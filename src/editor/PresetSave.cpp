#include "PresetSave.h"

#include "WindowsNames.h"
#include "Win.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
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

} // namespace solstice::editor
