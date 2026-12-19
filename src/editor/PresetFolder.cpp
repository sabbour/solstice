#include "PresetFolder.h"

#include "Win.h"

#include <system_error>

namespace solstice::editor
{
PresetFolderResult openPresetFolder(const std::filesystem::path& folder, const FolderOpener& open)
{
    PresetFolderResult result;
    if (folder.empty())
    {
        result.error = "Solstice has no My presets folder. Open ROLI Setup and choose a folder.";
        return result;
    }
    const auto name = folder.u8string();

    std::error_code error;
    const auto status = std::filesystem::status(folder, error);
    if (error && status.type() != std::filesystem::file_type::not_found)
    {
        result.error = "Solstice cannot read the My presets folder " + name + ". " + error.message();
        return result;
    }
    if (status.type() == std::filesystem::file_type::not_found)
    {
        std::filesystem::create_directories(folder, error);
        if (error)
        {
            result.error = "Solstice cannot make the My presets folder " + name + ". " + error.message();
            return result;
        }
        result.created = true;
    }
    else if (status.type() != std::filesystem::file_type::directory)
    {
        result.error = "The My presets path is not a folder: " + name + ". Choose another folder in ROLI Setup.";
        return result;
    }

    const auto opened = open ? open(folder) : std::string("Solstice has no file manager.");
    if (!opened.empty())
    {
        result.error = "File Explorer did not open the My presets folder " + name + ". " + opened;
        return result;
    }
    result.ok = true;
    return result;
}

std::string openFolderInExplorer(const std::filesystem::path& folder)
{
    const auto result = solstice::win::openFolderInFileManager(folder);
    if (result.ok)
        return {};
    return result.message.empty() ? "Windows error " + std::to_string(result.error) + "." : result.message;
}
} // namespace solstice::editor
