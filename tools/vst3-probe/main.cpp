#include "HostSession.h"
#include "PresetStateAdapter.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr auto defaultPlugin =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

struct Options
{
    std::filesystem::path pluginPath = defaultPlugin;
    std::filesystem::path dumpStatePath;
    std::filesystem::path presetPath;
    std::filesystem::path renderPath;
    bool dumpParameters = false;
};

bool takeValue (const std::vector<std::string>& arguments,
                std::size_t& index,
                std::filesystem::path& destination)
{
    if (index + 1 >= arguments.size())
        return false;
    destination = arguments[++index];
    return true;
}

bool parseOptions (const std::vector<std::string>& arguments, Options& options)
{
    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        if (arguments[index] == "--plugin"
            && takeValue (arguments, index, options.pluginPath))
            continue;
        if (arguments[index] == "--dump-params")
        {
            options.dumpParameters = true;
            continue;
        }
        if (arguments[index] == "--dump-state"
            && takeValue (arguments, index, options.dumpStatePath))
            continue;
        if (arguments[index] == "--load-preset"
            && takeValue (arguments, index, options.presetPath))
            continue;
        if (arguments[index] == "--render"
            && takeValue (arguments, index, options.renderPath))
            continue;
        std::cerr << "Unknown or incomplete option: " << arguments[index]
                  << '\n';
        return false;
    }
    return true;
}

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

bool writeFile (const std::filesystem::path& path,
                const solstice::host::PluginStateBlob& state)
{
    std::ofstream stream (path, std::ios::binary);
    if (! stream)
        return false;
    stream.write (reinterpret_cast<const char*> (state.bytes.data()),
                  static_cast<std::streamsize> (state.bytes.size()));
    return stream.good();
}

void writeUint16 (std::ofstream& stream, const std::uint16_t value)
{
    const char bytes[] = {static_cast<char> (value & 0xFFU),
                          static_cast<char> ((value >> 8U) & 0xFFU)};
    stream.write (bytes, sizeof (bytes));
}

void writeUint32 (std::ofstream& stream, const std::uint32_t value)
{
    const char bytes[] = {static_cast<char> (value & 0xFFU),
                          static_cast<char> ((value >> 8U) & 0xFFU),
                          static_cast<char> ((value >> 16U) & 0xFFU),
                          static_cast<char> ((value >> 24U) & 0xFFU)};
    stream.write (bytes, sizeof (bytes));
}

bool writeWaveFile (const std::filesystem::path& path,
                    const solstice::host::RenderResult& render)
{
    if (! render.ok() || render.channels > 2
        || render.frames
               > (std::numeric_limits<std::uint32_t>::max() - 36U)
                     / (render.channels * 2U))
        return false;

    std::ofstream stream (path, std::ios::binary);
    if (! stream)
        return false;
    const auto channels = static_cast<std::uint16_t> (render.channels);
    const auto byteRate = render.sampleRate * channels * 2U;
    const auto dataSize =
        static_cast<std::uint32_t> (render.frames * channels * 2U);

    stream.write ("RIFF", 4);
    writeUint32 (stream, 36U + dataSize);
    stream.write ("WAVEfmt ", 8);
    writeUint32 (stream, 16);
    writeUint16 (stream, 1);
    writeUint16 (stream, channels);
    writeUint32 (stream, render.sampleRate);
    writeUint32 (stream, byteRate);
    writeUint16 (stream, static_cast<std::uint16_t> (channels * 2U));
    writeUint16 (stream, 16);
    stream.write ("data", 4);
    writeUint32 (stream, dataSize);

    for (const auto sample : render.interleavedSamples)
    {
        const auto limited = std::clamp (sample, -1.0F, 1.0F);
        const auto integer = static_cast<std::int16_t> (
            std::lround (limited * 32767.0));
        writeUint16 (stream, static_cast<std::uint16_t> (integer));
    }
    return stream.good();
}

int run (const Options& options)
{
    const auto loaded = solstice::host::HostSession::load (options.pluginPath);
    if (! loaded.ok())
    {
        std::cerr << loaded.error << '\n';
        return 1;
    }

    if (options.dumpParameters)
    {
        const auto parameters = loaded.session->listParameters();
        if (! parameters.ok())
        {
            std::cerr << parameters.error << '\n';
            return 1;
        }
        for (const auto& parameter : parameters.parameters)
            std::cout << parameter.index << '\t' << parameter.id << '\t'
                      << std::setprecision (9) << parameter.value << '\t'
                      << parameter.name << '\n';
    }

    if (! options.presetPath.empty())
    {
        const auto preset = readFile (options.presetPath);
        if (preset.empty())
        {
            std::cerr << "Could not read preset: "
                      << options.presetPath.string() << '\n';
            return 1;
        }
        const auto state =
            solstice::host::PresetStateAdapter::build (preset);
        if (! state.ok())
        {
            std::cerr << state.error << '\n';
            return 1;
        }
        const auto result = loaded.session->setState (state);
        if (! result.ok())
        {
            std::cerr << result.error << '\n';
            return 1;
        }
    }

    if (! options.dumpStatePath.empty())
    {
        const auto state = loaded.session->getState();
        if (! state.ok())
        {
            std::cerr << state.error << '\n';
            return 1;
        }
        if (! writeFile (options.dumpStatePath, state))
        {
            std::cerr << "Could not write state: "
                      << options.dumpStatePath.string() << '\n';
            return 1;
        }
    }

    if (! options.renderPath.empty())
    {
        const auto render = loaded.session->renderFixedMidi();
        if (! render.ok())
        {
            std::cerr << render.error << '\n';
            return 1;
        }
        if (! writeWaveFile (options.renderPath, render))
        {
            std::cerr << "Could not write render: "
                      << options.renderPath.string() << '\n';
            return 1;
        }
    }
    return 0;
}
} // namespace

int main (const int argc, const char* const argv[])
{
    std::vector<std::string> arguments;
    arguments.reserve (static_cast<std::size_t> (argc - 1));
    for (int index = 1; index < argc; ++index)
        arguments.emplace_back (argv[index]);

    Options options;
    if (! parseOptions (arguments, options))
        return 2;

    juce::ScopedJuceInitialiser_GUI initializer;
    return run (options);
}
