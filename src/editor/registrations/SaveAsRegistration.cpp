#include "registrations/EditorRegistration.h"

#include "PresetSave.h"

#include <memory>
#include <sstream>
#include <utility>
#include <variant>

namespace solstice::editor
{
namespace
{
std::string trimmed(const std::string& text)
{
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// The first request: the name of the open preset and the type, the tags, and the description of document.
ui::SaveAsRequest currentRequest(
    const PresetSession& session, const std::shared_ptr<const preset::PresetDocument>& document)
{
    ui::SaveAsRequest request;
    request.name = session.path() ? session.path()->stem().u8string() : std::string("init MPE");
    if (document == nullptr)
        return request;

    std::istringstream tags(document->tags().value);
    for (std::string tag; std::getline(tags, tag, ',');)
    {
        tag = trimmed(tag);
        // The type tag is the type choice of the panel. The save writes it again as the last tag.
        if (tag == "5D")
            request.type = ui::SaveAsPresetType::Mpe;
        else if (tag == "2D")
            request.type = ui::SaveAsPresetType::Standard;
        else if (!tag.empty())
            request.tags.push_back(tag);
    }
    request.description = document->description().value;
    return request;
}

std::string errorText(const PresetSessionResult& result)
{
    if (!result.error.empty())
        return result.error;
    if (!result.diagnostics.empty())
        return result.diagnostics.front().message;
    return "The preset did not save.";
}
} // namespace

// #57 owns the target, the replacement decision, and the write. This slice shows the panel and keeps it open after
// an error, so the user can change the name and try again.
void registerSaveAs(EditorParts& parts)
{
    if (parts.saveAs == nullptr)
        return;

    // The candidate of the open panel. An empty document means that the panel saves the open preset.
    auto candidate = std::make_shared<CandidateSaveAs>();
    // True when the panel saves the candidate that is open in the editor.
    auto draft = std::make_shared<bool>(false);

    const auto modelFor = [&parts, candidate, draft](const ui::SaveAsRequest& request)
    {
        const auto folder = parts.userPresets ? parts.userPresets() : std::filesystem::path();
        const auto openFile = *draft && parts.candidate != nullptr ? parts.candidate->earlierPath() : parts.session.path();
        auto model = saveAsModel(folder, request, openFile);
        // A candidate is always a new file. It never replaces the open preset or another preset.
        if ((candidate->document != nullptr || *draft) && model.available && model.mode == ui::SaveAsMode::Update)
        {
            model.mode = ui::SaveAsMode::SaveAs;
            model.available = false;
            model.error = "A preset with this name exists. Type a new name.";
        }
        return model;
    };

    auto afterSave = std::make_shared<std::function<void()>>();
    auto openedRevision = std::make_shared<std::uint64_t>(0);

    parts.openSaveAs = [&parts, modelFor, afterSave, openedRevision, candidate, draft](std::function<void()> after)
    {
        if (!parts.session.canSaveAs())
        {
            parts.showMessage("Save As is unavailable for this version.");
            return;
        }
        *candidate = {};
        *draft = parts.candidate != nullptr && parts.candidate->owns(parts.session);
        *afterSave = std::move(after);
        *openedRevision = parts.session.revision();
        auto request = currentRequest(parts.session, parts.session.document());
        if (*draft)
            request.name = parts.candidate->name();
        parts.saveAs->setModel(modelFor(request));
        parts.shell.showModal(parts.saveAs, &parts.shell.saveAsButton());
    };

    parts.openCandidateSaveAs = [&parts, modelFor, afterSave, candidate, draft](CandidateSaveAs next)
    {
        if (next.document == nullptr || presetAccess(*next.document) != PresetAccess::Editable
            || (next.current && !next.current()))
        {
            parts.showMessage("The candidate is old. Match again to make a new candidate.");
            return;
        }
        *afterSave = {};
        *draft = false;
        *candidate = std::move(next);
        auto request = currentRequest(parts.session, candidate->document);
        request.name += candidate->nameSuffix;
        parts.saveAs->setModel(modelFor(request));
        parts.shell.showModal(parts.saveAs, &parts.shell.saveAsButton());
    };

    parts.saveAs->setActionCallback(
        [&parts, modelFor, afterSave, openedRevision, candidate, draft](const ui::SaveAsAction& action)
        {
            if (std::holds_alternative<ui::CancelSaveAs>(action))
            {
                // Cancel writes nothing, so an existing file stays as it is.
                *afterSave = {};
                *candidate = {};
                *draft = false;
                parts.shell.closeModal();
                return;
            }
            if (const auto* edit = std::get_if<ui::EditSaveAs>(&action))
            {
                parts.saveAs->setModel(modelFor(edit->request));
                return;
            }

            if (candidate->document != nullptr)
            {
                const auto& submit = std::get<ui::SubmitSaveAs>(action);
                auto model = modelFor(submit.request);
                if (candidate->current && !candidate->current())
                {
                    model.available = false;
                    model.error = "The candidate is old. Close and match again.";
                }
                if (!model.available)
                {
                    parts.saveAs->setModel(std::move(model));
                    return;
                }
                const auto result = saveCandidateAs(candidate->document, parts.session.factoryRoot(), model.target,
                                                    saveAsMetadata(submit.request), parts.log);
                if (!result.ok)
                {
                    model.error = errorText(result);
                    parts.saveAs->setModel(std::move(model));
                    return;
                }
                const auto saved = std::exchange(*candidate, {});
                if (parts.refreshLibrary)
                    parts.refreshLibrary();
                parts.shell.closeModal();
                if (saved.saved)
                    saved.saved(model.target);
                return;
            }

            if (parts.session.revision() != *openedRevision)
            {
                auto stale = parts.saveAs->model();
                stale.available = false;
                stale.error = "The open preset changed. Close and open Save As again.";
                parts.saveAs->setModel(std::move(stale));
                return;
            }

            if (*draft)
            {
                // The edited candidate in the editor goes to a new file. A failure keeps the draft open.
                const auto& submit = std::get<ui::SubmitSaveAs>(action);
                auto model = modelFor(submit.request);
                if (!model.available)
                {
                    parts.saveAs->setModel(std::move(model));
                    return;
                }
                const auto result = parts.candidate->saveAs(parts.session, model.target,
                                                            saveAsMetadata(submit.request), parts.log);
                if (!result.ok)
                {
                    model.error = errorText(result);
                    parts.saveAs->setModel(std::move(model));
                    return;
                }
                *draft = false;
                parts.wiring.sync();
                if (parts.refresh)
                    parts.refresh();
                if (parts.refreshLibrary)
                    parts.refreshLibrary();
                parts.wiring.documentReplaced();
                parts.shell.closeModal();
                if (auto continuation = std::exchange(*afterSave, {}))
                    continuation();
                return;
            }

            const auto& submit = std::get<ui::SubmitSaveAs>(action);
            const auto shownTarget = parts.saveAs->model().target;
            auto model = modelFor(submit.request);
            // A name that exists shows Update and the warning first. Only a click on Update for the target that the
            // panel showed replaces the file. A name typed after the panel showed Update gets its own warning first.
            const bool confirmed = submit.mode == ui::SaveAsMode::Update && model.target == shownTarget;
            if (!model.available || (model.mode == ui::SaveAsMode::Update && !confirmed))
            {
                parts.saveAs->setModel(std::move(model));
                return;
            }

            const auto result = parts.session.saveAs(
                model.target, model.mode == ui::SaveAsMode::Update, saveAsMetadata(submit.request));
            if (!result.ok)
            {
                model.error = errorText(result);
                parts.saveAs->setModel(std::move(model));
                return;
            }
            parts.wiring.sync();
            if (parts.refresh)
                parts.refresh();
            if (parts.refreshLibrary)
                parts.refreshLibrary();
            parts.wiring.documentReplaced(true);
            parts.shell.closeModal();
            if (auto continuation = std::exchange(*afterSave, {}))
                continuation();
        });
}
} // namespace solstice::editor
