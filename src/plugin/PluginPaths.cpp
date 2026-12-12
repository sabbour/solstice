#include "PluginPaths.h"

#include <juce_data_structures/juce_data_structures.h>

namespace solstice::plugin
{
namespace
{
juce::PropertiesFile::Options settingsOptions()
{
    // The same storage parameters as the application, so both read one file.
    juce::PropertiesFile::Options options;
    options.applicationName = "Solstice";
    options.filenameSuffix = ".settings";
    options.folderName = "Solstice";
    options.commonToAllUsers = false;
    options.doNotSave = true;
    return options;
}
} // namespace

juce::File solsticeSettingsFile()
{
    return settingsOptions().getDefaultFile();
}

std::filesystem::path pluginUserPresets (
    const juce::File& settingsFile,
    const std::filesystem::path& documents)
{
    if (settingsFile.existsAsFile())
    {
        const juce::PropertiesFile settings (settingsFile, settingsOptions());
        const auto presets = settings.getValue ("setup.userPresets");
        if (presets.isNotEmpty())
            return std::filesystem::path (presets.toWideCharPointer());
    }
    return documents / L"ROLI" / L"Equator2" / L"Presets";
}
} // namespace solstice::plugin