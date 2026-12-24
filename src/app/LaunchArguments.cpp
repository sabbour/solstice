#include "LaunchArguments.h"

#include <system_error>

#include <windows.h>

namespace solstice::app
{
void allowForegroundHandoff() noexcept
{
    AllowSetForegroundWindow(ASFW_ANY);
}

LaunchArguments parseLaunchArguments(const juce::String& commandLine)
{
    LaunchArguments result;
    const auto arguments = juce::StringArray::fromTokens(commandLine, " \t", "\"");
    for (const auto& raw : arguments)
    {
        const auto argument = raw.unquoted().trim();
        if (argument.isEmpty())
            continue;
        if (argument == "--version-file" || argument == "--build-stamp-file")
        {
            result.utility = true;
            continue;
        }
        if (result.utility || argument.startsWith("--") || result.preset)
            continue;

        std::filesystem::path path(argument.toWideCharPointer());
        std::error_code error;
        const auto absolute = std::filesystem::absolute(path, error);
        result.preset = error ? path : absolute;
    }
    if (result.utility)
        result.preset.reset();
    return result;
}
} // namespace solstice::app
