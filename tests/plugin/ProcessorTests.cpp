#include <doctest/doctest.h>

#include "AssetFreeSine.h"
#include "LiveOutput.h"
#include "PluginState.h"
#include "Preset.h"
#include "SolsticeAudioProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace
{
using Processor = solstice::plugin::SolsticeAudioProcessor;

double rms (const juce::AudioBuffer<float>& buffer)
{
    double sum = 0.0;
    std::size_t count = 0;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        for (int frame = 0; frame < buffer.getNumSamples(); ++frame)
        {
            const auto sample =
                static_cast<double> (buffer.getSample (channel, frame));
            sum += sample * sample;
            ++count;
        }
    }
    return count == 0 ? 0.0
                      : std::sqrt (sum / static_cast<double> (count));
}

// JUCE getMagnitude (start, count) reads all channels. A channel number in
// that call becomes a start sample and reads past the end of the buffer.
float channelMagnitude (
    const juce::AudioBuffer<float>& buffer, const int channel)
{
    return buffer.getMagnitude (channel, 0, buffer.getNumSamples());
}

double frequency (const float* samples, const int sampleCount)
{
    double first = 0.0;
    double last = 0.0;
    std::size_t crossings = 0;
    for (int index = 1; index < sampleCount; ++index)
    {
        if (samples[index - 1] > 0.0F || samples[index] <= 0.0F)
            continue;
        const auto crossing = static_cast<double> (index - 1)
            + static_cast<double> (samples[index - 1])
                / static_cast<double> (samples[index - 1] - samples[index]);
        if (crossings == 0)
            first = crossing;
        last = crossing;
        ++crossings;
    }
    return crossings < 2 ? 0.0
        : static_cast<double> (crossings - 1) * 48000.0 / (last - first);
}

double frequency (const juce::AudioBuffer<float>& buffer)
{
    return frequency (buffer.getReadPointer (0), buffer.getNumSamples());
}

void addMidi (
    juce::MidiBuffer& midi,
    const int start,
    const int end,
    const int noteChannel = 2)
{
    if (start <= 0 && end > 0)
        midi.addEvent (
            juce::MidiMessage::noteOn (noteChannel, 60, 100.0F),
            0 - start);
    if (start <= 100 && end > 100)
        midi.addEvent (
            juce::MidiMessage::pitchWheel (noteChannel, 10000),
            100 - start);
    if (start <= 300 && end > 300)
        midi.addEvent (
            juce::MidiMessage::channelPressureChange (noteChannel, 72),
            300 - start);
    if (start <= 500 && end > 500)
        midi.addEvent (
            juce::MidiMessage::controllerEvent (noteChannel, 74, 30),
            500 - start);
    if (start <= 1600 && end > 1600)
        midi.addEvent (
            juce::MidiMessage::noteOff (noteChannel, 60, 90.0F),
            1600 - start);
}

std::array<float, 6> parameterValues (const Processor& processor)
{
    std::array<float, 6> values {};
    const auto& parameters = processor.getParameters();
    for (std::size_t index = 0; index < values.size(); ++index)
        values[index] = parameters[static_cast<int> (index)]->getValue();
    return values;
}

void waitForCandidate (Processor& processor)
{
    for (int attempt = 0; attempt < 500; ++attempt)
    {
        if (! processor.editorState().candidatePending)
            return;
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    FAIL("The plugin candidate did not finish.");
}

void waitForReadyCandidate (Processor& processor)
{
    for (int attempt = 0; attempt < 5000; ++attempt)
    {
        if (processor.candidateReadyForTesting())
            return;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    FAIL("The plugin candidate did not become ready: "
         << processor.editorState().error);
}

std::shared_ptr<const solstice::preset::PresetDocument> changedUuid (
    const solstice::preset::PresetDocument& document,
    const std::string& uuid)
{
    const auto plan =
        solstice::preset::planRootUuid (document, uuid);
    REQUIRE(plan.valid());
    const auto result =
        solstice::preset::apply (document, plan.plan);
    REQUIRE(result.valid());
    return result.document;
}
} // namespace

TEST_CASE("plugin ignores quarter-tone controller while mode is off")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto sine = solstice::plugin::test::assetFreeSinePreset (state.state.requestedPreset);
    REQUIRE(processor.loadPresetBytes (sine));
    waitForReadyCandidate (processor);
    {
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
    }

    const auto render = [&] (const bool withController)
    {
        juce::AudioBuffer<float> output (2, 8192);
        juce::MidiBuffer midi;
        if (withController)
            midi.addEvent (
                juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
        processor.processBlock (output, midi);
        std::vector<float> samples (
            output.getReadPointer (0),
            output.getReadPointer (0) + output.getNumSamples());
        return samples;
    };

    // The first note on the built-in Sine table fades in, so play it before the compared notes.
    render (false);
    processor.reset();
    const auto nominal = render (false);
    CHECK(frequency (nominal.data(), static_cast<int> (nominal.size()))
          == doctest::Approx (440.0).epsilon (0.0002));
    processor.reset();
    CHECK(render (true) == nominal);
    CHECK(processor.requestedPresetBytes() == sine);
}

TEST_CASE("plugin Quarter tones applies to new strikes and keeps held offsets")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    const auto sine = solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes());
    REQUIRE(processor.loadPresetBytes (sine));
    waitForReadyCandidate (processor);
    {
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
    }
    CHECK_FALSE(processor.quarterTones());

    const auto block = [&] (juce::MidiBuffer midi)
    {
        juce::AudioBuffer<float> output (2, 8192);
        processor.processBlock (output, midi);
        return frequency (output);
    };
    const auto strike = [] (const int controller)
    {
        juce::MidiBuffer midi;
        if (controller >= 0)
            midi.addEvent (juce::MidiMessage::controllerEvent (2, 119, controller), 0);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
        return midi;
    };
    const auto release = [&]
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOff (2, 69, 0.5F), 0);
        juce::AudioBuffer<float> output (2, 64);
        processor.processBlock (output, midi);
        processor.reset();
    };

    REQUIRE(processor.setStoredTuning (solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::BayatiNahawand, 11)));
    processor.setQuarterTones (true);
    CHECK(processor.quarterTones());
    CHECK(processor.tuning().mode
          == solstice::synth::TuningMode::QuarterToneKeys);
    CHECK(processor.tuning().profile
          == solstice::synth::MaqamProfile::BayatiNahawand);
    CHECK(processor.tuning().tonic == 11);
    CHECK(solstice::synth::validTuningSettings (processor.tuning()));
    CHECK(block (strike (127)) == doctest::Approx (452.893).epsilon (0.0003));

    // The held note keeps +50 cents after the switch turns off at the next block.
    processor.setQuarterTones (false);
    CHECK(block ({}) == doctest::Approx (452.893).epsilon (0.0003));
    release();
    CHECK(block (strike (127)) == doctest::Approx (440.0).epsilon (0.0003));
    release();

    // A switch change clears the channel selection, also off and on before one block.
    const auto select = [&]
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        juce::AudioBuffer<float> output (2, 64);
        processor.processBlock (output, midi);
    };
    processor.setQuarterTones (true);
    select();
    CHECK(block (strike (-1)) == doctest::Approx (452.893).epsilon (0.0003));
    release();
    select();
    processor.setQuarterTones (false);
    processor.setQuarterTones (true);
    CHECK(block (strike (-1)) == doctest::Approx (440.0).epsilon (0.0003));
    release();

    // The switch is instance state. It does not edit the preset bytes.
    CHECK(processor.requestedPresetBytes() == sine);
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    const auto decoded = solstice::plugin::decodePluginState (state.getData(), state.getSize());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.quarterTones);
    CHECK(decoded.state.requestedPreset == sine);
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK(restored.quarterTones());
    CHECK(restored.requestedPresetBytes() == sine);
    Processor other;
    CHECK_FALSE(other.quarterTones());

    // An older project has no switch byte and restores it off.
    auto legacy = solstice::plugin::encodePluginState (decoded.state);
    // Version 3 ends before Arp start, the tuning and clock settings, routes and gestures.
    REQUIRE(legacy[4] == 10);
    constexpr std::size_t routesAndGestures = 36 + 1;
    legacy.resize (legacy.size() - routesAndGestures - 14);
    legacy[legacy.size() - 93] = 91;
    legacy[4] = 3;
    const auto older = solstice::plugin::decodePluginState (legacy.data(), legacy.size());
    REQUIRE(older.valid());
    REQUIRE(older.version == 3);
    restored.setStateInformation (legacy.data(), static_cast<int> (legacy.size()));
    CHECK_FALSE(restored.quarterTones());
}

TEST_CASE("plugin project restore with the same Quarter tones setting clears CC 119 before preset adoption")
{
    // The compile hook uses the gate, so the gate must outlive the processor and its worker.
    std::mutex gateMutex;
    std::condition_variable gate;
    bool entered = false;
    bool release = false;
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    REQUIRE(processor.loadPresetBytes (
        solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes())));
    waitForReadyCandidate (processor);
    const auto block = [&processor] (const bool withController, const bool strike)
    {
        juce::AudioBuffer<float> output (2, 8192);
        juce::MidiBuffer midi;
        if (withController)
            midi.addEvent (juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        if (strike)
            midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
        processor.processBlock (output, midi);
        return frequency (output);
    };
    processor.setQuarterTones (true);
    (void) block (false, false);
    juce::MemoryBlock state;
    processor.getStateInformation (state);

    // Hold the restored preset in the worker, so the active processor plays the next block.
    processor.setCompilePublishHookForTesting ([&] (std::uint64_t)
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        entered = true;
        gate.notify_all();
        gate.wait (lock, [&] { return release; });
    });
    const auto open = [&]
    {
        {
            std::lock_guard<std::mutex> lock (gateMutex);
            release = true;
        }
        gate.notify_all();
    };

    (void) block (true, false);
    processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        if (! gate.wait_for (lock, std::chrono::seconds (10), [&] { return entered; }))
        {
            lock.unlock();
            open();
            FAIL("The restored preset did not reach the publish hook.");
        }
    }
    CHECK(processor.candidateReadyForTesting() == false);
    CHECK(processor.quarterTones());
    CHECK(block (false, true) == doctest::Approx (440.0).epsilon (0.0003));
    open();
    waitForCandidate (processor);
    processor.setCompilePublishHookForTesting ({});
}

TEST_CASE("plugin restores Bayati per instance without changing preset bytes")
{
    Processor first;
    first.prepareToPlay (48000.0, 256);
    const auto requested = first.requestedPresetBytes();
    const auto bayati = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::BayatiNahawand, 11, 1);
    REQUIRE(first.setStoredTuning (bayati));
    juce::AudioBuffer<float> sounding (2, 256);
    juce::MidiBuffer strike;
    addMidi (strike, 0, 256);
    first.processBlock (sounding, strike);
    REQUIRE(rms (sounding) > 0.000001F);
    std::array<solstice::plugin::PluginMidiEvent, 8> priorPlayed {};
    bool priorOverflow = false;
    (void) first.readPlayedMidi (
        priorPlayed.data(), priorPlayed.size(), priorOverflow);
    juce::MemoryBlock state;
    first.getStateInformation (state);
    solstice::plugin::PluginMidiEvent staleLocal;
    staleLocal.bytes = {0x91, 64, 127};
    staleLocal.size = 3;
    staleLocal.local = true;
    solstice::plugin::PluginMidiEvent postRestoreLocal;
    postRestoreLocal.bytes = {0x91, 67, 127};
    postRestoreLocal.size = 3;
    postRestoreLocal.local = true;
    REQUIRE(first.queueLocalMidi (staleLocal));
    first.setAfterLocalCollectionHookForTesting ([&]
    {
        first.setStateInformation (
            state.getData(), static_cast<int> (state.getSize()));
        REQUIRE(first.queueLocalMidi (postRestoreLocal));
    });
    juce::AudioBuffer<float> restoreBlock (2, 256);
    juce::MidiBuffer restoreMidi;
    first.processBlock (restoreBlock, restoreMidi);
    CHECK(restoreBlock.getMagnitude (0, 0, 256) == 0.0F);
    CHECK(restoreBlock.getMagnitude (1, 0, 256) == 0.0F);
    std::array<solstice::plugin::PluginMidiEvent, 8> played {};
    bool overflow = false;
    const auto playedCount =
        first.readPlayedMidi (played.data(), played.size(), overflow);
    CHECK_FALSE(overflow);
    CHECK(playedCount == 0);
    waitForReadyCandidate (first);
    juce::AudioBuffer<float> postRestore (2, 256);
    juce::MidiBuffer postRestoreMidi;
    first.processBlock (postRestore, postRestoreMidi);
    CHECK(rms (postRestore) > 0.000001F);
    const auto restoredCount =
        first.readPlayedMidi (played.data(), played.size(), overflow);
    CHECK_FALSE(overflow);
    CHECK(restoredCount == 1);
    REQUIRE(restoredCount == 1);
    CHECK(played[0].local);
    CHECK(played[0].bytes[1] == 67);
    Processor restored, separate;
    restored.setStateInformation (
        state.getData(), static_cast<int> (state.getSize()));
    CHECK(solstice::synth::sameTuningSettings (restored.tuning(), bayati));
    CHECK(restored.requestedPresetBytes() == requested);
    CHECK(separate.tuning().mode == solstice::synth::TuningMode::Standard);
    CHECK(separate.requestedPresetBytes() == requested);
}

TEST_CASE("plugin Suznak keeps a held E and applies the new B tuning to new strikes")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    const auto sine = solstice::plugin::test::assetFreeSinePreset (
        processor.requestedPresetBytes());
    REQUIRE(processor.loadPresetBytes (sine));
    waitForReadyCandidate (processor);
    {
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
    }
    const auto block = [&] (const juce::MidiBuffer& midi)
    {
        juce::AudioBuffer<float> output (2, 8192);
        auto copy = midi;
        processor.processBlock (output, copy);
        return frequency (output);
    };
    const auto strike = [] (int note)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (2, note, 1.0F), 0);
        return midi;
    };
    const auto cSuznak = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Suznak, 0, 1);
    REQUIRE(processor.setTuning (cSuznak));
    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));

    const auto cHijaz = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::HijazRast, 0, 2);
    REQUIRE(processor.setTuning (cHijaz));
    CHECK(block ({})
          == doctest::Approx (320.2437).epsilon (0.0003));
    CHECK(block (strike (64))
          == doctest::Approx (329.6276).epsilon (0.0003));
    processor.reset();
    REQUIRE(processor.setTuning (cSuznak));
    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));

    const auto bSuznak = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Suznak, 11, 2);
    REQUIRE(processor.setTuning (bSuznak));
    CHECK(block ({})
          == doctest::Approx (320.2437).epsilon (0.0003));
    CHECK(block (strike (64))
          == doctest::Approx (329.6276).epsilon (0.0003));
    processor.reset();
    CHECK(block (strike (63))
          == doctest::Approx (302.2688).epsilon (0.0003));
    CHECK(processor.requestedPresetBytes() == sine);
}

TEST_CASE("plugin resolves C and transposed Rast without changing project state")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    const auto sine = solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes());
    REQUIRE(processor.loadPresetBytes (sine));
    waitForReadyCandidate (processor);
    {
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
    }

    const auto cRast = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam, 0, 1);
    const auto dRast = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam, 2, 1);
    juce::MemoryBlock before;
    processor.getStateInformation (before);
    REQUIRE(processor.setTuning (cRast));
    juce::MemoryBlock after;
    processor.getStateInformation (after);
    CHECK(after.getSize() == before.getSize());
    CHECK(std::memcmp (
              after.getData(), before.getData(), before.getSize()) == 0);
    CHECK(processor.requestedPresetBytes() == sine);

    const auto block = [&] (
        juce::MidiBuffer midi, const bool withLocalQuarterTarget = false)
    {
        if (withLocalQuarterTarget)
        {
            solstice::plugin::PluginMidiEvent local;
            local.bytes = {0x91, 64, 127};
            local.size = 3;
            local.local = true;
            local.quarterToneOffset = true;
            REQUIRE(processor.queueLocalMidi (local));
        }
        juce::AudioBuffer<float> output (2, 8192);
        processor.processBlock (output, midi);
        return frequency (output);
    };
    juce::MidiBuffer external;
    external.addEvent (
        juce::MidiMessage::controllerEvent (2, 119, 127), 0);
    external.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(block (std::move (external))
          == doctest::Approx (320.2437).epsilon (0.0003));
    processor.reset();
    CHECK(block ({}, true)
          == doctest::Approx (320.2437).epsilon (0.0003));
    processor.reset();

    for (const auto [note, expected] : std::array {
             std::pair {60, 261.6256}, std::pair {61, 277.1826}})
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (2, note, 1.0F), 0);
        CHECK(block (std::move (midi))
              == doctest::Approx (expected).epsilon (0.0003));
        processor.reset();
    }

    juce::MidiBuffer heldStrike;
    heldStrike.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(block (std::move (heldStrike))
          == doctest::Approx (320.2437).epsilon (0.0003));
    REQUIRE(processor.setTuning (dRast));
    CHECK(block ({}) == doctest::Approx (320.2437).epsilon (0.0003));
    juce::MidiBuffer freshStrike;
    freshStrike.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(block (std::move (freshStrike))
          == doctest::Approx (329.6276).epsilon (0.0003));
    processor.reset();

    juce::MidiBuffer zeroVelocity;
    zeroVelocity.addEvent (
        juce::MidiMessage::noteOn (2, 64, 0.0F), 0);
    juce::AudioBuffer<float> silent (2, 512);
    processor.processBlock (silent, zeroVelocity);
    CHECK(silent.getMagnitude (0, 512) == 0.0F);
    CHECK(processor.requestedPresetBytes() == sine);
}

TEST_CASE("plugin accepts native performance settings without a preset reload")
{
    Processor processor;
    solstice::synth::PerformanceConfig config;
    config.audioEffects = true;
    config.pads[0].contact = true;
    CHECK(processor.setPerformanceConfig (config));
    CHECK(solstice::synth::samePerformanceConfig (processor.performanceConfig(), config));
    config.pads[1].effect = solstice::synth::PerformanceEffect::LowPass;
    CHECK_FALSE(processor.setPerformanceConfig (config));
    CHECK(processor.performanceConfig().pads[0].contact);
}

TEST_CASE("plugin project restore preserves performance and clears contacts without an editor")
{
    Processor processor;
    auto config = processor.performanceConfig();
    config.routes[2][1] = {solstice::synth::ArpSource::Press3, -25, true};
    config.chords.enabled = true;
    config.chords.root = 0;
    config.arpeggiator = true;
    config.layers[1].hits = 12;
    config.pads[2].hold = true;
    config.pads[2].contact = true;
    REQUIRE(processor.setPerformanceConfig (config));
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    const auto original = solstice::plugin::decodePluginState (state.getData(), state.getSize());
    REQUIRE(original.valid());
    CHECK_FALSE(original.state.performanceConfig.pads[2].contact);
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    config.pads[2].contact = false;
    CHECK(solstice::synth::samePerformanceConfig (restored.performanceConfig(), config));
    config.routes[2][1].amount = 100;
    CHECK_FALSE(restored.setPerformanceConfig (config));
    CHECK(restored.performanceConfig().routes[2][1].amount == -25);
    CHECK(restored.getActiveEditor() == nullptr);
    CHECK(restored.setPerformanceConfig ({}));
}

TEST_CASE("plugin starts as a stereo MIDI instrument with stable controls")
{
    Processor processor;
    CHECK(processor.getName() == "Solstice");
    CHECK(processor.acceptsMidi());
    CHECK_FALSE(processor.producesMidi());
    CHECK_FALSE(processor.isMidiEffect());
    CHECK(processor.getBusCount (true) == 0);
    CHECK(
        processor.getBus (false, 0)->getCurrentLayout()
        == juce::AudioChannelSet::stereo());
    CHECK(processor.getParameters().size() == 6);
    for (std::size_t index = 0; index < 6; ++index)
    {
        CHECK(
            processor.getParameters()[static_cast<int> (index)]->getName (64)
            == solstice::plugin::performanceParameterNames[index]);
        CHECK(
            processor.getParameterID (static_cast<int> (index))
            == solstice::plugin::performanceParameterIds[index]);
    }
    CHECK(parameterValues (processor) == std::array<float, 6> {
              0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F});
}

TEST_CASE("plugin state preserves exact bytes, controls, and MPE layout")
{
    Processor processor;
    const std::array<float, 6> values {
        0.1F, 0.2F, 0.3F, 0.4F, 0.5F, 0.6F};
    for (std::size_t index = 0; index < values.size(); ++index)
        processor.getParameters()[static_cast<int> (index)]
            ->setValueNotifyingHost (values[index]);
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Upper, 6, {9, 36, 72, 24}});

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    Processor restored;
    restored.setStateInformation (
        state.getData(), static_cast<int> (state.getSize()));
    juce::MemoryBlock restoredState;
    restored.getStateInformation (restoredState);
    const auto decoded = solstice::plugin::decodePluginState (
        restoredState.getData(), restoredState.getSize());

    REQUIRE(decoded.valid());
    CHECK(decoded.state.performance == values);
    CHECK(
        decoded.state.mpe.mode
        == solstice::plugin::PluginMpeMode::Upper);
    CHECK(decoded.state.mpe.memberChannels == 6);
    CHECK(restored.mpeLayout().notes.standardChannel == 9);
    CHECK(restored.mpeLayout().notes.standardBend == 36);
    CHECK(restored.mpeLayout().notes.memberBend == 72);
    CHECK(restored.mpeLayout().notes.globalBend == 24);
    CHECK(restoredState.getSize() == state.getSize());
    CHECK(
        std::memcmp (
            restoredState.getData(),
            state.getData(),
            state.getSize())
        == 0);
    CHECK(parameterValues (restored) == values);
}

TEST_CASE("plugin maps five preset macro fields without changing Master")
{
    Processor processor;
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed =
        solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    for (std::size_t index = 0; index < 5; ++index)
    {
        const auto plan = solstice::preset::planParamValue (
            *document,
            "Macro " + std::to_string (index + 1),
            "0." + std::to_string (index + 1));
        REQUIRE(plan.valid());
        const auto applied = solstice::preset::apply (
            *document, plan.plan);
        REQUIRE(applied.valid());
        document = applied.document;
    }
    processor.getParameters()[5]->setValueNotifyingHost (0.6F);

    REQUIRE(processor.loadPresetBytes (*document->bytes()));

    CHECK(
        parameterValues (processor)
        == std::array<float, 6> {
               0.1F, 0.2F, 0.3F, 0.4F, 0.5F, 0.6F});
}

TEST_CASE("plugin preserves an unsupported state frame")
{
    Processor processor;
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    REQUIRE(state.getSize() > 8);
    auto* bytes = static_cast<std::uint8_t*> (state.getData());
    bytes[4] = static_cast<std::uint8_t> (solstice::plugin::stateFormatVersion + 1);
    bytes[5] = 0;
    bytes[6] = 0;
    bytes[7] = 0;

    processor.setStateInformation (
        state.getData(), static_cast<int> (state.getSize()));
    CHECK_FALSE(processor.editorState().error.empty());
    juce::MemoryBlock restored;
    processor.getStateInformation (restored);
    CHECK(restored.getSize() == state.getSize());
    CHECK(
        std::memcmp (
            restored.getData(), state.getData(), state.getSize())
        == 0);
}

TEST_CASE("plugin compiles a 2.0.6 preset with Math and exponent records")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    std::string older = state.state.requestedPreset;
    const auto version = older.find ("version=\"2.0.11\"");
    REQUIRE(version != std::string::npos);
    older.replace (
        version, std::string_view {"version=\"2.0.11\""}.size(),
        "version=\"2.0.6\"");
    const std::string id = "Math 1 Quantise Resolution";
    const auto start = older.find ("<PARAM id=\"" + id + "\"");
    REQUIRE(start != std::string::npos);
    const auto lineEnd = older.find ("\r\n", start);
    REQUIRE(lineEnd != std::string::npos);
    older.insert (lineEnd + 2U,
        "  <PARAM id=\"" + id + "\" value=\"0.0\"/>\r\n");
    const std::string macro = "<PARAM id=\"Macro 1\" value=\"";
    const auto macroStart = older.find (macro);
    REQUIRE(macroStart != std::string::npos);
    const auto macroValue = macroStart + macro.size();
    const auto macroEnd = older.find ('"', macroValue);
    REQUIRE(macroEnd != std::string::npos);
    older.replace (macroValue, macroEnd - macroValue, "1e-1");

    REQUIRE(processor.loadPresetBytes (older));
    waitForReadyCandidate (processor);
    CHECK(processor.editorState().error.empty());
    CHECK(processor.requestedPresetBytes() == older);
    CHECK(processor.getParameters()[0]->getValue()
        == doctest::Approx (0.1F));
}

TEST_CASE("plugin renders the first event and equal variable blocks")
{
    Processor single;
    Processor chunked;
    single.prepareToPlay (48000.0, 2048);
    chunked.prepareToPlay (48000.0, 2048);

    juce::AudioBuffer<float> expected (2, 2048);
    juce::MidiBuffer expectedMidi;
    addMidi (expectedMidi, 0, 2048);
    single.processBlock (expected, expectedMidi);
    CHECK(rms (expected) > 0.000001);

    juce::AudioBuffer<float> actual (2, 2048);
    const std::array<int, 5> sizes {64, 448, 512, 512, 512};
    int position = 0;
    for (const auto size : sizes)
    {
        juce::AudioBuffer<float> part (2, size);
        juce::MidiBuffer midi;
        addMidi (midi, position, position + size);
        chunked.processBlock (part, midi);
        for (int channel = 0; channel < 2; ++channel)
            actual.copyFrom (
                channel, position, part, channel, 0, size);
        position += size;
    }
    for (int channel = 0; channel < 2; ++channel)
        for (int frame = 0; frame < 2048; ++frame)
            CHECK(
                actual.getSample (channel, frame)
                == doctest::Approx (
                    expected.getSample (channel, frame)).epsilon (0.000001));
}

TEST_CASE("plugin keeps playback and reports Grain Delay disabled at a changed host rate")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    const auto parsed = solstice::preset::parse (processor.requestedPresetBytes());
    REQUIRE(parsed.valid());
    const auto effect = solstice::preset::planEffectType (*parsed.document, 9, solstice::preset::EffectType::GrainDelay);
    REQUIRE(effect.valid());
    auto changed = solstice::preset::apply (*parsed.document, effect.plan);
    REQUIRE(changed.valid());
    for (const auto& field : std::array<std::pair<const char*, const char*>, 2> {{
             {"Effect 9 Delay BPM Sync Enabled", "1"}, {"Effect 9 Grain Delay Time", "1"}}})
    {
        const auto plan = solstice::preset::planParamValue (*changed.document, field.first, field.second);
        REQUIRE(plan.valid());
        changed = solstice::preset::apply (*changed.document, plan.plan);
        REQUIRE(changed.valid());
    }
    REQUIRE(processor.loadPresetBytes (*changed.document->bytes()));
    waitForReadyCandidate (processor);
    {
        juce::AudioBuffer<float> output (2, 1);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
    }
    REQUIRE(processor.editorState().error.empty());
    CHECK_NOTHROW(processor.prepareToPlay (384000.0, 512));
    CHECK(processor.isPrepared());
    const auto limited = processor.editorState();
    CHECK(limited.error.find ("Effect 9") != std::string::npos);
    CHECK(limited.requestedPresetUuid == limited.acceptedPresetUuid);
    CHECK(processor.requestedPresetBytes() == *changed.document->bytes());
    juce::AudioBuffer<float> output (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (2, 60, 100.0F), 0);
    CHECK_NOTHROW(processor.processBlock (output, midi));
    CHECK(rms (output) > 0.000001);
    CHECK_NOTHROW(processor.prepareToPlay (48000.0, 512));
    CHECK(processor.editorState().error.empty());
    CHECK(processor.requestedPresetBytes() == *changed.document->bytes());
    output.clear();
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOn (2, 60, 100.0F), 0);
    CHECK_NOTHROW(processor.processBlock (output, midi));
    CHECK(rms (output) > 0.000001);
}

TEST_CASE("plugin applies Lower, Upper, and Standard MIDI layouts")
{
    const auto render = [] (
        const solstice::plugin::PluginMpeMode mode,
        const int members,
        const int channel)
    {
        Processor processor;
        processor.setMpeLayout ({mode, members});
        processor.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> output (2, 256);
        juce::MidiBuffer midi;
        midi.addEvent (
            juce::MidiMessage::noteOn (channel, 60, 100.0F), 0);
        processor.processBlock (output, midi);
        return rms (output);
    };

    CHECK(render (solstice::plugin::PluginMpeMode::Lower, 15, 2) > 0.000001);
    CHECK(render (solstice::plugin::PluginMpeMode::Lower, 15, 1) > 0.000001);
    CHECK(render (solstice::plugin::PluginMpeMode::Lower, 2, 4) == 0.0);
    CHECK(render (solstice::plugin::PluginMpeMode::Upper, 2, 13) == 0.0);
    CHECK(render (solstice::plugin::PluginMpeMode::Upper, 6, 10) > 0.000001);
    CHECK(render (solstice::plugin::PluginMpeMode::Upper, 6, 9) == 0.0);
    CHECK(
        render (solstice::plugin::PluginMpeMode::Standard, 15, 1)
        > 0.000001);
}

TEST_CASE("Both MPE endpoints play and release, but only the selected endpoint follows the global wheel")
{
    using namespace solstice::plugin;
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    const auto sine = test::assetFreeSinePreset (processor.requestedPresetBytes());
    const auto parsed = solstice::preset::parse (sine);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planParamValue (*parsed.document, "Amp Envelope Release", "0");
    REQUIRE(plan.valid());
    const auto preset = solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE(preset.valid());
    REQUIRE(processor.loadPresetBytes (*preset.document->bytes()));
    waitForCandidate (processor);

    juce::AudioBuffer<float> output (2, 8192);
    const auto play = [&](const juce::MidiMessage& message)
    {
        juce::MidiBuffer midi;
        midi.addEvent (message, 0);
        processor.processBlock (output, midi);
        return frequency (output.getReadPointer (0, 4096), 4096);
    };
    for (const int master : {1, 16})
    {
        const bool lower = master == 1;
        processor.setMpeLayout ({lower ? PluginMpeMode::Lower : PluginMpeMode::Upper,
            2, {0, 2, lower ? 12 : 24, lower ? 24 : 12}});
        for (const int channel : {1, 16})
        {
            CAPTURE(master);
            CAPTURE(channel);
            play (juce::MidiMessage::pitchWheel (master, 8192));
            CHECK(play (juce::MidiMessage::noteOn (channel, 69, 1.0F)) == doctest::Approx (440.0).epsilon (0.002));
            const double expected = channel != master ? 440.0 : lower ? 880.0 : 622.25;
            CHECK(play (juce::MidiMessage::pitchWheel (master, 12288)) == doctest::Approx (expected).epsilon (0.002));
            play (juce::MidiMessage::noteOff (channel, 69));
            CHECK(output.getMagnitude (4096, 4096) == 0.0F);
        }
    }
}

TEST_CASE("Note Configuration filters Standard channels and adds global bend to the member bend")
{
    using namespace solstice::plugin;
    Processor processor;
    processor.prepareToPlay (48000.0, 8192);
    const auto sine = test::assetFreeSinePreset (processor.requestedPresetBytes());
    REQUIRE(processor.loadPresetBytes (sine));
    waitForCandidate (processor);
    const auto render = [&](PluginMpeLayout layout, int channel, int wheel, int master)
    {
        processor.setMpeLayout (layout);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::allSoundOff (channel), 0);
        if (master)
            midi.addEvent (juce::MidiMessage::pitchWheel (master, 12288), 0);
        midi.addEvent (juce::MidiMessage::pitchWheel (wheel, 12288), 0);
        midi.addEvent (juce::MidiMessage::noteOn (channel, 69, 1.0F), 0);
        juce::AudioBuffer<float> output (2, 8192);
        processor.processBlock (output, midi);
        return frequency (output.getReadPointer (0, 4096), 4096);
    };
    PluginMpeLayout layout {PluginMpeMode::Standard, 2, {5, 24, 12, 12}};
    CHECK(render (layout, 4, 4, 0) == 0.0);
    CHECK(render (layout, 5, 5, 0) == doctest::Approx (880.0).epsilon (0.002));
    layout.notes.standardBend = 0;
    CHECK(render (layout, 5, 5, 0) == doctest::Approx (440.0).epsilon (0.002));
    layout.mode = PluginMpeMode::Lower;
    CHECK(render (layout, 2, 3, 1) == doctest::Approx (622.25).epsilon (0.002));
    layout.mode = PluginMpeMode::Upper;
    CHECK(render (layout, 15, 15, 16) == doctest::Approx (880.0).epsilon (0.002));
    layout.notes.globalBend = 0;
    layout.notes.memberBend = 96;
    processor.setMpeLayout (layout);
    juce::AudioBuffer<float> held (2, 8192);
    juce::MidiBuffer change;
    change.addEvent (juce::MidiMessage::pitchWheel (15, 7168), 0);
    processor.processBlock (held, change);
    CHECK(frequency (held.getReadPointer (0, 4096), 4096) == doctest::Approx (220.0).epsilon (0.002));
    layout.mode = PluginMpeMode::Standard;
    processor.setMpeLayout (layout);
    processor.processBlock (held, change);
    CHECK(rms (held) == 0.0);
    CHECK(processor.requestedPresetBytes() == sine);
}

TEST_CASE("plugin keeps accepted audio after a blocked preset")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> before (2, 512);
    juce::MidiBuffer beforeMidi;
    addMidi (beforeMidi, 0, 512);
    processor.processBlock (before, beforeMidi);
    REQUIRE(rms (before) > 0.000001);

    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed = solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planModMatrixAdd (
        *parsed.document, "Multi-mod 1:0", "Multi-mod 1:0");
    REQUIRE(plan.valid());
    const auto blocked = solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE(blocked.valid());

    CHECK(processor.loadPresetBytes (*blocked.document->bytes()));
    waitForCandidate (processor);
    const auto editor = processor.editorState();
    CHECK(editor.error
        == "Modulation route 2 (Multi-mod 1:0 to Multi-mod 1:0) is unsupported.");
    processor.getStateInformation (stateBytes);
    const auto saved = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(saved.valid());
    CHECK(saved.state.requestedPreset == *blocked.document->bytes());
    CHECK(saved.state.acceptedPreset == state.state.acceptedPreset);
    juce::AudioBuffer<float> after (2, 512);
    juce::MidiBuffer afterMidi;
    processor.processBlock (after, afterMidi);
    CHECK(rms (after) > 0.000001);
}

TEST_CASE("plugin discards a stale pending candidate")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed =
        solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    const auto first = changedUuid (
        *parsed.document, "00000000000000000000000000000031");
    const auto second = changedUuid (
        *parsed.document, "00000000000000000000000000000032");

    std::mutex gateMutex;
    std::condition_variable gate;
    bool release = false;
    bool entered = false;
    processor.setCompilePublishHookForTesting (
        [&] (const std::uint64_t revision)
        {
            if (revision != 1)
                return;
            std::unique_lock<std::mutex> lock (gateMutex);
            entered = true;
            gate.notify_all();
            gate.wait (lock, [&] { return release; });
        });
    CHECK(processor.loadPresetBytes (*first->bytes()));
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        gate.wait_for (
            lock,
            std::chrono::seconds (2),
            [&] { return entered; });
        REQUIRE(entered);
        CHECK(processor.loadPresetBytes (*second->bytes()));
        release = true;
    }
    gate.notify_all();
    waitForCandidate (processor);

    CHECK(
        processor.editorState().acceptedPresetUuid
        == "00000000000000000000000000000032");
    juce::MemoryBlock currentBytes;
    processor.getStateInformation (currentBytes);
    const auto current = solstice::plugin::decodePluginState (
        currentBytes.getData(), currentBytes.getSize());
    REQUIRE(current.valid());
    CHECK(current.state.requestedPreset == *second->bytes());
}

TEST_CASE("plugin queues a document compile only for its exact revision")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    const auto snapshot = processor.documentSnapshot();
    const auto parsed = solstice::preset::parse (snapshot.bytes);
    REQUIRE(parsed.valid());
    const auto editorPreset = changedUuid (
        *parsed.document, "00000000000000000000000000000036");
    const auto restoredPreset = changedUuid (
        *parsed.document, "00000000000000000000000000000037");

    solstice::plugin::PluginState restore;
    restore.requestedPreset = *restoredPreset->bytes();
    restore.acceptedPreset = snapshot.bytes;
    const auto restoreBytes =
        solstice::plugin::encodePluginState (restore);

    std::mutex gateMutex;
    std::condition_variable gate;
    bool entered = false;
    bool release = false;
    std::optional<std::uint64_t> editorRevision;
    std::uint64_t hookRevision = 0;
    processor.setDocumentCommitHookForTesting (
        [&] (const std::uint64_t revision)
        {
            std::unique_lock<std::mutex> lock (gateMutex);
            entered = true;
            hookRevision = revision;
            gate.notify_all();
            gate.wait (lock, [&] { return release; });
        });
    std::thread editorCommit ([&]
    {
        editorRevision = processor.setDocument (
            *editorPreset->bytes(), {}, false, snapshot.revision);
    });
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        REQUIRE(gate.wait_for (
            lock, std::chrono::seconds (2), [&] { return entered; }));
        processor.setStateInformation (
            restoreBytes.data(), static_cast<int> (restoreBytes.size()));
        release = true;
    }
    gate.notify_all();
    editorCommit.join();
    REQUIRE(editorRevision.has_value());
    CHECK(hookRevision == snapshot.revision + 1);
    waitForCandidate (processor);

    CHECK(
        processor.requestedPresetBytes()
        == *restoredPreset->bytes());
    CHECK(
        processor.editorState().acceptedPresetUuid
        == "00000000000000000000000000000037");
}

TEST_CASE("plugin restore uses the saved fallback after a blocked request")
{
    Processor source;
    juce::MemoryBlock stateBytes;
    source.getStateInformation (stateBytes);
    auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    state.state.requestedPreset = "not a preset";
    const auto blocked = solstice::plugin::encodePluginState (state.state);

    Processor restored;
    restored.setStateInformation (
        blocked.data(), static_cast<int> (blocked.size()));
    const auto editor = restored.editorState();
    CHECK_FALSE(editor.error.empty());
    CHECK(editor.requestedPresetUuid.empty());
    CHECK_FALSE(editor.acceptedPresetUuid.empty());

    restored.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    addMidi (midi, 0, 256);
    restored.processBlock (output, midi);
    CHECK(rms (output) > 0.000001);
}

TEST_CASE("plugin failed initial restore keeps the accepted engine")
{
    Processor source;
    juce::MemoryBlock stateBytes;
    source.getStateInformation (stateBytes);
    auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    state.state.requestedPreset = "blocked requested preset";
    state.state.acceptedPreset = "blocked accepted preset";
    const auto blocked = solstice::plugin::encodePluginState (state.state);

    Processor restored;
    restored.setStateInformation (
        blocked.data(), static_cast<int> (blocked.size()));
    juce::MemoryBlock saved;
    restored.getStateInformation (saved);
    const auto savedState = solstice::plugin::decodePluginState (
        saved.getData(), saved.getSize());
    REQUIRE(savedState.valid());
    CHECK(savedState.state.requestedPreset == state.state.requestedPreset);
    CHECK(savedState.state.acceptedPreset == source.requestedPresetBytes());
    restored.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    addMidi (midi, 0, 256);
    restored.processBlock (output, midi);
    CHECK(channelMagnitude (output, 0) > 0.000001F);
    CHECK(channelMagnitude (output, 1) > 0.000001F);
}

TEST_CASE("plugin corrupt state before prepare keeps the accepted engine")
{
    Processor processor;
    const auto accepted = processor.requestedPresetBytes();
    const auto tuning = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Nairuz, 11);
    REQUIRE(processor.setStoredTuning (tuning));
    const auto acceptedTuning = processor.tuning();
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto decoded = solstice::plugin::decodePluginState (state.getData(), state.getSize());
    REQUIRE(decoded.valid());
    auto invalid = solstice::plugin::encodePluginState (decoded.state);
    decoded.state.maqamProfile = solstice::synth::MaqamProfile::BayatiNahawand;
    const auto other = solstice::plugin::encodePluginState (decoded.state);
    REQUIRE(invalid.size() == other.size());
    const auto profile = std::mismatch (invalid.begin(), invalid.end(), other.begin());
    REQUIRE(profile.first != invalid.end());
    REQUIRE(std::equal (profile.first + 1, invalid.end(), profile.second + 1));
    *profile.first = 6;
    REQUIRE(solstice::plugin::decodePluginState (invalid.data(), invalid.size()).status
            == solstice::plugin::PluginStateDecode::Status::Corrupt);
    processor.setStateInformation (
        invalid.data(), static_cast<int> (invalid.size()));
    CHECK(solstice::synth::sameTuningSettings (
        processor.tuning(), acceptedTuning));
    processor.setStateInformation ("corrupt", 7);
    CHECK(processor.requestedPresetBytes() == accepted);

    processor.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    addMidi (midi, 0, 256);
    processor.processBlock (output, midi);
    CHECK(rms (output) > 0.000001);
}

TEST_CASE("plugin reset clears the processor adopted at block entry")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed =
        solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    const auto candidate = changedUuid (
        *parsed.document, "00000000000000000000000000000033");
    CHECK(processor.loadPresetBytes (*candidate->bytes()));
    waitForReadyCandidate (processor);

    juce::AudioBuffer<float> noteBlock (2, 512);
    juce::MidiBuffer noteMidi;
    addMidi (noteMidi, 0, 512);
    processor.processBlock (noteBlock, noteMidi);
    REQUIRE(rms (noteBlock) > 0.000001);
    processor.reset();

    juce::AudioBuffer<float> tail (2, 512);
    for (int channel = 0; channel < tail.getNumChannels(); ++channel)
        juce::FloatVectorOperations::fill (
            tail.getWritePointer (channel), 1.0F, tail.getNumSamples());
    juce::MidiBuffer noMidi;
    processor.processBlock (tail, noMidi);
    CHECK(channelMagnitude (tail, 0) < 0.000001F);
    CHECK(channelMagnitude (tail, 1) < 0.000001F);
}

TEST_CASE("plugin invalid state cancels a compiling candidate")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed =
        solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    const auto candidate = changedUuid (
        *parsed.document, "00000000000000000000000000000034");

    std::mutex gateMutex;
    std::condition_variable gate;
    bool release = false;
    bool entered = false;
    processor.setCompilePublishHookForTesting (
        [&] (const std::uint64_t)
        {
            std::unique_lock<std::mutex> lock (gateMutex);
            entered = true;
            gate.notify_all();
            gate.wait (lock, [&] { return release; });
        });
    CHECK(processor.loadPresetBytes (*candidate->bytes()));
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        gate.wait_for (
            lock,
            std::chrono::seconds (2),
            [&] { return entered; });
        REQUIRE(entered);
        processor.setStateInformation ("corrupt", 7);
        release = true;
    }
    gate.notify_all();
    std::this_thread::sleep_for (std::chrono::milliseconds (20));

    CHECK(
        processor.editorState().acceptedPresetUuid
        == "00000000000000000000000000000042");
}

TEST_CASE("plugin unsupported state discards a ready candidate")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    const auto parsed =
        solstice::preset::parse (state.state.requestedPreset);
    REQUIRE(parsed.valid());
    const auto candidate = changedUuid (
        *parsed.document, "00000000000000000000000000000035");
    CHECK(processor.loadPresetBytes (*candidate->bytes()));
    waitForReadyCandidate (processor);

    const auto unsupported = solstice::plugin::encodePluginState (state.state);
    auto changedVersion = unsupported;
    changedVersion[4] = static_cast<std::uint8_t> (solstice::plugin::stateFormatVersion + 1);
    processor.setStateInformation (
        changedVersion.data(), static_cast<int> (changedVersion.size()));
    CHECK(
        processor.editorState().acceptedPresetUuid
        == "00000000000000000000000000000042");
    CHECK_FALSE(processor.candidateReadyForTesting());
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    CHECK(saved.getSize() == changedVersion.size());
    CHECK(
        std::memcmp (
            saved.getData(),
            changedVersion.data(),
            changedVersion.size())
        == 0);
}

TEST_CASE("plugin all-sound-off follows member and master channels")
{
    Processor processor;
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Lower, 15});
    processor.prepareToPlay (48000.0, 512);

    juce::AudioBuffer<float> memberStop (2, 512);
    juce::MidiBuffer memberMidi;
    memberMidi.addEvent (
        juce::MidiMessage::noteOn (2, 60, 100.0F), 0);
    memberMidi.addEvent (
        juce::MidiMessage::noteOn (3, 62, 100.0F), 0);
    memberMidi.addEvent (
        juce::MidiMessage::allSoundOff (2), 128);
    processor.processBlock (memberStop, memberMidi);
    CHECK(memberStop.getRMSLevel (0, 129, 382) > 0.001);

    processor.reset();
    juce::AudioBuffer<float> masterStop (2, 512);
    juce::MidiBuffer masterMidi;
    masterMidi.addEvent (
        juce::MidiMessage::noteOn (2, 60, 100.0F), 0);
    masterMidi.addEvent (
        juce::MidiMessage::noteOn (3, 62, 100.0F), 0);
    masterMidi.addEvent (
        juce::MidiMessage::allSoundOff (1), 128);
    processor.processBlock (masterStop, masterMidi);
    CHECK(masterStop.getRMSLevel (0, 129, 382) == 0.0F);
    CHECK(masterStop.getRMSLevel (1, 129, 382) == 0.0F);
}

TEST_CASE("plugin maps Master to the shared processor output")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    processor.getParameters()[5]->setValueNotifyingHost (0.0F);
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    addMidi (midi, 0, 256);
    processor.processBlock (output, midi);
    CHECK(output.getMagnitude (0, 256) == 0.0F);
}

TEST_CASE("plugin publishes the routed destination values of the adopted preset for the editor")
{
    Processor processor;
    processor.prepareToPlay (48000.0, 512);
    juce::MemoryBlock stateBytes;
    processor.getStateInformation (stateBytes);
    const auto state = solstice::plugin::decodePluginState (
        stateBytes.getData(), stateBytes.getSize());
    REQUIRE(state.valid());
    auto document = solstice::preset::parse (state.state.requestedPreset).document;
    REQUIRE(document != nullptr);
    const auto edit = [&] (const solstice::preset::PlanResult& plan)
    {
        REQUIRE(plan.valid());
        const auto result = solstice::preset::apply (*document, plan.plan);
        REQUIRE(result.valid());
        document = result.document;
    };
    edit (solstice::preset::planParamValue (*document, "Filter 1 Enabled", "1"));
    edit (solstice::preset::planParamValue (*document, "Filter 2 Enabled", "1"));
    edit (solstice::preset::planParamValue (*document, "Source 1 Filter Enabled", "1"));
    edit (solstice::preset::planEffectType (
        *document, 1, solstice::preset::EffectType::BigReverb));
    edit (solstice::preset::planModMatrixAdd (*document, "Strike 1:0", "Filter 1:0"));
    edit (solstice::preset::planModMatrixAdd (*document, "Strike 1:0", "Filter 2:0"));
    edit (solstice::preset::planModMatrixAdd (*document, "Strike 1:0", "Source 1 Filter:0"));
    edit (solstice::preset::planModMatrixAdd (*document, "Strike 1:0", "Source 1:0"));
    edit (solstice::preset::planModMatrixAdd (*document, "Strike 1:0", "Source 1:3"));
    edit (solstice::preset::planModMatrixAdd (
        *document, "Strike 1:0", "Effect 1:57"));
    auto routed = std::string (*document->bytes());
    std::string routes;
    for (const auto* destination : {
             "Filter 1:1", "Filter 1:2", "Filter 2:1", "Filter 2:2",
             "Source 1 Filter:1", "Source 1 Filter:2",
             "Source 1:4", "Source 1:6"})
        routes += "    <CONNECTION source=\"Strike 1:0\" dest=\"" + std::string(destination)
            + "\" weight=\"0.5\">\r\n"
              "      <CURVE_STATE>\r\n"
              "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
              "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
              "      </CURVE_STATE>\r\n"
              "    </CONNECTION>\r\n";
    routed.insert(routed.find("</MODMATRIX>"), routes);
    const auto other = std::string (*changedUuid (*document, "00000000000000000000000000000047")->bytes());

    const auto play = [&] (const bool noteOn)
    {
        juce::AudioBuffer<float> output (2, 512);
        juce::MidiBuffer midi;
        if (noteOn)
            midi.addEvent (juce::MidiMessage::noteOn (2, 60, 1.0F), 0);
        processor.processBlock (output, midi);
        solstice::synth::LiveDestinationSnapshot snapshot;
        REQUIRE(processor.readLiveDestination (snapshot));
        return snapshot;
    };

    REQUIRE(processor.loadPresetBytes (routed));
    waitForCandidate (processor);
    auto snapshot = play (true);
    CHECK(snapshot.stamp == processor.liveDestinationStamp());
    REQUIRE(snapshot.value.filter1Cutoff.has_value());
    REQUIRE(snapshot.value.filter2Cutoff.has_value());
    REQUIRE(snapshot.value.filter1Resonance.has_value());
    REQUIRE(snapshot.value.filter2Resonance.has_value());
    REQUIRE(snapshot.value.filter1Drive.has_value());
    REQUIRE(snapshot.value.filter2Drive.has_value());
    REQUIRE(snapshot.value.sourceFilterCutoffs[0].has_value());
    REQUIRE(snapshot.value.sourceFilterResonances[0].has_value());
    REQUIRE(snapshot.value.sourceFilterDrives[0].has_value());
    REQUIRE(snapshot.value.sourceLevels[0].has_value());
    REQUIRE(snapshot.value.sourcePans[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetablePositions[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetableSymmetries[0].has_value());
    CHECK(snapshot.value.effectMixes[0].type
          == static_cast<std::uint8_t>(solstice::preset::EffectType::BigReverb));
    CHECK(snapshot.value.effectMixes[0].mix.has_value());
    CHECK(snapshot.value.voiceSerial != 0);
    const auto sequence = snapshot.sequence;
    snapshot = play (false);
    CHECK(snapshot.sequence > sequence);
    CHECK(snapshot.value.filter1Cutoff.has_value());
    CHECK(snapshot.value.filter2Cutoff.has_value());
    CHECK(snapshot.value.filter1Resonance.has_value());
    CHECK(snapshot.value.filter2Resonance.has_value());
    CHECK(snapshot.value.filter1Drive.has_value());
    CHECK(snapshot.value.filter2Drive.has_value());
    CHECK(snapshot.value.sourceFilterCutoffs[0].has_value());
    CHECK(snapshot.value.sourceFilterResonances[0].has_value());
    CHECK(snapshot.value.sourceFilterDrives[0].has_value());
    CHECK(snapshot.value.sourceLevels[0].has_value());
    CHECK(snapshot.value.sourcePans[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetablePositions[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetableSymmetries[0].has_value());
    CHECK(snapshot.value.effectMixes[0].type
          == static_cast<std::uint8_t>(solstice::preset::EffectType::BigReverb));
    CHECK(snapshot.value.effectMixes[0].mix.has_value());

    // While the next candidate compiles, the old sound plays and its value has an old stamp.
    std::mutex gateMutex;
    std::condition_variable gate;
    bool release = false;
    bool entered = false;
    processor.setCompilePublishHookForTesting ([&] (std::uint64_t)
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        entered = true;
        gate.notify_all();
        gate.wait (lock, [&] { return release; });
    });
    REQUIRE(processor.loadPresetBytes (other));
    {
        std::unique_lock<std::mutex> lock (gateMutex);
        gate.wait_for (lock, std::chrono::seconds (2), [&] { return entered; });
        REQUIRE(entered);
    }
    CHECK(play (false).stamp != processor.liveDestinationStamp());
    {
        std::lock_guard<std::mutex> lock (gateMutex);
        release = true;
    }
    gate.notify_all();
    waitForCandidate (processor);
    processor.setCompilePublishHookForTesting ({});
    CHECK(play (true).stamp == processor.liveDestinationStamp());

    // A reset clears the voices and starts a new epoch.
    processor.reset();
    CHECK(snapshot.stamp != processor.liveDestinationStamp());
    snapshot = play (false);
    CHECK(snapshot.stamp == processor.liveDestinationStamp());
    CHECK_FALSE(snapshot.value.filter1Cutoff.has_value());
    CHECK_FALSE(snapshot.value.filter1Resonance.has_value());
    CHECK_FALSE(snapshot.value.filter1Drive.has_value());
    CHECK_FALSE(snapshot.value.sourceLevels[0].has_value());
    CHECK_FALSE(snapshot.value.sourcePans[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetablePositions[0].has_value());
    CHECK_FALSE(snapshot.value.sourceWavetableSymmetries[0].has_value());
    CHECK(snapshot.value.effectMixes[0].type == 0);
    CHECK_FALSE(snapshot.value.effectMixes[0].mix.has_value());

    // A rejected compile keeps the old sound, so its value never gets the new stamp.
    edit (solstice::preset::planModMatrixAdd (*document, "Multi-mod 1:0", "Multi-mod 1:0"));
    REQUIRE(processor.loadPresetBytes (std::string (*document->bytes())));
    waitForCandidate (processor);
    CHECK_FALSE(processor.editorState().error.empty());
    CHECK(play (true).stamp != processor.liveDestinationStamp());
}

namespace
{
// A running DAW transport at 120 BPM and 48 kHz. Beat 0 is frame 0.
struct GridPlayHead final : juce::AudioPlayHead
{
    std::int64_t frame = 0;
    double bpm = 120.0;
    bool playing = true;
    bool hasTempo = true;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        if (hasTempo)
            info.setBpm (bpm);
        info.setIsPlaying (playing);
        info.setTimeInSamples (frame);
        info.setPpqPosition (
            static_cast<double> (frame) * bpm / (60.0 * 48000.0));
        return info;
    }
};

// Plays one held key at keyFrame in host blocks of blockSize frames and returns the first audible frame.
int firstSound (
    const solstice::synth::ArpStart start, const int keyFrame,
    const int blockSize, const bool playing = true, const double bpm = 120.0,
    const bool internal = false, const bool hasTempo = true)
{
    Processor processor;
    processor.prepareToPlay (48000.0, blockSize);
    auto config = processor.performanceConfig();
    config.arpeggiator = true;
    config.arpStart = start;
    config.layers[0] = {24, 0, 8, solstice::synth::ArpFeel::Straight, -1, 1, solstice::synth::ArpOrder::Up, 50};
    REQUIRE(processor.setPerformanceConfig (config));
    GridPlayHead playHead;
    if (internal)
        REQUIRE(processor.setClockSettings ({false, 101.0F}));
    playHead.hasTempo = hasTempo;
    playHead.bpm = bpm;
    playHead.playing = playing;
    processor.setPlayHead (&playHead);
    int first = -1;
    for (int position = 0; position < 60000 && first < 0; position += blockSize)
    {
        juce::AudioBuffer<float> block (2, blockSize);
        juce::MidiBuffer midi;
        if (keyFrame >= position && keyFrame < position + blockSize)
            midi.addEvent (juce::MidiMessage::noteOn (2, 60, 100.0F), keyFrame - position);
        playHead.frame = position;
        processor.processBlock (block, midi);
        for (int frame = 0; frame < blockSize && first < 0; ++frame)
            if (block.getSample (0, frame) != 0.0F || block.getSample (1, frame) != 0.0F)
                first = position + frame;
    }
    processor.setPlayHead (nullptr);
    return first;
}
} // namespace

TEST_CASE("plugin DAW grid uses the host beat of each 512-frame chunk")
{
    using solstice::synth::ArpStart;
    for (const int blockSize : {700, 1024})
    {
        CAPTURE(blockSize);
        const auto onLine = firstSound (ArpStart::DawGrid, 12000, blockSize);
        CHECK(onLine >= 12000);
        CHECK(onLine < 12016);
        const auto next = firstSound (ArpStart::DawGrid, 12001, blockSize);
        CHECK(next >= 24000);
        CHECK(next < 24016);
        const auto keyPress = firstSound (ArpStart::KeyPress, 12001, blockSize);
        CHECK(keyPress >= 12001);
        CHECK(keyPress < 12017);
        const auto stopped = firstSound (ArpStart::DawGrid, 12001, blockSize, false);
        CHECK(stopped >= 12001);
        CHECK(stopped < 12017);
    }
}

TEST_CASE("plugin DAW grid follows the host tempo")
{
    using solstice::synth::ArpStart;
    for (const int blockSize : {700, 1024})
    {
        CAPTURE(blockSize);
        const auto at120 = firstSound (ArpStart::DawGrid, 24001, blockSize, true, 120.0);
        const auto at60 = firstSound (ArpStart::DawGrid, 24001, blockSize, true, 60.0);
        CHECK(at120 >= 36000);
        CHECK(at120 < 36016);
        CHECK(at60 >= 48000);
        CHECK(at60 < 48016);
    }
}

TEST_CASE("plugin DAW grid uses current DAW timing even with the internal clock")
{
    using solstice::synth::ArpStart;
    const auto valid = firstSound (ArpStart::DawGrid, 12001, 1024, true, 120.0, true);
    CHECK(valid >= 24000);
    CHECK(valid < 24016);
    const auto absent = firstSound (ArpStart::DawGrid, 12001, 1024, true, 120.0, true, false);
    CHECK(absent >= 12001);
    CHECK(absent < 12017);
}

TEST_CASE("plugin keeps the last valid DAW tempo for synced glides")
{
    GridPlayHead clock;
    Processor processor;
    processor.prepareToPlay (48000.0, 24576);
    auto bytes = solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes());
    for (const auto& [name, value] : std::array<std::pair<const char*, const char*>, 3> {{
             {"Voice Mode", "2"}, {"Portamento Sync", "1"}, {"Portamento Duration", "0.5"}}})
    {
        const auto preset = solstice::preset::parse (bytes);
        REQUIRE(preset.valid());
        const auto plan = solstice::preset::planParamValue (*preset.document, name, value);
        REQUIRE(plan.valid());
        const auto changed = solstice::preset::apply (*preset.document, plan.plan);
        REQUIRE(changed.valid());
        bytes = *changed.document->bytes();
    }
    REQUIRE(processor.loadPresetBytes (bytes));
    waitForReadyCandidate (processor);
    const auto measure = [] (Processor& instrument, int firstFrame)
    {
        instrument.reset();
        juce::AudioBuffer<float> output (2, 24576);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (2, 60, 1.0F), 0);
        midi.addEvent (juce::MidiMessage::noteOn (3, 72, 1.0F), 4096);
        instrument.processBlock (output, midi);
        return frequency (output.getReadPointer (0, firstFrame), 2048);
    };
    // At 120 BPM the two-thirds-beat glide has ended. At 60 BPM it is still rising.
    const auto glide = [&] { return measure (processor, 22528); };
    processor.setPlayHead (&clock);
    clock.hasTempo = false;
    CHECK(glide() == doctest::Approx (523.25).epsilon (0.01));
    clock.hasTempo = true;
    clock.playing = false;
    clock.bpm = 60.0;
    const auto slow = glide();
    REQUIRE(slow > 350.0);
    REQUIRE(slow < 450.0);
    clock.playing = true;
    clock.hasTempo = false;
    CHECK(glide() == doctest::Approx (slow).epsilon (0.01));
    clock.hasTempo = true;
    clock.bpm = 0.0;
    CHECK(glide() == doctest::Approx (slow).epsilon (0.01));
    processor.setPlayHead (nullptr);
    CHECK(glide() == doctest::Approx (slow).epsilon (0.01));
    processor.setPlayHead (&clock);
    clock.bpm = 120.0;
    CHECK(glide() == doctest::Approx (523.25).epsilon (0.01));

    // Measure earlier so the 93.5, 101, 120 and 145.25 BPM ramps are distinct.
    const auto ramp = [&] { return measure (processor, 16000); };
    const auto initial = ramp();
    clock.bpm = 101.0;
    const auto internal = ramp();
    REQUIRE(internal < initial - 10.0);
    REQUIRE(processor.setClockSettings ({false, 101.0F}));
    clock.playing = false;
    clock.bpm = 93.5;
    CHECK(ramp() == doctest::Approx (internal).epsilon (0.005));
    juce::MemoryBlock internalState;
    processor.getStateInformation (internalState);

    REQUIRE(processor.setClockSettings ({true, 101.0F}));
    clock.hasTempo = false;
    const auto remembered = ramp();
    REQUIRE(remembered < internal - 5.0);
    clock.playing = true;
    clock.hasTempo = true;
    clock.bpm = 145.25;
    const auto fast = ramp();
    REQUIRE(fast > initial + 10.0);
    clock.hasTempo = false;
    CHECK(ramp() == doctest::Approx (fast).epsilon (0.005));
    clock.hasTempo = true;
    clock.bpm = 93.5;
    CHECK(ramp() == doctest::Approx (remembered).epsilon (0.005));
    juce::MemoryBlock externalState;
    processor.getStateInformation (externalState);
    REQUIRE(processor.setClockSettings ({false, 101.0F}));
    CHECK(ramp() == doctest::Approx (internal).epsilon (0.005));
    CHECK(processor.requestedPresetBytes() == bytes);
    processor.setPlayHead (nullptr);

    for (const bool external : {false, true})
    {
        CAPTURE(external);
        Processor restored;
        const auto& state = external ? externalState : internalState;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        restored.prepareToPlay (48000.0, 24576);
        CHECK(restored.clockSettings().external == external);
        CHECK(restored.clockSettings().userBpm == 101.0F);
        CHECK(restored.requestedPresetBytes() == bytes);
        CHECK(measure (restored, 16000) == doctest::Approx (external ? initial : internal).epsilon (0.005));
    }
}