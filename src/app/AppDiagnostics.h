#pragma once

#include <exception>

namespace juce
{
class String;
}

namespace solstice::win
{
class RuntimeLog;
}

namespace solstice::app
{

/**
 * Writes the privacy-safe fields of one JUCE exception.
 *
 * The app owns log for the call. JUCE calls this function on the message
 * thread. Exception dispatch continues after a log failure.
 */
void logJuceException(
    solstice::win::RuntimeLog& log,
    const std::exception* exception,
    const juce::String& sourceFilename,
    int lineNumber) noexcept;

} // namespace solstice::app
