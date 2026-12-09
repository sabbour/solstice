#include "AppDiagnostics.h"

#include "RuntimeLog.h"

#include <juce_core/juce_core.h>

#include <filesystem>
#include <string>
#include <typeinfo>

namespace solstice::app
{

void logJuceException(
    solstice::win::RuntimeLog& log,
    const std::exception* exception,
    const juce::String& sourceFilename,
    const int lineNumber) noexcept
{
    try
    {
        log.write("juce_exception", {
            { "category", exception != nullptr ? typeid(*exception).name() : "unknown" },
            { "source", std::filesystem::path(
                sourceFilename.toWideCharPointer()).filename().u8string() },
            { "line", std::to_string(lineNumber) },
            { "outcome", "caught" }
        });
    }
    catch (...)
    {
    }
}

} // namespace solstice::app
