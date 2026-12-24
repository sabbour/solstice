#include "ContentImport.h"

#include "AssetDecoder.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace solstice::synth
{
namespace
{
constexpr std::uint32_t wavetableCycle = 2048U;
constexpr std::size_t maximumCycles = 256U;
constexpr juce::int64 maximumSampleFrames = 48'000LL * 60LL * 10LL;

struct LoadedAudio
{
    std::vector<std::vector<float>> channels;
    std::uint32_t sampleRate { 0 };
};

bool supportedExtension(const std::filesystem::path& file)
{
    auto extension = file.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return extension == ".wav" || extension == ".aif" || extension == ".aiff" || extension == ".flac";
}

std::optional<LoadedAudio> loadAudio(const std::filesystem::path& file, juce::int64 frameLimit, std::string& message)
{
    if (!supportedExtension(file))
    {
        message = "Use a WAV, AIFF, or FLAC file.";
        return std::nullopt;
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(file.wstring().c_str())));
    if (reader == nullptr || reader->numChannels == 0 || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        message = "Solstice cannot read the audio in this file.";
        return std::nullopt;
    }
    if (reader->lengthInSamples > frameLimit)
    {
        message = "The audio file is too long.";
        return std::nullopt;
    }
    const auto channels = static_cast<int>(std::min<unsigned int>(reader->numChannels, 2U));
    const auto frames = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> buffer(channels, frames);
    if (!reader->read(&buffer, 0, frames, 0, true, channels > 1))
    {
        message = "Solstice cannot read the audio in this file.";
        return std::nullopt;
    }
    LoadedAudio result;
    result.sampleRate = static_cast<std::uint32_t>(std::lround(reader->sampleRate));
    for (int channel = 0; channel < channels; ++channel)
        result.channels.emplace_back(buffer.getReadPointer(channel), buffer.getReadPointer(channel) + frames);
    return result;
}

std::string newId()
{
    return juce::Uuid().toString().toLowerCase().toStdString();
}

std::string hyphenated(const std::string& hex)
{
    return hex.substr(0, 8) + '-' + hex.substr(8, 4) + '-' + hex.substr(12, 4) + '-' + hex.substr(16, 4) + '-'
        + hex.substr(20);
}

// Returns a file or folder name in folder that is not in use: name, then "name 2", "name 3", and so on.
std::string freeName(const std::filesystem::path& folder, const std::string& name, const std::string& extension)
{
    for (int number = 1; number < 1000; ++number)
    {
        const auto candidate = number == 1 ? name : name + " " + std::to_string(number);
        std::error_code error;
        if (!std::filesystem::exists(folder / std::filesystem::u8path(candidate + extension), error) && !error)
            return candidate;
    }
    return name + " " + newId().substr(0, 8);
}

std::string safeName(const std::filesystem::path& audio)
{
    auto name = audio.stem().u8string();
    for (auto& ch : name)
        if (static_cast<unsigned char>(ch) < 0x20U || std::string_view("/\\:\"<>|?*&").find(ch) != std::string_view::npos)
            ch = '_';
    while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
        name.pop_back();
    return name.empty() ? std::string("Imported") : name;
}

bool writeBytes(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes)
{
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    output.close();
    return output.good();
}

std::vector<float> monoCycles(const LoadedAudio& audio, std::string& message)
{
    const auto frames = audio.channels.front().size();
    std::vector<float> mono(frames, 0.0F);
    for (const auto& channel : audio.channels)
        for (std::size_t frame = 0; frame < frames; ++frame)
            mono[frame] += channel[frame] / static_cast<float>(audio.channels.size());

    if (frames <= wavetableCycle)
    {
        // One short cycle is stretched to the 2048-frame cycle with linear interpolation.
        std::vector<float> cycle(wavetableCycle);
        for (std::size_t index = 0; index < wavetableCycle; ++index)
        {
            const auto position = static_cast<double>(index) * static_cast<double>(frames) / wavetableCycle;
            const auto first = static_cast<std::size_t>(position);
            const auto second = (first + 1U) % frames;
            const auto fraction = static_cast<float>(position - static_cast<double>(first));
            cycle[index] = mono[first] + (mono[second] - mono[first]) * fraction;
        }
        return cycle;
    }
    if (frames % wavetableCycle != 0U || frames / wavetableCycle > maximumCycles)
    {
        message = "A wavetable file must have 2048 samples or less, or whole cycles of 2048 samples, up to 256 cycles.";
        return {};
    }
    return mono;
}
} // namespace

ContentImportResult importUserWavetable(const std::filesystem::path& audio, const std::filesystem::path& folder)
{
    ContentImportResult result;
    auto loaded = loadAudio(audio, static_cast<juce::int64>(wavetableCycle * maximumCycles), result.message);
    if (!loaded)
        return result;
    const auto samples = monoCycles(*loaded, result.message);
    if (samples.empty())
        return result;

    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error)
    {
        result.message = "Solstice cannot make the user wavetable folder.";
        return result;
    }
    const auto id = newId();
    const auto name = freeName(folder, safeName(audio), ".equatorwavetable");
    const auto file = folder / std::filesystem::u8path(name + ".equatorwavetable");
    if (!writeBytes(file, encodeEquatorWavetable(id, "User", wavetableCycle, loaded->sampleRate, samples)))
    {
        std::filesystem::remove(file, error);
        result.message = "Solstice cannot write the wavetable file.";
        return result;
    }
    return { true, {}, id, name, file };
}

ContentImportResult importUserSample(const std::filesystem::path& audio, const std::filesystem::path& folder)
{
    ContentImportResult result;
    auto loaded = loadAudio(audio, maximumSampleFrames, result.message);
    if (!loaded)
        return result;

    const auto name = freeName(folder, safeName(audio), {});
    const auto setFolder = folder / std::filesystem::u8path(name);
    std::error_code error;
    std::filesystem::create_directories(setFolder, error);
    if (error)
    {
        result.message = "Solstice cannot make the user sample folder.";
        return result;
    }
    const auto id = newId();
    const auto sampleFile = name + ".roliaudio";
    const auto instrument = setFolder / std::filesystem::u8path(name + ".roliinstrument");
    if (!writeBytes(setFolder / std::filesystem::u8path(sampleFile), encodeRoliAudio(loaded->channels, loaded->sampleRate))
        || !writeBytes(instrument, encodeRoliInstrument(id, sampleFile, 60)))
    {
        std::filesystem::remove_all(setFolder, error);
        result.message = "Solstice cannot write the sample files.";
        return result;
    }
    return { true, {}, hyphenated(id), name, instrument };
}
} // namespace solstice::synth
