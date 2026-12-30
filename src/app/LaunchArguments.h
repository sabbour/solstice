#pragma once

#include <juce_core/juce_core.h>

#include <filesystem>
#include <optional>
#include <string>
#include <cstdint>
#include <vector>

namespace solstice::app
{
/** A value-owned headless command. parseLaunchArguments sets errors without throwing. */
struct PrismLaunchArguments
{
    std::string action { "separate" };
    std::string separator { "htdemucs" };
    std::string mode { "factory" };
    std::string stem;
    std::string sourceId;
    std::string error;
    std::vector<std::string> pins;
    std::filesystem::path input;
    std::filesystem::path preset;
    std::filesystem::path factoryRoot;
    std::filesystem::path scratchModel;
    std::filesystem::path cacheRoot;
    std::filesystem::path output;
    std::filesystem::path candidate;
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    /** Optional match deadline in whole seconds. Zero keeps the default search. */
    std::uint64_t matchDeadlineSeconds = 0;
    bool offline = false;
    bool help = false;
};

/**
 * The meaning of the Solstice command line.
 *
 * utility is true for PRISM commands, --version-file and --build-stamp-file.
 * These commands run independently of an open Solstice window. preset
 * is the first argument that is not an option, as an absolute path. Explorer
 * sends it when the user opens an .equatorpreset file. The value does not
 * check that the file exists; the editor reports that when it opens the file.
 */
struct LaunchArguments
{
    bool utility { false };
    std::optional<std::filesystem::path> preset;
    std::optional<PrismLaunchArguments> prism;
};

/** Returns owned tokens without outer quotes. Any thread can call this.
    Malformed commands return tokens for the parser to validate. */
[[nodiscard]] juce::StringArray launchTokens(const juce::String& commandLine);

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
