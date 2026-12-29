#include "PresetSave.h"

#include "WindowsNames.h"
#include "Win.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <map>
#include <system_error>
#include <utility>

namespace solstice::editor
{
namespace
{

std::string pathTextError(const std::error_code& error)
{
    return error ? error.message() : "The preset name is invalid.";
}

// Adds the extension after the full name, so "Piano.v2" keeps ".v2". A name with the extension keeps it as is.
std::string presetFileName(const std::string& name)
{
    constexpr std::string_view extension = ".equatorpreset";
    const bool hasExtension = name.size() >= extension.size()
        && std::equal(extension.begin(), extension.end(), name.end() - static_cast<std::ptrdiff_t>(extension.size()),
                      [](char wanted, char actual)
                      { return wanted == std::tolower(static_cast<unsigned char>(actual)); });
    return hasExtension ? name : name + std::string(extension);
}

bool validName(std::string_view name, std::string& error)
{
    if (name.empty())
    {
        error = "Enter a preset name.";
        return false;
    }
    try
    {
        const auto wide = std::filesystem::u8path(std::string(name)).wstring();
        if (wide.size() > 240)
        {
            error = "The preset name is too long.";
            return false;
        }
        if (wide.back() == L' ' || wide.back() == L'.')
        {
            error = "The preset name cannot end with a space or dot.";
            return false;
        }
        if (win::isReservedWindowsFileName(wide))
        {
            error = "Windows reserves this preset name.";
            return false;
        }
        if (!win::safeWindowsFileNameComponent(wide))
        {
            error = "The preset name contains a character that Windows does not allow.";
            return false;
        }
        return true;
    }
    catch (const std::exception&)
    {
        error = "The preset name is invalid.";
        return false;
    }
}

bool scalarEditsOnly(const preset::PresetDocument& baseline, const preset::PresetDocument& current)
{
    if (baseline.bytes() == current.bytes() || *baseline.bytes() == *current.bytes())
        return true;
    std::map<std::string, std::string> values;
    for (const auto& parameter : current.parameters())
        values.emplace(parameter.id, parameter.value.value);
    auto document = std::shared_ptr<const preset::PresetDocument>(&baseline, [](const preset::PresetDocument*) {});
    for (const auto& parameter : baseline.parameters()) {
        const auto found = values.find(parameter.id);
        if (found == values.end())
            return false;
        if (found->second != parameter.value.value) {
            const auto& id = parameter.id;
            if ((id.rfind("Source ", 0) == 0 || id.rfind("Effect ", 0) == 0)
                && id.size() >= 5 && id.compare(id.size() - 5, 5, " Type") == 0)
                return false;
            const auto planned = preset::planParamValue(*document, id, found->second);
            if (!planned.valid())
                return false;
            const auto applied = preset::apply(*document, planned.plan);
            if (!applied.valid())
                return false;
            document = applied.document;
        }
        values.erase(found);
    }
    return values.empty() && *document->bytes() == *current.bytes();
}

} // namespace

std::string presetNameError(const std::string_view name)
{
    std::string error;
    validName(name, error);
    return error;
}

PresetMetadata saveAsMetadata(const ui::SaveAsRequest& request)
{
    std::string tags;
    for (const auto& tag : request.tags)
    {
        if (tag == "5D" || tag == "2D")
            continue;
        if (!tags.empty())
            tags += ',';
        tags += tag;
    }
    if (!tags.empty())
        tags += ',';
    tags += request.type == ui::SaveAsPresetType::Mpe ? "5D" : "2D";
    return { std::move(tags), request.description };
}

ui::SaveAsModel saveAsModel(
    const std::filesystem::path& myPresets,
    const ui::SaveAsRequest& request,
    const std::optional<std::filesystem::path>& openFile)
{
    ui::SaveAsModel model;
    model.request = request;
    if (!validName(request.name, model.error))
        return model;
    if (myPresets.empty())
    {
        model.error = "Choose the My presets folder in ROLI Setup.";
        return model;
    }

    std::error_code absoluteError;
    const auto absoluteRoot = std::filesystem::absolute(myPresets, absoluteError);
    if (absoluteError)
    {
        model.error = pathTextError(absoluteError);
        return model;
    }
    const auto root = win::resolveFinalPath(absoluteRoot);
    std::error_code directoryError;
    const bool rootDirectory =
        !directoryError && std::filesystem::is_directory(root.path, directoryError);
    if (!root.status.ok || directoryError || !rootDirectory)
    {
        model.error = "Choose the My presets folder in ROLI Setup.";
        return model;
    }
    const auto folder = request.type == ui::SaveAsPresetType::Mpe
        ? std::filesystem::path("MPE") : std::filesystem::path("Standard");
    model.target = root.path / folder / std::filesystem::u8path(presetFileName(request.name));

    std::error_code error;
    const bool exists = std::filesystem::exists(model.target, error);
    if (error)
    {
        model.error = pathTextError(error);
        return model;
    }
    model.mode = exists ? ui::SaveAsMode::Update : ui::SaveAsMode::SaveAs;
    if (openFile)
    {
        const auto absoluteOpen = std::filesystem::absolute(*openFile, absoluteError);
        if (absoluteError)
        {
            model.error = pathTextError(absoluteError);
            model.available = false;
            return model;
        }
        if (win::sameWindowsPath(absoluteOpen, model.target))
            model.mode = ui::SaveAsMode::Update;
    }
    model.available = true;
    return model;
}

PresetSessionResult saveCandidateAs(
    std::shared_ptr<const preset::PresetDocument> candidate,
    const std::filesystem::path& factoryRoot,
    const std::filesystem::path& file,
    const PresetMetadata& metadata,
    solstice::win::RuntimeLog* log)
{
    if (candidate == nullptr || presetAccess(*candidate) != PresetAccess::Editable)
        return { false, "The candidate cannot be saved.", {}, {} };
    // A separate session gives the candidate the Save As rules without a change to the open preset.
    PresetSession copy(factoryRoot, log);
    const auto loaded = copy.newFromTemplate(std::move(candidate));
    if (!loaded.ok)
        return loaded;
    return copy.saveAs(file, false, metadata);
}

PresetSessionResult PresetCandidate::open(
    PresetSession& session, std::shared_ptr<const preset::PresetDocument> candidate)
{
    if (candidate == nullptr || presetAccess(*candidate) != PresetAccess::Editable)
        return { false, "The candidate cannot open in the editor.", {}, {} };
    // A second candidate would replace the first and its edits. The user saves or discards the first one before.
    if (owns(session))
        return { false, "A candidate is open in the editor. Save it with SAVE AS or discard it first.", {}, {} };
    auto earlier = session.snapshot();
    const auto result = session.newFromTemplate(std::move(candidate));
    if (!result.ok)
        return result;
    name_ = (earlier.path() ? earlier.path()->stem().u8string() : std::string("init MPE")) + " PRISM";
    earlier_ = std::move(earlier);
    revision_ = session.revision();
    generation_ = session.documentGeneration();
    ++attachment_;
    attached_ = true;
    baseline_ = session.document();
    marks_.clear();
    pins_.clear();
    return result;
}

PresetSessionResult PresetCandidate::update(PresetSession& session, const std::uint64_t attachment,
                                            std::shared_ptr<const preset::PresetDocument> candidate,
                                            std::vector<CandidateMark> marks)
{
    if (!owns(session, attachment))
        return { false, "The candidate is not open in the editor.", {}, {} };
    if (candidate == nullptr || presetAccess(*candidate) != PresetAccess::Editable)
        return { false, "The candidate cannot open in the editor.", {}, {} };
    if (baseline_ && session.document() && !scalarEditsOnly(*baseline_, *session.document()))
        return { false, "Save or discard your candidate edits before replacing it.", {}, {} };
    auto pins = pinned(session);
    const auto result = session.newFromTemplate(std::move(candidate));
    if (!result.ok)
        return result;
    revision_ = session.revision();
    generation_ = session.documentGeneration();
    baseline_ = session.document();
    marks_ = std::move(marks);
    pins_ = std::move(pins);
    return result;
}

bool PresetCandidate::owns(const PresetSession& session) const noexcept
{
    return attached_ && earlier_ && session.revision() == revision_;
}

bool PresetCandidate::owns(const PresetSession& session, const std::uint64_t attachment) const noexcept
{
    return attachment != 0 && attachment == attachment_ && owns(session);
}

bool PresetCandidate::edited(const PresetSession& session) const noexcept
{
    return owns(session) && (session.documentGeneration() != generation_ || !pins_.empty());
}

std::vector<std::string> PresetCandidate::pinned(const PresetSession& session) const
{
    if (!owns(session) || baseline_ == nullptr)
        return {};
    auto pins = pins_;
    const auto document = session.document();
    if (document != nullptr && document != baseline_)
    {
        // A field is pinned when its stored value differs from the document that PRISM put in the editor.
        std::map<std::string, std::string> before;
        for (const auto& parameter : baseline_->parameters())
            before.emplace(parameter.id, parameter.value.value);
        for (const auto& parameter : document->parameters())
        {
            const auto found = before.find(parameter.id);
            if (found == before.end() || found->second != parameter.value.value)
                pins.push_back(parameter.id);
            if (found != before.end())
                before.erase(found);
        }
        for (const auto& removed : before)
            pins.push_back(removed.first);
    }
    std::sort(pins.begin(), pins.end());
    pins.erase(std::unique(pins.begin(), pins.end()), pins.end());
    return pins;
}

void PresetCandidate::markFields(const PresetSession& session, ui::ControlValues& values) const
{
    if (!owns(session))
        return;
    for (const auto& mark : marks_)
        if (const auto found = values.find(juce::String::fromUTF8(mark.fieldId.c_str())); found != values.end())
        {
            found->second.prism = ui::PrismMark::Changed;
            found->second.prismReason = juce::String::fromUTF8(mark.reason.c_str());
        }
    for (const auto& pin : pinned(session))
        if (const auto found = values.find(juce::String::fromUTF8(pin.c_str())); found != values.end())
        {
            found->second.prism = ui::PrismMark::Pinned;
            found->second.prismReason = candidatePinnedText;
        }
}

std::optional<std::filesystem::path> PresetCandidate::earlierPath() const
{
    return earlier_ ? earlier_->path() : std::nullopt;
}

PresetSessionResult PresetCandidate::restore(PresetSession& session)
{
    if (!owns(session))
        return { false, "The candidate is not open in the editor.", {}, {} };
    const auto result = session.restoreSnapshot(*earlier_);
    if (!result.ok)
        return result;
    attached_ = false;
    earlier_.reset();
    baseline_.reset();
    marks_.clear();
    pins_.clear();
    return result;
}

PresetSessionResult PresetCandidate::saveAs(PresetSession& session, const std::filesystem::path& file,
                                            const PresetMetadata& metadata, solstice::win::RuntimeLog* log)
{
    if (!owns(session))
        return { false, "The candidate is not open in the editor.", {}, {} };
    if (const auto earlier = earlierPath(); earlier && win::sameWindowsPath(*earlier, file))
        return { false, "Type a new name. The candidate cannot replace the preset from before.", {}, {} };
    const auto saved = saveCandidateAs(session.document(), session.factoryRoot(), file, metadata, log);
    if (!saved.ok)
        return saved;
    return restore(session);
}

} // namespace solstice::editor
