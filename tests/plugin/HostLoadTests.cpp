#include <doctest/doctest.h>

#include "AssetFreeSine.h"
#include "PluginState.h"
#include "SolsticeVST3Path.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int keyFrame = 6000;
constexpr juce::uint8 keyVelocity = 100;
constexpr int hostProbeSize = 4096;
constexpr std::string_view hostPrivateMarker = "JUCEPrivateData";
constexpr std::size_t hostPrivateLengthSize = 8;

struct HostComponentState
{
    std::vector<std::uint8_t> payload;
    std::vector<std::uint8_t> trailer;
};

std::optional<HostComponentState> splitHostComponentState (
    const void* data, const std::size_t size)
{
    // JUCE writes eight zero bytes, private data, then a little-endian size and marker.
    const auto minimum = hostPrivateLengthSize + hostPrivateLengthSize + hostPrivateMarker.size();
    if (data == nullptr || size < minimum)
        return std::nullopt;
    const auto* const bytes = static_cast<const std::uint8_t*> (data);
    const auto markerStart = size - hostPrivateMarker.size();
    if (std::string_view (
            reinterpret_cast<const char*> (bytes + markerStart), hostPrivateMarker.size())
        != hostPrivateMarker)
        return std::nullopt;

    const auto lengthStart = markerStart - hostPrivateLengthSize;
    std::uint64_t privateSize = 0;
    for (std::size_t index = 0; index < hostPrivateLengthSize; ++index)
        privateSize |= static_cast<std::uint64_t> (bytes[lengthStart + index]) << (index * 8);
    if (privateSize > size - minimum)
        return std::nullopt;

    const auto payloadSize = size - minimum - static_cast<std::size_t> (privateSize);
    if (! std::all_of (bytes + payloadSize, bytes + payloadSize + hostPrivateLengthSize,
                       [] (const std::uint8_t byte) { return byte == 0; }))
        return std::nullopt;
    return HostComponentState {
        std::vector<std::uint8_t> (bytes, bytes + payloadSize),
        std::vector<std::uint8_t> (bytes + payloadSize, bytes + size)};
}

std::vector<std::uint8_t> replaceHostComponentPayload (
    const HostComponentState& state, const std::vector<std::uint8_t>& payload)
{
    auto bytes = payload;
    bytes.insert (bytes.end(), state.trailer.begin(), state.trailer.end());
    return bytes;
}

std::vector<std::uint8_t> hostComponentFixture (
    const std::vector<std::uint8_t>& payload, const std::vector<std::uint8_t>& privateData)
{
    auto bytes = payload;
    bytes.insert (bytes.end(), hostPrivateLengthSize, 0);
    bytes.insert (bytes.end(), privateData.begin(), privateData.end());
    auto length = static_cast<std::uint64_t> (privateData.size());
    for (std::size_t index = 0; index < hostPrivateLengthSize; ++index)
    {
        bytes.push_back (static_cast<std::uint8_t> (length & 0xFF));
        length >>= 8;
    }
    bytes.insert (bytes.end(), hostPrivateMarker.begin(), hostPrivateMarker.end());
    return bytes;
}

std::unique_ptr<juce::AudioPluginInstance> loadSolstice (
    juce::VST3PluginFormat& format, const int blockSize)
{
    juce::File pluginFile { juce::String (solsticeVst3Path) };
    // On Linux and macOS, TARGET_FILE points inside Contents/...; JUCE expects the .vst3 bundle directory.
    if (! pluginFile.hasFileExtension (".vst3"))
    {
        auto candidate = pluginFile;
        while (candidate != candidate.getParentDirectory())
        {
            candidate = candidate.getParentDirectory();
            if (candidate.hasFileExtension (".vst3"))
            {
                pluginFile = candidate;
                break;
            }
        }
    }
    juce::OwnedArray<juce::PluginDescription> descriptions;
    format.findAllTypesForFile (descriptions, pluginFile.getFullPathName());
    REQUIRE(descriptions.size() == 1);
    CHECK(descriptions[0]->name == "Solstice");
    CHECK(descriptions[0]->isInstrument);
    juce::String error;
    auto instance = format.createInstanceFromDescription (
        *descriptions[0], sampleRate, blockSize, error);
    REQUIRE_MESSAGE(instance != nullptr, error.toStdString());
    CHECK(instance->getTotalNumOutputChannels() == 2);
    instance->prepareToPlay (sampleRate, blockSize);
    return instance;
}

struct HostGridPlayHead final : juce::AudioPlayHead
{
    int frame = 0;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (120.0);
        info.setIsPlaying (true);
        info.setTimeInSamples (frame);
        info.setPpqPosition (static_cast<double> (frame) / 24000.0);
        return info;
    }
};

std::vector<float> hostGridRender (
    juce::VST3PluginFormat& format, const int blockSize,
    const solstice::synth::PerformanceConfig& config, const int frames)
{
    auto instance = loadSolstice (format, blockSize);
    juce::MemoryBlock bytes;
    instance->getStateInformation (bytes);
    auto wrapper = juce::AudioProcessor::getXmlFromBinary (bytes.getData(), static_cast<int> (bytes.getSize()));
    REQUIRE(wrapper != nullptr);
    auto* component = wrapper->getChildByName ("IComponent");
    REQUIRE(component != nullptr);
    juce::MemoryBlock componentBytes;
    REQUIRE(componentBytes.fromBase64Encoding (component->getAllSubText()));
    const auto componentState = splitHostComponentState (componentBytes.getData(), componentBytes.getSize());
    REQUIRE(componentState.has_value());
    auto decoded = solstice::plugin::decodePluginState (
        componentState->payload.data(), componentState->payload.size());
    REQUIRE(decoded.valid());
    const auto sine = solstice::plugin::test::assetFreeSinePreset (decoded.state.requestedPreset);
    const auto parsed = solstice::preset::parse (sine);
    REQUIRE(parsed.valid());
    const auto release = solstice::preset::planParamValue (*parsed.document, "Amp Envelope Release", "0");
    REQUIRE(release.valid());
    const auto preset = solstice::preset::apply (*parsed.document, release.plan);
    REQUIRE(preset.valid());
    decoded.state.requestedPreset = std::string (*preset.document->bytes());
    decoded.state.acceptedPreset = decoded.state.requestedPreset;
    decoded.state.performanceConfig = config;
    const auto state = solstice::plugin::encodePluginState (decoded.state);
    const auto edited = replaceHostComponentPayload (*componentState, state);
    component->deleteAllChildElements();
    component->addTextElement (juce::MemoryBlock (edited.data(), edited.size()).toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary (*wrapper, wrapped);
    instance->setStateInformation (wrapped.getData(), static_cast<int> (wrapped.getSize()));

    HostGridPlayHead playHead;
    instance->setPlayHead (&playHead);
    // The VST3 wrapper drops MIDI in the first block after a state restore. Let the worker adopt the preset first.
    for (int block = 0; block < 16; ++block)
    {
        if (block < 8)
            juce::Thread::sleep (5);
        juce::AudioBuffer<float> audio (2, blockSize);
        juce::MidiBuffer midi;
        instance->processBlock (audio, midi);
    }

    std::vector<float> output;
    for (int position = 0; position < frames; position += blockSize)
    {
        const auto size = std::min (blockSize, frames - position);
        juce::AudioBuffer<float> audio (2, size);
        juce::MidiBuffer midi;
        if (keyFrame >= position && keyFrame < position + size)
        {
            const auto key = juce::MidiMessage::noteOn (2, 60, keyVelocity);
            CHECK(key.getVelocity() == 100);
            midi.addEvent (key, keyFrame - position);
        }
        playHead.frame = position;
        instance->processBlock (audio, midi);
        output.insert (output.end(), audio.getReadPointer (0), audio.getReadPointer (0) + size);
    }
    instance->setPlayHead (nullptr);
    return output;
}

int hostFirstSound (const std::vector<float>& samples)
{
    for (int frame = 0; frame < static_cast<int> (samples.size()); ++frame)
        if (std::abs (samples[static_cast<std::size_t> (frame)]) > 0.000001F)
            return frame;
    return -1;
}

double hostFrequency (const std::vector<float>& samples, const int frame)
{
    REQUIRE(frame + hostProbeSize <= static_cast<int> (samples.size()));
    int first = -1;
    int last = -1;
    int crossings = 0;
    for (int index = frame + 1; index < frame + hostProbeSize; ++index)
    {
        if (samples[static_cast<std::size_t> (index - 1)] > 0.0F
            || samples[static_cast<std::size_t> (index)] <= 0.0F)
            continue;
        if (first < 0)
            first = index;
        last = index;
        ++crossings;
    }
    return crossings < 2 ? 0.0 : static_cast<double> (crossings - 1) * sampleRate / (last - first);
}

double hostPitchEnergy (const std::vector<float>& samples, const int frame, const double frequency)
{
    constexpr double pi = 3.14159265358979323846;
    REQUIRE(frame >= 0);
    REQUIRE(frame + hostProbeSize <= static_cast<int> (samples.size()));
    double real = 0.0;
    double imaginary = 0.0;
    double windowSum = 0.0;
    for (int index = 0; index < hostProbeSize; ++index)
    {
        const auto phase = 2.0 * pi * index / (hostProbeSize - 1);
        // Four-term Blackman-Harris keeps neighboring chord pitches out of pre-onset probes.
        const auto window = 0.35875 - 0.48829 * std::cos (phase)
            + 0.14128 * std::cos (2.0 * phase) - 0.01168 * std::cos (3.0 * phase);
        windowSum += window;
        const auto tonePhase = 2.0 * pi * frequency * index / sampleRate;
        const auto sample = samples[static_cast<std::size_t> (frame + index)] * window;
        real += sample * std::cos (tonePhase);
        imaginary += sample * std::sin (tonePhase);
    }
    return std::hypot (real, imaginary) * 2.0 / windowSum;
}
} // namespace

TEST_CASE("VST3 host test separates the Solstice state from the JUCE trailer")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "original";
    const auto payload = solstice::plugin::encodePluginState (state);
    const std::vector<std::uint8_t> privateData {
        0, 1, 0xFF, 'J', 'U', 'C', 'E', 'P', 'r', 'i', 'v', 'a', 't', 'e', 'D', 'a', 't', 'a', 0};
    const auto wrapped = hostComponentFixture (payload, privateData);
    const auto split = splitHostComponentState (wrapped.data(), wrapped.size());
    REQUIRE(split.has_value());
    CHECK(split->payload == payload);
    CHECK(split->trailer == std::vector<std::uint8_t> (
        wrapped.begin() + static_cast<std::ptrdiff_t> (payload.size()), wrapped.end()));
    CHECK_FALSE(solstice::plugin::decodePluginState (wrapped.data(), wrapped.size()).valid());
    CHECK(solstice::plugin::decodePluginState (split->payload.data(), split->payload.size()).valid());

    state.requestedPreset = "a different preset length";
    const auto edited = solstice::plugin::encodePluginState (state);
    const auto replaced = replaceHostComponentPayload (*split, edited);
    CHECK(replaced == hostComponentFixture (edited, privateData));
    const auto restored = splitHostComponentState (replaced.data(), replaced.size());
    REQUIRE(restored.has_value());
    CHECK(restored->trailer == split->trailer);
    const auto decoded = solstice::plugin::decodePluginState (
        restored->payload.data(), restored->payload.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.requestedPreset == state.requestedPreset);

    const auto empty = hostComponentFixture (payload, {});
    const auto emptySplit = splitHostComponentState (empty.data(), empty.size());
    REQUIRE(emptySplit.has_value());
    CHECK(emptySplit->payload == payload);
    CHECK(replaceHostComponentPayload (*emptySplit, edited) == hostComponentFixture (edited, {}));
}

TEST_CASE("VST3 host test rejects malformed JUCE trailers")
{
    const std::vector<std::uint8_t> payload {1, 2, 3};
    const std::vector<std::uint8_t> privateData {4, 5, 6};
    auto bytes = hostComponentFixture (payload, privateData);
    CHECK_FALSE(splitHostComponentState (nullptr, bytes.size()).has_value());
    for (const auto size : {std::size_t {0}, hostPrivateMarker.size(), hostPrivateMarker.size() + 8})
        CHECK_FALSE(splitHostComponentState (bytes.data(), size).has_value());

    bytes.back() = 'X';
    CHECK_FALSE(splitHostComponentState (bytes.data(), bytes.size()).has_value());
    bytes = hostComponentFixture (payload, privateData);
    const auto lengthStart = bytes.size() - hostPrivateMarker.size() - hostPrivateLengthSize;
    bytes[lengthStart] = static_cast<std::uint8_t> (privateData.size() + payload.size() + 1);
    CHECK_FALSE(splitHostComponentState (bytes.data(), bytes.size()).has_value());
    bytes = hostComponentFixture (payload, privateData);
    bytes[lengthStart + 7] = 0x80;
    CHECK_FALSE(splitHostComponentState (bytes.data(), bytes.size()).has_value());
    bytes = hostComponentFixture (payload, privateData);
    bytes[lengthStart] = 0;
    CHECK_FALSE(splitHostComponentState (bytes.data(), bytes.size()).has_value());

    for (std::size_t index = 0; index < hostPrivateLengthSize; ++index)
    {
        CAPTURE(index);
        bytes = hostComponentFixture (payload, privateData);
        bytes[payload.size() + index] = 1;
        CHECK_FALSE(splitHostComponentState (bytes.data(), bytes.size()).has_value());
    }
}

TEST_CASE("VST3 host pitch energy suppresses neighboring tones")
{
    constexpr double pi = 3.14159265358979323846;
    const auto sine = [&] (const double frequency)
    {
        std::vector<float> samples (static_cast<std::size_t> (hostProbeSize));
        for (std::size_t index = 0; index < samples.size(); ++index)
            samples[index] = static_cast<float> (
                std::sin (2.0 * pi * frequency * static_cast<double> (index) / sampleRate));
        return samples;
    };
    const auto root = sine (261.626);
    const auto third = sine (329.628);
    const auto fifth = sine (391.995);
    CHECK(hostPitchEnergy (root, 0, 261.626) == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(hostPitchEnergy (third, 0, 329.628) == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(hostPitchEnergy (fifth, 0, 391.995) == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(hostPitchEnergy (root, 0, 329.628) < 0.00001);
    CHECK(hostPitchEnergy (third, 0, 391.995) < 0.00001);
    CHECK(hostPitchEnergy (root, 0, 391.995) < 0.00001);
}

TEST_CASE("VST3 host loads Solstice and renders MIDI")
{
    juce::ScopedJuceInitialiser_GUI initialiseJuce;
    juce::VST3PluginFormat format;
    auto instance = loadSolstice (format, 2048);
    std::set<std::string> names;
    for (const auto* parameter : instance->getParameters())
        names.insert (parameter->getName (128).toStdString());
    for (const auto* name : {
             "Macro 1", "Macro 2", "Macro 3", "X", "Y", "Master"})
        CHECK(names.count (name) == 1);

    juce::AudioBuffer<float> audio (2, 2048);
    juce::MidiBuffer midi;
    midi.addEvent (
        juce::MidiMessage::noteOn (2, 60, keyVelocity), 512);
    midi.addEvent (
        juce::MidiMessage::noteOff (2, 60, keyVelocity), 1536);
    instance->processBlock (audio, midi);

    double peak = 0.0;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        peak = std::max (
            peak,
            static_cast<double> (
                audio.getMagnitude (channel, 0, audio.getNumSamples())));
    CHECK(peak > 0.000001);
}

TEST_CASE("VST3 host applies DAW grid and Strum to synthetic Smart Chords")
{
    using namespace solstice::synth;
    juce::ScopedJuceInitialiser_GUI initialiseJuce;
    juce::VST3PluginFormat format;
    PerformanceConfig config;
    config.chords.enabled = true;
    config.chords.root = 0;
    config.chords.scale = PerformanceScale::Major;
    config.chords.shapes[0] = ChordShape::Triad;
    config.chords.bass = false;
    config.arpeggiator = true;
    config.layers[0] = {24, 0, 8, ArpFeel::Straight, -1, 1, ArpOrder::Up, 50};
    constexpr int gridLastProbe = 24000 + 256;
    constexpr int strumSecondOnset = 54000;
    constexpr int strumThirdOnset = 102000;
    constexpr int strumLastProbe = strumThirdOnset + 256;

    for (const int blockSize : {512, 700})
    {
        CAPTURE(blockSize);
        config.arpStart = ArpStart::KeyPress;
        const auto keyPress = hostGridRender (format, blockSize, config, gridLastProbe + hostProbeSize);
        config.arpStart = ArpStart::DawGrid;
        const auto grid = hostGridRender (format, blockSize, config, gridLastProbe + hostProbeSize);
        const auto keyFirst = hostFirstSound (keyPress);
        const auto gridFirst = hostFirstSound (grid);
        REQUIRE(keyFirst >= keyFrame);
        CHECK(keyFirst < keyFrame + 32);
        REQUIRE(gridFirst >= 12000);
        CHECK(gridFirst < 12032);
        CHECK(hostFrequency (keyPress, keyFrame + 256) == doctest::Approx (261.626).epsilon (0.02));
        CHECK(hostFrequency (grid, 12000 + 256) == doctest::Approx (261.626).epsilon (0.02));
        CHECK(hostFrequency (grid, gridLastProbe) == doctest::Approx (329.628).epsilon (0.02));
    }

    config.arpeggiator = false;
    config.chords.strum = 100;
    const auto strum = hostGridRender (format, 700, config, strumLastProbe + hostProbeSize);
    const auto strumFirst = hostFirstSound (strum);
    REQUIRE(strumFirst >= keyFrame);
    CHECK(strumFirst < keyFrame + 32);
    CHECK(hostFrequency (strum, keyFrame + 256) == doctest::Approx (261.626).epsilon (0.02));
    CHECK(hostPitchEnergy (strum, strumSecondOnset - hostProbeSize, 329.628) < 0.0001);
    CHECK(hostPitchEnergy (strum, strumSecondOnset + 256, 329.628) > 0.001);
    CHECK(hostPitchEnergy (strum, strumThirdOnset - hostProbeSize, 391.995) < 0.0001);
    CHECK(hostPitchEnergy (strum, strumLastProbe, 391.995) > 0.001);
}
