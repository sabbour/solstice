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

#include <windows.h>

namespace
{
constexpr auto defaultPlugin =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

struct Step
{
    enum class Kind
    {
        initial,
        preset,
        rawState
    };

    Kind kind = Kind::initial;
    std::filesystem::path inputPath;
    std::filesystem::path dumpStatePath;
    std::filesystem::path renderPath;
    int pumpMilliseconds = 0;
};

struct Options
{
    std::filesystem::path pluginPath = defaultPlugin;
    std::vector<Step> steps {Step {}};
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
    // Dump, render, and pump options apply to the most recent load step.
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
            && takeValue (
                arguments, index, options.steps.back().dumpStatePath))
            continue;
        if (arguments[index] == "--render"
            && takeValue (
                arguments, index, options.steps.back().renderPath))
            continue;
        if (arguments[index] == "--pump-ms"
            && index + 1 < arguments.size())
        {
            options.steps.back().pumpMilliseconds =
                std::stoi (arguments[++index]);
            continue;
        }
        if (arguments[index] == "--load-preset"
            || arguments[index] == "--set-state-file")
        {
            Step step;
            step.kind = arguments[index] == "--load-preset"
                ? Step::Kind::preset
                : Step::Kind::rawState;
            if (takeValue (arguments, index, step.inputPath))
            {
                options.steps.push_back (step);
                continue;
            }
        }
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

void pumpMessages (const int milliseconds)
{
    // The plugin builds its graph and applies state on the Windows message thread.
    const auto end =
        GetTickCount64() + static_cast<ULONGLONG> (milliseconds);
    while (GetTickCount64() < end)
    {
        MSG message {};
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage (&message);
            DispatchMessageW (&message);
        }
        Sleep (5);
    }
}

// The plugin applies state on the message thread. A startup restore can
// replace state that arrives early. Apply the state again if the readback differs.
bool loadPreset (solstice::host::HostSession& session,
                 const std::string& preset)
{
    using solstice::host::PresetStateAdapter;
    constexpr int attempts = 3;
    constexpr int pollMilliseconds = 500;
    constexpr int timeoutMilliseconds = 20000;
    for (int attempt = 1; attempt <= attempts; ++attempt)
    {
        const auto current = session.getState();
        if (! current.ok())
        {
            std::cerr << current.error << '\n';
            return false;
        }
        const auto state =
            PresetStateAdapter::build (preset, current);
        if (! state.ok())
        {
            std::cerr << state.error << '\n';
            return false;
        }
        if (const auto result = session.setState (state); ! result.ok())
        {
            std::cerr << result.error << '\n';
            return false;
        }

        // Readback waits for asynchronous plugin state, which a startup restore can replace.
        const auto expected = PresetStateAdapter::loadedPresetUuid (state);
        for (int waited = 0;
             waited < timeoutMilliseconds;
             waited += pollMilliseconds)
        {
            pumpMessages (pollMilliseconds);
            if (PresetStateAdapter::loadedPresetUuid (session.getState())
                == expected)
            {
                std::cout << "confirmed\t" << expected << "\tattempt "
                          << attempt << '\t'
                          << waited + pollMilliseconds << " ms\n";
                return true;
            }
        }
    }
    std::cerr << "The plugin did not keep the preset state.\n";
    return false;
}

double rms (const solstice::host::RenderResult& render)
{
    if (render.interleavedSamples.empty())
        return 0.0;
    double sum = 0.0;
    for (const auto sample : render.interleavedSamples)
        sum += static_cast<double> (sample) * sample;
    return std::sqrt (
        sum / static_cast<double> (render.interleavedSamples.size()));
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
    // The probe writes little-endian 16-bit PCM in interleaved channel order.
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

    for (const auto& step : options.steps)
    {
        if (step.kind != Step::Kind::initial)
        {
            const auto input = readFile (step.inputPath);
            if (input.empty())
            {
                std::cerr << "Could not read input: "
                          << step.inputPath.string() << '\n';
                return 1;
            }
            if (step.kind == Step::Kind::preset)
            {
                if (! loadPreset (*loaded.session, input))
                    return 1;
            }
            else
            {
                solstice::host::PluginStateBlob state;
                const auto* data =
                    reinterpret_cast<const std::byte*> (input.data());
                state.bytes.assign (data, data + input.size());
                if (const auto result =
                        loaded.session->setState (state);
                    ! result.ok())
                {
                    std::cerr << result.error << '\n';
                    return 1;
                }
            }
            std::cout << "loaded\t" << step.inputPath.string() << '\n';
        }

        if (step.pumpMilliseconds > 0)
            pumpMessages (step.pumpMilliseconds);

        if (! step.dumpStatePath.empty())
        {
            const auto state = loaded.session->getState();
            if (! state.ok())
            {
                std::cerr << state.error << '\n';
                return 1;
            }
            if (! writeFile (step.dumpStatePath, state))
            {
                std::cerr << "Could not write state: "
                          << step.dumpStatePath.string() << '\n';
                return 1;
            }
        }

        if (! step.renderPath.empty())
        {
            const auto render = loaded.session->renderFixedMidi();
            if (! render.ok())
            {
                std::cerr << render.error << '\n';
                return 1;
            }
            if (! writeWaveFile (step.renderPath, render))
            {
                std::cerr << "Could not write render: "
                          << step.renderPath.string() << '\n';
                return 1;
            }
            std::cout << "rms\t" << std::setprecision (6) << rms (render)
                      << '\t' << step.renderPath.string() << '\n';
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
        // Exit 2 is reserved for command-line errors.
        return 2;

    juce::ScopedJuceInitialiser_GUI initializer;
    return run (options);
}
