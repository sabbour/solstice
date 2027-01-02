#include "LaunchArguments.h"

#include <limits>
#include <set>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#endif

namespace solstice::app
{
namespace
{
std::filesystem::path absoluteArgument(const std::string& value)
{
    std::filesystem::path path(juce::String::fromUTF8(value.c_str()).toWideCharPointer());
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    return error ? path : absolute;
}

bool frames(std::string_view text, std::uint64_t& value)
{
    if (text.empty())
        return false;
    value = 0;
    for (const char character : text) {
        if (character < '0' || character > '9')
            return false;
        const auto digit = static_cast<unsigned>(character - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
            return false;
        value = value * 10 + digit;
    }
    return true;
}

void parsePrism(const juce::StringArray& arguments, int index, PrismLaunchArguments& command)
{
    std::set<std::string> seen;
    bool action = false;
    bool clip = false;
    const auto fail = [&command](const std::string& message) {
        if (command.error.empty())
            command.error = message;
    };
    const auto take = [&arguments](int& position, std::string& value) {
        if (position + 1 >= arguments.size())
            return false;
        const auto& next = arguments[position + 1];
        if (next.startsWith("--"))
            return false;
        value = next.toStdString();
        ++position;
        return !value.empty();
    };
    for (++index; index < arguments.size(); ++index) {
        const auto option = arguments[index].toStdString();
        if (option == "separate" || option == "match" || option == "help") {
            if (action)
                fail("Supply one PRISM action.");
            action = true;
            if (option == "help")
                command.help = true;
            else
                command.action = option;
            continue;
        }
        if (option == "--help" || option == "-h") {
            command.help = true;
            continue;
        }
        if (option == "--headless") {
            continue;
        }
        if (option == "--offline") {
            if (!seen.insert(option).second)
                fail("The option is repeated: " + option);
            command.offline = true;
            continue;
        }
        if (option != "--input" && option != "--source-id" && option != "--clip"
            && option != "--separator" && option != "--stem" && option != "--preset"
            && option != "--factory-root" && option != "--cache-root" && option != "--output"
            && option != "--candidate" && option != "--pin" && option != "--mode"
            && option != "--scratch-model" && option != "--match-deadline-seconds") {
            fail("Unknown PRISM option: " + option);
            continue;
        }
        if (option != "--pin" && !seen.insert(option).second)
            fail("The option is repeated: " + option);
        std::string value;
        if (!take(index, value)) {
            fail("The option needs a value: " + option);
            continue;
        }
        if (option == "--input")
            command.input = absoluteArgument(value);
        else if (option == "--source-id")
            command.sourceId = value;
        else if (option == "--clip") {
            clip = true;
            const auto colon = value.find(':');
            if (colon == std::string::npos || !frames(std::string_view(value).substr(0, colon), command.start)
                || !frames(std::string_view(value).substr(colon + 1), command.end)
                || command.start >= command.end)
                fail("The clip must be two increasing frame numbers: start:end.");
        }
        else if (option == "--separator")
            command.separator = value;
        else if (option == "--stem")
            command.stem = value;
        else if (option == "--preset")
            command.preset = absoluteArgument(value);
        else if (option == "--factory-root")
            command.factoryRoot = absoluteArgument(value);
        else if (option == "--mode")
            command.mode = value == "from-scratch" ? "scratch" : value;
        else if (option == "--scratch-model")
            command.scratchModel = absoluteArgument(value);
        else if (option == "--cache-root")
            command.cacheRoot = absoluteArgument(value);
        else if (option == "--output")
            command.output = absoluteArgument(value);
        else if (option == "--candidate")
            command.candidate = absoluteArgument(value);
        else if (option == "--pin")
            command.pins.push_back(value);
        else if (option == "--match-deadline-seconds") {
            if (!frames(value, command.matchDeadlineSeconds) || command.matchDeadlineSeconds == 0)
                fail("The match deadline must be a positive whole number of seconds.");
        }
    }
    if (command.help)
        return;
    if (command.input.empty() == command.sourceId.empty())
        fail("Supply either --input or --source-id.");
    if (!clip)
        fail("Supply --clip start:end.");
    if (command.separator != "htdemucs" && command.separator != "deformer")
        fail("The separator must be htdemucs or deformer.");
    if (command.mode != "factory" && command.mode != "scratch")
        fail("The match mode must be factory or scratch.");
    if (command.action != "match" && (!command.scratchModel.empty() || command.mode != "factory"))
        fail("--mode and --scratch-model need the match action.");
    if (command.action != "match" && command.matchDeadlineSeconds != 0)
        fail("--match-deadline-seconds needs the match action.");
    if (!command.stem.empty() && (command.stem.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") != std::string::npos))
        fail("The stem must be a lowercase stem ID.");
    if (command.action != "match" && (!command.preset.empty() || !command.factoryRoot.empty()
        || !command.candidate.empty() || !command.pins.empty()))
        fail("--preset, --factory-root, --candidate, and --pin need the match action.");
    if (command.action != "match" && !command.stem.empty())
        fail("--stem needs the match action.");
}
} // namespace

void allowForegroundHandoff() noexcept
{
#ifdef _WIN32
    AllowSetForegroundWindow(ASFW_ANY);
#endif
}

juce::StringArray launchTokens(const juce::String& commandLine)
{
    auto arguments = juce::StringArray::fromTokens(commandLine, " \t", "\"");
    for (auto& argument : arguments)
        argument = argument.unquoted();
    return arguments;
}

LaunchArguments parseLaunchArguments(const juce::String& commandLine)
{
    LaunchArguments result;
    const auto arguments = launchTokens(commandLine);
    const auto prism = arguments.indexOf("--prism");
    const auto alias = arguments.indexOf("--prism-headless");
    const auto headless = arguments.indexOf("--headless");
    if (prism >= 0 || alias >= 0 || headless >= 0) {
        if (prism >= 0 && alias >= 0) {
            result.utility = true;
            result.prism.emplace();
            result.prism->error = "Supply one PRISM command.";
            return result;
        }
        const auto position = prism >= 0 ? prism : alias >= 0 ? alias : headless;
        result.utility = true;
        result.prism.emplace();
        if (prism < 0 && alias < 0 && position == arguments.size() - 1)
            result.prism->help = true;
        parsePrism(arguments, position, *result.prism);
        return result;
    }
    for (const auto& raw : arguments)
    {
        const auto argument = raw.trim();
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
