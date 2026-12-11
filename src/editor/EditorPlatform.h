#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace solstice::editor
{
/** Selects product-owned shell behavior without exposing the product module. */
enum class ShellProfile
{
    Desktop,
    Plugin
};

/** Shared file locations. Each path is an owned copy. */
struct EditorPaths
{
    std::filesystem::path factoryPresets;
    std::filesystem::path myPresets;
    std::filesystem::path favorites;
    std::filesystem::path playlists;
};

/** A file choice requested by the editor. */
enum class FileRequest
{
    OpenPreset,
    SavePreset
};

/**
 * Product-owned window and file operations.
 *
 * The controller owns the value. Every callback runs on the JUCE message
 * thread. A chooser callback receives no path when the user cancels. Callbacks
 * report no OS failure; the product shows or returns that failure in its own
 * workflow.
 */
struct EditorPlatform
{
    ShellProfile profile { ShellProfile::Desktop };
    EditorPaths paths;
    std::function<void(
        FileRequest,
        std::function<void(std::optional<std::filesystem::path>)>)> chooseFile;
    std::function<void(const std::filesystem::path&)> reveal;
    std::function<void(const std::string&)> openUrl;
    std::function<void()> openDeviceSettings;
    std::function<void()> openInstall;
};
} // namespace solstice::editor
