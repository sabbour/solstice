#include <doctest/doctest.h>

#include "AssetFreeSine.h"
#include "PluginState.h"
#include "SolsticeVST3Path.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int keyFrame = 6000;
constexpr juce::uint8 keyVelocity = 100;

std::unique_ptr<juce::AudioPluginInstance> loadSolstice (
    juce::VST3PluginFormat& format, const int blockSize)
{
    juce::OwnedArray<juce::PluginDescription> descriptions;
    format.findAllTypesForFile (descriptions, juce::String (solsticeVst3Path));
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
    auto decoded = solstice::plugin::decodePluginState (componentBytes.getData(), componentBytes.getSize());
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
    component->deleteAllChildElements();
    component->addTextElement (juce::MemoryBlock (state.data(), state.size()).toBase64Encoding());
    juce::MemoryBlock wrapped;
    juce::AudioProcessor::copyXmlToBinary (*wrapper, wrapped);
    instance->setStateInformation (wrapped.getData(), static_cast<int> (wrapped.getSize()));

    HostGridPlayHead playHead;
    instance->setPlayHead (&playHead);
    // The VST3 wrapper drops MIDI in the first block after a state restore. Let the worker adopt the preset first.
    for (int block = 0; block < 8; ++block)
    {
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
    REQUIRE(frame + 4096 <= static_cast<int> (samples.size()));
    int first = -1;
    int last = -1;
    int crossings = 0;
    for (int index = frame + 1; index < frame + 4096; ++index)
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
    constexpr int size = 4096;
    constexpr double pi = 3.14159265358979323846;
    REQUIRE(frame + size <= static_cast<int> (samples.size()));
    double real = 0.0;
    double imaginary = 0.0;
    for (int index = 0; index < size; ++index)
    {
        const auto window = 0.5 * (1.0 - std::cos (2.0 * pi * index / (size - 1)));
        const auto phase = 2.0 * pi * frequency * index / sampleRate;
        const auto sample = samples[static_cast<std::size_t> (frame + index)] * window;
        real += sample * std::cos (phase);
        imaginary += sample * std::sin (phase);
    }
    return std::hypot (real, imaginary) * 4.0 / size;
}
} // namespace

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

    for (const int blockSize : {512, 700})
    {
        CAPTURE(blockSize);
        config.arpStart = ArpStart::KeyPress;
        const auto keyPress = hostGridRender (format, blockSize, config, 28000);
        config.arpStart = ArpStart::DawGrid;
        const auto grid = hostGridRender (format, blockSize, config, 28000);
        const auto keyFirst = hostFirstSound (keyPress);
        const auto gridFirst = hostFirstSound (grid);
        REQUIRE(keyFirst >= keyFrame);
        CHECK(keyFirst < keyFrame + 32);
        REQUIRE(gridFirst >= 12000);
        CHECK(gridFirst < 12032);
        CHECK(hostFrequency (keyPress, keyFrame + 256) == doctest::Approx (261.626).epsilon (0.02));
        CHECK(hostFrequency (grid, 12000 + 256) == doctest::Approx (261.626).epsilon (0.02));
        CHECK(hostFrequency (grid, 24000 + 256) == doctest::Approx (329.628).epsilon (0.02));
    }

    config.arpeggiator = false;
    config.chords.strum = 100;
    const auto strum = hostGridRender (format, 700, config, 106000);
    const auto strumFirst = hostFirstSound (strum);
    REQUIRE(strumFirst >= keyFrame);
    CHECK(strumFirst < keyFrame + 32);
    CHECK(hostFrequency (strum, keyFrame + 256) == doctest::Approx (261.626).epsilon (0.02));
    CHECK(hostPitchEnergy (strum, 50000, 329.628) < 0.0001);
    CHECK(hostPitchEnergy (strum, 54000 + 256, 329.628) > 0.001);
    CHECK(hostPitchEnergy (strum, 98000, 391.995) < 0.0001);
    CHECK(hostPitchEnergy (strum, 102000 + 256, 391.995) > 0.001);
}
