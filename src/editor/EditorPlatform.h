#pragma once

#include "shell/ShellProfile.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace juce
{
class Component;
}

namespace solstice::editor
{
/** Selects product-owned shell behavior without exposing the product module. */
using ShellProfile = ui::ShellProfile;

/** Shared file locations. Each path is an owned copy. */
struct EditorPaths
{
    std::filesystem::path factoryPresets;
    std::filesystem::path myPresets;
    std::filesystem::path favorites;
    std::filesystem::path playlists;
    std::filesystem::path soundpacks;
};

/**
 * The folders of the content catalogs that the source content browser lists. Each path is an owned copy. A missing
 * or empty folder adds no entries. Any thread can copy it.
 */
struct ContentRoots
{
    std::filesystem::path factoryWavetables;
    std::filesystem::path factoryInstruments;
    std::filesystem::path soundpacks;
    std::filesystem::path userWavetables;
    std::filesystem::path userInstruments;
};

/** A file choice requested by the editor. */
enum class FileRequest
{
    OpenPreset,
    SavePreset,
    ImportRouteCurve,
    ExportRouteCurve,
    LoadExpressionCurve,
    SaveExpressionCurve,
    OpenEffectChain,
    SaveEffectChain,
    LoadEffectPreset,
    SaveEffectPreset
};

/** An update command of the desktop app menu. Any thread can read it. It cannot fail. */
enum class UpdateCommand
{
    Check,
    ViewRelease
};

/**
 * The update state that the desktop app menu shows. checking disables the
 * update rows. Empty release text shows no View Release row. release is the
 * offered version, with the channel for Dev. detail gives the full build
 * commit for Dev, the installer name, and its SHA-256 digest. A value type.
 * Any thread can copy it. Copy can throw an allocation exception.
 */
struct UpdateMenu
{
    bool checking { false };
    std::string release;
    std::string detail;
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
    // Opens a folder in the file manager and returns an empty string or the error text. This callback reports
    // its OS failure, so the preset browser can show it. Empty: the editor uses Windows File Explorer.
    std::function<std::string(const std::filesystem::path&)> openFolder;
    std::function<void(const std::string&)> openUrl;
    std::function<void()> openDeviceSettings;
    // Opens the audio device settings with the focus on Tuning mode. The opener gets the focus back when they close.
    // Empty: the Tuning button opens the MIDI settings of the plug-in.
    std::function<void(juce::Component& opener)> openTuningSettings;
    std::function<void()> openInstall;
    std::function<void()> openRoliSetup;
    // Runs each time the editor shows SYNTH, ROUTING, or EFFECTS, before the page shows.
    std::function<void()> editorShown;
    // The desktop app sets both update callbacks. Empty: the app menu has no update rows, as in the VST3.
    std::function<UpdateMenu()> updateMenu;
    std::function<void(UpdateCommand)> updateCommand;
    // The content catalogs. The editor scans them on a worker thread when a view first attaches, after a refresh in
    // the content browser, and after a file import. Empty: the editor lists only the catalogs that the product sets
    // in PresetWiring, and it cannot import files.
    std::optional<ContentRoots> content;
};

/**
 * Returns the shared file locations with myPresets. factoryPresets stays
 * empty, so PresetSession uses the default Equator2 factory root. favorites is
 * LocalAppData\Solstice\favorites.json and playlists is
 * Documents\ROLI\Equator2\Playlists. soundpacks is the installed Soundpacks
 * folder that gives the pack tiles. A missing known folder gives empty
 * favorites and playlists paths, so the editor has no collections, and an
 * empty soundpacks path, so the browser shows no Soundpack tiles. Call it on
 * the message thread. Allocation can throw an exception.
 */
EditorPaths standardEditorPaths(std::filesystem::path myPresets);

/**
 * Returns the standard content folders: the Equator2 Factory Library wavetables and samples and the installed
 * Soundpacks under Public Documents, and the user wavetables and samples under Documents\ROLI\Equator2\Samples.
 * A failed known folder query gives an empty path. Call it on any thread. Allocation can throw an exception.
 */
ContentRoots standardContentRoots();
} // namespace solstice::editor
