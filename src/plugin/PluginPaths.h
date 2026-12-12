#pragma once

#include <juce_core/juce_core.h>

#include <filesystem>

namespace solstice::plugin
{
/**
 * Returns the settings file of the Solstice application:
 * %APPDATA%\Solstice\Solstice.settings. The plug-in reads it and never
 * writes it. Any thread can call it. It does no file I/O.
 */
[[nodiscard]] juce::File solsticeSettingsFile();

/**
 * Returns the My presets folder of the plug-in. It reads the
 * setup.userPresets value from settingsFile and does not write the file. A
 * missing file, a file that does not read, or an empty value gives
 * documents\ROLI\Equator2\Presets. The caller owns the result. Call it on the
 * message thread. Allocation can throw an exception.
 */
[[nodiscard]] std::filesystem::path pluginUserPresets (
    const juce::File& settingsFile,
    const std::filesystem::path& documents);
} // namespace solstice::plugin