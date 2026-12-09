#include "editor/EditorRegistration.h"

#include "PresetSave.h"

#include <sstream>
#include <utility>
#include <variant>

namespace solstice::app::editor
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

// The first request: the name, the type, the tags, and the description of the current preset.
ui::SaveAsRequest currentRequest(const PresetSession& session)
{
    ui::SaveAsRequest request;
    request.name = session.path() ? session.path()->stem().u8string() : std::string("init MPE");
    const auto document = session.document();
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

    const auto isUpgrade = [&parts]()
    {
        const auto document = parts.session.document();
        return document != nullptr && !document->valid() && parts.session.canSaveAs();
    };

    const auto modelFor = [&parts, isUpgrade](const ui::SaveAsRequest& request)
    {
        const auto folder = parts.userPresets ? parts.userPresets() : std::filesystem::path();
        return saveAsModel(folder, request, parts.session.path(), isUpgrade());
    };

    auto afterSave = std::make_shared<std::function<void()>>();
    auto openedRevision = std::make_shared<std::uint64_t>(0);

    parts.openSaveAs = [&parts, modelFor, afterSave, openedRevision](std::function<void()> after)
    {
        if (!parts.session.canSaveAs())
        {
            parts.showMessage("Save As is unavailable for this version.");
            return;
        }
        *afterSave = std::move(after);
        *openedRevision = parts.session.revision();
        parts.saveAs->setModel(modelFor(currentRequest(parts.session)));
        parts.shell.showModal(parts.saveAs, &parts.shell.saveAsButton());
    };

    parts.saveAs->setActionCallback(
        [&parts, modelFor, afterSave, openedRevision](const ui::SaveAsAction& action)
        {
            if (std::holds_alternative<ui::CancelSaveAs>(action))
            {
                // Cancel writes nothing, so an existing file stays as it is.
                *afterSave = {};
                parts.shell.closeModal();
                return;
            }
            if (const auto* edit = std::get_if<ui::EditSaveAs>(&action))
            {
                parts.saveAs->setModel(modelFor(edit->request));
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
} // namespace solstice::app::editor
