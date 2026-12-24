#pragma once

#include <juce_core/juce_core.h>

#include <filesystem>
#include <optional>

namespace solstice::app
{
/**
 * The meaning of the Solstice command line.
 *
 * utility is true for --version-file and --build-stamp-file. These runs write
 * one file and stop, so they can run next to an open Solstice window. preset
 * is the first argument that is not an option, as an absolute path. Explorer
 * sends it when the user opens an .equatorpreset file. The value does not
 * check that the file exists; the editor reports that when it opens the file.
 */
struct LaunchArguments
{
    bool utility { false };
    std::optional<std::filesystem::path> preset;
};

/**
 * Reads the command line without the executable name. Quoted arguments can
 * contain spaces. A relative path resolves against the current folder. Any
 * thread can call it. It does not throw for a malformed line; it returns the
 * parts that it can read.
 */
[[nodiscard]] LaunchArguments parseLaunchArguments(const juce::String& commandLine);

/**
 * Lets the running Solstice window come to the front when this process sends
 * it a command line. Windows gives the foreground right to the process that
 * the user started, so that process must pass it on. Any thread can call it.
 * A failure only leaves the window where it is.
 */
void allowForegroundHandoff() noexcept;
} // namespace solstice::app
