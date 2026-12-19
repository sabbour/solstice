#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace solstice::editor
{
/**
 * Opens one folder in the file manager. It returns an empty string on success
 * or the error text of the file manager. The caller owns the path.
 */
using FolderOpener = std::function<std::string(const std::filesystem::path&)>;

/** The result of one Open My presets folder request. The caller owns the value. */
struct PresetFolderResult
{
    bool ok = false;
    // True when this request made the missing folder.
    bool created = false;
    std::string error;
};

/**
 * Opens the configured My presets folder for the user.
 *
 * If the folder is missing, the function makes that folder and its missing
 * parents. It makes no subfolder and writes, copies, or deletes no file. An
 * empty path, a path that is not a folder, a failed create, or a failed open
 * returns ok false and an error that names the folder. Call it on the message
 * thread after an explicit user action. Allocation can throw an exception.
 */
PresetFolderResult openPresetFolder(const std::filesystem::path& folder, const FolderOpener& open);

/** Opens a folder in Windows File Explorer. Call it on the message thread. */
std::string openFolderInExplorer(const std::filesystem::path& folder);
} // namespace solstice::editor
