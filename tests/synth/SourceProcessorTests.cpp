#include <doctest/doctest.h>

#include "AssetDecoder.h"
#include "Biquad.h"
#include "LocalAssetResolver.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "RuntimePreset.h"
#include "SourceProcessor.h"

#include <algorithm>
#include <numeric>
#include <array>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <new>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
thread_local bool countAllocations = false;
thread_local std::size_t allocationCount = 0;
} // namespace

void* operator new (std::size_t size)
{
    if (countAllocations)
        ++allocationCount;
    if (auto* memory = std::malloc (std::max (size, std::size_t {1})))
        return memory;
    throw std::bad_alloc {};
}

void* operator new[] (std::size_t size) { return ::operator new (size); }
void operator delete (void* memory) noexcept { std::free (memory); }
void operator delete[] (void* memory) noexcept { ::operator delete (memory); }
void operator delete (void* memory, std::size_t) noexcept { ::operator delete (memory); }
void operator delete[] (void* memory, std::size_t) noexcept { ::operator delete (memory); }

void* operator new (std::size_t size, std::align_val_t alignment)
{
    if (countAllocations)
        ++allocationCount;
#ifdef _WIN32
    if (auto* memory = _aligned_malloc (std::max (size, std::size_t {1}),
                                       static_cast<std::size_t> (alignment)))
        return memory;
#else
    void* memory = nullptr;
    if (::posix_memalign (&memory,
                          std::max (static_cast<std::size_t> (alignment), sizeof (void*)),
                          std::max (size, std::size_t {1})) == 0)
        return memory;
#endif
    throw std::bad_alloc {};
}

void* operator new[] (std::size_t size, std::align_val_t alignment)
{
    return ::operator new (size, alignment);
}

#ifdef _WIN32
void operator delete (void* memory, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete[] (void* memory, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete (void* memory, std::size_t, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete[] (void* memory, std::size_t, std::align_val_t) noexcept { _aligned_free (memory); }
#else
void operator delete (void* memory, std::align_val_t) noexcept { std::free (memory); }
void operator delete[] (void* memory, std::align_val_t) noexcept { std::free (memory); }
void operator delete (void* memory, std::size_t, std::align_val_t) noexcept { std::free (memory); }
void operator delete[] (void* memory, std::size_t, std::align_val_t) noexcept { std::free (memory); }
#endif

namespace
{
using solstice::synth::DecodedAudio;
using solstice::synth::DecodedWavetable;
using solstice::synth::EnvelopeCurve;
using solstice::synth::EnvelopeRepeat;
using solstice::synth::GrainDirection;
using solstice::synth::MidiEvent;
using solstice::synth::MpeVoiceSnapshot;
using solstice::synth::Processor;
using solstice::synth::SampleRegion;
using solstice::synth::SourceProcessor;
using solstice::synth::SourceProcessorConfig;
using solstice::synth::SourceType;
using solstice::synth::TuningMode;
using solstice::synth::TuningSettings;
using solstice::synth::TuningSettingsBuffer;
using solstice::synth::makeTuningSettings;
using solstice::synth::sameTuningSettings;
using solstice::synth::validTuningSettings;

struct Render
{
    std::vector<float> left;
    std::vector<float> right;
};

template<typename Samples>
double rms (const Samples& samples)
{
    double sum = 0.0;
    for (const auto sample : samples)
        sum += static_cast<double> (sample) * sample;
    return std::sqrt (sum / static_cast<double> (samples.size()));
}

std::size_t positiveCrossings (
    const float* samples,
    const std::size_t sampleCount)
{
    std::size_t result = 0;
    for (std::size_t index = 1; index < sampleCount; ++index)
        if (samples[index - 1] <= 0.0F && samples[index] > 0.0F)
            ++result;
    return result;
}

double frequency (const std::vector<float>& samples, const double sampleRate)
{
    std::array<double, 2> firstLast {};
    std::size_t count = 0;
    for (std::size_t index = 1; index < samples.size(); ++index)
    {
        if (samples[index - 1] > 0.0F || samples[index] <= 0.0F)
            continue;
        const auto fraction = static_cast<double> (samples[index - 1])
            / static_cast<double> (samples[index - 1] - samples[index]);
        const auto crossing =
            static_cast<double> (index - 1) + fraction;
        if (count == 0)
            firstLast[0] = crossing;
        firstLast[1] = crossing;
        ++count;
    }
    return count < 2
        ? 0.0
        : static_cast<double> (count - 1) * sampleRate
            / (firstLast[1] - firstLast[0]);
}

double frequency (
    const float* samples,
    const std::size_t sampleCount,
    const double sampleRate)
{
    return frequency (
        std::vector<float> (samples, samples + sampleCount), sampleRate);
}

Render render (
    const SourceProcessorConfig& config,
    const std::vector<MidiEvent>& events,
    const std::size_t sampleCount,
    double sampleRate = 48000.0)
{
    SourceProcessor concrete;
    Processor& processor = concrete;
    processor.prepare (sampleRate);
    processor.configure (config);

    Render output {
        std::vector<float> (sampleCount),
        std::vector<float> (sampleCount)};
    processor.processBlock (
        output.left.data(),
        output.right.data(),
        sampleCount,
        events.data(),
        events.size());
    return output;
}

// Renders in host-sized blocks. Events must start in the first block.
Render renderInBlocks (
    const SourceProcessorConfig& config,
    const std::vector<MidiEvent>& events,
    const std::size_t sampleCount,
    const std::size_t blockSize = 512)
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    processor.configure (config);
    Render output {
        std::vector<float> (sampleCount),
        std::vector<float> (sampleCount)};
    for (std::size_t start = 0; start < sampleCount; start += blockSize)
        processor.processBlock (
            output.left.data() + start,
            output.right.data() + start,
            std::min (blockSize, sampleCount - start),
            start == 0 ? events.data() : nullptr,
            start == 0 ? events.size() : 0);
    return output;
}

TEST_CASE("a wavetable keeps the DC of its cycle at a high pitch")
{
    DecodedWavetable table;
    table.cycleLength = 2048;
    table.samples.resize (table.cycleLength);
    for (std::size_t index = 0; index < table.cycleLength; ++index)
        table.samples[index] = 0.25F + 0.5F * static_cast<float> (
            std::sin (6.283185307179586 * static_cast<double> (index) / table.cycleLength));
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    const auto meanAndPeak = [&] (int note)
    {
        const auto output = render (config, {{MidiEvent::Type::NoteOn, 0, note, 100}}, 48000);
        double sum = 0.0, peak = 0.0;
        for (std::size_t i = 24000; i < output.left.size(); ++i)
        {
            sum += output.left[i];
            peak = std::max (peak, static_cast<double> (std::abs (output.left[i])));
        }
        return std::pair {sum / 24000.0, peak};
    };
    const auto [lowMean, lowPeak] = meanAndPeak (48);
    const auto [highMean, highPeak] = meanAndPeak (108);
    // The cycle mean is a third of its peak, at a low and at a high pitch.
    CHECK(lowMean / lowPeak == doctest::Approx (1.0 / 3.0).epsilon (0.01));
    CHECK(highMean / highPeak == doctest::Approx (1.0 / 3.0).epsilon (0.02));
}

TEST_CASE("the pulse wavetable keeps its duty cycle live")
{
    DecodedWavetable pulse;
    pulse.id = "pulse";
    pulse.cycleLength = 128;
    pulse.samples.resize (pulse.cycleLength);
    for (std::size_t index = 0; index < pulse.cycleLength; ++index)
        pulse.samples[index] = index < pulse.cycleLength / 4 ? 1.0F : -1.0F;
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &pulse;
    config.wavetablePulse = true;
    config.pitchKeytracking = false;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100}};
    config.wavetablePulseWidth = 0.25F;
    const auto narrow = render (config, events, 512);
    config.wavetablePulseWidth = 0.75F;
    const auto wide = render (config, events, 512);
    CHECK((rms (narrow.left) > 0.0 && rms (wide.left) > 0.0));
    CHECK(narrow.left != wide.left);
}

float sourceSlide (
    const std::vector<MidiEvent>& events, const int note = 60,
    const bool relative = true)
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.releaseSeconds = 1.0F;
    config.mpeSlideRelative = relative;
    processor.configure (config);

    std::array<float, 8> left {}, right {};
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());

    for (std::size_t voice = 0; voice < solstice::synth::mpeVoiceCount; ++voice)
    {
        MpeVoiceSnapshot snapshot;
        REQUIRE(processor.voiceSnapshot (voice, snapshot));
        if (snapshot.active && snapshot.note == note)
            return snapshot.values.slide;
    }
    FAIL("The expected note did not start.");
    return 0.0F;
}

DecodedAudio rampSample (double sampleRate = 24000.0)
{
    DecodedAudio audio;
    audio.sampleRate = sampleRate;
    audio.channels.resize (2);
    for (int index = 0; index < 32; ++index)
    {
        const auto value = static_cast<float> (index) / 32.0F;
        audio.channels[0].push_back (value);
        audio.channels[1].push_back (value * 0.5F);
    }
    return audio;
}

DecodedWavetable twoCycleTable()
{
    DecodedWavetable table;
    table.cycleLength = 4;
    table.samples = {0.0F, 1.0F, 0.0F, -1.0F, 1.0F, 0.0F, -1.0F, 0.0F};
    return table;
}
} // namespace

TEST_CASE("adapter captures CC119 per channel across native chunks")
{
    using namespace solstice::synth;
    RuntimePreset runtime;
    auto& source = runtime.sources[0];
    source.enabled = true;
    source.config.source = SourceType::Sine;
    source.config.level = 1.0F;
    source.config.envelopeLevel = 1.0F;
    source.sends[4] = 1.0F;
    runtime.outputGains[2] = 1.0F;

    const auto render = [&] (const auto add, const bool enabled = false) {
        auto processor = std::make_unique<PresetProcessor> (runtime, 48000.0);
        auto adapter = std::make_unique<PresetProcessorAdapter> (*processor);
        juce::AudioBuffer<float> output (2, 8192);
        juce::MidiBuffer midi;
        add (midi);
        countAllocations = true;
        allocationCount = 0;
        PerformanceSnapshot performance;
        performance.tuning = makeTuningSettings (
            enabled ? TuningMode::QuarterToneKeys : TuningMode::Standard, 0, 1);
        performance.hasTuning = true;
        adapter->processBlock (output, midi, performance);
        countAllocations = false;
        CHECK(allocationCount == 0);
        std::vector<float> samples (8192);
        std::copy (
            output.getReadPointer (0),
            output.getReadPointer (0) + 8192,
            samples.begin());
        return samples;
    };
    const auto noteFrequency = [&] (
        const int channel, const int controllerValue, const int start = 0,
        const bool enabled = true)
    {
        const auto samples = render ([&] (auto& midi) {
            midi.addEvent (
                juce::MidiMessage::controllerEvent (channel, 119, controllerValue),
                start);
            midi.addEvent (
                juce::MidiMessage::noteOn (channel, 69, 1.0F),
                start);
        }, enabled);
        return frequency (
            samples.data() + start, samples.size() - start, 48000.0);
    };

    const auto plain = render ([] (auto& midi) {
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
    });
    const auto ignored = render ([] (auto& midi) {
        midi.addEvent (
            juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
    });
    CHECK(ignored == plain);

    CHECK(noteFrequency (2, 63) == doctest::Approx (440.0).epsilon (0.0002));
    CHECK(noteFrequency (2, 64) == doctest::Approx (452.892984).epsilon (0.0002));
    CHECK(noteFrequency (2, 127, 500)
          == doctest::Approx (452.892984).epsilon (0.0002));

    const auto independent = render ([] (auto& midi) {
        midi.addEvent (
            juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        midi.addEvent (juce::MidiMessage::noteOn (3, 69, 1.0F), 0);
    }, true);
    CHECK(frequency (independent, 48000.0)
          == doctest::Approx (440.0).epsilon (0.0002));

    const auto zeroVelocity = render ([] (auto& midi) {
        midi.addEvent (
            juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 0.0F), 0);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 512);
    }, true);
    CHECK(frequency (
              zeroVelocity.data() + 512, zeroVelocity.size() - 512, 48000.0)
          == doctest::Approx (452.892984).epsilon (0.0002));

    const auto reset = render ([] (auto& midi) {
        midi.addEvent (
            juce::MidiMessage::controllerEvent (2, 119, 127), 0);
        midi.addEvent (juce::MidiMessage (0xFF), 500);
        midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 512);
    }, true);
    CHECK(frequency (reset.data() + 512, reset.size() - 512, 48000.0)
          == doctest::Approx (440.0).epsilon (0.0002));

    for (const auto clearAll : {
             juce::MidiMessage::allNotesOff (2),
             juce::MidiMessage::allSoundOff (2)})
    {
        CAPTURE(clearAll.getRawData()[1]);
        const auto cleared = render ([clearAll] (auto& midi) {
            midi.addEvent (
                juce::MidiMessage::controllerEvent (2, 119, 127), 0);
            midi.addEvent (clearAll, 500);
            midi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 512);
        }, true);
        CHECK(frequency (
                  cleared.data() + 512, cleared.size() - 512, 48000.0)
              == doctest::Approx (440.0).epsilon (0.0002));
    }

    auto processor = std::make_unique<PresetProcessor> (runtime, 48000.0);
    auto adapter = std::make_unique<PresetProcessorAdapter> (*processor);
    juce::AudioBuffer<float> held (2, 8192), changed (2, 8192), fresh (2, 8192);
    juce::MidiBuffer onMidi, noMidi, freshMidi;
    onMidi.addEvent (juce::MidiMessage::controllerEvent (2, 119, 127), 0);
    onMidi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
    PerformanceSnapshot on;
    on.tuning = makeTuningSettings (TuningMode::QuarterToneKeys, 0, 1);
    on.hasTuning = true;
    PerformanceSnapshot off = on;
    off.tuning = makeTuningSettings (TuningMode::Standard, 0, 2);
    adapter->processBlock (held, onMidi, on);
    adapter->processBlock (changed, noMidi, off);
    freshMidi.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
    auto onAgain = on;
    onAgain.tuning.modeRevision = 3;
    adapter->processBlock (fresh, freshMidi, onAgain);
    CHECK(frequency (changed.getReadPointer (0), 8192, 48000.0)
          == doctest::Approx (452.892984).epsilon (0.0002));
    CHECK(frequency (fresh.getReadPointer (0), 8192, 48000.0)
          == doctest::Approx (440.0).epsilon (0.0002));
}

TEST_CASE("adapter resolves C and transposed Rast at each positive strike")
{
    using namespace solstice::synth;
    RuntimePreset runtime;
    auto& source = runtime.sources[0];
    source.enabled = true;
    source.config.source = SourceType::Sine;
    source.config.level = 1.0F;
    source.config.envelopeLevel = 1.0F;
    source.sends[4] = 1.0F;
    runtime.outputGains[2] = 1.0F;
    auto processor = std::make_unique<PresetProcessor> (runtime, 48000.0);
    auto adapter = std::make_unique<PresetProcessorAdapter> (*processor);

    const auto cRast = makeTuningSettings (TuningMode::Maqam, 0, 1);
    const auto dRast = makeTuningSettings (TuningMode::Maqam, 2, 1);
    const auto render = [&] (
        juce::MidiBuffer midi, const TuningSettings& tuning,
        const AdditionalMidiEvent* local = nullptr,
        std::size_t localCount = 0)
    {
        juce::AudioBuffer<float> output (2, 8192);
        PerformanceSnapshot performance;
        performance.tuning = tuning;
        performance.hasTuning = true;
        adapter->processBlock (output, midi, performance, {}, local, localCount);
        return frequency (
            output.getReadPointer (0), output.getNumSamples(), 48000.0);
    };

    juce::MidiBuffer external;
    external.addEvent (juce::MidiMessage::controllerEvent (2, 119, 127), 0);
    external.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(render (external, cRast)
          == doctest::Approx (320.2437).epsilon (0.0002));
    adapter->reset();

    AdditionalMidiEvent local;
    local.bytes = {0x91, 64, 127};
    local.size = 3;
    local.quarterToneOffset = true;
    CHECK(render ({}, cRast, &local, 1)
          == doctest::Approx (320.2437).epsilon (0.0002));
    adapter->reset();

    juce::MidiBuffer ignoredSelection;
    ignoredSelection.addEvent (
        juce::MidiMessage::controllerEvent (2, 119, 127), 0);
    (void) render (ignoredSelection, cRast);
    const auto quarterTones = makeTuningSettings (
        TuningMode::QuarterToneKeys, 0, 2);
    juce::MidiBuffer quarterStrike;
    quarterStrike.addEvent (juce::MidiMessage::noteOn (2, 69, 1.0F), 0);
    CHECK(render (quarterStrike, quarterTones)
          == doctest::Approx (440.0).epsilon (0.0002));
    adapter->reset();

    for (const auto [note, expected] : std::array {
             std::pair {60, 261.6256}, std::pair {61, 277.1826}})
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (2, note, 1.0F), 0);
        CHECK(render (midi, cRast)
              == doctest::Approx (expected).epsilon (0.0002));
        adapter->reset();
    }

    juce::MidiBuffer strike;
    strike.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(render (strike, cRast)
          == doctest::Approx (320.2437).epsilon (0.0002));
    CHECK(render ({}, dRast)
          == doctest::Approx (320.2437).epsilon (0.0002));
    strike = {};
    strike.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(render (strike, dRast)
          == doctest::Approx (329.6276).epsilon (0.0002));
    adapter->reset();

    juce::MidiBuffer zeroVelocity;
    zeroVelocity.addEvent (juce::MidiMessage::noteOn (2, 64, 0.0F), 0);
    juce::AudioBuffer<float> silent (2, 512);
    PerformanceSnapshot performance;
    performance.tuning = cRast;
    performance.hasTuning = true;
    adapter->processBlock (silent, zeroVelocity, performance);
    CHECK(silent.getMagnitude (0, 512) == 0.0F);
}

TEST_CASE("quarter-tone strike adds 50 cents only with pitch keytracking")
{
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    auto ordinary = MidiEvent {};
    ordinary.type = MidiEvent::Type::NoteOn;
    ordinary.note = 69;
    ordinary.velocity = 127;
    const auto nominal = render (config, {ordinary}, 48000);
    auto raised = ordinary;
    raised.tuningCents = 50;
    const auto offset = render (config, {raised}, 48000);

    CHECK(frequency (nominal.left, 48000.0) == doctest::Approx (440.0).epsilon (0.0002));
    CHECK(frequency (offset.left, 48000.0)
          == doctest::Approx (452.892984).epsilon (0.0002));
    CHECK(nominal.left != offset.left);

    auto explicitOrdinary = ordinary;
    explicitOrdinary.tuningCents = 0;
    CHECK(render (config, {explicitOrdinary}, 48000).left == nominal.left);

    config.pitchKeytracking = false;
    CHECK(render (config, {raised}, 48000).left
          == render (config, {ordinary}, 48000).left);
}

TEST_CASE("Rast settings publish one signed resolved cents table")
{
    const auto cRast = makeTuningSettings (TuningMode::Maqam, 0, 1);
    const auto dRast = makeTuningSettings (TuningMode::Maqam, 2, 1);

    REQUIRE(validTuningSettings (cRast));
    REQUIRE(validTuningSettings (dRast));
    CHECK(cRast.cents[4] == -50);
    CHECK(cRast.cents[11] == -50);
    CHECK(cRast.cents[0] == 0);
    CHECK(dRast.cents[6] == -50);
    CHECK(dRast.cents[1] == -50);
    CHECK(dRast.cents[4] == 0);

    TuningSettingsBuffer buffer;
    REQUIRE(buffer.publish (cRast));
    auto invalid = cRast;
    invalid.cents[4] = 50;
    CHECK_FALSE(buffer.publish (invalid));
    TuningSettings read;
    REQUIRE(buffer.read (read));
    CHECK(sameTuningSettings (read, cRast));
}

TEST_CASE("signed Maqam cents survive Glide in one native voice snapshot")
{
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    const std::array<solstice::synth::ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}}};
    const std::array<solstice::synth::ModulationCurveInput, 2> bipolar {{
        {-1.0F, -1.0F, 0.0F}, {1.0F, 1.0F, 0.0F}}};
    const auto route = solstice::synth::compileModulationCurve (
        points.data(), points.size());
    const auto glide = solstice::synth::compileModulationCurve (
        bipolar.data(), bipolar.size(), -1.0F, 1.0F);
    REQUIRE(route.valid());
    REQUIRE(glide.valid());
    config.mpePitchBendRange = 2;
    config.mpe.curves.glide[0] = glide.curve;
    config.mpe.glidePitch = route.curve;
    config.mpe.glidePitchRouted = true;
    config.mpe.glidePitchWeight = 1.0F;

    auto note = MidiEvent {};
    note.note = 64;
    note.channel = 2;
    note.tuningCents = -50;
    const auto lowered = render (config, {note}, 48000);
    CHECK(frequency (lowered.left, 48000.0)
          == doctest::Approx (320.2437).epsilon (0.0002));

    MidiEvent bend;
    bend.type = MidiEvent::Type::PitchBend;
    bend.channel = 2;
    bend.value = 16383;
    bend.sampleOffset = 1;
    SourceProcessor processor;
    processor.prepare (48000.0);
    processor.configure (config);
    const std::array<MidiEvent, 2> events {{note, bend}};
    std::array<float, 8> left {}, right {};
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());

    MpeVoiceSnapshot voice;
    REQUIRE(processor.voiceSnapshot (0, voice));
    REQUIRE(voice.active);
    CHECK(voice.tuningCents == -50);
    CHECK(voice.values.glide == doctest::Approx (8191.0 / 8192.0));
}

TEST_CASE("quarter-tone offset and Glide keep separate channel voice state")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    processor.configure (config);

    MidiEvent raised;
    raised.note = 69;
    raised.channel = 2;
    raised.tuningCents = 50;
    MidiEvent ordinary;
    ordinary.note = 69;
    ordinary.channel = 3;
    MidiEvent bend;
    bend.type = MidiEvent::Type::PitchBend;
    bend.channel = 3;
    bend.value = 16383;
    bend.sampleOffset = 1;
    const std::array<MidiEvent, 3> events {{raised, ordinary, bend}};
    std::array<float, 8> left {}, right {};
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());

    bool foundRaised = false;
    bool foundOrdinary = false;
    for (std::size_t index = 0;
         index < solstice::synth::mpeVoiceCount;
         ++index)
    {
        MpeVoiceSnapshot voice;
        REQUIRE(processor.voiceSnapshot (index, voice));
        if (! voice.active)
            continue;
        if (voice.channel == 2)
        {
            foundRaised = true;
            CHECK(voice.tuningCents);
            CHECK(voice.values.glide == 0.0F);
        }
        if (voice.channel == 3)
        {
            foundOrdinary = true;
            CHECK_FALSE(voice.tuningCents);
            CHECK(voice.values.glide == 8191.0F / 8192.0F);
        }
    }
    CHECK(foundRaised);
    CHECK(foundOrdinary);
}

TEST_CASE("each source starts on a MIDI note-on")
{
    const std::array<SourceType, 3> sources {
        SourceType::Sine,
        SourceType::Saw,
        SourceType::Noise};
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127}};

    for (const auto source : sources)
    {
        SourceProcessorConfig config;
        config.source = source;
        config.level = 0.5F;
        const auto output = render (config, events, 512);
        CHECK(rms (output.left) > 0.001);
        CHECK(rms (output.right) > 0.001);
    }
}

TEST_CASE("MIDI note-off releases a note to silence")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.level = 0.4F;
    config.releaseSeconds = 0.01F;
    processor.configure (config);

    std::array<float, 1024> live {};
    const std::array<MidiEvent, 1> noteOn {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 127}};
    processor.processBlock (
        live.data(),
        live.data() + 512,
        512,
        noteOn.data(),
        noteOn.size());
    REQUIRE(rms (std::vector<float> (
                    live.begin(),
                    live.begin() + 512))
            > 0.001);

    std::array<float, 2048> tail {};
    const std::array<MidiEvent, 1> noteOff {
        MidiEvent {MidiEvent::Type::NoteOff, 0, 60, 0}};
    processor.processBlock (
        tail.data(),
        tail.data() + 1024,
        1024,
        noteOff.data(),
        noteOff.size());
    CHECK(std::all_of (
        tail.begin() + 768,
        tail.begin() + 1024,
        [] (const float sample)
        { return sample == 0.0F; }));
    CHECK(std::all_of (
        tail.begin() + 1792,
        tail.end(),
        [] (const float sample)
        { return sample == 0.0F; }));
}

TEST_CASE("source level creates a nonzero render delta")
{
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 69, 100}};
    SourceProcessorConfig low;
    low.level = 0.1F;
    SourceProcessorConfig high;
    high.level = 0.5F;

    const auto lowRender = render (low, events, 512);
    const auto highRender = render (high, events, 512);
    std::vector<float> delta (512);
    for (std::size_t index = 0; index < delta.size(); ++index)
        delta[index] =
            highRender.left[index] - lowRender.left[index];

    CHECK(rms (delta) > 0.01);
}

TEST_CASE("processor render repeats exactly")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.level = 0.3F;
    config.pan = -0.25F;
    config.attackSeconds = 0.002F;
    config.releaseSeconds = 0.015F;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOff, 700, 60, 0}};

    const auto first = render (config, events, 2048);
    const auto second = render (config, events, 2048);
    CHECK(first.left == second.left);
    CHECK(first.right == second.right);
}

TEST_CASE("Mono White Noise has triangular peaks at the reference level")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.level = 1.0F;
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto output = render (config, events, 65536);
    const auto level = rms (output.left);
    double peak = 0.0;
    double fourthMoment = 0.0;
    for (const double sample : output.left)
    {
        peak = std::max (peak, std::abs (sample));
        fourthMoment += sample * sample * sample * sample;
    }
    CHECK(level == doctest::Approx (0.992 / std::sqrt (6.0)).epsilon (0.006));
    CHECK(peak / level == doctest::Approx (std::sqrt (6.0)).epsilon (0.03));
    CHECK(fourthMoment / (output.left.size() * std::pow (level, 4)) == doctest::Approx (2.4).epsilon (0.02));
}

TEST_CASE("White Noise width separates both draws without changing their sequence")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.level = 1.0F;
    config.noiseDensity = 0.5F;
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    constexpr std::size_t frames = 65536;
    const auto mono = render (config, events, frames);
    config.noiseWidth = 1.0F;
    const auto wide = render (config, events, frames);
    config.noiseWidth = 0.5F;
    const auto half = render (config, events, frames);
    double largestError = 0.0;
    std::size_t occupiedLeft = 0, occupiedRight = 0;
    for (std::size_t i = 0; i < frames; ++i)
    {
        largestError = std::max ({largestError,
            std::abs (mono.left[i] - (wide.left[i] + wide.right[i]) / std::sqrt (2.0)),
            std::abs (half.left[i] - 0.5 * (mono.left[i] + wide.left[i])),
            std::abs (half.right[i] - 0.5 * (mono.right[i] + wide.right[i]))});
        occupiedLeft += wide.left[i] != 0.0F;
        occupiedRight += wide.right[i] != 0.0F;
    }
    CHECK(largestError < 1e-6);
    CHECK(static_cast<double> (occupiedLeft) / frames == doctest::Approx (0.0625).epsilon (0.05));
    CHECK(static_cast<double> (occupiedRight) / frames == doctest::Approx (0.0625).epsilon (0.05));
}

TEST_CASE("White Noise density changes sample occupancy instead of scaling every sample")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.level = 1.0F;
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    constexpr std::size_t frames = 65536;
    const auto full = rms (render (config, events, frames).left);
    for (const auto [density, occupancy, gain] : {std::array {0.0F, 0.0F, 0.0F}, {0.5F, 0.1211F, 0.4195F}})
    {
        CAPTURE(density);
        config.noiseDensity = density;
        const auto output = render (config, events, frames);
        const auto active = std::count_if (output.left.begin(), output.left.end(), [] (float value) { return value != 0.0F; });
        CHECK(std::abs (static_cast<double> (active) / frames - occupancy) < 0.005);
        CHECK(std::abs (rms (output.left) / full - gain) < 0.008);
    }
}

TEST_CASE("Noise notes that start together play the same stream")
{
    using solstice::synth::NoiseType;
    for (const auto type : {NoiseType::White, NoiseType::Pink, NoiseType::Crackle})
    {
        CAPTURE(static_cast<int> (type));
        SourceProcessorConfig config;
        config.source = SourceType::Noise;
        config.noiseType = type;
        config.noiseWidth = 1.0F;
        config.level = 0.25F;
        config.noiseSeedSalt = 0x9E3779B9U;
        const auto single = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 96}}, 8192);
        const auto chord = render (config, {
            {MidiEvent::Type::NoteOn, 0, 60, 96},
            {MidiEvent::Type::NoteOn, 0, 64, 96},
            {MidiEvent::Type::NoteOn, 0, 67, 96}}, 8192);
        REQUIRE(rms (single.left) > 0.0);
        for (std::size_t i = 0; i < single.left.size(); ++i)
        {
            REQUIRE(chord.left[i] == doctest::Approx (3.0F * single.left[i]).epsilon (1e-5));
            REQUIRE(chord.right[i] == doctest::Approx (3.0F * single.right[i]).epsilon (1e-5));
        }
    }
}

TEST_CASE("Pink Noise segments end at events and every 109 frames after the note-on")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.noiseType = solstice::synth::NoiseType::Pink;
    config.noiseWidth = 1.0F;
    const MidiEvent on {MidiEvent::Type::NoteOn, 0, 60, 127};
    const auto whole = render (config, {on}, 1090);
    const auto same = [] (const std::vector<float>& a, const std::vector<float>& b, std::size_t end)
    {
        for (std::size_t i = 0; i < end; ++i)
            if (std::abs (a[i] - b[i]) > 1e-6F)
                return false;
        return true;
    };
    // The host block size does not change the segments.
    const auto blocks = renderInBlocks (config, {on}, 1090, 500);
    CHECK(same (blocks.left, whole.left, 1090));
    CHECK(same (blocks.right, whole.right, 1090));
    // A note-off for a note that does not play only starts a segment.
    // At frame 218 a segment starts anyway. At frame 300 the event starts a new one.
    const auto onGrid = render (config, {on, {MidiEvent::Type::NoteOff, 218, 100, 0}}, 1090);
    CHECK(same (onGrid.left, whole.left, 1090));
    CHECK(same (onGrid.right, whole.right, 1090));
    const auto offGrid = render (config, {on, {MidiEvent::Type::NoteOff, 300, 100, 0}}, 1090);
    CHECK(same (offGrid.left, whole.left, 300));
    CHECK(same (offGrid.right, whole.right, 300));
    CHECK(std::abs (offGrid.left[300] - whole.left[300]) > 1e-4F);
}
TEST_CASE("Pink Noise keeps low octave energy without overwhelming White Noise")
{
    using solstice::synth::NoiseType;
    // The Equator2 low band ratio over four 65,536-frame segments is 0.567, 0.553, 0.558, and 0.541.
    // One segment varies too much for these limits, so measure all four.
    constexpr std::size_t frames = 4 * 65536;
    constexpr std::size_t window = 256;
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    const auto white = render (config, events, frames);
    config.noiseType = NoiseType::Pink;
    const auto pink = render (config, events, frames);
    const auto gainRatio = rms (pink.left) / rms (white.left);
    CHECK(gainRatio > 0.15);
    CHECK(gainRatio < 0.25);

    std::vector<float> lowBand (frames / window);
    for (std::size_t i = 0; i < frames; ++i)
        lowBand[i / window] += pink.left[i] / window;
    const auto lowRatio = rms (lowBand) / rms (pink.left);
    CHECK(lowRatio > 0.55);
    CHECK(lowRatio < 0.63);
    CHECK(pink.left == pink.right);
    CHECK(pink.left == render (config, events, frames).left);
}

TEST_CASE("Pink Noise shares more bass than treble between the stereo channels")
{
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.noiseType = solstice::synth::NoiseType::Pink;
    config.noiseWidth = 1.0F;
    const auto output = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 65536);
    double bassMid = 0.0, bassSide = 0.0, trebleMid = 0.0, trebleSide = 0.0;
    for (std::size_t start = 0; start < output.left.size(); start += 512)
    {
        double mid = 0.0, side = 0.0;
        for (auto i = start; i < start + 512; ++i)
        {
            mid += output.left[i] + output.right[i];
            side += output.left[i] - output.right[i];
            if (i == start)
                continue;
            const auto left = output.left[i] - output.left[i - 1];
            const auto right = output.right[i] - output.right[i - 1];
            trebleMid += (left + right) * (left + right);
            trebleSide += (left - right) * (left - right);
        }
        bassMid += mid * mid;
        bassSide += side * side;
    }
    CHECK(bassSide / bassMid < 0.3);
    CHECK(trebleSide / trebleMid == doctest::Approx (1.0).epsilon (0.1));
}

TEST_CASE("Pink Noise density gates the filtered channels before mono summing")
{
    constexpr std::size_t frames = 65536;
    constexpr auto threshold = 0.2976 / 2.0 * 0.7014671;
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.noiseType = solstice::synth::NoiseType::Pink;
    config.noiseWidth = 1.0F;
    config.level = 1.0F;
    const auto full = render (config, events, frames);
    config.noiseDensity = 0.5F;
    const auto sparse = render (config, events, frames);
    config.noiseWidth = 0.0F;
    const auto mono = render (config, events, frames);
    std::size_t nonzero = 0;
    double largestError = 0.0;
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        const auto gate = [threshold] (float sample) { return std::abs (sample) > threshold ? sample : 0.0F; };
        largestError = std::max ({largestError,
            static_cast<double> (std::abs (sparse.left[frame] - gate (full.left[frame]))),
            static_cast<double> (std::abs (sparse.right[frame] - gate (full.right[frame]))),
            std::abs (mono.left[frame] - (sparse.left[frame] + sparse.right[frame]) / std::sqrt (2.0))});
        nonzero += sparse.left[frame] != 0.0F;
    }
    CHECK(largestError < 1e-6);
    CHECK(static_cast<double> (nonzero) / frames == doctest::Approx (0.134).epsilon (0.25));
}

TEST_CASE("Noise Width spreads both channels around the same center")
{
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    const auto mono = render (config, events, 16384);
    config.noiseWidth = 0.5F;
    const auto half = render (config, events, 16384);
    config.noiseWidth = 1.0F;
    const auto stereo = render (config, events, 16384);

    CHECK(mono.left == mono.right);
    CHECK(stereo.left != stereo.right);
    CHECK(rms (half.left) == doctest::Approx (rms (half.right)).epsilon (0.02));
    CHECK(rms (mono.left) == doctest::Approx (rms (stereo.left)).epsilon (0.02));
}

TEST_CASE("Crackle density changes the number of short clicks")
{
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    SourceProcessorConfig config;
    config.source = SourceType::Noise;
    config.noiseType = solstice::synth::NoiseType::Crackle;
    config.noiseWidth = 1.0F;
    config.noiseDensity = 0.0F;
    const auto sparse = render (config, events, 16384);
    config.noiseDensity = 1.0F;
    const auto dense = render (config, events, 16384);
    const auto clicks = [] (const auto& audio)
    {
        return std::count_if (audio.left.begin(), audio.left.end(), [] (float value)
        {
            return value != 0.0F;
        });
    };
    CHECK(clicks (sparse) > 0);
    CHECK(clicks (dense) > 10 * clicks (sparse));
    CHECK(clicks (dense) < 1000);
}

TEST_CASE("pan keeps a hard-left source out of the right channel")
{
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.level = 0.4F;
    config.pan = -1.0F;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto output = render (config, events, 512);

    CHECK(rms (output.left) > 0.01);
    // The reference pan polynomial leaves about -136 dB at a hard pan.
    CHECK(rms (output.right) < 0.000001 * rms (output.left));
}

TEST_CASE("source pan follows the measured center and half-pan gains")
{
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    SourceProcessorConfig config;
    config.pan = -1.0F;
    const auto hardLeft = rms (render (config, events, 512).left);
    REQUIRE(hardLeft > 0.0);

    config.pan = 0.0F;
    const auto center = render (config, events, 512);
    CHECK(rms (center.left) / hardLeft == doctest::Approx (0.701468).epsilon (0.00001));
    CHECK(center.left == center.right);

    config.pan = -0.5F;
    const auto left = render (config, events, 512);
    CHECK(rms (left.left) / hardLeft == doctest::Approx (0.922334).epsilon (0.00001));
    CHECK(rms (left.right) / hardLeft == doctest::Approx (0.373802).epsilon (0.00001));
    config.pan = 0.5F;
    const auto right = render (config, events, 512);
    CHECK(left.left == right.right);
    CHECK(left.right == right.left);
}

TEST_CASE("phase wraps at 8 kHz for note 127")
{
    SourceProcessor processor;
    processor.prepare (8000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.level = 0.5F;
    processor.configure (config);

    std::array<float, 1024> left {};
    std::array<float, 1024> right {};
    const std::array<MidiEvent, 1> events {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 127, 127}};
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        events.data(),
        events.size());

    CHECK(std::all_of (
        left.begin(),
        left.end(),
        [] (const float sample)
        {
            return std::isfinite (sample)
                   && std::abs (sample) <= 0.5F;
        }));
    CHECK(rms (std::vector<float> (left.begin(), left.end()))
          > 0.01);
}

TEST_CASE("a 60 second release ends at its 192 kHz sample count")
{
    constexpr std::size_t sampleRate = 192000;
    constexpr std::size_t releaseSamples = 60 * sampleRate;
    constexpr std::size_t blockSize = 4096;
    SourceProcessor processor;
    processor.prepare (static_cast<double> (sampleRate));
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 0.5F;
    config.releaseSeconds = 60.0F;
    processor.configure (config);

    std::array<float, blockSize> left {};
    std::array<float, blockSize> right {};
    const std::array<MidiEvent, 1> noteOn {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 68, 127}};
    processor.processBlock (
        left.data(),
        right.data(),
        1,
        noteOn.data(),
        noteOn.size());

    const std::array<MidiEvent, 1> noteOff {
        MidiEvent {MidiEvent::Type::NoteOff, 0, 68, 0}};
    std::size_t processed = 0;
    float lastLeft = 0.0F;
    float lastRight = 0.0F;
    while (processed < releaseSamples)
    {
        const auto count =
            std::min (blockSize, releaseSamples - processed);
        processor.processBlock (
            left.data(),
            right.data(),
            count,
            processed == 0 ? noteOff.data() : nullptr,
            processed == 0 ? noteOff.size() : 0);
        processed += count;
        lastLeft = left[count - 1];
        lastRight = right[count - 1];
    }

    CHECK(lastLeft != 0.0F);
    CHECK(lastRight != 0.0F);
    processor.processBlock (
        left.data(),
        right.data(),
        16,
        nullptr,
        0);
    CHECK(std::all_of (
        left.begin(),
        left.begin() + 16,
        [] (const float sample)
        { return sample == 0.0F; }));
    CHECK(std::all_of (
        right.begin(),
        right.begin() + 16,
        [] (const float sample)
        { return sample == 0.0F; }));
}

TEST_CASE("prepare changes the phase step of active voices")
{
    SourceProcessor processor;
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 0.5F;
    processor.configure (config);
    processor.prepare (48000.0);

    std::array<float, 512> left {};
    std::array<float, 512> right {};
    const std::array<MidiEvent, 1> noteOn {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 69, 127}};
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        noteOn.data(),
        noteOn.size());

    processor.prepare (96000.0);
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        nullptr,
        0);
    const auto crossings = positiveCrossings (
        left.data(),
        left.size());

    CHECK(crossings >= 2);
    CHECK(crossings <= 3);
}

TEST_CASE("negative MIDI velocity cannot release a voice")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.level = 0.5F;
    config.releaseSeconds = 0.0F;
    processor.configure (config);

    std::array<float, 512> left {};
    std::array<float, 512> right {};
    const std::array<MidiEvent, 1> noteOn {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 127}};
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        noteOn.data(),
        noteOn.size());

    const std::array<MidiEvent, 2> invalid {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, -1},
        MidiEvent {MidiEvent::Type::NoteOff, 0, 60, -2}};
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        invalid.data(),
        invalid.size());
    CHECK(rms (std::vector<float> (left.begin(), left.end()))
          > 0.01);

    const std::array<MidiEvent, 1> zeroVelocity {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 0}};
    processor.processBlock (
        left.data(),
        right.data(),
        left.size(),
        zeroVelocity.data(),
        zeroVelocity.size());
    CHECK(std::all_of (
        left.begin(),
        left.end(),
        [] (const float sample)
        { return sample == 0.0F; }));
}

TEST_CASE("MPE events update independent note and channel voice values")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.releaseSeconds = 1.0F;
    processor.configure (config);

    std::array<float, 16> left {}, right {};
    const std::array<MidiEvent, 5> starts {{
        {MidiEvent::Type::NoteOn, 0, 60, 64, 2},
        {MidiEvent::Type::NoteOn, 1, 62, 100, 3},
        {MidiEvent::Type::ChannelPressure, 2, 60, 100, 2, 0, 96},
        {MidiEvent::Type::ControlChange, 3, 60, 100, 2, 74, 32},
        {MidiEvent::Type::PitchBend, 4, 60, 100, 3, 0, 12288},
    }};
    processor.processBlock (
        left.data(), right.data(), left.size(), starts.data(), starts.size());

    MpeVoiceSnapshot first, second;
    REQUIRE(processor.voiceSnapshot (0, first));
    REQUIRE(processor.voiceSnapshot (1, second));
    CHECK(first.active);
    CHECK(first.channel == 2);
    CHECK(first.note == 60);
    CHECK(first.values.strike == doctest::Approx (64.0 / 127.0));
    CHECK(first.values.press == doctest::Approx (96.0 / 127.0));
    CHECK(first.values.slide == doctest::Approx (-0.5));
    CHECK(first.values.glide == 0.0F);
    CHECK(second.active);
    CHECK(second.channel == 3);
    CHECK(second.note == 62);
    CHECK(second.values.strike == doctest::Approx (100.0 / 127.0));
    CHECK(second.values.glide == doctest::Approx (0.5));

    const std::array<MidiEvent, 1> release {{
        MidiEvent::Type::NoteOff, 0, 60, 48, 2
    }};
    processor.processBlock (
        left.data(), right.data(), left.size(), release.data(), release.size());
    REQUIRE(processor.voiceSnapshot (0, first));
    CHECK(first.active);
    CHECK(first.values.lift == doctest::Approx (48.0 / 127.0));
    REQUIRE(processor.voiceSnapshot (1, second));
    CHECK(second.active);
    CHECK(second.values.lift == 0.0F);

    const std::array<MidiEvent, 1> reset {{
        MidiEvent::Type::Reset, 0
    }};
    processor.processBlock (
        left.data(), right.data(), left.size(), reset.data(), reset.size());
    for (std::size_t voice = 0; voice < solstice::synth::mpeVoiceCount; ++voice)
    {
        REQUIRE(processor.voiceSnapshot (voice, first));
        CHECK_FALSE(first.active);
    }
}

TEST_CASE("relative Slide uses the note strike as its fixed origin")
{
    const auto control = [] (const std::int8_t value)
    {
        return MidiEvent {
            MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, value};
    };

    CHECK(sourceSlide ({
        control (32),
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1},
        {MidiEvent::Type::ControlChange, 2, 0, 0, 1, 74, 48}
    }) == doctest::Approx (2048.0F / 12287.0F));
    CHECK(sourceSlide ({
        control (96),
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1},
        {MidiEvent::Type::ControlChange, 2, 0, 0, 1, 74, 64}
    }) == doctest::Approx (-4160.0F / 12352.0F));
    CHECK(sourceSlide ({
        control (127),
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1}
    }) == doctest::Approx (1.0F));
    CHECK(sourceSlide ({
        {MidiEvent::Type::NoteOn, 0, 60, 100, 1},
        {MidiEvent::Type::ControlChange, 1, 0, 0, 1, 74, 32}
    }) == doctest::Approx (-0.5F));
}

TEST_CASE("relative Slide resets and accepts same-frame origin changes")
{
    const MidiEvent noteOn {MidiEvent::Type::NoteOn, 0, 62, 100, 1};
    const MidiEvent strikeSlide {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 32};
    const MidiEvent move {MidiEvent::Type::ControlChange, 1, 0, 0, 1, 74, 48};
    CHECK(sourceSlide ({noteOn, strikeSlide, move}, 62)
          == doctest::Approx (2048.0F / 12287.0F));
    CHECK(sourceSlide ({strikeSlide, noteOn, move}, 62)
          == doctest::Approx (2048.0F / 12287.0F));
    CHECK(sourceSlide ({
        {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 32},
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1},
        {MidiEvent::Type::NoteOff, 2, 60, 0, 1},
        {MidiEvent::Type::NoteOn, 3, 62, 100, 1},
        {MidiEvent::Type::ControlChange, 4, 0, 0, 1, 74, 80}
    }, 62) == doctest::Approx (2080.0F / 8191.0F));
}

TEST_CASE("absolute Slide starts at the channel value before note-on")
{
    CHECK(sourceSlide ({
        {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 32},
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1}
    }, 60, false) == doctest::Approx (32.0F / 127.0F));
}

TEST_CASE("proven MPE routes change Glide pitch and Strike output")
{
    const std::array<solstice::synth::ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F},
        {1.0F, 1.0F, 0.0F}
    }};
    const std::array<solstice::synth::ModulationCurveInput, 2> bipolar {{
        {-1.0F, -1.0F, 0.0F},
        {1.0F, 1.0F, 0.0F}
    }};
    const auto route = solstice::synth::compileModulationCurve (
        points.data(), points.size());
    const auto glide = solstice::synth::compileModulationCurve (
        bipolar.data(), bipolar.size(), -1.0F, 1.0F);
    REQUIRE(route.valid());
    REQUIRE(glide.valid());

    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    config.mpePitchBendRange = 12.0F;
    config.mpe.curves.glide[0] = glide.curve;
    config.mpe.glidePitch = route.curve;
    config.mpe.glidePitchWeight = 1.0F;
    config.mpe.glidePitchRouted = true;

    constexpr std::array pitchEvents {
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 127, 1},
        MidiEvent {MidiEvent::Type::PitchBend, 512, 60, 127, 1, 0, 16383}
    };
    const auto pitchRender = render (config, std::vector<MidiEvent> (
        pitchEvents.begin(), pitchEvents.end()), 1024);
    CHECK(positiveCrossings (pitchRender.left.data() + 512, 512)
        > positiveCrossings (pitchRender.left.data(), 512));

    config.envelopeLevel = 0.0F;
    config.mpe.curves.strike[0] = route.curve;
    config.mpe.strikeAmpEnvelope = route.curve;
    config.mpe.strikeAmpEnvelopeWeight = 1.0F;
    config.mpe.strikeAmpEnvelopeRouted = true;
    const auto soft = render (
        config, {{MidiEvent::Type::NoteOn, 0, 60, 64}}, 256);
    const auto hard = render (
        config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 256);
    REQUIRE(std::abs (hard.left[127]) > 0.001F);
    constexpr float velocityRatio = 0.500031F;
    CHECK(soft.left[127]
        == doctest::Approx (hard.left[127] * velocityRatio).epsilon (0.00001));
}

TEST_CASE("continuous MPE events do not change a releasing voice")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Saw;
    config.releaseSeconds = 1.0F;
    processor.configure (config);

    std::array<float, 8> left {}, right {};
    const std::array<MidiEvent, 1> oldNote {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 64, 2}
    }};
    processor.processBlock (
        left.data(), right.data(), left.size(), oldNote.data(), oldNote.size());
    const std::array<MidiEvent, 4> replaceAndMove {{
        MidiEvent {MidiEvent::Type::NoteOff, 0, 60, 48, 2},
        MidiEvent {MidiEvent::Type::NoteOn, 1, 62, 96, 2},
        MidiEvent {MidiEvent::Type::PitchBend, 2, 60, 127, 2, 0, 12288},
        MidiEvent {MidiEvent::Type::ChannelPressure, 3, 60, 127, 2, 0, 96},
    }};
    processor.processBlock (
        left.data(), right.data(), left.size(),
        replaceAndMove.data(), replaceAndMove.size());

    MpeVoiceSnapshot voice;
    REQUIRE(processor.voiceSnapshot (0, voice));
    CHECK(voice.note == 60);
    CHECK(voice.values.glide == 0.0F);
    CHECK(voice.values.press == 0.0F);
    REQUIRE(processor.voiceSnapshot (1, voice));
    CHECK(voice.note == 62);
    CHECK(voice.values.glide == doctest::Approx (0.5));
    CHECK(voice.values.press == doctest::Approx (96.0 / 127.0));
}

TEST_CASE("the source keeps 16 simultaneous notes before voice stealing")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    processor.configure (config);

    std::array<float, 32> left {}, right {};
    std::array<MidiEvent, 16> notes {};
    for (std::size_t index = 0; index < notes.size(); ++index)
        notes[index] = MidiEvent {
            MidiEvent::Type::NoteOn, index, 60 + static_cast<int> (index), 100,
            static_cast<int> (index % 16) + 1};
    processor.processBlock (
        left.data(), right.data(), left.size(), notes.data(), notes.size());

    for (std::size_t index = 0; index < notes.size(); ++index)
    {
        MpeVoiceSnapshot voice;
        REQUIRE(processor.voiceSnapshot (index, voice));
        CHECK(voice.active);
    }
}

TEST_CASE("decoded wavetable interpolates adjacent cycles and wraps phase")
{
    constexpr float centerGain = 0.7014671F;
    const auto table = twoCycleTable();
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    const auto firstCycle = render (config, on, 9, 3520.0);
    config.wavetablePosition = 0.25F;
    const auto blended = render (config, on, 9, 3520.0);

    CHECK(blended.left[0] == doctest::Approx (0.25 * centerGain * 0.4960048));
    CHECK(blended.left[1] == doctest::Approx (0.5 * centerGain * 0.4960048));
    CHECK(blended.left[2] == doctest::Approx (0.75 * centerGain * 0.4960048));
    CHECK(blended.left[7] == doctest::Approx (-0.25 * centerGain * 0.4960048));
    CHECK(blended.left[8] == blended.left[0]);
    CHECK(blended.left != firstCycle.left);
    CHECK(blended.left == render (config, on, 9, 3520.0).left);

    config.wavetable = nullptr;
    CHECK(rms (render (config, on, 9, 3520.0).left) == 0.0);
}

TEST_CASE("wavetable pitch fades high harmonics without shifting phase")
{
    constexpr auto tau = 6.283185307179586;
    constexpr auto period = 128.0;
    constexpr auto sampleRate = 440.0 * period;
    constexpr auto frames = 512;
    DecodedWavetable table;
    table.cycleLength = 2048;
    table.samples.resize (table.cycleLength);
    for (std::size_t i = 0; i < table.samples.size(); ++i)
    {
        const auto phase = tau * static_cast<double> (i) / table.cycleLength;
        table.samples[i] = static_cast<float> (
            0.25 * (std::cos (phase) + std::sin (10.0 * phase) + std::sin (16.0 * phase)));
    }

    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.pan = -1.0F;
    const auto low = render (config, {{MidiEvent::Type::NoteOn, 0, 69, 127}}, frames, sampleRate);
    const auto high = render (config, {{MidiEvent::Type::NoteOn, 0, 93, 127}}, frames, sampleRate);
    auto lowError = 0.0;
    auto highError = 0.0;
    constexpr auto amplitude = 0.25 * 0.4960048;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const auto phase = tau * static_cast<double> (i) / period;
        const auto lowExpected = amplitude * (std::cos (phase) + std::sin (10.0 * phase) + std::sin (16.0 * phase));
        const auto highExpected = amplitude * (std::cos (4.0 * phase) + 0.91036 * std::sin (40.0 * phase));
        lowError = std::max (lowError, std::abs (low.left[i] - lowExpected));
        highError = std::max (highError, std::abs (high.left[i] - highExpected));
    }
    CHECK(lowError < 0.00011);
    CHECK(highError < 0.00012);
}

TEST_CASE("held wavetable notes follow the measured oscillator phase")
{
    constexpr auto tau = 6.283185307179586;
    constexpr std::size_t frame = 23552;
    DecodedWavetable table;
    table.cycleLength = 2048;
    table.samples.resize (table.cycleLength);
    for (std::size_t i = 0; i < table.samples.size(); ++i)
        table.samples[i] = static_cast<float> (std::sin (tau * i / table.cycleLength));

    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.pan = -1.0F;
    for (const auto [note, expected] : {std::pair {62, 0.26943323F}, std::pair {74, 0.45309003F}})
    {
        CAPTURE(note);
        const auto audio = render (config, {{MidiEvent::Type::NoteOn, 0, note, 127}}, frame + 1, 48000.0);
        CHECK(std::abs (audio.left[frame] - expected) < 0.00002);
    }
}

TEST_CASE("single wavetable oscillator matches held RMS at two levels and pitches")
{
    constexpr auto tau = 6.283185307179586;
    constexpr double unitSineRms = 0.35072836;
    DecodedWavetable table;
    table.cycleLength = 2048;
    table.samples.resize (table.cycleLength);
    for (std::size_t i = 0; i < table.samples.size(); ++i)
        table.samples[i] = static_cast<float> (std::sin (tau * i / table.cycleLength));

    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.pan = -1.0F;
    for (const auto [note, sustain] : {std::pair {69, 0.25F}, std::pair {93, 0.95F}})
    {
        CAPTURE(note);
        CAPTURE(sustain);
        config.sustainLevel = sustain;
        const auto audio = render (config, {{MidiEvent::Type::NoteOn, 0, note, 127}}, 512, 440.0 * 128.0);
        CHECK(rms (audio.left) == doctest::Approx (unitSineRms * sustain).epsilon (0.00002));
    }
}

TEST_CASE("the low wavetable bands drop their first excluded harmonic")
{
    constexpr auto tau = 6.283185307179586;
    constexpr std::size_t period = 768;
    DecodedWavetable table;
    table.cycleLength = 2048;
    table.samples.resize (table.cycleLength);
    for (std::size_t i = 0; i < table.samples.size(); ++i)
    {
        const auto phase = tau * static_cast<double> (i) / table.cycleLength;
        table.samples[i] = static_cast<float> (0.5 * (std::sin (343.0 * phase) + std::sin (344.0 * phase)));
    }

    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.pan = -1.0F;
    const auto audio = render (config, {{MidiEvent::Type::NoteOn, 0, 33, 127}}, period, 42240.0);
    double retained = 0.0, removed = 0.0;
    for (std::size_t i = 0; i < period; ++i)
    {
        const auto phase = tau * static_cast<double> (i) / period;
        retained += audio.left[i] * std::sin (343.0 * phase);
        removed += audio.left[i] * std::sin (344.0 * phase);
    }
    CHECK(2.0 * retained / period > 0.1);
    CHECK(std::abs (2.0 * removed / period) < 0.001);
}

TEST_CASE("sampler selects a note and velocity region and resamples at the requested pitch")
{
    const auto ramp = rampSample();
    auto soft = rampSample();
    soft.channels = {{0.75F, 0.75F, 0.75F, 0.75F}};

    std::array<SampleRegion, 2> regions {{ {&soft}, {&ramp} }};
    regions[0].lowNote = regions[1].lowNote = 60;
    regions[0].highNote = regions[1].highNote = 72;
    regions[0].highVelocity = 63;
    regions[1].lowVelocity = 64;
    regions[1].startFrame = 1;
    regions[1].endFrame = 6;
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = regions.data();
    config.sampleRegionCount = regions.size();
    config.sampleStartOffset = 0.25F;
    config.level = 1.0F;

    constexpr float centerGain = 0.7071067811865475F;
    const auto atRoot = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 10);
    CHECK(atRoot.left[0] == doctest::Approx (2.0 / 32.0 * centerGain * 0.992));
    CHECK(atRoot.left[1] == doctest::Approx (2.5 / 32.0 * centerGain * 0.992));
    CHECK(atRoot.right[1] == doctest::Approx (atRoot.left[1] * 0.5));
    CHECK(atRoot.left[7] > 0.0F);
    CHECK(atRoot.left[8] == 0.0F);

    const auto octave = render (config, {{MidiEvent::Type::NoteOn, 0, 72, 127}}, 10);
    CHECK(octave.left[1] == doctest::Approx (atRoot.left[2]));
    regions[1].rootNote = 72;
    CHECK(render (config, {{MidiEvent::Type::NoteOn, 0, 72, 127}}, 10).left == atRoot.left);
    regions[1].rootNote = 60;
    config.pitchSemitones = 12.0F;
    CHECK(render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 10).left == octave.left);
    const auto softRender = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 63}}, 2);
    CHECK(softRender.left[0] == doctest::Approx (0.75 * 63.0 / 127.0 * centerGain * 0.992));
    CHECK(softRender.left == softRender.right);
    CHECK(rms (render (config, {{MidiEvent::Type::NoteOn, 0, 59, 127}}, 10).left) == 0.0);
}

TEST_CASE("sampler interpolates across the loop seam and releases on note-off")
{
    constexpr float centerGain = 0.7071067811865475F;
    auto audio = rampSample();
    audio.loopStart = 1;
    audio.loopEnd = 3;
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.level = 1.0F;
    config.releaseSeconds = 0.0F;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOff, 9, 60, 0}
    };
    const auto looped = render (config, events, 12);
    CHECK(looped.left[5] == doctest::Approx (1.5 / 32.0 * centerGain * 0.992));
    CHECK(looped.left[6] == looped.left[2]);
    CHECK(looped.left[7] == looped.left[3]);
    CHECK(looped.left[8] == looped.left[4]);
    CHECK(looped.left[9] == 0.0F);

    region.loop = false;
    const auto oneShot = render (config, events, 12);
    CHECK(oneShot.left[5] == doctest::Approx (2.5 / 32.0 * centerGain * 0.992));
    CHECK(oneShot.left[8] > looped.left[8]);
}

TEST_CASE("sample region tuning level and pan change sampler playback")
{
    const auto audio = rampSample();
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.level = 1.0F;
    config.pan = -1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto original = render(config, on, 8).left;

    region.tune = 1200;
    const auto tuned = render(config, on, 8).left;
    CHECK(tuned[1] == doctest::Approx(original[2]));
    region.tune = 0;
    region.transpose = 12;
    CHECK(render(config, on, 8).left == tuned);

    region.transpose = 0;
    region.volume = -6.0F;
    const auto quieter = render(config, on, 8).left;
    CHECK(quieter[1] == doctest::Approx(original[1] * std::pow(10.0F, -6.0F / 20.0F)));

    config.pan = 0.0F;
    region.volume = 0.0F;
    region.pan = 100.0F;
    const auto panned = render(config, on, 8);
    CHECK(panned.left[1] == 0.0F);
    CHECK(panned.right[1] > 0.0F);
}

TEST_CASE("sample processor rejects unsupported region tuning values")
{
    const auto audio = rampSample();
    auto region = SampleRegion {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    region.volume = -145.0F;
    SourceProcessor processor;
    processor.prepare(48000.0);
    processor.configure(config);
    std::array<float, 1> left {};
    std::array<float, 1> right {};
    const std::array<MidiEvent, 1> on {{{MidiEvent::Type::NoteOn, 0, 60, 127}}};
    processor.processBlock(left.data(), right.data(), 1, on.data(), 1);
    CHECK(left[0] == 0.0F);
}

TEST_CASE("granular position and window controls change the rendered grains")
{
    const auto audio = rampSample (1000.0);
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 125.0F;
    config.grainSizeSeconds = 0.008F;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto output = render (config, on, 24, 1000.0);
    REQUIRE(rms (output.left) > 0.001);
    CHECK(output.left == output.right);
    CHECK(output.left[0] == 0.0F);
    CHECK(output.left[1] > 0.0F);
    CHECK(output.left[1] == output.left[9]);

    SUBCASE("position moves the read start")
    {
        config.grainPosition = 1.0F;
        CHECK(render (config, on, 24, 1000.0).left[1] > output.left[1]);
    }
    SUBCASE("the scan moves one sample frame per output frame and wraps in either direction")
    {
        config.grainScanRate = 0.75F;
        const auto forward = render (config, on, 40, 1000.0);
        config.grainScanRate = 0.25F;
        const auto backward = render (config, on, 40, 1000.0);
        CHECK(forward.left[9] == doctest::Approx (9.0F * output.left[1]));
        CHECK(backward.left[9] == doctest::Approx (25.0F * output.left[1]));
        CHECK(forward.left[33] == output.left[1]);
        CHECK(backward.left[33] == output.left[1]);
    }
    SUBCASE("the rate can stop grain launches")
    {
        config.grainRateHz = 0.0F;
        CHECK(rms (render (config, on, 24, 1000.0).left) == 0.0);
    }
    SUBCASE("the scan and grain launches continue until the Amp Envelope release ends")
    {
        config.grainScanRate = 0.75F;
        config.releaseSeconds = 0.016F;
        const auto held = render (config, on, 32, 1000.0);
        const auto released = render (config, {on.front(), {MidiEvent::Type::NoteOff, 5, 60, 0}}, 32, 1000.0);
        REQUIRE(held.left[9] > 0.0F);
        REQUIRE(held.left[17] > 0.0F);
        CHECK(released.left[9] == doctest::Approx (0.75F * held.left[9]));
        CHECK(released.left[17] == doctest::Approx (0.25F * held.left[17]));
        CHECK(released.left[25] == 0.0F);
    }
    SUBCASE("size changes grain duration")
    {
        config.grainSizeSeconds = 0.004F;
        CHECK(render (config, on, 24, 1000.0).left[5] == 0.0F);
        CHECK(output.left[5] > 0.0F);
    }
    SUBCASE("tilt and shape change the window")
    {
        config.grainTilt = 1.0F;
        CHECK(render (config, on, 24, 1000.0).left[1] < output.left[1]);
        config.grainTilt = 0.5F;
        config.grainShape = 1.0F;
        CHECK(render (config, on, 24, 1000.0).left[1] < output.left[1]);
    }
    SUBCASE("reverse starts at the opposite end of the grain")
    {
        config.grainDirection = GrainDirection::Reverse;
        CHECK(render (config, on, 24, 1000.0).left[1] > output.left[1]);
    }
}

TEST_CASE("random grains repeat across reset and audio block boundaries")
{
    const auto audio = rampSample (1000.0);
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 150.0F;
    config.grainScanRate = 0.73F;
    config.grainSizeSeconds = 0.017F;
    config.grainWidth = 0.8F;
    config.grainRandomDepth = 0.5F;
    config.grainDirection = GrainDirection::Random;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto reference = render (config, on, 64, 1000.0);
    REQUIRE(rms (reference.left) > 0.001);
    CHECK(reference.left != reference.right);
    auto fixedPitch = config;
    fixedPitch.grainRandomDepth = 0.0F;
    CHECK(render (fixedPitch, on, 64, 1000.0).left != reference.left);

    SourceProcessor processor;
    processor.prepare (1000.0);
    processor.configure (config);
    std::vector<float> left (64), right (64);
    processor.processBlock (left.data(), right.data(), 13, on.data(), on.size());
    processor.processBlock (left.data() + 13, right.data() + 13, 51, nullptr, 0);
    CHECK(left == reference.left);
    CHECK(right == reference.right);
    processor.reset();
    processor.processBlock (left.data(), right.data(), left.size(), on.data(), on.size());
    CHECK(left == reference.left);
    CHECK(right == reference.right);
}

TEST_CASE("a pitched grain fades within the playable region in either direction")
{
    auto audio = rampSample (1000.0);
    audio.channels = {std::vector<float> (20, 1.0F)};
    SampleRegion region {&audio};
    region.startFrame = 4;
    region.endFrame = 14;
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 10.0F;
    config.grainSizeSeconds = 0.05F;
    config.level = 1.0F;
    config.pan = -1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 72, 127}};

    for (const auto direction : {GrainDirection::Forward, GrainDirection::Reverse})
    {
        config.grainDirection = direction;
        const auto output = render (config, on, 7, 1000.0);
        const auto peak = output.left[2];
        REQUIRE(peak > 0.0F);
        CHECK(output.left == std::vector<float> {0.0F, 0.5F * peak, peak, 0.5F * peak, 0.0F, 0.0F, 0.0F});
    }
}

TEST_CASE("Grain Shape bends the window and keeps its area up to a gain of 3")
{
    auto audio = rampSample (1000.0);
    audio.channels = {std::vector<float> (400, 1.0F)};
    SampleRegion region {&audio};
    region.endFrame = 400;
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 5.0F;
    config.grainSizeSeconds = 0.1F;
    config.level = 1.0F;
    config.pan = -1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 72, 127}};
    const auto grain = [&] (float shape, float tilt)
    {
        config.grainShape = shape;
        config.grainTilt = tilt;
        return render (config, on, 150, 1000.0).left;
    };
    const auto area = [] (const std::vector<float>& samples)
    {
        return std::accumulate (samples.begin(), samples.end(), 0.0);
    };
    const auto triangle = area (grain (0.5F, 0.5F));
    REQUIRE(triangle > 0.0);
    for (const auto shape : {0.0F, 0.25F, 0.75F})
        CHECK(area (grain (shape, 0.5F)) == doctest::Approx (triangle).epsilon (0.03));
    // A narrow window reaches the gain limit of 3 and loses area.
    CHECK(area (grain (0.95F, 0.5F)) < 0.7 * triangle);
    // Tilt 0 puts the peak at the start of the grain.
    const auto early = grain (0.5F, 0.0F);
    const auto first = std::find_if (early.begin(), early.end(), [] (float v) { return v > 0.0F; });
    REQUIRE(first != early.end());
    CHECK(*first == *std::max_element (early.begin(), early.end()));
}
TEST_CASE("the grain window matches Equator2 renders at Shape 0, 0.5 and 1 and Tilt 0 and 1")
{
    auto audio = rampSample (48000.0);
    audio.channels = {std::vector<float> (96000, 1.0F)};
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 5.0F;
    config.grainSizeSeconds = 0.08F;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    // Equator2 2.0.11 grain level divided by the sample level, at 25% and 75% of the grain.
    // Each value is the RMS of one cycle of a steady sawtooth sample in nine grains.
    struct Point { float shape, tilt; double early, late; };
    const std::array<Point, 6> measured {{
        {0.0F, 0.0F, 1.070, 0.933}, {0.0F, 1.0F, 0.950, 1.056},
        {0.5F, 0.0F, 1.451, 0.475}, {0.5F, 1.0F, 0.497, 1.436},
        {1.0F, 0.0F, 0.384, 0.047}, {1.0F, 1.0F, 0.049, 0.382}}};
    std::vector<double> ratios;
    for (const auto& point : measured)
    {
        CAPTURE(point.shape);
        CAPTURE(point.tilt);
        config.grainShape = point.shape;
        config.grainTilt = point.tilt;
        const auto output = render (config, on, 14400).left;
        // Measure the second grain, which starts at the launch one interval after the first.
        std::size_t start = 9000;
        while (start < output.size() && output[start] == 0.0F)
            ++start;
        REQUIRE(start < 10000);
        const auto span = 0.08 * 48000.0;
        ratios.push_back (output[start + static_cast<std::size_t> (0.25 * span)] / point.early);
        ratios.push_back (output[start + static_cast<std::size_t> (0.75 * span)] / point.late);
    }
    // One common scale relates the render to the sample level. Every point must agree with it.
    const auto scale = std::accumulate (ratios.begin(), ratios.end(), 0.0) / ratios.size();
    REQUIRE(scale > 0.0);
    for (const auto ratio : ratios)
        CHECK(ratio == doctest::Approx (scale).epsilon (0.06));
}
TEST_CASE("the grain pool reuses a slot at the next scheduled launch")
{
    for (const auto frames : {40U, 42U})
    {
        CAPTURE(frames);
        auto audio = rampSample (1000.0);
        audio.channels = {std::vector<float> (frames, 1.0F)};
        const SampleRegion region {&audio};
        SourceProcessorConfig config;
        config.source = SourceType::Granular;
        config.sampleRegions = &region;
        config.sampleRegionCount = 1;
        config.grainRateHz = 200.0F;
        config.grainSizeSeconds = 0.1F;
        const auto output = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 50, 1000.0);
        REQUIRE(output.left[36] > 0.0F);
        for (std::size_t i = 41; i < 50; ++i)
            CHECK(output.left[i] == doctest::Approx (output.left[i - 5]));
    }
}

TEST_CASE("repeated notes randomize first-grain pitch above and below the root")
{
    const auto audio = rampSample (1000.0);
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainSizeSeconds = 0.009F;
    config.level = 1.0F;
    config.pan = -1.0F;
    constexpr std::size_t noteSpacing = 16;
    std::vector<MidiEvent> events;
    for (std::size_t i = 0; i < 32; ++i)
        events.push_back ({MidiEvent::Type::NoteOn, i * noteSpacing, 60, 127});
    const auto reference = render (config, events, events.size() * noteSpacing, 1000.0);
    config.grainRandomDepth = 1.0F;
    const auto randomized = render (config, events, reference.left.size(), 1000.0);

    int higher = 0;
    int lower = 0;
    for (const auto& event : events)
    {
        const auto frame = event.sampleOffset + 1;
        higher += randomized.left[frame] > reference.left[frame];
        lower += randomized.left[frame] < reference.left[frame];
    }
    CHECK(higher >= 8);
    CHECK(lower >= 8);
}

TEST_CASE("decoded source callbacks allocate no memory")
{
    auto audio = rampSample (1000.0);
    audio.channels[0].resize (256, 0.5F);
    audio.channels[1].resize (256, 0.25F);
    const auto table = twoCycleTable();
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.wavetable = &table;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 200.0F;
    config.grainSizeSeconds = 0.1F;
    const std::array<MidiEvent, 3> events {{
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOn, 3, 64, 127},
        {MidiEvent::Type::NoteOff, 100, 60, 0}
    }};
    SourceProcessor processor;
    processor.prepare (1000.0);
    std::array<float, 256> left {}, right {};
    for (const auto source : {SourceType::WavetableAsset, SourceType::Sampler, SourceType::Granular})
    {
        config.source = source;
        processor.configure (config);
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (left.data(), right.data(), left.size(), events.data(), events.size());
        countAllocations = false;
        CHECK(allocationCount == 0);
    }
}

TEST_CASE("MPE processing is deterministic and allocates no memory")
{
    const std::array<solstice::synth::ModulationCurveInput, 3> unipolar {{
        {0.0F, 0.0F, 0.5F},
        {0.5F, 1.0F, -0.5F},
        {1.0F, 0.0F, 0.0F}
    }};
    const std::array<solstice::synth::ModulationCurveInput, 4> bipolar {{
        {-1.0F, -1.0F, 0.0F},
        {0.0F, -1.0F, 0.5F},
        {0.0F, 1.0F, -0.5F},
        {1.0F, 1.0F, 0.0F}
    }};
    const auto route = solstice::synth::compileModulationCurve (
        unipolar.data(), unipolar.size());
    const auto expression = solstice::synth::compileModulationCurve (
        bipolar.data(), bipolar.size(), -1.0F, 1.0F);
    REQUIRE(route.valid());
    REQUIRE(expression.valid());

    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    config.level = 0.5F;
    config.mpe.curves.glide[0] = expression.curve;
    config.mpe.glidePitch = route.curve;
    config.mpe.glidePitchWeight = 0.5F;
    config.mpe.glidePitchRouted = true;
    const std::array<MidiEvent, 6> events {{
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::PitchBend, 4, 60, 100, 2, 0, 12288},
        {MidiEvent::Type::ControlChange, 8, 60, 100, 2, 74, 96},
        {MidiEvent::Type::ChannelPressure, 12, 60, 100, 2, 0, 127},
        {MidiEvent::Type::NoteOff, 16, 60, 80, 2},
        {MidiEvent::Type::Reset, 20}
    }};
    const auto first = render (config, std::vector<MidiEvent> (
        events.begin(), events.end()), 128);
    const auto second = render (config, std::vector<MidiEvent> (
        events.begin(), events.end()), 128);
    CHECK(first.left == second.left);
    CHECK(first.right == second.right);

    SourceProcessor processor;
    processor.prepare (48000.0);
    processor.configure (config);
    std::array<float, 128> left {}, right {};
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());
    countAllocations = false;
    CHECK(allocationCount == 0);
}

namespace
{
namespace preset = solstice::preset;
using solstice::synth::AssetResolver;
using solstice::synth::compileRuntimePreset;
using solstice::synth::FilterType;
using solstice::synth::ModulationCurveError;
using solstice::synth::ModulationCurveInput;
using solstice::synth::mixerGain;
using solstice::synth::PerformanceSnapshot;
using solstice::synth::PresetProcessor;
using solstice::synth::ResolvedSample;
using solstice::synth::RuntimePreset;
using solstice::synth::RuntimePresetResult;
using solstice::synth::RuntimeModulationDestination;
using solstice::synth::RuntimeModulationSource;
using solstice::synth::RuntimePresetError;
using solstice::synth::StereoBlock;
using solstice::synth::compileModulationCurve;
using solstice::synth::evaluateModulationCurve;
using solstice::synth::evaluateModulationRoute;
using solstice::synth::portamentoSyncSeconds;

constexpr auto granularId = "11111111-1111-1111-1111-111111111111";
constexpr auto samplerId = "22222222-2222-2222-2222-222222222222";
constexpr auto mappedId = "33333333-3333-3333-3333-333333333333";

struct GeneratedAssets final : AssetResolver
{
    GeneratedAssets()
        : audio (rampSample (48000.0)), region {&audio, 60, 60, 60}
    {
        audio.channels[0].resize (4096, 0.35F);
        audio.channels[1].resize (4096, 0.12F);
    }

    const DecodedWavetable* resolveWavetable (std::string_view id) const override
    {
        ++requests;
        return available && id == "graph-wt" ? &table : nullptr;
    }

    ResolvedSample resolveSample (std::string_view id) const override
    {
        ++requests;
        if (available && id == samplerId)
            return {&audio, nullptr, 0};
        if (available && (id == granularId || id == mappedId))
            return {nullptr, &region, 1};
        return {};
    }

    DecodedWavetable table = twoCycleTable();
    DecodedAudio audio;
    SampleRegion region;
    bool available = true;
    mutable std::size_t requests = 0;
};

struct Equator1Assets final : AssetResolver
{
    const DecodedWavetable* resolveWavetable (std::string_view id) const override
    {
        lastWavetable = id;
        return &table;
    }

    ResolvedSample resolveSample (std::string_view id) const override
    {
        lastInstrument = id;
        return {};
    }

    DecodedWavetable table = twoCycleTable();
    mutable std::string lastWavetable;
    mutable std::string lastInstrument;
};

struct FixtureAssets final : AssetResolver
{
    const DecodedWavetable* resolveWavetable (std::string_view) const override
    {
        return &generated.table;
    }

    ResolvedSample resolveSample (std::string_view) const override
    {
        return {nullptr, &generated.region, 1};
    }

    GeneratedAssets generated;
};

std::shared_ptr<const preset::PresetDocument> graphDocument (
    unsigned enabled = 0x3FU, std::string filter1Dry = "1", std::string filter2Fx = "1",
    std::string source2Dry = "0", std::initializer_list<std::pair<const char*, const char*>> edits = {})
{
    auto base = preset::baseline();
    const auto set = [&] (const std::string& id, const std::string& value)
    {
        const auto parameter = std::find_if (base.parameters.begin(), base.parameters.end(),
            [&] (const preset::BaselineParameter& item) { return item.id == id; });
        REQUIRE(parameter != base.parameters.end());
        parameter->defaultToken = value;
    };
    constexpr std::array types {"0", "2", "3", "1", "1", "2"};
    constexpr std::array sends {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"};
    for (std::size_t slot = 0; slot < types.size(); ++slot)
    {
        const auto source = "Source " + std::to_string (slot + 1) + " ";
        set (source + "Type", types[slot]);
        set (source + "Enabled", (enabled & (1U << slot)) != 0U ? "1" : "0");
        set (source + "Level", "1");
        for (std::size_t bus = 0; bus < sends.size(); ++bus)
            set (source + "to " + sends[bus] + " Mixer Gain",
                 bus == std::min (slot, sends.size() - 1) ? "1" : "0");
    }
    set ("Source 1 Coarse", "0.25");
    set ("Source 1 Fine", "-0.5");
    set ("Source 1 Pan", "-0.25");
    set ("Source 1 Pitch Keytracking Enabled", "0");
    set ("Source 1 Wavetable Position", "0.75");
    set ("Source 1 Wavetable Morph", "0");
    set ("Source 1 Wavetable Pulse Width", "0.625");
    set ("Source 1 Wavetable Symmetry", "-0.375");
    set ("Source 1 Wavetable Unison", "1");
    set ("Source 1 Wavetable Detune", "0.75");
    set ("Source 1 Wavetable Stereo Spread", "0.5");
    set ("Source 2 to Dry Mixer Gain", source2Dry);
    set ("Source 3 Granular Rate", "0.25");
    set ("Source 3 Granular Grain Size", "0.04");
    set ("Source 3 Granular Grain Direction", "0.75");
    set ("Source 3 Granular Start Position Random Depth", "0.5");
    set ("Source 4 Sampler Start Offset", "0.25");
    set ("Source 4 Sampler Normalisation Gain", "1");
    set ("Source 5 Level", "0.5");
    set ("Source 6 Noise Type", "2");
    set ("Source 6 Noise Width", "1");
    set ("Source 6 Noise Density", "0.75");
    set ("Filter Routing Type", "1");
    set ("Amp Envelope Level", "1");
    set ("Output to FX 1 Mixer Gain", "1");
    set ("Output to FX 2 Mixer Gain", "1");
    set ("Output to Dry Mixer Gain", "1");
    set ("Input 1 to FX 1 Mixer Gain", "0");
    set ("Input 1 to FX 2 Mixer Gain", "0");
    set ("Input 1 to Dry Mixer Gain", filter1Dry);
    set ("Input 2 to FX 1 Mixer Gain", "0");
    set ("Input 2 to FX 2 Mixer Gain", filter2Fx);
    set ("Input 2 to Dry Mixer Gain", "0");
    set ("Output to FX 1 Mixer Gain", "1");
    set ("Output to FX 2 Mixer Gain", "1");
    set ("Output to Dry Mixer Gain", "1");
    for (const auto& edit : edits)
        set (edit.first, edit.second);
    auto bytes = preset::emitCanonical (base, "00000000000000000000000000000001");
    const auto matrix = bytes.find ("<MODMATRIX>");
    const auto matrixEnd = bytes.find ("</MODMATRIX>", matrix);
    REQUIRE(matrix != std::string::npos);
    REQUIRE(matrixEnd != std::string::npos);
    bytes.replace (matrix + std::string_view {"<MODMATRIX>"}.size(),
        matrixEnd - matrix - std::string_view {"<MODMATRIX>"}.size(), "\r\n");
    auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto apply = [&] (preset::PlanResult plan)
    {
        REQUIRE(plan.valid());
        const auto edited = preset::apply (*document.document, std::move (plan.plan));
        REQUIRE(edited.valid());
        document.document = edited.document;
    };
    apply (preset::planWavetableChoice (*document.document, 1, "graph-wt", "Generated"));
    apply (preset::planSamplerInstrumentChoice (*document.document, 3, granularId, "Generated"));
    apply (preset::planSamplerInstrumentChoice (*document.document, 4, samplerId, "Generated"));
    apply (preset::planSamplerInstrumentChoice (*document.document, 5, mappedId, "Generated"));
    return document.document;
}

std::shared_ptr<const preset::PresetDocument> graphEdit (const preset::PresetDocument& document,
    const std::string& id, const std::string& value)
{
    const auto plan = preset::planParamValue (document, id, value);
    REQUIRE(plan.valid());
    auto edited = preset::apply (document, plan.plan);
    REQUIRE(edited.valid());
    return edited.document;
}

std::shared_ptr<const preset::PresetDocument> graphEffect (
    const preset::PresetDocument& document, std::size_t slot, preset::EffectType type)
{
    auto plan = preset::planEffectType (document, slot, type);
    REQUIRE(plan.valid());
    auto edited = preset::apply (document, std::move (plan.plan));
    REQUIRE(edited.valid());
    return edited.document;
}

std::string replaceOnce (std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find (before);
    REQUIRE(offset != std::string::npos);
    text.replace (offset, before.size(), after);
    return text;
}

std::string connection (std::string_view source, std::string_view destination,
    std::string_view weight = "1.0")
{
    return "    <CONNECTION source=\"" + std::string (source)
        + "\" dest=\"" + std::string (destination) + "\" weight=\"" + std::string (weight) + "\">\r\n"
        + "      <CURVE_STATE>\r\n"
        + "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        + "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        + "      </CURVE_STATE>\r\n"
        + "    </CONNECTION>\r\n";
}

std::string withAmpEnvelopeRoutes (std::string bytes, std::string_view weight = "1.0")
{
    std::string routes;
    for (std::size_t output = 0; output < 3; ++output)
        routes += connection (
            "Amp Envelope:0", "Output Mixer Gain:" + std::to_string (output), weight);
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close, routes);
    return bytes;
}

std::string withAmpEnvelopeRoute (
    std::string bytes, std::size_t destination, std::string_view weight)
{
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close, connection (
        "Amp Envelope:0", "Output Mixer Gain:" + std::to_string (destination), weight));
    return bytes;
}

std::shared_ptr<const preset::PresetDocument> withRoute (
    const preset::PresetDocument& document,
    std::string_view source, std::string_view destination,
    std::string_view weight = "1.0")
{
    auto bytes = *document.bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close, connection (source, destination, weight));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    return parsed.document;
}

// Equator2 applies the Amp Envelope to the output only through an output route.
// The document must have zero Output Mixer Gain values so that the route sets the level.
std::shared_ptr<const preset::PresetDocument> withAmpEnvelopeOutput (
    const preset::PresetDocument& document)
{
    const auto parsed = preset::parse (withAmpEnvelopeRoutes (*document.bytes()));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> withExpressionCurve (
    const preset::PresetDocument& document,
    std::string_view name, std::string_view points)
{
    auto bytes = *document.bytes();
    const auto open = "<" + std::string (name) + ">";
    const auto close = "</" + std::string (name) + ">";
    const auto first = bytes.find (open);
    const auto last = bytes.find (close, first);
    REQUIRE(first != std::string::npos);
    REQUIRE(last != std::string::npos);
    bytes.replace (
        first, last + close.size() - first,
        "  " + open + "\r\n    <CURVE_STATE>\r\n" + std::string (points)
        + "    </CURVE_STATE>\r\n  " + close);
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    return parsed.document;
}

constexpr MidiEvent graphNote {MidiEvent::Type::NoteOn, 16, 60, 127};

std::unique_ptr<RuntimePreset> compileGraph(const preset::PresetDocument& document, const GeneratedAssets& assets)
{
    auto result = compileRuntimePreset(document, assets);
    REQUIRE_MESSAGE(result.preset, result.errorMessage(document));
    return std::make_unique<RuntimePreset>(std::move(*result.preset));
}

StereoBlock renderGraph (const solstice::synth::RuntimePreset& preset)
{
    PresetProcessor processor (preset, 48000.0);
    StereoBlock output;
    processor.processBlock (output, &graphNote, 1);
    return output;
}

StereoBlock renderGraph (
    const solstice::synth::RuntimePreset& preset,
    const MidiEvent* events,
    std::size_t eventCount)
{
    PresetProcessor processor (preset, 48000.0);
    StereoBlock output;
    processor.processBlock (output, events, eventCount);
    return output;
}

StereoBlock renderGraph (
    const solstice::synth::RuntimePreset& preset,
    const PerformanceSnapshot& performance)
{
    PresetProcessor processor (preset, 48000.0);
    StereoBlock output;
    processor.processBlock (
        output, &graphNote, 1, StereoBlock::frames, performance);
    return output;
}

StereoBlock renderGraph (
    const solstice::synth::RuntimePreset& preset,
    const MidiEvent* events, std::size_t eventCount,
    const PerformanceSnapshot& performance)
{
    PresetProcessor processor (preset, 48000.0);
    StereoBlock output;
    processor.processBlock (
        output, events, eventCount, StereoBlock::frames, performance);
    return output;
}

bool hasAudio (const std::array<float, StereoBlock::frames>& channel)
{
    return std::any_of (channel.begin(), channel.end(), [] (float value) { return std::abs (value) > 0.001F; });
}

Render routeTimeline (const solstice::synth::RuntimePreset& preset,
    std::size_t frames, const std::vector<MidiEvent>& events,
    const PerformanceSnapshot& performance = {})
{
    PresetProcessor processor (preset, 48000.0);
    Render result {std::vector<float> (frames), std::vector<float> (frames)};
    for (std::size_t frame = 0; frame < frames; frame += StereoBlock::frames)
    {
        const auto count = std::min (StereoBlock::frames, frames - frame);
        std::vector<MidiEvent> blockEvents;
        for (auto event : events)
            if (event.sampleOffset >= frame && event.sampleOffset < frame + count)
            {
                event.sampleOffset -= frame;
                blockEvents.push_back (event);
            }
        StereoBlock output;
        processor.processBlock (output, blockEvents.data(), blockEvents.size(), count, performance);
        std::copy_n (output.left.begin(), count, result.left.begin() + frame);
        std::copy_n (output.right.begin(), count, result.right.begin() + frame);
    }
    return result;
}
} // namespace

TEST_CASE("synced Grain Delay compiles at 48 kHz and keeps the true 384 kHz storage limit")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 Type", "2"}, {"Source 1 to Dry Mixer Gain", "1"}});
    document = graphEffect (*document, 9, preset::EffectType::GrainDelay);
    document = graphEdit (*document, "Effect 9 Delay BPM Sync Enabled", "1");
    document = graphEdit (*document, "Effect 9 Grain Delay Time", "1");
    const auto accepted = compileRuntimePreset (*document, assets, 48000.0);
    REQUIRE_MESSAGE(accepted.preset, accepted.errorMessage (*document));
    const auto& slot = accepted.preset->effects.slots[8];
    CHECK(slot.type == solstice::synth::EffectType::GrainDelay);
    CHECK(slot.delay.sync);
    const auto storage = solstice::synth::planSimpleDelayStorage (accepted.preset->effects, 48000.0);
    REQUIRE(storage.valid);
    auto effectsWithoutGrain = accepted.preset->effects;
    effectsWithoutGrain.slots[8].enabled = false;
    const auto storageWithoutGrain = solstice::synth::planSimpleDelayStorage (effectsWithoutGrain, 48000.0);
    REQUIRE(storageWithoutGrain.valid);
    REQUIRE(storage.totalFrames >= storageWithoutGrain.totalFrames);
    CHECK(storage.totalFrames - storageWithoutGrain.totalFrames == 2239824);
    const auto worstStorage = solstice::synth::planSimpleDelayStorage (accepted.preset->effects, 384000.0);
    CHECK_FALSE(worstStorage.valid);
    CHECK(worstStorage.exceededSlot == 9);
    CHECK(worstStorage.totalFrames == 0);
    const auto limit = compileRuntimePreset (*document, assets, 384000.0);
    REQUIRE_FALSE(limit.preset);
    REQUIRE(limit.diagnostics.size() == 1);
    CHECK(limit.diagnostics.front().error == RuntimePresetError::EffectStorageLimitExceeded);
    CHECK(limit.diagnostics.front().effectSlot == 9);
    CHECK(limit.errorMessage (*document).find ("Effect 9 (Grain Delay)") != std::string::npos);
    const auto worstCase = compileRuntimePreset (*document, assets);
    CHECK_FALSE(worstCase.preset);
    const auto invalidRate = compileRuntimePreset (*document, assets, 0.0);
    CHECK(invalidRate.preset.has_value());

    document = graphEdit (*document, "Effect 9 Delay BPM Sync Enabled", "0");
    const auto unsynced = compileRuntimePreset (*document, assets, 384000.0);
    REQUIRE(unsynced.preset);
    CHECK(solstice::synth::planSimpleDelayStorage (unsynced.preset->effects, 384000.0).valid);
}

TEST_CASE("a voice keeps playing after its Amp Envelope on a bus without an envelope route")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to Dry Mixer Gain", "0"}, {"Output to FX 1 Mixer Gain", "1"},
        {"Output to FX 2 Mixer Gain", "0"}, {"Amp Envelope Release", "0"}});
    const auto parsed = preset::parse (withAmpEnvelopeRoute (*base->bytes(), 2, "1"));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    // The envelope routes only to the Dry bus, and the source plays on FX 1.
    const std::array<MidiEvent, 2> events {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 100},
        MidiEvent {MidiEvent::Type::NoteOff, 128, 60, 0}}};
    const auto released = routeTimeline (*compiled.preset, 48000, {events[0], events[1]});
    const auto held = routeTimeline (*compiled.preset, 48000, {events[0]});
    CHECK(std::abs (held.left[47000]) > 0.0F);
    CHECK(released.left == held.left);
}
TEST_CASE("a released voice stops when its output stays silent, as in Equator2")
{
    // Source 1 Level follows a unipolar LFO, so the held note has silent gaps.
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0.25"}, {"Amp Envelope Release", "0.8"},
        {"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.1"}, {"LFO 1 Wave Shape", "4"},
        {"LFO 1 Polarity", "1"}, {"LFO 1 Trigger", "1"}, {"LFO 1 Fade", "0"},
        {"LFO 1 BPM Sync Enabled", "0"}});
    document = withRoute (*document, "LFO 1:0", "Source 1:0", "0.5");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);

    constexpr std::size_t frames = 48000;
    const auto peak = [] (const Render& render, std::size_t begin, std::size_t end)
    {
        float value = 0.0F;
        for (auto frame = begin; frame < end; ++frame)
            value = std::max ({value, std::abs (render.left[frame]), std::abs (render.right[frame])});
        return value;
    };
    const auto held = routeTimeline (*compiled.preset, frames, {graphNote});
    // Find the first silent gap of at least 512 frames after a sound of at least 2000 frames.
    std::size_t gapStart = 0, gapEnd = 0, run = 0, sounding = 0, lastSound = 0;
    for (std::size_t frame = graphNote.sampleOffset; frame < frames && gapEnd == 0; ++frame)
    {
        const bool silent = peak (held, frame, frame + 1) == 0.0F;
        if (gapStart == 0)
        {
            if (! silent)
            {
                sounding = run > 64 ? 1 : sounding + run + 1;
                run = 0;
                lastSound = sounding;
            }
            else if (++run == 512 && lastSound >= 2000)
                gapStart = frame + 1 - run;
        }
        else if (! silent)
            gapEnd = frame;
    }
    REQUIRE(gapStart != 0);
    REQUIRE(gapEnd > gapStart + 2000);
    REQUIRE(peak (held, gapEnd, frames) > 0.01F);

    const auto noteOff = [] (std::size_t frame)
    {
        return MidiEvent {MidiEvent::Type::NoteOff, frame, 60, 64};
    };
    // A note-off in the silent gap gives no tail when the LFO rises again.
    const auto quiet = routeTimeline (*compiled.preset, frames,
        {graphNote, noteOff (gapStart + 100)});
    CHECK(peak (quiet, gapStart, frames) == 0.0F);

    // A note-off while the voice sounds keeps the release through the next gap.
    const auto loud = routeTimeline (*compiled.preset, frames,
        {graphNote, noteOff (gapStart / 2)});
    CHECK(peak (loud, gapStart, gapEnd) == 0.0F);
    CHECK(peak (loud, gapEnd, frames) > 0.01F);
}

TEST_CASE("a bipolar LFO route with a negative weight plays a source with zero Level")
{
    // Equator2 plays the source while the LFO is below zero, because the route then raises
    // the level. A bipolar triangle starts at its minimum.
    const GeneratedAssets assets;
    const auto lfo = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.001"},
        {"LFO 1 Wave Shape", "4"}, {"LFO 1 Polarity", "1"}, {"LFO 1 Trigger", "1"},
        {"LFO 1 Fade", "0"}, {"LFO 1 BPM Sync Enabled", "0"}});
    const auto negative = compileRuntimePreset (
        *withRoute (*lfo, "LFO 1:0", "Source 1:0", "-0.5"), assets);
    REQUIRE(negative.preset);
    CHECK(hasAudio (renderGraph (*negative.preset).left));
    const auto unipolar = compileRuntimePreset (
        *withRoute (*graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Level", "0"}, {"LFO 1 Polarity", "0"}}), "LFO 1:0", "Source 1:0", "-0.5"),
        assets);
    REQUIRE(unipolar.preset);
    CHECK_FALSE(hasAudio (renderGraph (*unipolar.preset).left));
}
TEST_CASE("a Random LFO holds its lowest value for the first half cycle and then glides")
{
    // Equator2 starts Random at its lowest value and moves to a new value each half cycle.
    const GeneratedAssets assets;
    const auto lfo = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.05"},
        {"LFO 1 Wave Shape", "5"}, {"LFO 1 Polarity", "0"}, {"LFO 1 Trigger", "1"},
        {"LFO 1 Fade", "0"}, {"LFO 1 BPM Sync Enabled", "0"}});
    const auto routed = compileRuntimePreset (
        *withRoute (*lfo, "LFO 1:0", "Source 1:0", "1"), assets);
    REQUIRE(routed.preset);
    // 2 Hz gives a half cycle of 12000 frames.
    constexpr std::size_t frames = 24000;
    const auto timeline = routeTimeline (*routed.preset, frames, {graphNote});
    const auto peakIn = [&] (std::size_t begin, std::size_t end)
    {
        float peak = 0.0F;
        for (auto frame = begin; frame < end; ++frame)
            peak = std::max (peak, std::abs (timeline.left[frame]));
        return peak;
    };
    CHECK(peakIn (0, 11000) < 0.000001F);
    CHECK(peakIn (13000, 18000) < peakIn (18000, frames));
}

TEST_CASE("an LFO route moves Source Level on 109-frame ticks and holds at the block end")
{
    // Equator2 ramps the routed gain over each tick that starts at note-on. When a tick
    // crosses the end of the block, the gain holds until the next block starts.
    const GeneratedAssets assets;
    const auto lfo = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0.5"}, {"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.1"},
        {"LFO 1 Wave Shape", "4"}, {"LFO 1 Polarity", "1"}, {"LFO 1 Trigger", "1"},
        {"LFO 1 Fade", "0"}, {"LFO 1 BPM Sync Enabled", "0"}});
    const auto routed = compileRuntimePreset (
        *withRoute (*lfo, "LFO 1:0", "Source 1:0", "0.25"), assets);
    const auto fixed = compileRuntimePreset (*lfo, assets);
    REQUIRE(routed.preset);
    REQUIRE(fixed.preset);
    constexpr std::size_t frames = 2048;
    const auto moving = routeTimeline (*routed.preset, frames, {graphNote});
    const auto still = routeTimeline (*fixed.preset, frames, {graphNote});
    // The ratio of the two renders is the routed gain over the fixed gain.
    const auto change = [&] (std::size_t begin, std::size_t end)
    {
        float lowest = std::numeric_limits<float>::max();
        float highest = 0.0F;
        for (auto frame = begin; frame < end; ++frame)
            if (std::abs (still.left[frame]) > 0.02F)
            {
                const auto ratio = moving.left[frame] / still.left[frame];
                lowest = std::min (lowest, ratio);
                highest = std::max (highest, ratio);
            }
        REQUIRE(highest > 0.0F);
        return highest - lowest;
    };
    // The first tick ramps from the fixed gain, so the ratio starts near 1.
    float movingSum = 0.0F, stillSum = 0.0F;
    for (auto frame = graphNote.sampleOffset + 1; frame < graphNote.sampleOffset + 9; ++frame)
    {
        movingSum += std::abs (moving.left[frame]);
        stillSum += std::abs (still.left[frame]);
    }
    REQUIRE(stillSum > 0.0F);
    CHECK(movingSum / stillSum == doctest::Approx (1.0).epsilon (0.06));
    // With Fade at 0, the first tick already ramps to the full LFO depth: Source Level 0.25
    // against 0.5. Without this, the first lobe starts one tick late.
    const auto fullDepth = (std::pow (10.0, -0.6 * 0.75) - std::pow (10.0, -0.6))
        / (std::pow (10.0, -0.6 * 0.5) - std::pow (10.0, -0.6));
    movingSum = stillSum = 0.0F;
    for (auto frame = graphNote.sampleOffset + 107; frame < graphNote.sampleOffset + 112; ++frame)
    {
        movingSum += std::abs (moving.left[frame]);
        stillSum += std::abs (still.left[frame]);
    }
    REQUIRE(stillSum > 0.0F);
    CHECK(movingSum / stillSum == doctest::Approx (fullDepth).epsilon (0.08));
    // Ticks start at 16, 125, 234, 343 and 452. The tick at 452 crosses the block end at 512.
    const auto held = change (454, 510);
    const auto ramped = change (514, 559);
    CHECK(ramped > 0.003F);
    CHECK(held < ramped / 10.0F);
}

TEST_CASE("the first note on the built-in Sine table starts at a quarter gain, as in Equator2")
{
    struct SineAssets final : AssetResolver
    {
        const DecodedWavetable* resolveWavetable (std::string_view id) const override
        {
            return id == "sine" ? local.resolveWavetable (id) : generated.resolveWavetable (id);
        }
        ResolvedSample resolveSample (std::string_view id) const override
        {
            return generated.resolveSample (id);
        }
        GeneratedAssets generated;
        solstice::synth::LocalAssetResolver local;
    };
    const SineAssets assets;
    auto document = graphDocument (0x01U, "1", "0", "0", {{"Amp Envelope Release", "0"},
        {"Output to Dry Mixer Gain", "0"}, {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"}});
    auto choice = preset::planWavetableChoice (*document, 1, "sine", std::string ("Sine"));
    REQUIRE(choice.diagnostics.empty());
    const auto sine = preset::apply (*document, std::move (choice.plan));
    REQUIRE(sine.valid());
    const auto routed = preset::parse (withAmpEnvelopeRoutes (*sine.document->bytes()));
    REQUIRE(routed.valid());
    const auto compiled = compileRuntimePreset (*routed.document, assets);
    REQUIRE(compiled.preset);
    constexpr std::size_t second = 24576;
    const auto render = routeTimeline (*compiled.preset, second + 2048, {
        graphNote,
        MidiEvent {MidiEvent::Type::NoteOff, 4096, 60, 64},
        MidiEvent {MidiEvent::Type::NoteOn, second + graphNote.sampleOffset, 60, 127}});
    REQUIRE(std::all_of (render.left.begin() + second - 4096, render.left.begin() + second,
                         [] (float value) { return value == 0.0F; }));
    // Compare the first note with the same frames of the second note.
    const auto ratio = [&] (std::size_t offset)
    {
        float first = 0.0F, later = 0.0F;
        for (auto frame = graphNote.sampleOffset + offset - 4;
             frame < graphNote.sampleOffset + offset + 4; ++frame)
        {
            first += std::abs (render.left[frame]);
            later += std::abs (render.left[second + frame]);
        }
        REQUIRE(later > 0.0F);
        return first / later;
    };
    // The gain is 1/4 for one 109-frame tick, then rises to full gain at four ticks.
    CHECK(ratio (50) == doctest::Approx (0.25).epsilon (0.02));
    CHECK(ratio (100) == doctest::Approx (0.25).epsilon (0.02));
    CHECK(ratio (218) == doctest::Approx (0.5).epsilon (0.03));
    CHECK(ratio (600) == doctest::Approx (1.0).epsilon (0.01));

    const auto handoff = [&] (std::size_t offset, bool process, bool reapply)
    {
        auto processor = std::make_unique<PresetProcessor> (*compiled.preset, 48000.0);
        StereoBlock block;
        if (process)
            processor->processBlock (block);
        if (reapply)
        {
            auto previous = std::move (processor);
            processor = std::make_unique<PresetProcessor> (*compiled.preset, 48000.0);
            processor->adoptVoicesFrom (*previous);
        }
        auto note = graphNote;
        note.sampleOffset = offset;
        processor->processBlock (block, &note, 1);
        return block.left;
    };
    for (const auto offset : {16U, 240U})
    {
        const auto cold = handoff (offset, false, false);
        CHECK(handoff (offset, false, true) == cold);
        CHECK(handoff (offset, true, false) == cold);
        const auto primed = handoff (offset, true, true);
        REQUIRE(std::abs (primed[offset + 50]) > 0.0F);
        CHECK(cold[offset + 50] / primed[offset + 50] == doctest::Approx (0.25));
        // At offset 240 the third tick crosses the block end and holds its starting gain.
        REQUIRE(std::abs (primed[offset + 260]) > 0.0F);
        const auto expected = offset == 240 ? 0.5 : 261.0 / 436.0;
        CHECK(cold[offset + 260] / primed[offset + 260] == doctest::Approx (expected).epsilon (0.001));
    }
}

TEST_CASE("the first note on each voice on the built-in Sine table starts at a quarter gain")
{
    struct SineAssets final : AssetResolver
    {
        const DecodedWavetable* resolveWavetable (std::string_view id) const override
        {
            return id == "sine" ? local.resolveWavetable (id) : generated.resolveWavetable (id);
        }
        ResolvedSample resolveSample (std::string_view id) const override
        {
            return generated.resolveSample (id);
        }
        GeneratedAssets generated;
        solstice::synth::LocalAssetResolver local;
    };
    const SineAssets assets;
    auto document = graphDocument (0x01U, "1", "0", "0", {{"Amp Envelope Release", "0"},
        {"Output to Dry Mixer Gain", "0"}, {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"}});
    auto choice = preset::planWavetableChoice (*document, 1, "sine", std::string ("Sine"));
    REQUIRE(choice.diagnostics.empty());
    const auto sine = preset::apply (*document, std::move (choice.plan));
    REQUIRE(sine.valid());
    const auto routed = preset::parse (withAmpEnvelopeRoutes (*sine.document->bytes()));
    REQUIRE(routed.valid());
    const auto compiled = compileRuntimePreset (*routed.document, assets);
    REQUIRE(compiled.preset);
    // Each pass holds note 60 and adds note 64 on a second voice. The middle pass has note 60 only.
    constexpr std::size_t pass = 24576;
    constexpr std::size_t second = 2048;
    std::vector<MidiEvent> events;
    for (std::size_t start : {std::size_t {0}, pass, 2 * pass})
    {
        events.push_back ({MidiEvent::Type::NoteOn, start + graphNote.sampleOffset, 60, 127});
        if (start != pass)
            events.push_back ({MidiEvent::Type::NoteOn, start + second, 64, 127, 2});
        events.push_back ({MidiEvent::Type::NoteOff, start + 4096, 60, 64});
        if (start != pass)
            events.push_back ({MidiEvent::Type::NoteOff, start + 4096, 64, 64, 2});
    }
    const auto render = routeTimeline (*compiled.preset, 2 * pass + 6144, events);
    // Remove note 60 with the middle pass. This leaves the first and a later note 64.
    const auto ratio = [&] (std::size_t offset)
    {
        float first = 0.0F, later = 0.0F;
        for (auto frame = second + offset - 4; frame < second + offset + 4; ++frame)
        {
            first += std::abs (render.left[frame] - render.left[pass + frame]);
            later += std::abs (render.left[2 * pass + frame] - render.left[pass + frame]);
        }
        REQUIRE(later > 0.0F);
        return first / later;
    };
    CHECK(ratio (50) == doctest::Approx (0.25).epsilon (0.02));
    CHECK(ratio (218) == doctest::Approx (0.5).epsilon (0.03));
    CHECK(ratio (600) == doctest::Approx (1.0).epsilon (0.01));
}

TEST_CASE("Math Quantise moves Source Pan by the reference step law")
{
    const GeneratedAssets assets;
    const auto render = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset);
    };
    // Resolution 0.5 gives floor(253 * 0.25 + 2) = 65 steps, so 0.6 rounds to 38 / 64.
    // Scale Factor s multiplies the result by 2s, and a Pan route adds weight times the result.
    for (const auto& [scale, pan] : {std::pair {"0.5", "0.296875"}, {"0.25", "0.1484375"}})
    {
        INFO(scale);
        const auto math = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Pan", "0"}, {"Math 1 Mode", "2"},
            {"Math 1 Source 1 Amount", "0.6"}, {"Math 1 Source 2 Amount", "0"},
            {"Math 1 Scale Factor", scale}, {"Math 1 Quantise Resolution", "0.5"},
            {"Math 1 Lag Amount", "0"}});
        const auto routed = render (*withRoute (*math, "Math 1:0", "Source 1:3", "0.5"));
        const auto fixed = render (*graphDocument (0x01U, "1", "0", "0", {{"Source 1 Pan", pan}}));
        REQUIRE(hasAudio (fixed.left));
        CHECK(routed.left == fixed.left);
        CHECK(routed.right == fixed.right);
    }
}

TEST_CASE("Math Add Multiply and Threshold use the reference output")
{
    const GeneratedAssets assets;
    const auto render = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset);
    };
    const std::array cases {
        std::tuple {"0", "0.6", "0.2", "0.4"},
        std::tuple {"1", "0.6", "0.2", "0.06"},
        std::tuple {"3", "0.7", "0.3", "0.15"},
        std::tuple {"4", "0.3", "0.7", "0.35"}};
    for (const auto& [mode, first, second, pan] : cases)
    {
        INFO(mode);
        const auto math = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Pan", "0"}, {"Math 1 Mode", mode},
            {"Math 1 Source 1 Amount", first},
            {"Math 1 Source 2 Amount", second},
            {"Math 1 Scale Factor", "0.25"},
            {"Math 1 Quantise Resolution", "0.25"},
            {"Math 1 Lag Amount", "0.05"}});
        const auto routed = render (
            *withRoute (*math, "Math 1:0", "Source 1:3"));
        const auto fixed = render (*graphDocument (
            0x01U, "1", "0", "0", {{"Source 1 Pan", pan}}));
        REQUIRE(hasAudio (fixed.left));
        CHECK(routed.left == fixed.left);
        CHECK(routed.right == fixed.right);
    }
}

TEST_CASE("Macro routes move source Pan and Fine by the reference ranges")
{
    const GeneratedAssets assets;
    const auto render = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset, PerformanceSnapshot {1, 0, 0, 0, 0});
    };
    const auto centered = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Pan", "0"}, {"Source 1 Fine", "0"}});
    // A Pan route adds amount times source value to the stored Pan.
    const auto pan = render (*withRoute (*centered, "Macro:0", "Source 1:3", "0.5"));
    const auto fixedPan = render (*graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Pan", "0.5"}, {"Source 1 Fine", "0"}}));
    REQUIRE(hasAudio (fixedPan.left));
    CHECK(pan.left == fixedPan.left);
    CHECK(pan.right == fixedPan.right);

    // A Fine route adds 99 cents per unit, and stored Fine gives 99 cents times its cube.
    const auto fine = render (*withRoute (*centered, "Macro:0", "Source 1:2", "0.125"));
    const auto fixedFine = render (*graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Pan", "0"}, {"Source 1 Fine", "0.5"}}));
    float error = 0.0F;
    for (std::size_t frame = 0; frame < StereoBlock::frames; ++frame)
        error = std::max (error, std::abs (fine.left[frame] - fixedFine.left[frame]));
    CHECK(error < 1.0e-5F);
}

TEST_CASE("chord control routes stay exact across block boundaries and immediate MIDI changes")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U, "1", "0", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "0"}, {"Filter 1 Cutoff", "0.4"},
        {"LFO 1 Level", "1"}, {"LFO 1 Frequency", "0.03"}, {"LFO 1 Wave Shape", "4"},
        {"LFO 1 Fade", "0"}, {"LFO 1 Trigger", "1"}, {"LFO 1 BPM Sync Enabled", "0"},
        {"LFO 2 Level", "1"}, {"LFO 2 Frequency", "0.05"}, {"LFO 2 Wave Shape", "4"},
        {"LFO 2 Fade", "0"}, {"LFO 2 Trigger", "1"}, {"LFO 2 BPM Sync Enabled", "0"}});
    document = withRoute (*document, "LFO 1:0", "Filter 1:0", "0.2");
    document = withRoute (*document, "Macro:0", "Filter 1:0", "0.1");
    document = withRoute (*document, "LFO 2:0", "Source 1:3", "0.3");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);

    const std::array<MidiEvent, 6> events {{
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::NoteOn, 1, 64, 100, 3},
        {MidiEvent::Type::NoteOn, 15, 67, 100, 4},
        {MidiEvent::Type::NoteOn, 16, 71, 100, 5},
        {MidiEvent::Type::ControlChange, 17, 0, 0, 2, 74, 110},
        {MidiEvent::Type::ChannelPressure, 31, 0, 0, 3, 0, 80}}};
    const auto render = [&] (const std::size_t size)
    {
        PresetProcessor processor (*compiled.preset, 48000.0);
        std::vector<float> samples;
        std::size_t frame = 0;
        while (frame < 2048)
        {
            const auto count = std::min (size, 2048 - frame);
            std::vector<MidiEvent> blockEvents;
            for (auto event : events)
                if (event.sampleOffset >= frame && event.sampleOffset < frame + count)
                {
                    event.sampleOffset -= frame;
                    blockEvents.push_back (event);
                }
            StereoBlock block;
            processor.processBlock (block, blockEvents.data(), blockEvents.size(), count);
            samples.insert (samples.end(), block.left.begin(), block.left.begin() + count);
            frame += count;
        }
        return samples;
    };
    const auto reference = render (512);
    REQUIRE(rms (reference) > 0.001);
    CHECK(reference == render (1));
    CHECK(reference == render (15));
    CHECK(reference == render (16));
    CHECK(reference == render (17));
    CHECK(reference == render (511));

    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock first, repeated;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (first, events.data(), events.size());
    countAllocations = false;
    CHECK(allocationCount == 0);
    processor.reset();
    processor.processBlock (repeated, events.data(), events.size());
    CHECK(first.left == repeated.left);
    CHECK(first.right == repeated.right);
}

TEST_CASE("the compiler accepts every historical live connection endpoint")
{
    GeneratedAssets assets;
    const auto base = graphDocument();
    std::size_t checked = 0;
    const auto check = [&] (std::string source, std::string destination)
    {
        CAPTURE(source);
        CAPTURE(destination);
        const auto document = withRoute (*base, source, destination);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 1);
        ++checked;
    };
    for (std::size_t macro = 0; macro < 5; ++macro)
    {
        const auto source = "Macro:" + std::to_string (macro);
        check (source, "Amp Envelope:0");
        check (source, "Amp Envelope:3");
        for (std::size_t envelope = 2; envelope <= 5; ++envelope)
            check (source, "Envelope " + std::to_string (envelope) + ":2");
        for (std::size_t lfo = 1; lfo <= 5; ++lfo)
        {
            check (source, "LFO " + std::to_string (lfo) + ":0");
            check (source, "LFO " + std::to_string (lfo) + ":1");
        }
        for (std::size_t sourceSlot = 1; sourceSlot <= 6; ++sourceSlot)
            check (source, "Source " + std::to_string (sourceSlot) + ":0");
        for (std::size_t multi = 1; multi <= 2; ++multi)
            check (source, "Multi-mod " + std::to_string (multi) + ":1");
    }
    for (std::size_t press = 1; press <= 4; ++press)
    {
        const auto source = "Press " + std::to_string (press) + ":0";
        check (source, "Amp Envelope:0");
        for (std::size_t math = 1; math <= 4; ++math)
            check (source, "Math " + std::to_string (math) + ":0");
    }
    for (std::size_t slide = 1; slide <= 4; ++slide)
        for (std::size_t lfo = 1; lfo <= 5; ++lfo)
            check ("Slide " + std::to_string (slide) + ":0",
                   "LFO " + std::to_string (lfo) + ":1");
    for (std::size_t lfo = 1; lfo <= 5; ++lfo)
        for (std::size_t sourceSlot = 1; sourceSlot <= 6; ++sourceSlot)
            check ("LFO " + std::to_string (lfo) + ":0",
                   "Source " + std::to_string (sourceSlot) + ":2");
    CHECK(checked == 190);
}

TEST_CASE("the compiler keeps every downstream installed route endpoint live")
{
    const GeneratedAssets assets;
    const auto granular = [&] (std::size_t source)
    {
        auto document = graphEdit (
            *graphDocument(),
            "Source " + std::to_string (source) + " Type", "3");
        const auto choice = preset::planSamplerInstrumentChoice (
            *document, source, granularId, "Generated");
        REQUIRE(choice.valid());
        const auto changed = preset::apply (*document, choice.plan);
        REQUIRE(changed.valid());
        return changed.document;
    };
    const std::array<std::tuple<const char*, const char*, std::size_t>, 26> pairs {{
        {"Amp Envelope:0", "Filter 1:0", 0},
        {"Slide 1:0", "Source 1:15", 1},
        {"Slide 1:0", "Source 1:24", 1},
        {"Slide 1:0", "Source 1:16", 1},
        {"Slide 1:0", "Source 1:17", 1},
        {"Slide 1:0", "Source 1:8", 0},
        {"Multi-mod 1:0", "Source 1:20", 1},
        {"Macro:0", "Source 2:15", 2},
        {"Envelope 2:0", "Source 2:16", 2},
        {"Lift 2:0", "Source 1:1", 0},
        {"Lift 1:0", "Source 1:1", 0},
        {"Slide 1:0", "Math 1:1", 0},
        {"Press 1:0", "Math 1:1", 0},
        {"LFO 4:0", "Source 1:15", 1},
        {"Macro:2", "Source 1:16", 1},
        {"Slide 1:0", "Source 2:15", 2},
        {"Macro:0", "Source 1:15", 1},
        {"Slide 1:0", "Source 1:1", 0},
        {"Math 1:0", "Source 1:16", 1},
        {"Macro:1", "Math 2:1", 0},
        {"Press 1:0", "Source 1:17", 1},
        {"LFO 2:0", "Source 1:23", 1},
        {"Slide 1:0", "Source 1:25", 1},
        {"Macro:0", "Source 2:21", 2},
        {"Macro:1", "Source 1:19", 1},
        {"LFO 5:0", "Source 1:5", 0},
    }};
    for (const auto& [source, destination, granularSource] : pairs)
    {
        CAPTURE(source);
        CAPTURE(destination);
        const auto base = granularSource == 0
            ? graphDocument() : granular (granularSource);
        const auto document = withRoute (*base, source, destination, "0.5");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 1);
    }
    const auto effectBase = graphEffect (
        *graphDocument(), 3, preset::EffectType::BigReverb);
    const auto effectRoute = withRoute (
        *effectBase, "Macro:2", "Effect 3:49", "0.5");
    const auto effect = compileRuntimePreset (*effectRoute, assets);
    REQUIRE_MESSAGE(effect.preset, effect.errorMessage (*effectRoute));
    CHECK(effect.preset->modulationRouteCount == 1);
    const auto dampingRoute = withRoute (
        *effectBase, "Macro:2", "Effect 3:51", "0.5");
    const auto damping = compileRuntimePreset (*dampingRoute, assets);
    REQUIRE_MESSAGE(damping.preset, damping.errorMessage (*dampingRoute));
    CHECK(damping.preset->modulationRouteCount == 1);
    const auto chorusBase = graphEffect (
        *graphDocument(), 3, preset::EffectType::Chorus);
    const auto chorusRoute = withRoute (
        *chorusBase, "Macro:3", "Effect 3:16", "0.5");
    const auto chorus = compileRuntimePreset (*chorusRoute, assets);
    REQUIRE_MESSAGE(chorus.preset, chorus.errorMessage (*chorusRoute));
    CHECK(chorus.preset->modulationRouteCount == 1);
}

TEST_CASE("Equator2 dangling effect routes compile without changing their endpoints")
{
    const FixtureAssets assets;
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data/equator2-2.0.11/evidence/mpe-init-dangling-routes";
    const std::array<std::pair<const char*, std::size_t>, 5> fixtures {{
        {"r01-slot1-slot2-chorus-routes.equatorpreset", 12},
        {"r02-slot1-chorus-to-bitcrusher.equatorpreset", 11},
        {"r03-slot2-chorus-to-empty.equatorpreset", 10},
        {"r04-route-add-lfo1-source1-wavetable-position.equatorpreset", 11},
        {"r05-source1-wavetable-to-noise.equatorpreset", 10}}};
    for (const auto& [name, count] : fixtures)
    {
        CAPTURE(name);
        std::ifstream file (root / name, std::ios::binary);
        REQUIRE(file.is_open());
        const std::string bytes (std::istreambuf_iterator<char> (file), {});
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.valid());
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        CHECK(compiled.preset->modulationRouteCount == count);
        if (std::string_view (name).compare (0, 3, "r01") == 0)
        {
            CHECK(compiled.preset->modulationRoutes[7].destination == RuntimeModulationDestination::ChorusDepth);
            CHECK(compiled.preset->modulationRoutes[7].target == 0);
            CHECK(compiled.preset->modulationRoutes[8].destination == RuntimeModulationDestination::ChorusDepth);
            CHECK(compiled.preset->modulationRoutes[8].target == 1);
        }
        CHECK(*parsed.document->bytes() == bytes);
    }
    auto base = graphEffect (*graphDocument(), 1, preset::EffectType::Bitcrusher);
    const auto dangling = withRoute (*base, "LFO 1:0", "Effect 1:44");
    const auto accepted = compileRuntimePreset (*dangling, assets);
    REQUIRE_MESSAGE(accepted.preset, accepted.errorMessage (*dangling));
    CHECK(accepted.preset->modulationRouteCount == 0);
    base = graphEffect (*base, 1, preset::EffectType::RoomReverb);
    const auto active = withRoute (*base, "LFO 1:0", "Effect 1:44");
    const auto live = compileRuntimePreset (*active, assets);
    REQUIRE_MESSAGE(live.preset, live.errorMessage (*active));
    REQUIRE(live.preset->modulationRouteCount == 1);
    CHECK(live.preset->modulationRoutes[0].destination == RuntimeModulationDestination::RoomReverbDelay);
    const auto unknown = withRoute (*base, "LFO 1:0", "Effect 1:102");
    CHECK_FALSE(compileRuntimePreset (*unknown, assets).preset);
}

TEST_CASE("all remaining effect-slot indexes compile live and ignore a different slot type")
{
    using D = solstice::synth::RuntimeModulationDestination;
    using Type = preset::EffectType;
    const GeneratedAssets assets;
    const std::array<std::pair<Type, std::vector<std::size_t>>, 9> groups {{
        {Type::RoomReverb, {44,45,46,47}},
        {Type::BigReverb, {48,52,53,54,55,56}},
        {Type::Filter, {58,59,60,61,62,63,64,65,66,67,121}},
        {Type::ModelDist, {75,76,77,78,79,80}},
        {Type::Eq, {81,82,83,84,86,87,88,89,90,91,92,93,94,95}},
        {Type::Flanger, {96,97,98,99,100,101}},
        {Type::Phaser, {104,105,106,107,108}},
        {Type::NoiseGate, {110,111,112,113,114,115,116,117}},
        {Type::UtilityGain, {119,120}}}};
    for (const auto& [type, indexes] : groups)
    {
        const auto base = graphEffect (*graphDocument (0x01U), 1, type);
        for (const auto index : indexes)
        {
            CAPTURE(index);
            const auto endpoint = "Effect 1:" + std::to_string (index);
            const auto route = withRoute (*base, "Macro:0", endpoint, "0.5");
            const auto compiled = compileRuntimePreset (*route, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*route));
            REQUIRE(compiled.preset->modulationRouteCount == 1);
            const auto& runtime = compiled.preset->modulationRoutes[0];
            CHECK(runtime.destination == solstice::synth::effectSlotDestination (index));
            CHECK(solstice::synth::effectSlotIndex (runtime.destination) == index);
            CHECK(runtime.target == 0);
            CHECK(runtime.macro.scope == solstice::synth::MacroRouteScope::Global);
            const auto wrong = graphEffect (*base, 1, type == Type::RoomReverb ? Type::BigReverb : Type::RoomReverb);
            const auto dangling = withRoute (*wrong, "Macro:0", endpoint, "0.5");
            const auto inactive = compileRuntimePreset (*dangling, assets);
            REQUIRE_MESSAGE(inactive.preset, inactive.errorMessage (*dangling));
            CHECK(inactive.preset->modulationRouteCount == 0);
        }
    }
    CHECK(solstice::synth::effectSlotDestination (102) == static_cast<D> (solstice::synth::runtimeDestinationCount));
}

TEST_CASE("Ring Modulator Mixer Gain routes each bus and keeps per-voice send values")
{
    const GeneratedAssets assets;
    constexpr std::array<const char*, 5> buses {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"};
    for (std::size_t bus = 0; bus < buses.size(); ++bus)
    {
        CAPTURE(bus);
        const auto base = graphDocument (0x03U, "1", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 Ring Mod Source", "1"}, {"Source 1 Ring Mod Amount", "1"},
            {"Ring Mod to Filter 1 Mixer Gain", "0"}, {"Ring Mod to Filter 2 Mixer Gain", "0"},
            {"Ring Mod to FX 1 Mixer Gain", "0"}, {"Ring Mod to FX 2 Mixer Gain", "0"},
            {"Ring Mod to Dry Mixer Gain", "0"},
            {"Input 1 to Dry Mixer Gain", "1"}, {"Input 2 to Dry Mixer Gain", "1"}});
        const auto endpoint = "Ring Modulator Mixer Gain:" + std::to_string (bus);
        const auto route = withRoute (*base, "Strike 1:0", endpoint);
        const auto compiled = compileRuntimePreset (*route, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*route));
        REQUIRE(compiled.preset->modulationRouteCount == 1);
        CHECK(compiled.preset->modulationRoutes[0].parameter == bus);
        const auto control = withRoute (*base, "Strike 1:0", endpoint, "0");
        const auto quiet = compileRuntimePreset (*control, assets);
        REQUIRE(quiet.preset);
        const auto active = renderGraph (*compiled.preset);
        CHECK(hasAudio (active.left));
        CHECK(! hasAudio (renderGraph (*quiet.preset).left));
        if (bus == 4)
        {
            const MidiEvent soft {MidiEvent::Type::NoteOn, 16, 60, 1};
            const auto low = renderGraph (*compiled.preset, &soft, 1);
            CHECK(rms (active.left) > 5.0 * rms (low.left));
        }
    }
}

TEST_CASE("per-note Big Reverb mix averages voices through the effect release tail")
{
    const GeneratedAssets assets;
    auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Slide Absolute To Relative Mode Enabled", "0"}, {"Amp Envelope Release", "0"},
        {"Effect Modulation Mode", "3"}});
    base = graphEffect (*base, 1, preset::EffectType::BigReverb);
    base = graphEdit (*base, "Effect 1 Big Reverb Dry / Wet", "0");
    const auto route = withRoute (*base, "Slide 1:0", "Effect 1:57");
    const auto compiled = compileRuntimePreset (*route, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*route));
    const auto fixed = graphEdit (*base, "Effect 1 Big Reverb Dry / Wet", "1");
    const auto reference = compileRuntimePreset (*fixed, assets);
    REQUIRE(reference.preset);
    const auto quiet = compileRuntimePreset (*base, assets);
    REQUIRE(quiet.preset);
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 127},
        {MidiEvent::Type::NoteOn, 16, 60, 127, 1},
        {MidiEvent::Type::NoteOff, 700, 60, 0, 1}};
    const auto held = routeTimeline (*compiled.preset, 16000, events);
    const auto expected = routeTimeline (*reference.preset, 16000, events);
    const auto dry = routeTimeline (*quiet.preset, 16000, events);
    CHECK(held.left == expected.left);
    CHECK(held.right == expected.right);
    double tail = 0.0;
    for (std::size_t frame = 1500; frame < 16000; ++frame)
        tail += std::abs (held.left[frame] - dry.left[frame]);
    CHECK(tail > 0.01);

    const std::vector<MidiEvent> chord {
        {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 127},
        {MidiEvent::Type::ControlChange, 1, 0, 0, 2, 74, 32},
        {MidiEvent::Type::NoteOn, 16, 60, 127, 1},
        {MidiEvent::Type::NoteOn, 16, 64, 127, 2},
        {MidiEvent::Type::NoteOff, 700, 60, 0, 1},
        {MidiEvent::Type::NoteOff, 900, 64, 0, 2}};
    const auto both = routeTimeline (*compiled.preset, 16000, chord);
    const auto reversed = std::vector<MidiEvent> {
        {MidiEvent::Type::ControlChange, 0, 0, 0, 2, 74, 32},
        {MidiEvent::Type::ControlChange, 1, 0, 0, 1, 74, 127},
        chord[3], chord[2],
        chord[4], chord[5]};
    const auto order = routeTimeline (*compiled.preset, 16000, reversed);
    CHECK(both.left == order.left);
}

TEST_CASE("shared effect mix feedback uses the applied value through release and tail")
{
    const GeneratedAssets assets;
    auto base = graphDocument(0x01U, "1", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Slide Absolute To Relative Mode Enabled", "0"}, {"Amp Envelope Release", "0"}});
    base = graphEffect(*base, 1, preset::EffectType::BigReverb);
    base = graphEdit(*base, "Effect 1 Big Reverb Dry / Wet", "0");
    const auto routed = withRoute(*base, "Slide 1:0", "Effect 1:57");
    const auto compiled = compileGraph(*routed, assets);
    const auto fixed = compileGraph(*graphEdit(*base, "Effect 1 Big Reverb Dry / Wet", "1"), assets);
    const auto inactive = compileGraph(*graphEdit(*routed, "Effect 1 Enabled", "0"), assets);
    const auto mismatched = compileGraph(*graphEffect(*routed, 1, preset::EffectType::Bitcrusher), assets);

    constexpr MidiEvent slide {
        MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 127};
    constexpr MidiEvent note {
        MidiEvent::Type::NoteOn, 16, 60, 127, 1};
    constexpr MidiEvent off {
        MidiEvent::Type::NoteOff, 0, 60, 0, 1};
    const std::array firstEvents {slide, note};
    auto processor = std::make_unique<PresetProcessor>(*compiled, 48000.0);
    auto fixedProcessor = std::make_unique<PresetProcessor>(*fixed, 48000.0);
    StereoBlock output, expected;
    bool tailHeard = false;
    for (std::size_t block = 0; block < 12; ++block)
    {
        const MidiEvent* events = block == 0
            ? firstEvents.data() : block == 2 ? &off : nullptr;
        const auto eventCount = block == 0 ? firstEvents.size() : block == 2 ? 1U : 0U;
        allocationCount = 0;
        countAllocations = true;
        processor->processBlock(output, events, eventCount, StereoBlock::frames);
        const auto destination = processor->liveDestination();
        countAllocations = false;
        CHECK(allocationCount == 0);
        fixedProcessor->processBlock(expected, events, eventCount, StereoBlock::frames);
        CHECK(output.left == expected.left);
        CHECK(output.right == expected.right);
        const auto& mix = destination.effectMixes[0];
        REQUIRE(mix.type == static_cast<std::uint8_t>(preset::EffectType::BigReverb));
        REQUIRE(mix.mix.has_value());
        CHECK(*mix.mix == doctest::Approx(1.0F));
        CHECK_FALSE(mix.rightMix.has_value());
        if (block >= 3)
            tailHeard = tailHeard || hasAudio(output.left);
    }
    CHECK(tailHeard);

    processor->reset();
    CHECK(processor->liveDestination().effectMixes[0].type == 0);
    CHECK_FALSE(processor->liveDestination().effectMixes[0].mix.has_value());
    for (const auto* runtime : {inactive.get(), mismatched.get()})
    {
        auto other = std::make_unique<PresetProcessor>(*runtime, 48000.0);
        other->processBlock(output, firstEvents.data(), firstEvents.size());
        CHECK(other->liveDestination().effectMixes[0].type == 0);
        CHECK_FALSE(other->liveDestination().effectMixes[0].mix.has_value());
        CHECK_FALSE(other->liveDestination().effectMixes[0].rightMix.has_value());
    }
}

TEST_CASE("Room Reverb mix follows the newest Slide and holds it through release")
{
    const GeneratedAssets assets;
    auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Slide Absolute To Relative Mode Enabled", "1"}, {"Amp Envelope Release", "0"}});
    base = graphEffect (*base, 1, preset::EffectType::RoomReverb);
    base = graphEdit (*base, "Effect 1 Room Reverb Dry / Wet", "0.25");
    const auto route = withRoute (*base, "Slide 1:0", "Effect 1:47", "0.5");
    const auto active = compileRuntimePreset (*route, assets);
    const auto neutral = compileRuntimePreset (*base, assets);
    const auto dry = compileRuntimePreset (
        *graphEdit (*base, "Effect 1 Room Reverb Dry / Wet", "0"), assets);
    REQUIRE_MESSAGE(active.preset, active.errorMessage (*route));
    REQUIRE(neutral.preset);
    REQUIRE(dry.preset);
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::ControlChange, 4096, 0, 0, 2, 74, 112},
        {MidiEvent::Type::NoteOn, 8192, 67, 100, 3},
        {MidiEvent::Type::ControlChange, 12288, 0, 0, 3, 74, 32},
        {MidiEvent::Type::NoteOff, 16384, 60, 64, 2},
        {MidiEvent::Type::NoteOff, 20480, 67, 64, 3}};
    const auto actual = routeTimeline (*active.preset, 32000, events);
    const auto quarter = routeTimeline (*neutral.preset, 32000, events);
    const auto zero = routeTimeline (*dry.preset, 32000, events);
    CHECK_FALSE(std::equal (actual.left.begin() + 4096, actual.left.begin() + 8192,
                            quarter.left.begin() + 4096));
    CHECK(std::equal (actual.left.begin() + 8192, actual.left.begin() + 12288,
                      quarter.left.begin() + 8192));
    CHECK(std::equal (actual.left.begin() + 12288, actual.left.end(), zero.left.begin() + 12288));
    CHECK(std::equal (actual.right.begin() + 12288, actual.right.end(), zero.right.begin() + 12288));
    CHECK_FALSE(std::equal (quarter.left.begin() + 24576, quarter.left.end(), zero.left.begin() + 24576));
}

TEST_CASE("Room Reverb Slide-only Mix honors every effect modulation mode")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* mode, const char* weight)
    {
        auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"},
            {"Source 1 to FX 1 Mixer Gain", "1"},
            {"Slide Absolute To Relative Mode Enabled", "1"},
            {"Effect Modulation Mode", mode}});
        base = graphEffect (*base, 1, preset::EffectType::RoomReverb);
        base = graphEdit (*base, "Effect 1 Room Reverb Dry / Wet", "0.25");
        const auto route = withRoute (*base, "Slide 1:0", "Effect 1:47", weight);
        const auto compiled = compileRuntimePreset (*route, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*route));
        return *compiled.preset;
    };
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::ControlChange, 1, 0, 0, 2, 74, 112},
        {MidiEvent::Type::NoteOn, 4096, 67, 100, 3},
        {MidiEvent::Type::ControlChange, 4097, 0, 0, 3, 74, 32}};
    const auto recent = routeTimeline (compile ("0", "0.5"), 8192, events);
    const auto lowest = routeTimeline (compile ("1", "0.5"), 8192, events);
    const auto highest = routeTimeline (compile ("2", "0.5"), 8192, events);
    const auto average = routeTimeline (compile ("3", "0.5"), 8192, events);
    const auto neutral = routeTimeline (compile ("3", "0"), 8192, events);

    CHECK_FALSE(recent.left == lowest.left);
    CHECK(recent.left == highest.left);
    CHECK_FALSE(average.left == recent.left);
    CHECK_FALSE(average.left == lowest.left);
    CHECK_FALSE(average.left == neutral.left);
}

TEST_CASE("Room Reverb selects the lower note's Press with or without a Slide route")
{
    const GeneratedAssets assets;
    auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Slide Absolute To Relative Mode Enabled", "1"},
        {"Effect Modulation Mode", "1"}});
    base = graphEffect (*base, 1, preset::EffectType::RoomReverb);
    base = graphEdit (*base, "Effect 1 Room Reverb Dry / Wet", "0.25");
    const auto press = withRoute (*base, "Press 1:0", "Effect 1:47", "0.5");
    const auto mixed = withRoute (*press, "Slide 1:0", "Effect 1:47", "0.125");
    const auto fixed = compileRuntimePreset (
        *graphEdit (*base, "Effect 1 Room Reverb Dry / Wet", "0.75"), assets);
    REQUIRE(fixed.preset);
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::ChannelPressure, 1, 0, 0, 2, 0, 127},
        {MidiEvent::Type::NoteOn, 4096, 67, 100, 3},
        {MidiEvent::Type::ControlChange, 4608, 0, 0, 3, 74, 127}};
    const auto expected = routeTimeline (*fixed.preset, 8192, events);
    for (const auto& document : {press, mixed})
    {
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        const auto actual = routeTimeline (*compiled.preset, 8192, events);
        CHECK(actual.left == expected.left);
        CHECK(actual.right == expected.right);
    }
}

TEST_CASE("live remaining effect controls and Ring sends allocate nothing on the audio thread")
{
    using Type = preset::EffectType;
    const GeneratedAssets assets;
    auto base = graphDocument (0x01U);
    const std::array<std::pair<Type, std::size_t>, 9> effects {{
        {Type::RoomReverb, 44}, {Type::BigReverb, 48}, {Type::ModelDist, 75},
        {Type::Eq, 81}, {Type::Filter, 58}, {Type::Flanger, 96},
        {Type::Phaser, 104}, {Type::NoiseGate, 115}, {Type::UtilityGain, 119}}};
    for (std::size_t slot = 0; slot < effects.size(); ++slot)
    {
        base = graphEffect (*base, slot + 1, effects[slot].first);
        base = withRoute (*base, "Macro:0",
            "Effect " + std::to_string (slot + 1) + ":" + std::to_string (effects[slot].second), "0.5");
    }
    base = withRoute (*base, "Macro:0", "Ring Modulator Mixer Gain:4", "0.5");
    const auto compiled = compileRuntimePreset (*base, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*base));
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock block;
    processor.processBlock (block, &graphNote, 1);
    PerformanceSnapshot performance;
    performance.macro1 = 1.0F;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (block, nullptr, 0, block.frames, performance);
    countAllocations = false;
    CHECK(allocationCount == 0);
}

TEST_CASE("Equator2 saved 2.0.11 fixtures compile and play with generated assets")
{
    const FixtureAssets assets;
    const auto root = std::filesystem::path (SOLSTICE_SOURCE_DIR) / "test-data/equator2-2.0.11";
    std::vector<std::filesystem::path> files {root / "init-mpe.equatorpreset"};
    for (const auto& directory : std::filesystem::directory_iterator (root / "evidence"))
    {
        const auto name = directory.path().filename().string();
        if (! directory.is_directory() || name.compare (0, 4, "mpe-") != 0
            || name == "mpe-init-route-indexes")
            continue;
        for (const auto& file : std::filesystem::directory_iterator (directory))
            if (file.path().extension() == ".equatorpreset")
                files.push_back (file.path());
    }
    std::sort (files.begin(), files.end());
    // The four route-index inputs were generated, not saved by Equator2.
    REQUIRE(files.size() == 121);
    const std::vector<MidiEvent> notes {
        {MidiEvent::Type::NoteOn, 0, 60, 100, 1},
        {MidiEvent::Type::NoteOff, 8192, 60, 0, 1}};
    const auto play = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return routeTimeline (*compiled.preset, 12288, notes);
    };
    for (const auto& path : files)
    {
        CAPTURE(path.filename().string());
        std::ifstream file (path, std::ios::binary);
        REQUIRE(file.is_open());
        const std::string bytes (std::istreambuf_iterator<char> (file), {});
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.valid());
        const auto audio = play (*parsed.document);
        const auto level = std::hypot (rms (audio.left), rms (audio.right)) / std::sqrt (2.0);
        REQUIRE(std::isfinite (level));
        if (path.filename() == "02-source-1-enabled-off.equatorpreset"
            || path.filename() == "04-source-1-level-min.equatorpreset")
            CHECK(level == 0.0);
        else
            CHECK(level > 1.0 / 32768.0);

        if (path.filename() == "r03-slot2-chorus-to-empty.equatorpreset")
        {
            const auto& routes = parsed.document->connections();
            const auto route = std::find_if (routes.begin(), routes.end(), [] (const auto& item)
            {
                return item.source == "LFO 1:0" && item.destination == "Effect 2:13";
            });
            REQUIRE(route != routes.end());
            REQUIRE(route->weight.value == "1.0");
            const auto plan = preset::planModMatrixWeight (*parsed.document, route - routes.begin(), "0");
            REQUIRE(plan.valid());
            const auto zero = preset::apply (*parsed.document, plan.plan);
            REQUIRE(zero.valid());
            const auto control = play (*zero.document);
            CHECK(audio.left == control.left);
            CHECK(audio.right == control.right);
        }
    }
}

TEST_CASE("Chorus Depth and Stereo Width modulate live in the native rack")
{
    const GeneratedAssets assets;
    auto base = graphEffect (*graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "1"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}, {"Effect Routing Type", "1"}}), 1, preset::EffectType::Chorus);
    base = graphEdit (*base, "Effect 1 Chorus Dry / Wet", "1");
    base = graphEdit (*base, "Effect 1 Chorus Depth", "0");
    base = graphEdit (*base, "Effect 1 Chorus Stereo Width", "0");
    auto routed = withRoute (*base, "Macro:0", "Effect 1:13");
    routed = withRoute (*routed, "Macro:1", "Effect 1:15");
    const auto compiled = compileRuntimePreset (*routed, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*routed));
    REQUIRE(compiled.preset->modulationRouteCount == 2);
    CHECK(compiled.preset->modulationRoutes[0].destination == RuntimeModulationDestination::ChorusDepth);
    CHECK(compiled.preset->modulationRoutes[1].destination == RuntimeModulationDestination::ChorusStereoWidth);
    CHECK(compiled.preset->modulationRoutes[0].macro.scope == solstice::synth::MacroRouteScope::Global);
    CHECK(compiled.preset->modulationRoutes[1].macro.scope == solstice::synth::MacroRouteScope::Global);
    CHECK(compiled.preset->modulationRoutes[0].macro.index == 0);
    CHECK(compiled.preset->modulationRoutes[1].macro.index == 1);
    auto stored = graphEdit (*base, "Effect 1 Chorus Depth", "1");
    stored = graphEdit (*stored, "Effect 1 Chorus Stereo Width", "1");
    const auto fixed = compileRuntimePreset (*stored, assets);
    REQUIRE(fixed.preset);
    const auto run = [] (const RuntimePreset& preset, const PerformanceSnapshot& performance)
    {
        PresetProcessor processor (preset, 48000.0);
        StereoBlock output;
        std::array<StereoBlock, 8> blocks;
        processor.processBlock (output, &graphNote, 1, StereoBlock::frames, performance);
        for (auto& block : blocks)
            processor.processBlock (block, nullptr, 0, StereoBlock::frames, performance);
        return blocks;
    };
    PerformanceSnapshot performance;
    const auto neutral = run (*compiled.preset, performance);
    performance.macro1 = 1.0F;
    const auto depth = run (*compiled.preset, performance);
    performance.macro2 = 1.0F;
    const auto both = run (*compiled.preset, performance);
    const auto expected = run (*fixed.preset, {});
    CHECK(neutral[0].left != depth[0].left);
    CHECK(depth[0].right != both[0].right);
    for (std::size_t block = 0; block < both.size(); ++block)
    {
        CHECK(both[block].left == expected[block].left);
        CHECK(both[block].right == expected[block].right);
    }
}

TEST_CASE("FX routing feedback maps supported sources and only moves in feedback modes")
{
    const GeneratedAssets assets;
    const auto base = [] (const char* routing, const char* feedback, bool bypass = false)
    {
        return graphDocument (0x01U, "0", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
            {"Output to FX 1 Mixer Gain", "1"}, {"Output to FX 2 Mixer Gain", "1"},
            {"Output to Dry Mixer Gain", "0"}, {"Effect Routing Type", routing},
            {"Effect Routing Feedback", feedback}, {"Effects Bypass", bypass ? "1" : "0"}});
    };
    const auto render = [] (const RuntimePreset& preset, const PerformanceSnapshot& performance,
                             int bend = 8192)
    {
        PresetProcessor processor (preset, 48000.0);
        std::array<StereoBlock, 4> blocks;
        MidiEvent note = graphNote;
        note.sampleOffset = 0;
        note.channel = 1;
        MidiEvent glide {MidiEvent::Type::PitchBend, 0, 0, 0, 1, 0, bend};
        const std::array events {glide, note};
        processor.processBlock (blocks[0], events.data(), events.size(), StereoBlock::frames, performance);
        for (std::size_t block = 1; block < blocks.size(); ++block)
            processor.processBlock (blocks[block], nullptr, 0, StereoBlock::frames, performance);
        return blocks;
    };
    for (const auto routing : {"0", "1", "2", "3"})
        for (const auto bypass : {false, true})
            for (const auto source : {"Glide 1:0", "Macro:0"})
            {
                CAPTURE(routing);
                CAPTURE(bypass);
                CAPTURE(source);
                const auto document = withRoute (*base (routing, "0.5", bypass), source, "FX Routing Gain:0");
                const auto compiled = compileRuntimePreset (*document, assets);
                REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
                REQUIRE(compiled.preset->modulationRouteCount == 1);
                CHECK(compiled.preset->modulationRoutes[0].destination == RuntimeModulationDestination::EffectRoutingFeedback);
                CHECK(compiled.preset->modulationRoutes[0].source
                      == (std::string_view (source) == "Glide 1:0"
                          ? RuntimeModulationSource::Glide : RuntimeModulationSource::Macro1));
                if (std::string_view (source) == "Macro:0")
                {
                    CHECK(compiled.preset->modulationRoutes[0].macro.active);
                    CHECK(compiled.preset->modulationRoutes[0].macro.scope == solstice::synth::MacroRouteScope::Global);
                }
                CHECK(compiled.preset->effects.feedback == 0.5F);
                const auto stored = compileRuntimePreset (*base (routing, "0.5", bypass), assets);
                REQUIRE(stored.preset);
                PerformanceSnapshot performance;
                const auto neutral = render (*compiled.preset, performance);
                const auto fixed = render (*stored.preset, performance);
                CHECK(neutral[0].left == fixed[0].left);
                CHECK(neutral[3].left == fixed[3].left);
                if (std::string_view (source) == "Macro:0")
                    performance.macro1 = 0.5F;
                const auto changed = render (*compiled.preset, performance, 16383);
                const bool live = ! bypass && (std::string_view (routing) == "2" || std::string_view (routing) == "3");
                if (live)
                {
                    CHECK(changed[0].left != neutral[0].left);
                    CHECK(changed[3].left != neutral[3].left);
                }
                else
                    for (std::size_t block = 0; block < changed.size(); ++block)
                    {
                        CHECK(changed[block].left == neutral[block].left);
                        CHECK(changed[block].right == neutral[block].right);
                    }
                if (std::string_view (source) == "Macro:0" && live)
                {
                    const auto full = compileRuntimePreset (*base (routing, "1"), assets);
                    REQUIRE(full.preset);
                    CHECK(changed[0].left == render (*full.preset, performance)[0].left);
                }
            }
    for (const auto source : {"Amp Envelope:0", "LFO 1:0", "Math 1:0", "Keytracking 1:0", "Slide 1:0"})
    {
        const auto document = withRoute (*base ("2", "0.5"), source, "FX Routing Gain:0");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        CHECK(compiled.preset->modulationRouteCount == 1);
    }
}

TEST_CASE("live FX routing feedback and Chorus controls allocate no audio memory")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Effect Routing Type", "2"}, {"Effect Routing Feedback", "0.5"}}), 1, preset::EffectType::Chorus);
    document = graphEdit (*document, "Effect 1 Chorus Depth", "0");
    document = withRoute (*document, "Macro:0", "FX Routing Gain:0");
    document = withRoute (*document, "Macro:0", "Effect 1:13");
    document = withRoute (*document, "Macro:1", "Effect 1:15");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock block;
    PerformanceSnapshot performance;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (block, &graphNote, 1, StereoBlock::frames, performance);
    performance.macro1 = 1.0F;
    performance.macro2 = 1.0F;
    processor.processBlock (block, nullptr, 0, StereoBlock::frames, performance);
    processor.reset();
    countAllocations = false;
    CHECK(allocationCount == 0);
}

TEST_CASE("Amp Envelope and a free LFO supply FX routing feedback")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "1"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}, {"Effect Routing Type", "3"},
        {"Effect Routing Feedback", "0"}, {"Amp Envelope Attack", "0.1"},
        {"LFO 1 Trigger", "0"}, {"LFO 1 Wave Shape", "1"}, {"LFO 1 Frequency", "0.1"}});
    const auto render = [] (const RuntimePreset& preset, bool prime)
    {
        PresetProcessor processor (preset, 48000.0);
        StereoBlock block;
        if (prime)
            for (int i = 0; i < 3; ++i)
                processor.processBlock (block);
        std::array<StereoBlock, 4> output;
        processor.processBlock (output[0], &graphNote, 1);
        for (std::size_t i = 1; i < output.size(); ++i)
            processor.processBlock (output[i]);
        return output;
    };
    const auto fixed = compileRuntimePreset (*base, assets);
    REQUIRE(fixed.preset);
    for (const auto source : {"Amp Envelope:0", "LFO 1:0"})
    {
        CAPTURE(source);
        const auto document = withRoute (*base, source, "FX Routing Gain:0");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        const bool free = std::string_view (source) == "LFO 1:0";
        const auto quiet = render (*fixed.preset, free);
        const auto routed = render (*compiled.preset, free);
        CHECK(routed[1].left != quiet[1].left);
    }
}

TEST_CASE("Slide opens a Source send that has no stored level")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"}});
    const auto routed = withRoute (*base, "Slide 1:0", "Source 1 Mixer Gain:0");
    const auto compiled = compileRuntimePreset (*routed, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*routed));
    const std::vector<MidiEvent> still {graphNote};
    const std::vector<MidiEvent> slide {
        graphNote,
        {MidiEvent::Type::ControlChange, 16, 0, 0, 1, 74, 127}};
    const auto quiet = renderGraph (*compiled.preset, still.data(), still.size());
    const auto open = renderGraph (*compiled.preset, slide.data(), slide.size());
    CHECK_FALSE((hasAudio (quiet.left) || hasAudio (quiet.right)));
    CHECK((hasAudio (open.left) || hasAudio (open.right)));
}

TEST_CASE("Poly voice count replaces the same held and releasing notes as Equator2")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* count)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Count", count}, {"Amp Envelope Release", "0.8"},
            {"Source 1 Pitch Keytracking Enabled", "1"}});
        auto result = compileRuntimePreset (*document, assets);
        REQUIRE(result.preset);
        return std::make_unique<solstice::synth::RuntimePreset> (std::move (*result.preset));
    };
    const auto two = compile ("2");
    const auto three = compile ("3");
    const auto four = compile ("4");
    const auto check = [&] (const auto& preset, std::vector<int> notes, std::vector<int> released,
                            int replaced, bool lowerLimit = false)
    {
        // Each pitch has its own channel. Silence the others to hear which notes survived.
        for (const auto solo : notes)
        {
            CAPTURE(solo);
            CAPTURE(replaced);
            auto processor = std::make_unique<PresetProcessor> (*preset, 48000.0);
            StereoBlock output;
            const auto send = [&] (MidiEvent::Type type, int note)
            {
                const auto channel = 2 + static_cast<int> (std::find (notes.begin(), notes.end(), note) - notes.begin());
                const MidiEvent event {type, 0, note, 100, channel};
                processor->processBlock (output, &event, 1);
            };
            for (std::size_t i = 0; i + 1 < notes.size(); ++i)
                send (MidiEvent::Type::NoteOn, notes[i]);
            for (const auto note : released)
                send (MidiEvent::Type::NoteOff, note);
            send (MidiEvent::Type::NoteOn, notes.back());
            if (lowerLimit)
            {
                auto next = std::make_unique<PresetProcessor> (*two, 48000.0);
                next->adoptVoicesFrom (*processor);
                processor = std::move (next);
            }
            for (const auto note : notes)
                if (note != solo)
                    send (MidiEvent::Type::AllSoundOff, note);
            processor->processBlock (output);
            CHECK(hasAudio (output.left) == (solo != replaced));
        }
    };
    check (two, {60, 67, 73}, {}, 67);
    check (two, {67, 60, 73}, {}, 67);
    check (two, {60, 67, 73}, {60}, 60);
    check (three, {60, 67, 73, 81}, {67, 60}, 60);
    check (four, {60, 67, 73, 81, 55}, {}, 67);
    check (four, {60, 73, 67, 81, 55}, {}, 73);
    check (four, {60, 67, 73, 81, 55}, {81}, 81);
    check (three, {60, 67, 73}, {}, 67, true);

    // The first middle pitch is alone on channel 3. It plays until note N + 1.
    for (int count : {8, 16})
    {
        const auto preset = compile (std::to_string (count).c_str());
        for (int notes : {count, count + 1})
        {
            auto processor = std::make_unique<PresetProcessor> (*preset, 48000.0);
            StereoBlock output;
            for (int i = 0; i < notes; ++i)
            {
                const MidiEvent note {MidiEvent::Type::NoteOn, 0, 60 + i, 100, i == 1 ? 3 : 2};
                processor->processBlock (output, &note, 1);
            }
            const MidiEvent mute {MidiEvent::Type::AllSoundOff, 0, 0, 0, 2};
            processor->processBlock (output, &mute, 1);
            CHECK(hasAudio (output.left) == (notes == count));
        }
    }
}

TEST_CASE("mono Voice Mode plays the last held key on one voice")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* mode)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", mode}, {"Source 1 Pitch Keytracking Enabled", "1"}});
        auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        return *compiled.preset;
    };
    const auto on = [] (int note, std::size_t frame)
    {
        MidiEvent event {MidiEvent::Type::NoteOn, frame, note, 100};
        return event;
    };
    const auto off = [] (int note, std::size_t frame)
    {
        MidiEvent event {MidiEvent::Type::NoteOff, frame, note, 0};
        return event;
    };
    const auto retrigger = compile ("1");
    const auto legato = compile ("2");
    const auto poly = compile ("0");
    CHECK(retrigger.voiceMode == solstice::synth::VoiceMode::MonoRetrigger);
    CHECK(legato.voiceMode == solstice::synth::VoiceMode::MonoLegato);

    const std::array chord {on (60, 16), on (64, 16), on (67, 16)};
    const std::array last {on (67, 16)};
    const auto single = renderGraph (retrigger, last.data(), last.size());
    REQUIRE(hasAudio (single.left));
    CHECK(renderGraph (retrigger, chord.data(), chord.size()).left == single.left);
    CHECK(renderGraph (legato, chord.data(), chord.size()).left == single.left);
    CHECK(renderGraph (poly, chord.data(), chord.size()).left != single.left);

    // A release of the sounding key returns to the key that is still held.
    const std::array back {on (60, 16), on (67, 100), off (67, 200)};
    const std::array again {on (60, 16), on (67, 100), on (60, 200)};
    CHECK(renderGraph (retrigger, back.data(), back.size()).left
          == renderGraph (retrigger, again.data(), again.size()).left);

    // Legato changes the key without a new attack. Retrigger starts the voice again.
    const std::array first {on (60, 16)};
    const std::array move {on (60, 16), on (67, 200)};
    const auto alone = renderGraph (legato, first.data(), first.size());
    const auto moved = renderGraph (legato, move.data(), move.size());
    const auto restarted = renderGraph (retrigger, move.data(), move.size());
    CHECK(std::equal (alone.left.begin(), alone.left.begin() + 200, moved.left.begin()));
    CHECK_FALSE(std::equal (moved.left.begin() + 200, moved.left.end(), restarted.left.begin() + 200));
    CHECK(hasAudio (moved.left));
}

TEST_CASE("Mono Retrigger fades the held voice across a block before restarting")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x01U, "1", "0", "0", {
        {"Voice Mode", "1"}, {"Source 1 Pitch Keytracking Enabled", "1"},
        {"Amp Envelope Attack", "0"}, {"Portamento Duration", "0.25"}});
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    constexpr std::size_t change = 4080;
    const MidiEvent first {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    const MidiEvent second {MidiEvent::Type::NoteOn, change, 72, 100, 3};
    const auto held = routeTimeline (*compiled.preset, 4608, {first});
    const auto moved = routeTimeline (*compiled.preset, 4608, {first, second});
    auto shifted = first;
    shifted.sampleOffset = 256;
    const auto other = routeTimeline (*compiled.preset, 4608, {shifted, second});
    REQUIRE(moved.left[change] != other.left[change]);
    for (std::size_t i = 0; i < 48; ++i)
    {
        const auto gain = static_cast<float> (48 - i) / 48.0F;
        CHECK(moved.left[change + i] == doctest::Approx (held.left[change + i] * gain).epsilon (0.00001));
    }
    CHECK(std::equal (moved.left.begin() + change + 48, moved.left.end(),
                      other.left.begin() + change + 48));
    CHECK(std::any_of (moved.left.begin() + change + 48, moved.left.end(),
                       [] (float sample) { return std::abs (sample) > 0.001F; }));

    const auto last = routeTimeline (*compiled.preset, 4608, {
        first, {MidiEvent::Type::NoteOn, change, 67, 100, 4},
        {MidiEvent::Type::NoteOn, change + 20, 72, 100, 3}});
    CHECK(last.left == moved.left);

    const auto released = routeTimeline (*compiled.preset, 4608, {
        first, second, {MidiEvent::Type::NoteOff, change + 10, 60, 0, 2},
        {MidiEvent::Type::NoteOff, change + 20, 72, 0, 3}});
    CHECK(std::all_of (released.left.begin() + change + 48, released.left.end(),
                       [] (float sample) { return sample == 0.0F; }));
}

TEST_CASE("Mono Retrigger holds a routed attack only for a pitch glide")
{
    const GeneratedAssets assets;
    const auto onset = [&] (const char* duration, int note, const char* attack = "0")
    {
        auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", "1"}, {"Source 1 Pitch Keytracking Enabled", "1"},
            {"Output to Dry Mixer Gain", "0"}, {"Amp Envelope Attack", attack},
            {"Portamento Duration", duration}});
        document = withRoute (*document, "Amp Envelope:0", "Output Mixer Gain:2", "1");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        const auto result = routeTimeline (*compiled.preset, 4608, {
            {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
            {MidiEvent::Type::NoteOn, 4080, note, 100, 3}});
        const auto start = result.left.begin() + 4080;
        return std::find_if (start + 48, result.left.end(),
                             [] (float sample) { return sample != 0.0F; }) - start;
    };
    CHECK(onset ("0.25", 72) == 128);
    CHECK(onset ("0.25", 48) == 128);
    CHECK(onset ("0.02", 72) == 64);
    CHECK(onset ("0.25", 72, "0.01") == 256);
    CHECK(onset ("0", 72) < 64);
    CHECK(onset ("0.25", 60) < 64);
}

TEST_CASE("Portamento Duration changes mono legato pitch motion")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* duration)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", "2"},
            {"Source 1 Pitch Keytracking Enabled", "1"},
            {"Portamento Duration", duration}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        return *compiled.preset;
    };
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100},
        {MidiEvent::Type::NoteOn, 12000, 72, 100},
        {MidiEvent::Type::NoteOff, 60000, 72, 0},
        {MidiEvent::Type::NoteOff, 60001, 60, 0}};
    const auto noGlide = routeTimeline (compile ("0"), 96000, events);
    const auto glide = routeTimeline (compile ("0.5"), 96000, events);

    CHECK_FALSE(noGlide.left == glide.left);
}

TEST_CASE("Portamento Duration changes mono retrigger pitch motion")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* duration)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", "1"},
            {"Source 1 Pitch Keytracking Enabled", "1"},
            {"Portamento Duration", duration}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        return *compiled.preset;
    };
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100},
        {MidiEvent::Type::NoteOn, 12000, 72, 100},
        {MidiEvent::Type::NoteOff, 60000, 72, 0},
        {MidiEvent::Type::NoteOff, 60001, 60, 0}};
    const auto noGlide = routeTimeline (compile ("0"), 96000, events);
    const auto glide = routeTimeline (compile ("0.5"), 96000, events);

    CHECK_FALSE(noGlide.left == glide.left);
}

TEST_CASE("standalone source processing keeps portamento ramp behavior")
{
    SourceProcessorConfig config;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    const auto renderPortamento = [&] (const float duration)
    {
        config.portamentoDuration = duration;
        auto transfer = MidiEvent {MidiEvent::Type::NoteOn, 12000, 72, 100};
        transfer.presetVoice = 0;
        transfer.monoTransfer = true;
        return render (config, {
            {MidiEvent::Type::NoteOn, 0, 60, 100}, transfer}, 48000);
    };

    const auto noGlide = renderPortamento (0.0F);
    const auto glide = renderPortamento (0.5F);
    CHECK_FALSE(noGlide.left == glide.left);
}

TEST_CASE("Portamento eases into the glide rate and stops at the target in both mono modes")
{
    for (const auto rate : {48000U, 96000U})
    {
        for (const bool legato : {false, true})
        {
            CAPTURE(rate);
            CAPTURE(legato);
            SourceProcessorConfig config;
            // Both settings give 62.5 ms at the default 120 BPM.
            config.portamentoSync = legato;
            config.portamentoDuration = legato ? 0.25F : 0.184201575F;
            const auto change = rate / 10;
            MidiEvent up {MidiEvent::Type::NoteOn, change, 72, 100};
            up.presetVoice = 0;
            up.monoTransfer = true;
            up.legato = legato;
            auto down = up;
            down.sampleOffset += change;
            down.note = 60;
            const auto audio = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 100}, up, down},
                                       3 * change, rate);
            const auto hz = [&] (unsigned start, unsigned ms)
            {
                return frequency (audio.left.data() + start + ms * rate / 1000, 12 * rate / 1000, rate);
            };
            // The pitch already moves before 20 ms, but is still below the target at 62.5 ms.
            CHECK(hz (change, 12) == doctest::Approx (276.0).epsilon (0.02));
            CHECK(hz (change, 60) == doctest::Approx (437.0).epsilon (0.025));
            CHECK(hz (change, 88) == doctest::Approx (523.25).epsilon (0.001));
            CHECK(hz (2 * change, 60) == doctest::Approx (314.0).epsilon (0.025));
            CHECK(hz (2 * change, 88) == doctest::Approx (261.63).epsilon (0.001));
        }
    }
}

TEST_CASE("Portamento Sync follows the host tempo")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* sync)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", "2"},
            {"Source 1 Pitch Keytracking Enabled", "1"},
            {"Portamento Duration", "0.5"},
            {"Portamento Sync", sync}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        return *compiled.preset;
    };
    const auto synced = compile ("1");
    const auto free = compile ("0");
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100},
        {MidiEvent::Type::NoteOn, 12000, 72, 100}};
    PerformanceSnapshot at120Tempo;
    at120Tempo.tempoBpm = 120.0;
    auto at60Tempo = at120Tempo;
    at60Tempo.tempoBpm = 60.0;
    const auto at120 = routeTimeline (synced, 96000, events, at120Tempo);
    const auto at60 = routeTimeline (synced, 96000, events, at60Tempo);
    const auto unsynced = routeTimeline (free, 96000, events, at120Tempo);

    CHECK(synced.sources[0].config.portamentoSync);
    CHECK_FALSE(free.sources[0].config.portamentoSync);
    CHECK_FALSE(at120.left == at60.left);
    CHECK_FALSE(at120.left == unsynced.left);
    CHECK_FALSE(at60.left == unsynced.left);
    CHECK(portamentoSyncSeconds (0.5, 60.0)
          == doctest::Approx (portamentoSyncSeconds (0.5, 120.0) * 2.0));
    CHECK(portamentoSyncSeconds (0.001, 120.0) == 0.0);
    CHECK(portamentoSyncSeconds (0.02, 120.0) == doctest::Approx (60.0 / (120.0 * 32.0)));
    CHECK(portamentoSyncSeconds (0.25, 120.0) == doctest::Approx (60.0 / (120.0 * 8.0)));
    CHECK(portamentoSyncSeconds (0.3, 120.0) == doctest::Approx (60.0 / (120.0 * 6.0)));
    CHECK(portamentoSyncSeconds (0.5, 120.0) == doctest::Approx (2.0 / 3.0 * 60.0 / 120.0));
    CHECK(portamentoSyncSeconds (0.6, 120.0) == doctest::Approx (4.0 / 3.0 * 60.0 / 120.0));
    CHECK(portamentoSyncSeconds (1.0, 120.0) == doctest::Approx (16.0 * 60.0 / 120.0));
}

TEST_CASE("Portamento Sync selects all 29 divisions and rounds ties to even")
{
    constexpr std::array beats {
        0.0, 1.0 / 32.0, 1.0 / 24.0, 3.0 / 64.0, 1.0 / 16.0,
        1.0 / 12.0, 3.0 / 32.0, 1.0 / 8.0, 1.0 / 6.0, 3.0 / 16.0,
        1.0 / 4.0, 1.0 / 3.0, 3.0 / 8.0, 1.0 / 2.0, 2.0 / 3.0,
        3.0 / 4.0, 1.0, 4.0 / 3.0, 1.5, 2.0, 8.0 / 3.0, 3.0, 4.0,
        16.0 / 3.0, 6.0, 8.0, 32.0 / 3.0, 12.0, 16.0};
    struct RoundingMode
    {
        int previous = std::fegetround();
        ~RoundingMode() { std::fesetround (previous); }
    } roundingMode;
    REQUIRE(roundingMode.previous >= 0);
    for (const int mode : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO})
    {
        REQUIRE(std::fesetround (mode) == 0);
        for (std::size_t index = 0; index < beats.size(); ++index)
        {
            const auto raw = static_cast<double> (index) / static_cast<double> (beats.size() - 1);
            CHECK(portamentoSyncSeconds (raw, 60.0) == doctest::Approx (beats[index]));
        }
        for (std::size_t index = 0; index + 1 < beats.size(); ++index)
        {
            const auto boundary = (static_cast<double> (2 * index + 1)) / 56.0;
            CHECK(portamentoSyncSeconds (std::nextafter (boundary, 0.0), 60.0)
                  == doctest::Approx (beats[index]));
            CHECK(portamentoSyncSeconds (std::nextafter (boundary, 1.0), 60.0)
                  == doctest::Approx (beats[index + 1]));
        }
        for (const auto& tie : {std::pair {0.125, 4U}, {0.375, 10U},
                                 {0.625, 18U}, {0.875, 24U}})
        {
            const auto raw = tie.first;
            const auto index = tie.second;
            CHECK(portamentoSyncSeconds (raw, 60.0) == doctest::Approx (beats[index]));
            const auto lower = index == 4 || index == 18 ? index - 1 : index;
            const auto upper = index == 4 || index == 18 ? index : index + 1;
            CHECK(portamentoSyncSeconds (std::nextafter (raw, 0.0), 60.0)
                  == doctest::Approx (beats[lower]));
            CHECK(portamentoSyncSeconds (std::nextafter (raw, 1.0), 60.0)
                  == doctest::Approx (beats[upper]));
        }
        CHECK(std::fegetround() == mode);
    }
    const auto infinity = std::numeric_limits<double>::infinity();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(portamentoSyncSeconds (-1.0, 60.0) == 0.0);
    CHECK(portamentoSyncSeconds (2.0, 60.0) == doctest::Approx (16.0));
    CHECK(portamentoSyncSeconds (std::numeric_limits<double>::denorm_min(), 60.0) == 0.0);
    CHECK(portamentoSyncSeconds (std::nextafter (1.0 / 64.0, 0.0), 60.0) == 0.0);
    CHECK(portamentoSyncSeconds (1.0 / 64.0, 60.0) == 0.0);
    for (const auto raw : {infinity, -infinity, nan})
        CHECK(portamentoSyncSeconds (raw, 60.0) == 0.0);
    for (const auto tempo : {0.0, -60.0, infinity, nan})
        CHECK(portamentoSyncSeconds (0.25, tempo) == doctest::Approx (0.0625));
}

TEST_CASE("Portamento Sync at zero glides instantly in both mono modes")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* mode, const char* sync, const char* duration)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Voice Mode", mode},
            {"Source 1 Pitch Keytracking Enabled", "1"},
            {"Source 1 Wavetable Unison", "0"},
            {"Amp Envelope Attack", "0"},
            {"Portamento Duration", duration},
            {"Portamento Sync", sync}});
        auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        return std::make_unique<RuntimePreset> (std::move (*compiled.preset));
    };
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100},
        {MidiEvent::Type::NoteOn, 12000, 72, 100}};
    for (const auto* mode : {"1", "2"})
    {
        const auto free = compile (mode, "0", "0");
        const auto synced = compile (mode, "1", "0");
        const auto nonzero = compile (mode, "1", "0.02");
        CHECK(synced->sources[0].config.portamentoSync);
        CHECK(synced->sources[0].config.portamentoDuration == 0.0F);
        const auto instant = routeTimeline (*free, 16000, events);
        REQUIRE(std::any_of (instant.left.begin() + 12000, instant.left.begin() + 12500,
                             [] (float sample) { return std::abs (sample) > 0.001F; }));
        const auto shortest = routeTimeline (*nonzero, 16000, events);
        CHECK_FALSE(std::equal (instant.left.begin() + 12000, instant.left.begin() + 12500,
                                shortest.left.begin() + 12000));
        for (const auto tempo : {0.0, 60.0, 120.0})
        {
            PerformanceSnapshot performance;
            performance.tempoBpm = tempo;
            const auto result = routeTimeline (*synced, 16000, events, performance);
            CHECK(result.left == instant.left);
            CHECK(result.right == instant.right);
            CHECK(portamentoSyncSeconds (0.0, tempo) == 0.0);
        }
        PerformanceSnapshot at60;
        at60.tempoBpm = 60.0;
        for (const auto& pair : {std::pair {"0", "0.001"}, {"0.25", "0.26"}, {"0.5", "0.49"},
                                 {"0.125", "0.15"}, {"0.375", "0.35"}, {"0.625", "0.65"},
                                 {"0.875", "0.85"}, {"1", "0.99"}})
        {
            const auto value = routeTimeline (*compile (mode, "1", pair.first), 16000, events, at60);
            const auto neighbor = routeTimeline (*compile (mode, "1", pair.second), 16000, events, at60);
            CHECK(value.left == neighbor.left);
            CHECK(value.right == neighbor.right);
        }
    }
}

TEST_CASE("Effect Modulation Mode selects the configured voice")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* mode)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Effect Modulation Mode", mode},
            {"Effect 1 Enabled", "1"},
            {"Effect 1 Type", "16"},
            {"Source 1 to FX 1 Mixer Gain", "1"}});
        const auto routed = withRoute (
            *document, "Press 1:0", "Effect 1:118", "0.5");
        const auto compiled = compileRuntimePreset (*routed, assets);
        REQUIRE(compiled.preset);
        return *compiled.preset;
    };
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 100, 2},
        {MidiEvent::Type::ChannelPressure, 1, 60, 100, 2, 0, 20},
        {MidiEvent::Type::NoteOn, 12000, 72, 100, 3},
        {MidiEvent::Type::ChannelPressure, 12001, 72, 100, 3, 0, 120},
        {MidiEvent::Type::NoteOff, 48000, 60, 0, 2},
        {MidiEvent::Type::NoteOff, 48000, 72, 0, 3}};
    const auto recent = routeTimeline (compile ("0"), 60000, events);
    const auto lowest = routeTimeline (compile ("1"), 60000, events);

    CHECK_FALSE(recent.left == lowest.left);
}

TEST_CASE("preset tuning adds to the source pitch without changing the note")
{
    const GeneratedAssets assets;
    const auto shifted = graphDocument (0x01U, "1", "0", "0", {
        {"Octave Shift", "-1"}, {"Transpose", "3"}, {"Fine Tune", "25"}});
    const auto direct = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Coarse", "0.0625"}, {"Fine Tune", "25"}});
    const auto tuned = compileRuntimePreset (*shifted, assets);
    const auto reference = compileRuntimePreset (*direct, assets);
    REQUIRE(tuned.preset);
    REQUIRE(reference.preset);
    CHECK(tuned.preset->sources[0].config.pitchSemitones == doctest::Approx (3.12625));
    const auto expected = renderGraph (*reference.preset);
    REQUIRE(hasAudio (expected.left));
    CHECK(renderGraph (*tuned.preset).left == expected.left);
}

TEST_CASE("Octave Shift and Transpose move the note that filter keytracking and Keytracking routes follow")
{
    const GeneratedAssets assets;
    const auto shifted = graphDocument (0x01U, "1", "0", "0", {
        {"Octave Shift", "-1"}, {"Transpose", "3"}, {"Fine Tune", "25"}});
    const auto compiled = compileRuntimePreset (*shifted, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->filters[0].keytrackingShift == -9);
    CHECK(compiled.preset->filters[1].keytrackingShift == -9);

    const auto routed = withRoute (*shifted, "Keytracking 1:0", "Source 1:0");
    const auto route = compileRuntimePreset (*routed, assets);
    REQUIRE(route.preset);
    CHECK(route.preset->noteSources->keytracking[0].noteShift == -9);
}

TEST_CASE("Filter 2 sums Slide with the live macro on the note channel")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x02U, "0", "1", "0", {
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "1"}, {"Filter 2 Cutoff", "0.5"}});
    auto routed = withRoute (*base, "Slide 1:0", "Filter 2:0", "-0.25");
    routed = withRoute (*routed, "Macro:0", "Filter 2:0", "0.25");
    const auto compiled = compileRuntimePreset (*routed, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*routed));
    // Each source event starts a new Pink Noise segment, so the reference has a note-off with no effect at the same frame.
    const MidiEvent unrelated[] {graphNote, {MidiEvent::Type::NoteOff, 257, 100, 0, 2}};
    const auto reference = renderGraph (*compiled.preset, unrelated, 2);
    REQUIRE(hasAudio (reference.left));
    MidiEvent events[] {graphNote, {MidiEvent::Type::ControlChange, 257, 0, 0, 2, 74, 127}};
    CHECK(renderGraph (*compiled.preset, events, 2).left == reference.left);
    events[1].channel = 1;
    const auto moved = renderGraph (*compiled.preset, events, 2);
    CHECK(std::equal (reference.left.begin(), reference.left.begin() + 257, moved.left.begin()));
    CHECK(moved.left != reference.left);
    const auto macro = renderGraph (*compiled.preset, PerformanceSnapshot {1.0F});
    CHECK(macro.left != reference.left);
}

TEST_CASE("Slide changes each wavetable oscillator control after the note starts")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Wavetable Unison", "0.3"}, {"Source 1 Wavetable Detune", "0.25"},
        {"Source 1 Wavetable Stereo Spread", "0.3"}});
    const MidiEvent events[] {graphNote, {MidiEvent::Type::ControlChange, 128, 0, 0, 1, 74, 127}};
    for (const auto dest : {"Source 1:6", "Source 1:7", "Source 1:8", "Source 1:9"})
    {
        CAPTURE(dest);
        const auto routed = withRoute (*base, "Slide 1:0", dest, "0.5");
        const auto compiled = compileRuntimePreset (*routed, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*routed));
        const auto still = renderGraph (*compiled.preset);
        const auto moved = renderGraph (*compiled.preset, events, 2);
        CHECK(std::equal (still.left.begin(), still.left.begin() + 128, moved.left.begin()));
        CHECK(moved.left != still.left);
    }
}

TEST_CASE("runtime Slide uses a pre-note CC74 as the relative origin")
{
    const GeneratedAssets assets;
    const auto base = withRoute (
        *graphDocument (0x01U), "Slide 1:0", "Source 1:3");
    const auto constant = withExpressionCurve (*base, "SLIDE0",
        "<NODE x=\"-1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "<NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n");
    const auto identityRuntime = compileRuntimePreset (*base, assets);
    const auto constantRuntime = compileRuntimePreset (*constant, assets);
    REQUIRE_MESSAGE(identityRuntime.preset, identityRuntime.errorMessage (*base));
    REQUIRE_MESSAGE(constantRuntime.preset, constantRuntime.errorMessage (*constant));

    const std::array<MidiEvent, 2> events {{
        {MidiEvent::Type::ControlChange, 0, 0, 0, 1, 74, 127},
        {MidiEvent::Type::NoteOn, 1, 60, 100, 1}
    }};
    const auto identity = renderGraph (
        *identityRuntime.preset, events.data(), events.size());
    const auto expected = renderGraph (
        *constantRuntime.preset, events.data(), events.size());
    CHECK(identity.left == expected.left);
    CHECK(identity.right == expected.right);
}

TEST_CASE("runtime Glide and Press capture values received before note-on")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    processor.configure (config);
    const std::array<MidiEvent, 3> events {{
        {MidiEvent::Type::PitchBend, 0, 0, 0, 2, 0, 16383},
        {MidiEvent::Type::ChannelPressure, 1, 0, 0, 2, 0, 96},
        {MidiEvent::Type::NoteOn, 2, 60, 100, 2}
    }};
    std::array<float, 8> left {}, right {};
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());
    MpeVoiceSnapshot voice;
    REQUIRE(processor.voiceSnapshot (0, voice));
    CHECK(voice.values.glide == 8191.0F / 8192.0F);
    CHECK(voice.values.press == doctest::Approx (96.0F / 127.0F));
}

TEST_CASE("runtime Press resets when the channel releases its last held note")
{
    SourceProcessor processor;
    processor.prepare (48000.0);
    SourceProcessorConfig config;
    config.source = SourceType::Sine;
    processor.configure (config);
    const std::array<MidiEvent, 4> events {{
        {MidiEvent::Type::NoteOn, 0, 60, 100, 1},
        {MidiEvent::Type::ChannelPressure, 1, 0, 0, 1, 0, 127},
        {MidiEvent::Type::NoteOff, 2, 60, 64, 1},
        {MidiEvent::Type::NoteOn, 3, 60, 100, 1}
    }};
    std::array<float, 8> left {}, right {};
    processor.processBlock (
        left.data(), right.data(), left.size(), events.data(), events.size());
    MpeVoiceSnapshot voice;
    REQUIRE(processor.voiceSnapshot (1, voice));
    CHECK(voice.active);
    CHECK(voice.values.press == 0.0F);
}

TEST_CASE("historical module connections change downstream audio")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const preset::PresetDocument& document)
    {
        const auto result = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(result.preset, result.errorMessage (document));
        return *result.preset;
    };
    const auto proves = [&] (
        const char* label,
        const std::shared_ptr<const preset::PresetDocument>& active,
        const std::shared_ptr<const preset::PresetDocument>& control,
        const std::vector<MidiEvent>& events,
        const PerformanceSnapshot& performance = {})
    {
        INFO(std::string (label));
        const auto activeRuntime = compile (*active);
        const auto controlRuntime = compile (*control);
        const auto first = renderGraph (
            activeRuntime, events.data(), events.size(), performance);
        const auto repeat = renderGraph (
            activeRuntime, events.data(), events.size(), performance);
        const auto muted = renderGraph (
            controlRuntime, events.data(), events.size(), performance);
        CHECK(first.left == repeat.left);
        CHECK(first.right == repeat.right);
        REQUIRE(std::all_of (first.left.begin(), first.left.end(),
            [] (float value) { return std::isfinite (value); }));
        REQUIRE(std::all_of (first.right.begin(), first.right.end(),
            [] (float value) { return std::isfinite (value); }));
        const bool audible = hasAudio (first.left) || hasAudio (first.right)
            || hasAudio (muted.left) || hasAudio (muted.right);
        const bool changed = first.left != muted.left || first.right != muted.right;
        REQUIRE(audible);
        CHECK(changed);
    };

    auto base = graphDocument (0x02U, "0", "1", "1", {
        {"Source 2 Level", "0"},
        {"Math 1 Mode", "5"},
        {"Math 1 Source 1 Amount", "0"},
        {"Math 1 Lag Amount", "0"}});
    auto active = withRoute (*base, "Press 1:0", "Math 1:0");
    active = withRoute (*active, "Math 1:0", "Source 2:0");
    auto control = withRoute (*base, "Press 1:0", "Math 1:0", "0");
    control = withRoute (*control, "Math 1:0", "Source 2:0");
    const std::vector<MidiEvent> pressure {
        graphNote,
        {MidiEvent::Type::ChannelPressure, 16, 0, 0, 1, 0, 127}};
    proves ("Press to Math to Source Level", active, control, pressure);

    base = graphDocument (0x01U, "1", "0", "0", {
        {"LFO 1 Level", "0"},
        {"LFO 1 Frequency", "0.1"},
        {"LFO 1 Wave Shape", "4"},
        {"LFO 1 Polarity", "1"}});
    active = withRoute (*base, "Slide 1:0", "LFO 1:1");
    active = withRoute (*active, "LFO 1:0", "Source 1:2");
    control = withRoute (*base, "Slide 1:0", "LFO 1:1", "0");
    control = withRoute (*control, "LFO 1:0", "Source 1:2");
    const std::vector<MidiEvent> slide {
        graphNote,
        {MidiEvent::Type::ControlChange, 16, 0, 0, 1, 74, 127}};
    proves ("Slide to LFO Level to Source Fine", active, control, slide);

    base = graphDocument (0x01U, "1", "0", "0", {
        {"LFO 2 Level", "0"},
        {"LFO 2 Frequency", "0.1"},
        {"LFO 2 Wave Shape", "4"},
        {"LFO 2 Polarity", "1"}});
    active = withRoute (*base, "Macro:4", "LFO 2:1");
    active = withRoute (*active, "LFO 2:0", "Source 1:2");
    control = withRoute (*base, "Macro:4", "LFO 2:1", "0");
    control = withRoute (*control, "LFO 2:0", "Source 1:2");
    proves ("Macro to LFO Level to Source Fine", active, control,
            {graphNote}, PerformanceSnapshot {0, 0, 0, 0, 1});

    base = graphDocument (0x02U, "0", "1", "1", {
        {"Source 2 Level", "0"},
        {"Envelope 4 Sustain", "0"},
        {"Envelope 4 Level", "1"}});
    active = withRoute (*base, "Macro:0", "Envelope 4:2");
    active = withRoute (*active, "Envelope 4:0", "Source 2:0");
    control = withRoute (*base, "Macro:0", "Envelope 4:2", "0");
    control = withRoute (*control, "Envelope 4:0", "Source 2:0");
    proves ("Macro to Envelope Sustain to Source Level", active, control,
            {graphNote}, PerformanceSnapshot {1, 0, 0, 0, 0});

    base = graphDocument (0x02U, "0", "1", "1", {
        {"Source 2 Level", "0"},
        {"Envelope 2 Sustain", "0"},
        {"Envelope 2 Level", "1"}});
    active = withRoute (*base, "Macro:0", "Envelope 2:2");
    active = withRoute (*active, "Envelope 2:0", "Source 2:0");
    control = withRoute (*base, "Macro:0", "Envelope 2:2", "0");
    control = withRoute (*control, "Envelope 2:0", "Source 2:0");
    proves ("Macro to Envelope 2 Sustain to Source Level", active, control,
            {graphNote}, PerformanceSnapshot {1, 0, 0, 0, 0});

    base = graphDocument (0x02U, "0", "1", "1", {
        {"Source 2 Level", "0"},
        {"Multi-mod 1 Level", "0"}});
    active = withRoute (*base, "Macro:3", "Multi-mod 1:1");
    active = withRoute (*active, "Multi-mod 1:0", "Source 2:0");
    control = withRoute (*base, "Macro:3", "Multi-mod 1:1", "0");
    control = withRoute (*control, "Multi-mod 1:0", "Source 2:0");
    proves ("Macro to Multi-mod Level to Source Level", active, control,
            {graphNote}, PerformanceSnapshot {0, 0, 0, 1, 0});

    base = graphDocument (0x01U, "1", "0", "0", {{"Source 1 Level", "0"}});
    active = withRoute (*base, "Macro:1", "Source 1:0");
    control = withRoute (*base, "Macro:1", "Source 1:0", "0");
    proves ("Macro to Source Level", active, control,
            {graphNote}, PerformanceSnapshot {0, 1, 0, 0, 0});

    base = withAmpEnvelopeOutput (*graphDocument (0x01U, "1", "0", "0", {
        {"Amp Envelope Attack", "0"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}}));
    active = withRoute (*base, "Macro:2", "Amp Envelope:0");
    control = withRoute (*base, "Macro:2", "Amp Envelope:0", "0");
    proves ("Macro to Amp Envelope Attack", active, control,
            {graphNote}, PerformanceSnapshot {0, 0, 1, 0, 0});

    base = withAmpEnvelopeOutput (*graphDocument (0x01U, "1", "0", "0", {
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Release", "0"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}}));
    active = withRoute (*base, "Macro:0", "Amp Envelope:3");
    control = withRoute (*base, "Macro:0", "Amp Envelope:3", "0");
    const std::vector<MidiEvent> release {
        graphNote,
        {MidiEvent::Type::NoteOff, 128, 60, 0, 1}};
    proves ("Macro to Amp Envelope Release", active, control,
            release, PerformanceSnapshot {1, 0, 0, 0, 0});

    active = withRoute (*base, "Press 1:0", "Amp Envelope:0");
    control = withRoute (*base, "Press 1:0", "Amp Envelope:0", "0");
    proves ("Press to Amp Envelope Attack", active, control, pressure);

    base = graphDocument (0x01U, "1", "0", "0", {
        {"LFO 3 Level", "1"},
        {"LFO 3 Frequency", "0"},
        {"LFO 3 Wave Shape", "4"},
        {"LFO 3 Polarity", "1"}});
    active = withRoute (*base, "Macro:3", "LFO 3:0");
    active = withRoute (*active, "LFO 3:0", "Source 1:2");
    control = withRoute (*base, "Macro:3", "LFO 3:0", "0");
    control = withRoute (*control, "LFO 3:0", "Source 1:2");
    proves ("Macro to LFO Frequency to Source Fine", active, control,
            {graphNote}, PerformanceSnapshot {0, 0, 0, 1, 0});
}

TEST_CASE("macro level routes target every source slot without extra output")
{
    const GeneratedAssets assets;
    for (std::size_t slot = 1; slot <= 6; ++slot)
    {
        CAPTURE(slot);
        const auto prefix = "Source " + std::to_string (slot) + " ";
        const auto base = graphDocument (
            1U << (slot - 1), "0", "0", "0");
        auto prepared = graphEdit (
            *base, prefix + "Level", "0");
        prepared = graphEdit (
            *prepared, prefix + "to Dry Mixer Gain", "1");
        const auto active = withRoute (
            *prepared, "Macro:0", "Source " + std::to_string (slot) + ":0");
        const auto control = withRoute (
            *prepared, "Macro:0", "Source " + std::to_string (slot) + ":0", "0");
        const auto compile = [&] (const preset::PresetDocument& document)
        {
            const auto result = compileRuntimePreset (document, assets);
            REQUIRE_MESSAGE(result.preset, result.errorMessage (document));
            return *result.preset;
        };
        const auto performance = PerformanceSnapshot {1, 0, 0, 0, 0};
        const auto audible = renderGraph (compile (*active), performance);
        const auto muted = renderGraph (compile (*control), performance);
        CHECK((hasAudio (audible.left) || hasAudio (audible.right)));
        CHECK_FALSE((hasAudio (muted.left) || hasAudio (muted.right)));
    }
}

TEST_CASE("inherited modulator cycles keep their stored settings")
{
    const GeneratedAssets assets;
    const auto routes =
        connection ("LFO 2:0", "Math 1:0")
        + connection ("Math 1:0", "LFO 2:0")
        + connection ("LFO 2:0", "Source 1:0");
    auto currentBytes = *graphDocument()->bytes();
    currentBytes.insert (currentBytes.find ("</MODMATRIX>"), routes);
    const auto current = preset::parse (std::move (currentBytes));
    REQUIRE(current.valid());
    const auto rejected = compileRuntimePreset (*current.document, assets);
    CHECK_FALSE(rejected.preset);

    auto olderBytes = replaceOnce (
        *graphDocument()->bytes(), "2.0.11", "2.0.9");
    olderBytes.insert (olderBytes.find ("</MODMATRIX>"), routes);
    const auto older = preset::parse (std::move (olderBytes));
    REQUIRE(older.document);
    const auto preserved = *older.document->bytes();
    const auto compiled = compileRuntimePreset (*older.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*older.document));
    CHECK(compiled.preset->modulationRouteCount == 1);
    CHECK(compiled.preset->modulationRoutes[0].source
          == RuntimeModulationSource::Lfo);
    CHECK(compiled.preset->modulationRoutes[0].destination
          == RuntimeModulationDestination::SourceLevel);
    CHECK(*older.document->bytes() == preserved);
}

TEST_CASE("LFO sync uses every measured division")
{
    static constexpr std::array<double, 17> expected {
        1.0 / 128.0, 1.0 / 96.0, 1.0 / 64.0, 1.0 / 48.0, 1.0 / 32.0,
        1.0 / 24.0, 1.0 / 16.0, 1.0 / 12.0, 1.0 / 8.0, 1.0 / 6.0,
        1.0 / 4.0, 1.0 / 3.0, 1.0 / 2.0, 2.0 / 3.0, 1.0, 1.5, 2.0};
    for (std::size_t index = 0; index < expected.size(); ++index)
        CHECK(solstice::synth::modulationSyncBeats (
                  static_cast<double> (index) / 16.0)
              == doctest::Approx (expected[index]));
    CHECK(solstice::synth::modulationSyncBeats (std::numeric_limits<double>::quiet_NaN())
          == expected.front());
}

TEST_CASE("named built-in wavetables render distinct owned waveforms")
{
    solstice::synth::LocalAssetResolver assets({}, {});
    std::vector<std::array<float, StereoBlock::frames>> renders;
    for (const char* id : {"sine", "sawtooth", "square", "triangle", "pulse", "digital_12"})
    {
        INFO(id);
        auto document = graphDocument(0x01U);
        const auto choice = preset::planWavetableChoice(*document, 1, id, "");
        REQUIRE(choice.valid());
        const auto changed = preset::apply(*document, choice.plan);
        REQUIRE(changed.valid());
        const auto compiled = compileRuntimePreset(*changed.document, assets);
        REQUIRE(compiled.preset);
        auto output = renderGraph(*compiled.preset);
        const auto repeat = renderGraph(*compiled.preset);
        CHECK(output.left == repeat.left);
        CHECK(output.right == repeat.right);
        for (const auto* channel : {&output.left, &output.right})
        {
            REQUIRE(hasAudio(*channel));
            REQUIRE(std::all_of(channel->begin(), channel->end(),
                [](float value) { return std::isfinite(value); }));
        }
        float peak = 0.0F;
        for (const auto sample : output.left)
            peak = std::max(peak, std::abs(sample));
        for (auto& sample : output.left)
            sample /= peak;
        renders.push_back(output.left);
    }
    REQUIRE(renders.size() == 6);
    // Equator2 Square reinforces Sawtooth and opposes Sine when the oscillators start together.
    const auto& square = renders[2];
    CHECK(std::inner_product(square.begin(), square.end(), renders[1].begin(), 0.0) > 0.0);
    CHECK(std::inner_product(square.begin(), square.end(), renders[0].begin(), 0.0) < 0.0);
    for (std::size_t left = 0; left < renders.size(); ++left)
        for (std::size_t right = left + 1; right < renders.size(); ++right)
            CHECK_FALSE(std::equal(renders[left].begin(), renders[left].end(), renders[right].begin(),
                [](float a, float b) { return std::abs(a - b) < 0.001F; }));
}

TEST_CASE("a level route resolves a silent wavetable before the first macro change")
{
    GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {{"Source 1 Level", "0"}});
    const auto compile = [&] (std::string_view weight)
    {
        auto bytes = *base->bytes();
        bytes.insert (bytes.find ("</MODMATRIX>"), connection ("Macro:0", "Source 1:0", weight));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        return compileRuntimePreset (*parsed.document, assets);
    };
    assets.available = false;
    REQUIRE(compile ("0").preset);
    REQUIRE(compile ("-1").preset);
    CHECK(assets.requests == 0);
    const auto blocked = compile ("0.5");
    REQUIRE_FALSE(blocked.preset);
    REQUIRE(blocked.diagnostics.size() == 1);
    CHECK(blocked.diagnostics.front().error == RuntimePresetError::MissingAsset);
    CHECK(blocked.diagnostics.front().assetId == "graph-wt");
    assets.available = true;
    const auto compiled = compile ("0.5");
    REQUIRE(compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock block;
    processor.processBlock (block, &graphNote, 1);
    CHECK_FALSE(hasAudio (block.left));
    processor.processBlock (block, nullptr, 0, StereoBlock::frames, {1.0F});
    CHECK(hasAudio (block.left));
    processor.processBlock (block);
    CHECK_FALSE(hasAudio (block.left));
}

TEST_CASE("Granular Note mode selects the velocity 127 region even on a soft strike")
{
    GeneratedAssets assets;
    auto soft = assets.audio;
    for (auto& channel : soft.channels)
        std::fill (channel.begin(), channel.end(), -0.25F);
    const SampleRegion quiet {&soft, 60, 60, 60, 0, 120};
    const SampleRegion loud {&assets.audio, 60, 60, 60, 121, 127};
    const SampleRegion alternate {&soft, 60, 60, 60, 121, 127};
    const auto play = [] (const std::vector<SampleRegion>& regions)
    {
        SourceProcessorConfig config;
        config.source = SourceType::Granular;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        config.granularSamplerIndex = 1.0F;
        return render (config, {{MidiEvent::Type::NoteOn, 0, 60, 35}}, 2048).left;
    };
    const auto expected = play ({assets.region});
    REQUIRE(rms (expected) > 0.0);
    CHECK(play ({quiet, loud, alternate}) == expected);
    CHECK(play ({loud, alternate, quiet}) == expected);
}

TEST_CASE("Granular Index selects the first, middle and last sample independently of the played note")
{
    GeneratedAssets assets;
    auto middle = assets.audio;
    auto last = assets.audio;
    for (auto& channel : middle.channels)
        std::fill (channel.begin(), channel.end(), -0.25F);
    for (auto& channel : last.channels)
        std::fill (channel.begin(), channel.end(), 0.75F);
    std::array<SampleRegion, 3> regions {{
        {&assets.audio, 60, 60, 60}, {&middle, 60, 61, 61}, {&last, 60, 62, 62}}};
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Source 3 Granular Stereo Width", "0"}, {"Source 3 Granular Note or Index", "1"}
    });
    const auto play = [&] (const char* index, bool useIndex)
    {
        const auto mode = graphEdit (*base, "Source 3 Granular Note or Index", useIndex ? "1" : "0");
        const auto doc = graphEdit (*mode, "Source 3 Granular Sampler Index", index);
        auto compiled = compileRuntimePreset (*doc, assets);
        REQUIRE(compiled.preset);
        auto& config = compiled.preset->sources[2].config;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        return render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 2048).left;
    };
    const auto first = play ("0", true);
    const auto center = play ("0.5", true);
    const auto end = play ("1", true);
    CHECK(first == play ("1", false));
    CHECK(first != center);
    REQUIRE(rms (center) > 0.0);
    CHECK(rms (end) == doctest::Approx (3.0 * rms (center)));
}

TEST_CASE("each Granular panel field changes the compiled Granular render")
{
    GeneratedAssets assets;
    std::array<DecodedAudio, 3> audio {assets.audio, assets.audio, assets.audio};
    for (std::size_t region = 0; region < audio.size(); ++region)
        for (auto& channel : audio[region].channels)
        {
            channel.resize (48000);
            for (std::size_t i = 0; i < channel.size(); ++i)
                channel[i] = static_cast<float> (
                    std::sin ((0.02 + 0.01 * static_cast<double> (region)) * static_cast<double> (i))
                    * (0.2 + 0.8 * static_cast<double> (i) / static_cast<double> (channel.size())));
        }
    std::array<SampleRegion, 3> regions {{
        {&audio[0], 60, 0, 59}, {&audio[1], 60, 60, 60}, {&audio[2], 60, 61, 127}}};
    const std::vector<std::pair<const char*, const char*>> base {
        {"Source 3 Granular Sampler Index", "0"}, {"Source 3 Granular Note or Index", "1"},
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Position", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Source 3 Granular Rate", "0.25"}, {"Source 3 Granular BPM Sync Enabled", "0"},
        {"Source 3 Granular Grain Size", "0.3"}, {"Source 3 Granular Grain Shape", "0"},
        {"Source 3 Granular Grain Tilt", "0"}, {"Source 3 Granular Stereo Width", "0"},
        {"Source 3 Granular Update Grain Pitch", "0"}, {"Source 3 Granular Pitch Random Depth", "0"}};
    auto document = graphDocument (0x04U, "0", "0", "0");
    for (const auto& [id, value] : base)
        document = graphEdit (*document, id, value);

    const auto play = [&] (const char* id, const char* value)
    {
        const auto doc = graphEdit (*document, id, value);
        auto compiled = compileRuntimePreset (*doc, assets);
        REQUIRE(compiled.preset);
        auto& config = compiled.preset->sources[2].config;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        return render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 12000);
    };
    // "a pitch bend changes the next grain when Update Grain Pitch is off" covers UPDATE PITCH, which needs a bend route.
    const auto reference = play ("Source 3 Granular Pitch Random Depth", "0");
    REQUIRE(rms (reference.left) > 0.0);
    const std::pair<const char*, const char*> changes[] {
        {"Source 3 Granular Sampler Index", "1"}, {"Source 3 Granular Note or Index", "0"},
        {"Source 3 Granular Grain Direction", "0"}, {"Source 3 Granular Scan Rate", "1"},
        {"Source 3 Granular Position", "0.6"}, {"Source 3 Granular Start Position Random Depth", "0.5"},
        {"Source 3 Granular Rate", "0.8"}, {"Source 3 Granular BPM Sync Enabled", "1"},
        {"Source 3 Granular Grain Size", "0.8"}, {"Source 3 Granular Grain Shape", "1"},
        {"Source 3 Granular Grain Tilt", "1"}, {"Source 3 Granular Pitch Random Depth", "0.5"}};
    for (const auto& [id, value] : changes)
    {
        const std::string field {id};
        CAPTURE(field);
        const auto changed = play (id, value);
        CHECK((changed.left != reference.left || changed.right != reference.right));
    }
}

TEST_CASE("Granular Stereo Width pans grains only with a random depth and keeps the mid level")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
    {
        channel.resize (65536);
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (std::sin (0.031 * static_cast<double> (i)));
    }
    std::array<SampleRegion, 1> regions {{{&assets.audio, 60, 0, 127}}};
    const auto play = [&] (const char* width, const char* startRandom)
    {
        auto doc = graphDocument (0x04U, "0", "0", "0", {
            {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Pitch Random Depth", "0"},
            {"Source 3 Granular Start Position Random Depth", startRandom},
            {"Source 3 Granular Stereo Width", width}});
        auto compiled = compileRuntimePreset (*doc, assets);
        REQUIRE(compiled.preset);
        auto& config = compiled.preset->sources[2].config;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        return render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 24000);
    };
    // Equator2 keeps every grain in the center when no random depth is set.
    const auto still = play ("1", "0");
    REQUIRE(rms (still.left) > 0.0);
    CHECK(still.left == still.right);

    const auto center = play ("0", "0.5");
    const auto wide = play ("1", "0.5");
    CHECK(wide.left != wide.right);
    double sideEnergy = 0.0, midError = 0.0;
    for (std::size_t i = 0; i < wide.left.size(); ++i)
    {
        sideEnergy += std::pow (wide.left[i] - wide.right[i], 2.0);
        midError = std::max (midError, static_cast<double> (std::abs (
            (wide.left[i] + wide.right[i]) - (center.left[i] + center.right[i]))));
    }
    CHECK(sideEnergy > 0.0);
    CHECK(midError < 1.0e-5);
}

TEST_CASE("Granular Index plays a Granular instrument region with middle C as its root")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
    {
        channel.resize (65536);
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (std::sin (0.031 * static_cast<double> (i)));
    }
    std::array<SampleRegion, 1> regions {{{&assets.audio, 72, 0, 127}}};
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Source 3 Granular Position", "0"}, {"Source 3 Granular Stereo Width", "0"}
    });
    const auto halfPeriod = [&] (bool useIndex, bool granularInstrument)
    {
        regions[0].granularInstrument = granularInstrument;
        const auto doc = graphEdit (*base, "Source 3 Granular Note or Index", useIndex ? "1" : "0");
        auto compiled = compileRuntimePreset (*doc, assets);
        REQUIRE(compiled.preset);
        auto& config = compiled.preset->sources[2].config;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        const auto left = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 8192).left;
        // Use the median distance between sign changes, so gaps between grains do not count.
        std::vector<std::size_t> gaps;
        std::size_t previous = 0;
        for (std::size_t i = 1; i < left.size(); ++i)
            if ((left[i - 1] < 0.0F) != (left[i] < 0.0F))
            {
                if (previous != 0)
                    gaps.push_back (i - previous);
                previous = i;
            }
        REQUIRE(gaps.size() > 20);
        std::nth_element (gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
        return static_cast<double> (gaps[gaps.size() / 2]);
    };
    // Note mode plays note 60 an octave below the region root of 72.
    // Index mode does not for a Granular instrument. A Sampler instrument keeps its root.
    const auto note = halfPeriod (false, true);
    CHECK(halfPeriod (true, true) == doctest::Approx (0.5 * note).epsilon (0.1));
    CHECK(halfPeriod (true, false) == doctest::Approx (note).epsilon (0.1));
}

TEST_CASE("a routed Granular index plays its region at the note pitch")
{
    GeneratedAssets assets;
    auto high = assets.audio;
    for (auto* audio : {&assets.audio, &high})
        for (auto& channel : audio->channels)
        {
            channel.resize (65536);
            const auto step = audio == &high ? 0.062 : 0.031;
            for (std::size_t i = 0; i < channel.size(); ++i)
                channel[i] = static_cast<float> (std::sin (step * static_cast<double> (i)));
        }
    // The second region is recorded one octave higher with a root one octave higher.
    std::array<SampleRegion, 2> regions {{{&assets.audio, 60, 0, 127}, {&high, 72, 0, 127}}};
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Source 3 Granular Position", "0"}, {"Source 3 Granular Stereo Width", "0"},
        {"Source 3 Granular Note or Index", "1"}
    });
    const auto crossings = [&] (float grainIndex)
    {
        auto compiled = compileRuntimePreset (*base, assets);
        REQUIRE(compiled.preset);
        auto& config = compiled.preset->sources[2].config;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = regions.size();
        // The note starts on the first region. A routed index can move the grains to another region.
        config.grainSamplerIndex = 0.0F;
        config.granularSamplerIndex = grainIndex;
        const auto left = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 8192).left;
        int count = 0;
        for (std::size_t i = 1; i < left.size(); ++i)
            count += (left[i - 1] < 0.0F) != (left[i] < 0.0F) ? 1 : 0;
        return count;
    };
    const auto first = crossings (0.0F);
    REQUIRE(first > 20);
    CHECK(static_cast<double> (crossings (1.0F)) == doctest::Approx (first).epsilon (0.1));
}

TEST_CASE("a pitch bend changes the next grain when Update Grain Pitch is off")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
    {
        channel.resize (65536);
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (std::sin (0.031 * i));
    }
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Source 3 Granular Rate", "0.1515151560306549"}, {"Source 3 Granular Grain Size", "0.4968553781509399"},
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Source 3 Granular Position", "0"}, {"Source 3 Granular Stereo Width", "0"}
    });
    auto bytes = *base->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"), connection ("Glidetracking:0", "Source 3:1"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    for (const bool update : {false, true})
    {
        const auto doc = graphEdit (*parsed.document, "Source 3 Granular Update Grain Pitch", update ? "1" : "0");
        const auto compiled = compileRuntimePreset (*doc, assets);
        REQUIRE(compiled.preset);
        const auto play = [&] (int bend)
        {
            PresetProcessor processor (*compiled.preset, 48000.0);
            std::array<float, 7 * StereoBlock::frames> samples {};
            for (std::size_t i = 0; i < samples.size(); i += StereoBlock::frames)
            {
                StereoBlock output;
                const MidiEvent event = i == 0 ? MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 100, 2}
                    : MidiEvent {MidiEvent::Type::PitchBend, 1000 - StereoBlock::frames, 0, 0, 2, 0, bend};
                processor.processBlock (output, &event, i < 1000 ? 1 : 0);
                std::copy (output.left.begin(), output.left.end(), samples.begin() + i);
            }
            return samples;
        };
        const auto held = play (8192);
        const auto bent = play (10240);
        const auto change = std::mismatch (held.begin(), held.end(), bent.begin()).first - held.begin();
        REQUIRE(change >= 1000);
        if (update)
            CHECK(change < 3000);
        else
            // The first grain sounds at frame 1. Equator2 starts the next 16 Hz grain 2999 frames later.
            CHECK(change == 3000);
    }
}

TEST_CASE("Slide and Press change the next grain on their own channel")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (i) / channel.size();
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Source 3 Granular Rate", "1"}, {"Source 3 Granular Grain Size", "0.04"},
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"LFO 1 Level", "0"}, {"LFO 1 Frequency", "0.1"}, {"LFO 1 Polarity", "1"},
        {"LFO 1 Wave Shape", "4"}, {"LFO 1 Fade", "0"}, {"LFO 1 Trigger", "1"},
        {"LFO 1 BPM Sync Enabled", "0"}
    });
    auto bytes = *base->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Slide 1:0", "LFO 1:1") + connection ("LFO 1:0", "Source 3:1", "0.25")
        + connection ("Press 1:0", "Source 3:20", "0.5"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    auto& runtime = *compiled.preset;
    REQUIRE(runtime.modulationRouteCount == 3);
    const auto unmodulated = renderGraph (runtime);
    for (const auto type : {MidiEvent::Type::ControlChange, MidiEvent::Type::ChannelPressure})
    {
        MidiEvent events[] {graphNote, {type, 120, 0, 0, 2, 74, 127}};
        CHECK(renderGraph (runtime, events, 2).left == unmodulated.left);
        events[1].channel = 1;
        const auto changed = renderGraph (runtime, events, 2);
        // Equator2 launches the next 100 Hz grain 479 frames after the first.
        CHECK(std::equal (changed.left.begin(), changed.left.begin() + 479, unmodulated.left.begin()));
        CHECK(changed.left != unmodulated.left);
        if (type == MidiEvent::Type::ControlChange)
        {
            runtime.lfo1Hz = 20.0F;
            CHECK(renderGraph (runtime, events, 2).left != changed.left);
            runtime.lfo1Hz = 4.0F;
        }
    }
}

TEST_CASE("performance routes apply the same normalized values as preset edits")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
    {
        channel.resize (32768);
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (std::sin (0.033 * i));
    }
    const auto base = graphDocument (0x05U, "0", "0", "0", {
        {"Source 1 Level", "0"}, {"Source 3 Granular Rate", "0.25"}, {"Source 3 Granular Grain Size", "0.5"},
        {"Source 3 to Filter 1 Mixer Gain", "1"}, {"Source 3 to FX 1 Mixer Gain", "0"},
        {"Filter Routing Type", "0"}, {"Input 1 to FX 1 Mixer Gain", "1"},
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.25"}, {"Filter 2 Enabled", "1"},
        {"Filter 2 Type", "9"}, {"Filter 2 Cutoff", "0"}, {"Effect Routing Type", "0"},
        {"Amp Envelope Attack", "0"}, {"Envelope 2 Attack", "0"}, {"Envelope 2 Level", "1"},
        {"Output to FX 1 Mixer Gain", "0"}, {"Output to FX 2 Mixer Gain", "0"}, {"Output to Dry Mixer Gain", "0"}
    });
    auto effects = graphEffect (*base, 5, preset::EffectType::Chorus);
    effects = graphEffect (*effects, 9, preset::EffectType::BigReverb);
    effects = graphEdit (*effects, "Effect 5 Chorus Speed", "0.125");
    effects = graphEdit (*effects, "Effect 5 Chorus Dry / Wet", "0");
    effects = graphEdit (*effects, "Effect 9 Big Reverb Dry / Wet", "0");
    // The Amp Envelope reaches the output only through output routes.
    effects = preset::parse (withAmpEnvelopeRoutes (*effects->bytes())).document;
    REQUIRE(effects);
    auto bytes = *effects->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Macro:0", "Source 1:0", "0.5") + connection ("Macro:0", "Filter 2:0", "0.25")
        + connection ("Macro:1", "Source 3:15", "0.5") + connection ("Macro:1", "Source 3:17", "-0.25")
        + connection ("Macro:2", "Amp Envelope:0", "0.015625") + connection ("Macro:2", "Envelope 2:0", "0.03125")
        + connection ("Envelope 2:0", "Filter 1:0", "0.125")
        + connection ("Macro:3", "Effect 5:14", "0.5") + connection ("Macro:4", "Effect 5:16", "0.5")
        + connection ("Macro:2", "Effect 9:57", "0.25")
        + connection ("Slide 1:0", "Effect 9:57", "0.5") + connection ("Slide 1:0", "Filter 1:0", "0.25"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    auto& runtime = *compiled.preset;
    REQUIRE(runtime.modulationRouteCount == 15);
    const PerformanceSnapshot performance {1.0F, 0.5F, 1.0F, 0.25F, 0.75F};
    const MidiEvent events[] {graphNote, {MidiEvent::Type::ControlChange, 244, 0, 0, 1, 74, 127}};
    const auto play = [&]
    {
        PresetProcessor processor (runtime, 48000.0);
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (block, events, 2, StereoBlock::frames, performance);
        countAllocations = false;
        CHECK(allocationCount == 0);
        return block.left;
    };
    const auto reference = play();
    REQUIRE(hasAudio (reference));
    for (std::size_t i = 0; i < runtime.modulationRouteCount; ++i)
    {
        CAPTURE(i);
        if (runtime.modulationRoutes[i].source == solstice::synth::RuntimeModulationSource::AmpEnvelope)
            continue;
        auto& weight = runtime.modulationRoutes[i].weight;
        const auto saved = std::exchange (weight, 0.0F);
        const auto muted = play();
        CHECK(muted != reference);
        if (runtime.modulationRoutes[i].source == solstice::synth::RuntimeModulationSource::Slide)
            CHECK(std::equal (reference.begin(), reference.begin() + 244, muted.begin()));
        weight = saved;
    }
    auto edited = graphEdit (*effects, "Source 1 Level", "0.5");
    edited = graphEdit (*edited, "Filter 2 Cutoff", "0.25");
    edited = graphEdit (*edited, "Source 3 Granular Rate", "0.5");
    edited = graphEdit (*edited, "Source 3 Granular Grain Size", "0.375");
    edited = graphEdit (*edited, "Amp Envelope Attack", "0.015625");
    edited = graphEdit (*edited, "Envelope 2 Attack", "0.03125");
    edited = graphEdit (*edited, "Effect 5 Chorus Speed", "0.25");
    edited = graphEdit (*edited, "Effect 5 Chorus Dry / Wet", "0.375");
    edited = graphEdit (*edited, "Effect 9 Big Reverb Dry / Wet", "0.25");
    bytes = *edited->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"), connection ("Envelope 2:0", "Filter 1:0", "0.125"));
    const auto fixed = preset::parse (std::move (bytes));
    REQUIRE(fixed.valid());
    const auto expected = compileRuntimePreset (*fixed.document, assets);
    REQUIRE(expected.preset);
    CHECK(renderGraph (*expected.preset).left == renderGraph (runtime, performance).left);
}

TEST_CASE("each live performance control drives a shared pitch route")
{
    const GeneratedAssets assets;
    for (std::size_t macro = 0; macro < 5; ++macro)
    {
        const auto base = graphDocument (0x01U);
        auto bytes = *base->bytes();
        const auto close = bytes.find ("</MODMATRIX>");
        REQUIRE(close != std::string::npos);
        bytes.insert (
            close,
            connection (
                "Macro:" + std::to_string (macro),
                "Source 1:1",
                "0.1"));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        const auto compiled =
            compileRuntimePreset (*parsed.document, assets);
        CAPTURE(macro);
        CAPTURE(compiled.diagnostics.size());
        REQUIRE(compiled.preset.has_value());
        const auto silent = renderGraph (*compiled.preset);
        PerformanceSnapshot performance;
        switch (macro)
        {
        case 0: performance.macro1 = 1.0F; break;
        case 1: performance.macro2 = 1.0F; break;
        case 2: performance.macro3 = 1.0F; break;
        case 3: performance.x = 1.0F; break;
        case 4: performance.y = 1.0F; break;
        default: FAIL("invalid performance control"); break;
        }
        const auto changed = renderGraph (
            *compiled.preset, performance);
        bool difference = false;
        for (std::size_t frame = 0;
             frame < StereoBlock::frames && ! difference;
             ++frame)
            difference = silent.left[frame] != changed.left[frame]
                || silent.right[frame] != changed.right[frame];
        CHECK_MESSAGE(
            difference,
            "performance control " << macro + 1 << " changed no samples");
    }
}

TEST_CASE("the compiler configures six source slots that each reach the mix")
{
    const GeneratedAssets assets;
    const auto compiled = compileRuntimePreset (*graphDocument(), assets);
    REQUIRE(compiled.preset);
    CHECK(assets.requests == 4);
    const auto& sources = compiled.preset->sources;
    CHECK(sources[0].wavetableId == "graph-wt");
    CHECK(sources[0].coarseSemitones == 12.0F);
    CHECK(sources[0].fineCents == -12.375F);
    CHECK(sources[0].config.pitchSemitones == doctest::Approx (11.87625));
    CHECK(sources[0].config.pan == -0.25F);
    CHECK_FALSE(sources[0].config.pitchKeytracking);
    CHECK(sources[0].config.wavetablePosition == 0.75F);
    CHECK(sources[0].config.wavetablePulseWidth == 0.625F);
    CHECK_FALSE(sources[0].config.wavetableMorph);
    CHECK(sources[0].config.wavetableSymmetry == -0.375F);
    CHECK(sources[0].config.wavetableUnison == 5);
    CHECK(sources[0].config.wavetableDetune == 0.75F);
    CHECK(sources[0].config.wavetableStereoSpread == 0.5F);
    CHECK(sources[2].instrumentId == granularId);
    CHECK_FALSE(sources[2].config.grainBpmSync);
    CHECK(sources[2].config.grainReverseChance == 0.25F);
    CHECK(sources[2].config.grainStartRandomDepth == 0.5F);
    CHECK(sources[3].instrumentId == samplerId);
    CHECK(sources[3].config.sampleStartOffset == 0.25F);
    CHECK(sources[3].config.normalizeSample);
    CHECK(sources[4].config.sampleRegionCount == 1);
    CHECK(sources[4].config.level == doctest::Approx (0.33387048F));
    CHECK(sources[5].config.noiseType == solstice::synth::NoiseType::Crackle);
    CHECK(sources[5].config.noiseWidth == 1.0F);
    CHECK(sources[5].config.noiseDensity == 0.75F);
    CHECK(compiled.preset->modulationRouteCount == 0);

    constexpr std::array types {SourceType::WavetableAsset, SourceType::Noise, SourceType::Granular,
                                SourceType::Sampler, SourceType::Sampler, SourceType::Noise};
    StereoBlock sum;
    for (std::size_t i = 0; i < types.size(); ++i)
    {
        CAPTURE(i);
        CHECK(sources[i].config.source == types[i]);
        auto solo = *compiled.preset;
        for (std::size_t other = 0; other < types.size(); ++other)
            solo.sources[other].enabled = other == i;
        const auto block = renderGraph (solo);
        // A Granular grain with a random start goes fully to one side.
        if (types[i] == SourceType::Granular)
            CHECK((hasAudio (block.left) || hasAudio (block.right)));
        else
        {
            CHECK(hasAudio (block.left));
            CHECK(hasAudio (block.right));
        }
        CHECK(block.left[graphNote.sampleOffset - 1] == 0.0F);
        for (std::size_t sample = 0; sample < StereoBlock::frames; ++sample)
        {
            sum.left[sample] += block.left[sample];
            sum.right[sample] += block.right[sample];
        }
    }
    const auto mix = renderGraph (*compiled.preset);
    for (std::size_t sample = 0; sample < StereoBlock::frames; ++sample)
    {
        CHECK(std::abs (mix.left[sample] - sum.left[sample]) < 0.00001F);
        CHECK(std::abs (mix.right[sample] - sum.right[sample]) < 0.00001F);
    }
}

TEST_CASE("the compiler applies legacy source aliases only through the versioned upgrade")
{
    const GeneratedAssets assets;
    const auto base = *graphDocument()->bytes();
    const auto compileOlder = [&] (std::string bytes)
    {
        bytes = replaceOnce(bytes, "version=\"2.0.11\"", "version=\"2.0.8\"");
        const auto parsed = preset::parse(std::move(bytes));
        REQUIRE(parsed.document);
        const auto upgraded = preset::upgradeTo2011(*parsed.document);
        REQUIRE(upgraded.valid());
        return compileRuntimePreset(*upgraded.document, assets);
    };
    const auto detuneLine =
        "<PARAM id=\"Source 1 Wavetable Detune\" value=\"0.75\"/>";
    const auto legacyLine =
        "<PARAM id=\"Source 1 Oscillator Detune\" value=\"0.25\"/>";

    auto prioritized = base;
    prioritized = replaceOnce(prioritized, "</EQUATOR_PRESET>",
        "  " + std::string(legacyLine) + "\r\n</EQUATOR_PRESET>");
    const auto currentWins = compileOlder(std::move(prioritized));
    REQUIRE(currentWins.preset);
    CHECK(currentWins.preset->sources[0].config.wavetableDetune == 0.75F);

    auto legacy = replaceOnce(base, detuneLine, legacyLine);
    const auto alias = compileOlder(std::move(legacy));
    REQUIRE(alias.preset);
    CHECK(alias.preset->sources[0].config.wavetableDetune == 0.25F);

    const auto missing = compileOlder(replaceOnce(base, detuneLine, ""));
    REQUIRE(missing.preset);
    CHECK(missing.preset->sources[0].config.wavetableDetune == 0.1F);

    auto currentFormat = replaceOnce(base, detuneLine, legacyLine);
    const auto currentParsed = preset::parse(std::move(currentFormat));
    REQUIRE(currentParsed.valid());
    const auto current = compileRuntimePreset(*currentParsed.document, assets);
    REQUIRE(current.preset);
    CHECK(current.preset->sources[0].config.wavetableDetune == 0.1F);
}

TEST_CASE("the compiler reads materialized older effect defaults")
{
    auto base = graphEffect(*graphDocument(), 2, preset::EffectType::SimpleDist);
    auto bytes = *base->bytes();
    bytes = replaceOnce(bytes, "version=\"2.0.11\"", "version=\"2.0.6\"");
    const auto drive =
        "<PARAM id=\"Effect 2 Simple Distortion Drive\" value=\"0.2000000029802322\"/>";
    bytes = replaceOnce(bytes, drive, "");
    bytes = replaceOnce(bytes, "<PARAM id=\"Effect 2 Type\" value=\"2.0\"/>",
        "<PARAM id=\"Effect 2 Type\" value=\"2\"/>");
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.document);
    const auto upgraded = preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    const auto compiled = compileRuntimePreset(*upgraded.document, GeneratedAssets {});
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->effects.slots[1].simpleDistortion.drive == 0.5F);
}

TEST_CASE("the compiler applies the shared Amp Envelope to all six sources")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x3FU, "1", "1", "0", {
        {"Amp Envelope Level", "0.2"},
        {"Amp Envelope Attack", "0.5"},
        {"Amp Envelope Decay", "0.25"},
        {"Amp Envelope Sustain", "0.4"},
        {"Amp Envelope Release", "0.75"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->ampEnvelope.level == doctest::Approx (0.2));
    CHECK(compiled.preset->ampEnvelope.attackSeconds == doctest::Approx (8.000075));
    CHECK(compiled.preset->ampEnvelope.decaySeconds == doctest::Approx (2.00009375));
    CHECK(compiled.preset->ampEnvelope.sustainLevel == doctest::Approx (0.4));
    CHECK(compiled.preset->ampEnvelope.releaseSeconds == doctest::Approx (18.0021875));
    for (const auto& source : compiled.preset->sources)
    {
        CHECK(source.config.envelopeLevel == doctest::Approx (0.2));
        CHECK(source.config.attackSeconds == doctest::Approx (8.000075));
        CHECK(source.config.decaySeconds == doctest::Approx (2.00009375));
        CHECK(source.config.sustainLevel == doctest::Approx (0.4));
        CHECK(source.config.releaseSeconds == doctest::Approx (18.0021875));
    }
}

TEST_CASE("a shared ADSR envelope controls a sample source")
{
    constexpr float centerGain = 0.7071067811865475F;
    DecodedAudio audio;
    audio.sampleRate = 1000.0;
    audio.channels = {std::vector<float> (100, 1.0F)};
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.level = 1.0F;
    config.envelopeLevel = 0.8F;
    config.attackSeconds = 0.01F;
    config.decaySeconds = 0.01F;
    config.sustainLevel = 0.25F;
    config.releaseSeconds = 0.01F;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOff, 30, 60, 0}
    };
    const auto output = render (config, events, 50, 1000.0);

    CHECK(output.left[0] == 0.0F);
    CHECK(output.left[1] == doctest::Approx (0.08 * centerGain * 0.992));
    CHECK(output.left[10] == doctest::Approx (0.8 * centerGain * 0.992));
    CHECK(output.left[11] == doctest::Approx (0.74 * centerGain * 0.992));
    CHECK(output.left[20] == doctest::Approx (0.2 * centerGain * 0.992));
    CHECK(output.left[30] == doctest::Approx (0.2 * centerGain * 0.992));
    CHECK(output.left[39] == doctest::Approx (0.02 * centerGain * 0.992));
    CHECK(std::all_of (output.left.begin() + 40, output.left.end(),
        [] (float sample) { return sample == 0.0F; }));

    config.decayCurve = EnvelopeCurve (0.5);
    config.releaseCurve = EnvelopeCurve (-0.5);
    const auto curved = render (config, events, 50, 1000.0);
    CHECK(curved.left[15] == doctest::Approx (0.754485 * centerGain * 0.992));
    CHECK(curved.left[35] == doctest::Approx (0.2 * 0.075858 * centerGain * 0.992));
    CHECK(curved.left[40] == 0.0F);
}

TEST_CASE("the shared Amp Envelope applies the measured attack curve to every source")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x3FU, "1", "1", "0", {
        {"Amp Envelope Attack", "0.5"},
        {"Amp Envelope Attack Slope", "1"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    for (const auto& source : compiled.preset->sources)
    {
        CHECK(source.config.attackCurve.progress (0.25)
            == doctest::Approx (0.93).epsilon (0.01));
        CHECK(source.config.attackCurve.progress (0.5)
            == doctest::Approx (0.99).epsilon (0.01));
        CHECK(source.config.attackCurve.progress (0.75) > 0.999);
    }

    DecodedAudio audio;
    audio.sampleRate = 1000.0;
    audio.channels = {std::vector<float> (100, 1.0F)};
    const SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.level = 1.0F;
    config.attackSeconds = 0.01F;
    config.attackCurve = EnvelopeCurve (-1.0);
    const auto output = render (
        config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 10, 1000.0);
    CHECK(output.left[0] == 0.0F);
    CHECK(output.left[2] > 0.5F);
    CHECK(output.left[9] > output.left[5]);
}

TEST_CASE("a Sampler note plays every region whose ranges hold it")
{
    // Equator2 sums overlapping velocity layers. At velocity 90, Attack - Mallets plays the
    // 53-102 and 79-122 layers together, and its level is the sum of both layers.
    DecodedAudio loud, soft;
    loud.sampleRate = soft.sampleRate = 1000.0;
    loud.channels = {std::vector<float> (200, 1.0F)};
    soft.channels = {std::vector<float> (200, 0.5F)};
    std::array<SampleRegion, 3> regions {};
    regions[0].audio = &loud;
    regions[0].lowVelocity = 53;
    regions[0].highVelocity = 102;
    regions[1].audio = &soft;
    regions[1].lowVelocity = 79;
    regions[1].highVelocity = 122;
    regions[2].audio = &soft;
    regions[2].lowVelocity = 123;
    const auto make = [&] (std::size_t count)
    {
        SourceProcessorConfig config;
        config.source = SourceType::Sampler;
        config.sampleRegions = regions.data();
        config.sampleRegionCount = count;
        config.level = 1.0F;
        return config;
    };
    const auto all = render (make (3), {{MidiEvent::Type::NoteOn, 0, 60, 90}}, 20, 1000.0);
    const auto first = render (make (1), {{MidiEvent::Type::NoteOn, 0, 60, 90}}, 20, 1000.0);
    REQUIRE(first.left[10] > 0.0F);
    CHECK(all.left[10] == doctest::Approx (1.5F * first.left[10]));
}

TEST_CASE("Amp Envelope repeat modes keep independent stage and gate state")
{
    DecodedAudio audio;
    audio.sampleRate = 1000.0;
    audio.channels = {std::vector<float> (200, 1.0F)};
    const SampleRegion region {&audio};
    const auto make = [&] (EnvelopeRepeat repeat)
    {
        SourceProcessorConfig config;
        config.source = SourceType::Sampler;
        config.sampleRegions = &region;
        config.sampleRegionCount = 1;
        config.level = 1.0F;
        config.attackSeconds = 0.01F;
        config.decaySeconds = 0.01F;
        config.sustainLevel = 0.4F;
        config.releaseSeconds = 0.01F;
        config.envelopeRepeat = repeat;
        config.pluckLevel = 0.2F;
        config.pluckWidthSeconds = 0.01F;
        return config;
    };

    const auto adr = render (make (EnvelopeRepeat::Adr),
        {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 31, 1000.0);
    CHECK(adr.left[20] > 0.0F);
    CHECK(adr.left[30] == 0.0F);

    const auto loop = render (make (EnvelopeRepeat::AdAdr),
        {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 61, 1000.0);
    CHECK(loop.left[21] < loop.left[30]);
    CHECK(loop.left[41] < loop.left[50]);
    // Each ADADR Decay falls to zero and ignores Sustain 0.4.
    CHECK(*std::min_element (loop.left.begin() + 15, loop.left.begin() + 26) < 0.15F);

    const auto pluck = render (make (EnvelopeRepeat::AdsPr),
        {{MidiEvent::Type::NoteOn, 0, 60, 127},
         {MidiEvent::Type::NoteOff, 20, 60, 64}}, 45, 1000.0);
    REQUIRE(pluck.left[20] > 0.0F);
    CHECK(*std::max_element (pluck.left.begin() + 21, pluck.left.begin() + 30)
          > 1.2F * pluck.left[20]);
    // The Pluck falls from its peak back to the note-off level.
    CHECK(pluck.left[27] > pluck.left[29]);
    CHECK(pluck.left[30] == doctest::Approx (pluck.left[20]));
    CHECK(pluck.left[40] == 0.0F);
}

TEST_CASE("Creep Bell releases from the current decay level along the measured Amp Envelope")
{
    GeneratedAssets assets;
    assets.audio.channels = {std::vector<float> (300000, 1.0F)};
    const auto document = graphDocument (0x08U, "0", "0", "0", {
        {"Source 4 Sampler Start Offset", "0"}, {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0.4525991380214691"}, {"Amp Envelope Decay Slope", "-0.3015075325965881"},
        {"Amp Envelope Sustain", "0.070220947265625"}, {"Amp Envelope Release", "0.4652101993560791"},
        {"Amp Envelope Release Slope", "-0.4088889360427856"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto output = render (compiled.preset->sources[3].config,
        {{MidiEvent::Type::NoteOn, 0, 60, 127}, {MidiEvent::Type::NoteOff, 24000, 60, 64}}, 280000);
    const auto level = output.left[24000];
    REQUIRE(level > 0.0F);
    CHECK(level / output.left[5] == doctest::Approx (0.8012).epsilon (0.005));
    // Equator2 sine amplitude at one quarter, one half, and three quarters of release.
    CHECK(level * 0.34868 == doctest::Approx (output.left[24000 + 83152]).epsilon (0.005));
    CHECK(level * 0.11442 == doctest::Approx (output.left[24000 + 166305]).epsilon (0.005));
    CHECK(level * 0.03025 == doctest::Approx (output.left[24000 + 249457]).epsilon (0.005));
}

TEST_CASE("a routed Amp Envelope releases on the voice timing grid")
{
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    solstice::synth::RuntimePreset preset;
    preset.modulationRoutes[0] = {solstice::synth::RuntimeModulationSource::AmpEnvelope,
        solstice::synth::RuntimeModulationDestination::OutputDry, 0, 1.0F, curve.curve};
    preset.modulationRouteCount = 1;
    auto& source = preset.sources[0];
    source.enabled = true;
    source.sends[4] = 1.0F;
    constexpr std::array events { MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 127},
                                  MidiEvent {MidiEvent::Type::NoteOff, 400, 60, 64} };

    for (const auto rate : {48000, 96000})
    {
        CAPTURE(rate);
        constexpr std::size_t frames = 2048;
        const auto attack = static_cast<std::size_t> (rate * 9 / 4000);
        const std::size_t hold = rate == 48000 ? 144 : 253;
        const auto release = static_cast<std::size_t> (218 * rate / 48000);
        const auto off = events[1].sampleOffset;
        DecodedAudio audio;
        audio.sampleRate = rate;
        audio.channels = {std::vector<float> (frames, 1.0F)};
        auto& config = source.config;
        config.source = SourceType::Sampler;
        config.level = 1.0F;
        config.pan = -1.0F;
        config.attackSeconds = 0.0001F;
        config.releaseSeconds = 0.005F;
        config.sampleAudio = &audio;
        PresetProcessor processor (preset, rate);
        const auto split = std::min (off + hold / 2, StereoBlock::frames);
        StereoBlock first, second, third;
        processor.processBlock (first, events.data(), events.size(), split);
        processor.processBlock (second);
        processor.processBlock (third);
        const auto output = [&] (std::size_t i)
        {
            if (i < split)
                return first.left[i];
            i -= split;
            return i < StereoBlock::frames ? second.left[i] : third.left[i - StereoBlock::frames];
        };
        REQUIRE(output (off - 1) > 0.0F);
        CHECK(output (0) == 0.0F);
        CHECK(output (attack / 2) == doctest::Approx (0.25F * output (off - 1)));
        CHECK(output (attack) == output (off - 1));
        // The tick before Release crosses the end of the first block. It holds, then ramps to the
        // first Release value at the tick end.
        CHECK(output (off + hold) == doctest::Approx (output (off - 1)).epsilon (0.005));
        CHECK(output (off + hold) < output (off - 1));
        CHECK(output (off + hold + 1) < output (off + hold));
        // A Release tick that crosses the 512-frame grid holds, so the midpoint moves by less than one step.
        CHECK(output (off + hold + release / 2)
              == doctest::Approx (0.5F * output (off - 1)).epsilon (0.001));
        CHECK(output (off + hold + release - 1) > 0.0F);
        CHECK(output (off + hold + release) == 0.0F);
    }
}

TEST_CASE("a routed Amp Envelope Pluck ramps on the voice timing grid and holds at the block end")
{
    // In Equator2 a routed Pluck starts at the second tick after note-off and lasts whole ticks.
    // The gain ramps to one Pluck value over each tick. A tick that crosses the block end holds
    // its gain until the block ends, and the next tick catches up.
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    solstice::synth::RuntimePreset preset;
    preset.modulationRoutes[0] = {solstice::synth::RuntimeModulationSource::AmpEnvelope,
        solstice::synth::RuntimeModulationDestination::OutputDry, 0, 1.0F, curve.curve};
    preset.modulationRouteCount = 1;
    auto& source = preset.sources[0];
    source.enabled = true;
    source.sends[4] = 1.0F;
    DecodedAudio audio;
    audio.sampleRate = 48000;
    audio.channels = {std::vector<float> (2048, 1.0F)};
    auto& config = source.config;
    config.source = SourceType::Sampler;
    config.level = 1.0F;
    config.pan = -1.0F;
    config.attackSeconds = 0.0001F;
    config.decaySeconds = 0.0001F;
    config.sustainLevel = 0.25F;
    config.releaseSeconds = 1.0F;
    config.envelopeRepeat = EnvelopeRepeat::AdsPr;
    config.pluckLevel = 1.0F;
    // 965 frames: the Pluck lasts eight whole ticks, 872 frames.
    config.pluckWidthSeconds = 0.0201F;
    config.sampleAudio = &audio;
    constexpr std::array events { MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 127},
                                  MidiEvent {MidiEvent::Type::NoteOff, 400, 60, 64} };
    PresetProcessor processor (preset, 48000.0);
    StereoBlock first, second, third;
    processor.processBlock (first, events.data(), events.size());
    processor.processBlock (second);
    processor.processBlock (third);
    const auto output = [&] (std::size_t i)
    {
        return i < StereoBlock::frames ? first.left[i]
            : i < 2 * StereoBlock::frames ? second.left[i - StereoBlock::frames]
                                          : third.left[i - 2 * StereoBlock::frames];
    };
    const auto sustain = output (399);
    REQUIRE(sustain > 0.0F);
    // A routed Decay shorter than one tick ramps to Sustain over one tick after the attack.
    CHECK(output (160) > 2.0F * sustain);
    CHECK(output (240) == sustain);
    // Ticks start at 436 and 545. The Pluck ticks start at 545, 654, 763, 872 and 981.
    CHECK(output (544) == sustain);
    CHECK(output (545) > sustain);
    const auto level = [sustain] (double pluck) { return sustain * (1.0 + 3.0 * pluck); };
    CHECK(output (653) == doctest::Approx (level (0.25)));
    CHECK(output (762) == doctest::Approx (level (0.5)));
    CHECK(output (980) == doctest::Approx (level (1.0)));
    // The tick at 981 crosses the block end at 1024, so the peak holds until that block ends.
    CHECK(output (1010) == output (980));
    CHECK(output (1030) < output (1010));
    CHECK(output (1198) == doctest::Approx (level (0.5)));
    CHECK(output (1416) == doctest::Approx (level (0.0)));
    // A ten-tick Pluck ends at 1635. Its last tick crosses the 512-frame grid at 1536 and holds.
    // Release starts at 1635, and its first tick ramps from the held gain without a jump.
    config.pluckWidthSeconds = 1100.0F / 48000.0F;
    PresetProcessor held (preset, 48000.0);
    std::vector<float> heldOutput;
    for (const std::size_t frames : {512, 512, 512, 512})
    {
        StereoBlock block;
        held.processBlock (block, heldOutput.empty() ? events.data() : nullptr,
                           heldOutput.empty() ? events.size() : 0, frames);
        heldOutput.insert (heldOutput.end(), block.left.begin(), block.left.begin() + frames);
    }
    CHECK(heldOutput[1535] == heldOutput[1526]);
    CHECK(heldOutput[1537] < heldOutput[1536]);
    CHECK(heldOutput[1636] < heldOutput[1635]);
    CHECK(heldOutput[1635] - heldOutput[1636] < 0.01F);
    CHECK(heldOutput[1744] < heldOutput[1635]);
}

TEST_CASE("a Macro-routed Amp Attack plays like the same fixed Attack")
{
    // Equator2 renders these two presets bit-identically, with the same onset hold.
    const GeneratedAssets assets;
    const auto compile = [&] (const char* attack, bool macro)
    {
        const auto document = graphDocument (0x01U, "1", "0", "0", {
            {"Amp Envelope Attack", attack}, {"Output to FX 1 Mixer Gain", "0"},
            {"Output to FX 2 Mixer Gain", "0"}, {"Output to Dry Mixer Gain", "0"}});
        auto parsed = preset::parse (withAmpEnvelopeRoutes (*document->bytes()));
        REQUIRE(parsed.valid());
        auto routed = macro
            ? withRoute (*parsed.document, "Macro:2", "Amp Envelope:0", "0.015625")
            : parsed.document;
        auto compiled = compileRuntimePreset (*routed, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*routed));
        return compiled;
    };
    const auto fixed = compile ("0.015625", false);
    const auto routed = compile ("0", true);
    const PerformanceSnapshot macro {0, 0, 1, 0, 0};
    const auto fixedRender = renderGraph (*fixed.preset, macro);
    const auto routedRender = renderGraph (*routed.preset, macro);
    REQUIRE(hasAudio (fixedRender.left));
    CHECK(fixedRender.left[graphNote.sampleOffset + 108] == 0.0F);
    CHECK(fixedRender.left[graphNote.sampleOffset + 109] != 0.0F);
    CHECK(routedRender.left == fixedRender.left);
    CHECK(routedRender.right == fixedRender.right);
}

TEST_CASE("a routed Amp Envelope tick that crosses the block end holds until the block ends")
{
    // In Equator2 the gain holds from the last tick of a block to the block end. The next whole
    // tick then catches up with the envelope.
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    solstice::synth::RuntimePreset preset;
    preset.modulationRoutes[0] = {solstice::synth::RuntimeModulationSource::AmpEnvelope,
        solstice::synth::RuntimeModulationDestination::OutputDry, 0, 1.0F, curve.curve};
    preset.modulationRouteCount = 1;
    auto& source = preset.sources[0];
    source.enabled = true;
    source.sends[4] = 1.0F;
    source.config.source = SourceType::Sampler;
    source.config.normalizedAttack = 0.1F;
    source.config.attackSeconds = 0.0001F + 31.9999F * 0.1F * 0.1F;
    DecodedAudio audio;
    audio.sampleRate = 48000;
    audio.channels = {std::vector<float> (4096, 1.0F)};
    source.config.sampleAudio = &audio;
    constexpr MidiEvent on {MidiEvent::Type::NoteOn, 0, 60, 127};
    const auto render = [&] (std::size_t firstBlock)
    {
        PresetProcessor processor (preset, 48000.0);
        std::vector<float> output;
        for (std::size_t frames = firstBlock; output.size() < 1024; frames = StereoBlock::frames)
        {
            StereoBlock block;
            processor.processBlock (block, output.empty() ? &on : nullptr,
                                    output.empty() ? 1 : 0, frames);
            output.insert (output.end(), block.left.begin(), block.left.begin() + frames);
        }
        return output;
    };
    // Ticks start at 436, 545, and 654. The tick at 436 crosses the 512-frame grid, so it holds.
    // The next tick catches up. A different host block size gives the same output.
    const auto even = render (StereoBlock::frames);
    const auto split = render (400);
    REQUIRE(even[436] > 0.0F);
    for (std::size_t frame = 437; frame <= 512; ++frame)
        CHECK(even[frame] == even[436]);
    CHECK(even[513] > even[512]);
    const auto step = even[600] - even[599];
    CHECK(even[700] - even[699] < step);
    CHECK(even[700] - even[699] > 0.0F);
    REQUIRE(split.size() >= even.size());
    CHECK(std::equal (even.begin(), even.end(), split.begin()));
}

TEST_CASE("a routed long attack starts 109 frames at 48 kHz after note-on")
{
    // Equator2 renders a fixed Attack, the same Attack from a Macro route, and the fixed Attack
    // with a base gain on another output bus identically. The output starts 109 frames after note-on.
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    solstice::synth::RuntimePreset preset;
    preset.modulationRoutes[0] = {solstice::synth::RuntimeModulationSource::AmpEnvelope,
        solstice::synth::RuntimeModulationDestination::OutputDry, 0, 1.0F, curve.curve};
    preset.modulationRouteCount = 1;
    auto& source = preset.sources[0];
    source.enabled = true;
    source.sends[4] = 1.0F;
    source.config.source = SourceType::Sampler;
    source.config.normalizedAttack = 0.009F;
    source.config.attackSeconds = 0.0001F + 31.9999F * 0.009F * 0.009F;
    constexpr MidiEvent on {MidiEvent::Type::NoteOn, 0, 60, 127};

    for (const auto rate : {48000, 96000})
    {
        CAPTURE(rate);
        DecodedAudio audio;
        audio.sampleRate = rate;
        audio.channels = {std::vector<float> (StereoBlock::frames, 1.0F)};
        source.config.sampleAudio = &audio;
        const auto lastSilent = static_cast<std::size_t> (rate * 109 / 48000 - 1);
        // A routed Attack of one tick or more lasts a whole number of ticks.
        const auto tick = static_cast<std::size_t> (rate * 109 / 48000);
        const auto attack = static_cast<std::size_t> (
            source.config.attackSeconds * static_cast<float> (rate)) / tick * tick;
        for (const auto otherBase : {0.0F, 0.5F})
        {
            CAPTURE(otherBase);
            preset.outputGains[0] = otherBase;
            preset.outputGains[2] = 0.0F;
            PresetProcessor routed (preset, rate);
            StereoBlock block;
            routed.processBlock (block, &on, 1);
            CHECK(block.left[lastSilent] == 0.0F);
            CHECK(block.left[lastSilent + 1] > 0.0F);
            CHECK(block.left[lastSilent + attack / 2]
                  == doctest::Approx (0.5F * block.left.back()).epsilon (0.01));
            CHECK(block.left[lastSilent + attack] == block.left.back());
        }
        preset.outputGains[0] = 0.0F;

        preset.outputGains[2] = 0.5F;
        PresetProcessor withBase (preset, rate);
        StereoBlock block;
        withBase.processBlock (block, &on, 1);
        CHECK(block.left[1] > 0.0F);
    }
}

TEST_CASE("route curves evaluate in fixed storage and report unsupported shapes")
{
    struct Bend
    {
        float coefficient;
        float expected;
    };
    for (const Bend bend : {
             Bend {-1.0F, 0.8408964F},
             Bend {-0.5F, 0.7071068F},
             Bend {0.0F, 0.5F},
             Bend {0.5F, 0.25F},
             Bend {1.0F, 0.0625F},
         })
    {
        CAPTURE(bend.coefficient);
        const std::array<ModulationCurveInput, 2> points {{
            {0.0F, 0.0F, bend.coefficient},
            {1.0F, 1.0F, 0.0F}
        }};
        const auto curve = compileModulationCurve (points.data(), points.size());
        REQUIRE(curve.valid());
        CHECK(evaluateModulationCurve (curve.curve, 0.5F)
            == doctest::Approx (bend.expected).epsilon (1.0e-6));
    }

    const std::array<ModulationCurveInput, 3> bent {{
        {0.0F, 0.0F, 0.0F},
        {0.5F, 1.0F, 0.5F},
        {1.0F, 0.0F, 0.0F},
    }};
    const auto bentCurve = compileModulationCurve (bent.data(), bent.size());
    REQUIRE(bentCurve.valid());
    CHECK(evaluateModulationCurve (bentCurve.curve, 0.25F) == doctest::Approx (0.5));
    CHECK(evaluateModulationCurve (bentCurve.curve, 0.75F) == doctest::Approx (0.75));
    CHECK(evaluateModulationRoute (bentCurve.curve, -2.0F, 0.75F)
        == doctest::Approx (-1.5));
    CHECK(evaluateModulationCurve (bentCurve.curve, -1.0F) == 0.0F);
    CHECK(evaluateModulationCurve (bentCurve.curve, 2.0F) == 0.0F);

    const std::array<ModulationCurveInput, 4> step {{
        {0.0F, 0.0F, 0.0F},
        {0.5F, 0.0F, 1.0F},
        {0.5F, 1.0F, -1.0F},
        {1.0F, 1.0F, 0.5F},
    }};
    const auto stepped = compileModulationCurve (step.data(), step.size());
    REQUIRE(stepped.valid());
    CHECK(evaluateModulationCurve (
        stepped.curve, std::nextafter (0.5F, 0.0F)) == 0.0F);
    CHECK(evaluateModulationCurve (stepped.curve, 0.5F) == 0.0F);
    CHECK(evaluateModulationCurve (
        stepped.curve, std::nextafter (0.5F, 1.0F)) == 1.0F);

    const std::array<ModulationCurveInput, 4> repeatedEnds {{
        {0.0F, 1.0F, 0.5F},
        {0.0F, 0.0F, -0.5F},
        {1.0F, 0.0F, 0.0F},
        {1.0F, 1.0F, 1.0F},
    }};
    const auto repeated = compileModulationCurve (repeatedEnds.data(), repeatedEnds.size());
    REQUIRE(repeated.valid());
    CHECK(evaluateModulationCurve (repeated.curve, -1.0F) == 1.0F);
    CHECK(evaluateModulationCurve (repeated.curve, 0.0F) == 1.0F);
    CHECK(evaluateModulationCurve (repeated.curve, 0.5F) == 0.0F);
    CHECK(evaluateModulationCurve (repeated.curve, 1.0F) == 0.0F);
    CHECK(evaluateModulationCurve (repeated.curve, 2.0F) == 1.0F);

    std::array<ModulationCurveInput, 17> many {};
    for (std::size_t point = 0; point < many.size(); ++point)
        many[point] = {static_cast<float> (point), 0.0F, 0.0F};
    CHECK(compileModulationCurve (many.data(), 1).error == ModulationCurveError::TooFewPoints);
    CHECK(compileModulationCurve (many.data(), many.size()).error
        == ModulationCurveError::TooManyPoints);
    for (std::size_t point = 0; point < 16; ++point)
        many[point].x = static_cast<float> (point) / 15.0F;
    CHECK(compileModulationCurve (many.data(), 16).valid());

    auto invalid = step;
    invalid[2].x = 0.4F;
    CHECK(compileModulationCurve (invalid.data(), invalid.size()).error
        == ModulationCurveError::UnorderedPoints);
    invalid = step;
    invalid[1].y = 1.0000001F;
    CHECK(compileModulationCurve (invalid.data(), invalid.size()).error
        == ModulationCurveError::InvalidCoordinate);
    invalid = step;
    invalid[2].x = std::numeric_limits<float>::infinity();
    CHECK(compileModulationCurve (invalid.data(), invalid.size()).error
        == ModulationCurveError::InvalidCoordinate);
    invalid = step;
    invalid.back().coefficient = 1.0000001F;
    CHECK(compileModulationCurve (invalid.data(), invalid.size()).error
        == ModulationCurveError::UnsupportedCoefficient);
}

TEST_CASE("Multi-mod shapes keep 128 points and repeated X positions")
{
    std::array<ModulationCurveInput, solstice::synth::maxMultiModCurvePoints> points {};
    for (std::size_t index = 0; index < points.size(); ++index)
        points[index] = {
            static_cast<float> (index) / static_cast<float> (points.size() - 1),
            static_cast<float> (index % 2), 0.0F};
    auto curve = solstice::synth::compileMultiModCurve (
        points.data(), points.size());
    REQUIRE(curve.valid());
    CHECK(curve.curve.pointCount == points.size());
    points[17].x = points[16].x;
    points[17].y = 0.75F;
    curve = solstice::synth::compileMultiModCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    CHECK(solstice::synth::evaluateMultiModCurve (
        curve.curve, points[17].x) == points[16].y);
    ModulationCurveInput excess[solstice::synth::maxMultiModCurvePoints + 1] {};
    CHECK(solstice::synth::compileMultiModCurve (
        excess, solstice::synth::maxMultiModCurvePoints + 1).error
        == ModulationCurveError::TooManyPoints);
}

TEST_CASE("note Randomise uses fixed stream and lane draws")
{
    const std::array<std::array<std::uint32_t, 4>, 2> seeds {{
        {{2044645950U, 3242895222U, 2934557138U, 2959232455U}},
        {{2328500245U, 845049181U, 1576862713U, 1131841516U}},
    }};
    const std::array<std::array<std::uint32_t, 4>, 2> first {{
        {{3501276594U, 555850020U, 1839957339U, 3263231082U}},
        {{4040377041U, 21227079U, 1305082424U, 3806497545U}},
    }};
    const std::array<std::array<float, 4>, 2> draws {{
        {{0.8152044415F, 0.1294189095F,
          0.4283984303F, 0.7597801685F}},
        {{0.9407235384F, 0.0049422980F,
          0.3038631678F, 0.8862692714F}},
    }};
    for (std::size_t stream = 0; stream < seeds.size(); ++stream)
        for (std::size_t lane = 0; lane < seeds[stream].size(); ++lane)
        {
            const auto seed = solstice::synth::detail::noteRandomiseSeed (
                stream, lane);
            CAPTURE(stream);
            CAPTURE(lane);
            CHECK(seed == seeds[stream][lane]);
            const auto next =
                solstice::synth::detail::nextNoteRandomise (seed);
            CHECK(next == first[stream][lane]);
            CHECK(solstice::synth::detail::noteRandomiseValue (next)
                  == doctest::Approx (draws[stream][lane]));
        }
}

TEST_CASE("a bent route changes generated runtime audio")
{
    const GeneratedAssets assets;
    const auto routeBytes = [] (std::string bytes, const std::string_view coefficient)
    {
        auto route = connection ("Strike 1:0", "Amp Envelope:4", "0.5");
        route = replaceOnce (
            std::move (route), "coef=\"0.0\"", "coef=\"" + std::string (coefficient) + "\"");
        bytes.insert (bytes.find ("</MODMATRIX>"),
            route + connection ("Amp Envelope:0", "Output Mixer Gain:2"));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        return parsed.document;
    };
    const auto base = graphDocument (0x02U, "0", "0", "1", {
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"},
    });
    const auto straight = compileRuntimePreset (*routeBytes (*base->bytes(), "0.0"), assets);
    const auto bent = compileRuntimePreset (*routeBytes (*base->bytes(), "0.5"), assets);
    REQUIRE(straight.preset);
    REQUIRE(bent.preset);
    CHECK(evaluateModulationCurve (
        bent.preset->modulationRoutes[0].curve, 0.5F) == doctest::Approx (0.25));
    constexpr MidiEvent strike {MidiEvent::Type::NoteOn, 16, 60, 64};
    CHECK(renderGraph (*bent.preset, &strike, 1).left
        != renderGraph (*straight.preset, &strike, 1).left);
}

TEST_CASE("an editor bend on an Expression curve changes the audio, and a handle reset restores it")
{
    const GeneratedAssets assets;
    auto bytes = *graphDocument (0x02U, "0", "0", "1", {
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"},
    })->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Amp Envelope:4", "0.5")
            + connection ("Amp Envelope:0", "Output Mixer Gain:2"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto edit = [] (const preset::PresetDocument& document, const char* coef)
    {
        const auto plan = preset::planExpressionPointCoef (document, "STRIKE0", 0, coef);
        REQUIRE(plan.valid());
        const auto applied = preset::apply (document, plan.plan);
        REQUIRE(applied.valid());
        return applied.document;
    };
    const auto bentDocument = edit (*parsed.document, "0.5");
    const auto resetDocument = edit (*bentDocument, "0.0");
    const auto straight = compileRuntimePreset (*parsed.document, assets);
    const auto bent = compileRuntimePreset (*bentDocument, assets);
    const auto reset = compileRuntimePreset (*resetDocument, assets);
    REQUIRE(straight.preset);
    REQUIRE(bent.preset);
    REQUIRE(reset.preset);
    CHECK(evaluateModulationCurve (bent.preset->mpeCurves.strike[0], 0.5F) == doctest::Approx (0.7317073));
    CHECK(evaluateModulationCurve (reset.preset->mpeCurves.strike[0], 0.5F) == doctest::Approx (0.5));
    constexpr MidiEvent strike {MidiEvent::Type::NoteOn, 16, 60, 64};
    const auto straightAudio = renderGraph (*straight.preset, &strike, 1).left;
    CHECK(renderGraph (*bent.preset, &strike, 1).left != straightAudio);
    CHECK(renderGraph (*reset.preset, &strike, 1).left == straightAudio);

    // The host output at velocity 82 is 30.168% of the full Strike level.
    const auto soft = compileRuntimePreset (*edit (*parsed.document, "-0.6666666865348816"), assets);
    REQUIRE(soft.preset);
    constexpr MidiEvent medium {MidiEvent::Type::NoteOn, 16, 60, 82};
    constexpr MidiEvent full {MidiEvent::Type::NoteOn, 16, 60, 127};
    const auto mediumAudio = renderGraph (*soft.preset, &medium, 1).left;
    const auto fullAudio = renderGraph (*soft.preset, &full, 1).left;
    REQUIRE(hasAudio (fullAudio));
    for (std::size_t i = 0; i < fullAudio.size(); ++i)
        CHECK(mediumAudio[i] == doctest::Approx (0.30168 * fullAudio[i]).epsilon (0.00002));
}

TEST_CASE("all MPE curves compile empty curves and repeated X coordinates")
{
    const GeneratedAssets assets;
    const auto replaceCurve = [] (
        std::string bytes, const std::string& name, std::string_view curve)
    {
        const auto blockStart = bytes.find ("<" + name + ">");
        REQUIRE(blockStart != std::string::npos);
        const auto curveStart = bytes.find ("<CURVE_STATE", blockStart);
        const auto blockEnd = bytes.find ("</" + name + ">", blockStart);
        REQUIRE(curveStart != std::string::npos);
        REQUIRE(blockEnd != std::string::npos);
        const auto close = bytes.find ("</CURVE_STATE>", curveStart);
        const auto selfClose = bytes.find ("/>\r\n", curveStart);
        const auto curveEnd = close != std::string::npos && close < blockEnd
            ? close + std::string_view {"</CURVE_STATE>"}.size()
            : selfClose != std::string::npos && selfClose < blockEnd
                ? selfClose + 2 : std::string::npos;
        REQUIRE(curveEnd != std::string::npos);
        bytes.replace (curveStart, curveEnd - curveStart, curve);
        return bytes;
    };

    auto steppedBytes = *graphDocument()->bytes();
    std::array<std::string, 20> names;
    std::size_t next = 0;
    for (const std::string_view family : {"STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT"})
        for (std::size_t instance = 0; instance < 4; ++instance)
            names[next++] = std::string (family) + std::to_string (instance);
    for (const auto& name : names)
    {
        const bool bipolar = name.rfind ("GLIDE", 0) == 0 || name.rfind ("SLIDE", 0) == 0;
        steppedBytes = replaceCurve (std::move (steppedBytes), name,
            bipolar
                ? (name.rfind ("SLIDE", 0) == 0
                    ? "<CURVE_STATE>\r\n"
                      "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.5\"/>\r\n"
                      "      <NODE x=\"0.5\" y=\"0.0\"/>\r\n"
                      "      <NODE x=\"0.5\" y=\"1.0\" coef=\"-0.5\"/>\r\n"
                      "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
                      "    </CURVE_STATE>"
                    : "<CURVE_STATE>\r\n"
                      "      <NODE x=\"-1.0\" y=\"-1.0\" coef=\"0.5\"/>\r\n"
                      "      <NODE x=\"0.0\" y=\"-1.0\"/>\r\n"
                      "      <NODE x=\"0.0\" y=\"1.0\" coef=\"-0.5\"/>\r\n"
                      "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
                      "    </CURVE_STATE>")
                : "<CURVE_STATE>\r\n"
                  "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.5\"/>\r\n"
                  "      <NODE x=\"0.5\" y=\"0.0\"/>\r\n"
                  "      <NODE x=\"0.5\" y=\"1.0\" coef=\"-0.5\"/>\r\n"
                  "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
                  "    </CURVE_STATE>");
    }
    const auto steppedDocument = preset::parse (std::move (steppedBytes));
    REQUIRE(steppedDocument.valid());
    const auto stepped = compileRuntimePreset (*steppedDocument.document, assets);
    REQUIRE(stepped.preset);
    CHECK(evaluateModulationCurve (stepped.preset->mpeCurves.strike[0], 0.5F) == 0.0F);
    CHECK(evaluateModulationCurve (stepped.preset->mpeCurves.glide[0], 0.0F) == -1.0F);
    CHECK(evaluateModulationCurve (stepped.preset->mpeCurves.slide[0], 0.0F) == -1.0F);
    CHECK(evaluateModulationCurve (stepped.preset->mpeCurves.press[0], 0.5F) == 0.0F);
    CHECK(evaluateModulationCurve (stepped.preset->mpeCurves.lift[0], 0.5F) == 0.0F);
    for (const auto& family : {stepped.preset->mpeCurves.strike, stepped.preset->mpeCurves.glide,
                              stepped.preset->mpeCurves.slide, stepped.preset->mpeCurves.press,
                              stepped.preset->mpeCurves.lift})
        for (const auto& curve : family)
            CHECK(curve.pointCount == 4);

    auto emptyBytes = *graphDocument()->bytes();
    for (const auto& name : names)
        emptyBytes = replaceCurve (std::move (emptyBytes), name, "<CURVE_STATE/>");
    const auto emptyDocument = preset::parse (std::move (emptyBytes));
    REQUIRE(emptyDocument.valid());
    const auto empty = compileRuntimePreset (*emptyDocument.document, assets);
    REQUIRE(empty.preset);
    for (const auto& family : {empty.preset->mpeCurves.strike, empty.preset->mpeCurves.glide,
                              empty.preset->mpeCurves.slide, empty.preset->mpeCurves.press,
                              empty.preset->mpeCurves.lift})
        for (const auto& curve : family)
            CHECK(curve.pointCount == 2);

    const auto invalidSlide = replaceCurve (*graphDocument()->bytes(), "SLIDE0",
        "<CURVE_STATE>"
        "<NODE x=\"-0.5\" y=\"-0.5\"/>"
        "<NODE x=\"1.0\" y=\"1.0\"/>"
        "</CURVE_STATE>");
    const auto invalidDocument = preset::parse (invalidSlide);
    REQUIRE(invalidDocument.valid());
    CHECK_FALSE(compileRuntimePreset (*invalidDocument.document, assets).preset);
}

constexpr auto independentModulationSources()
{
    return std::array {
        "Macro:0", "Macro:1", "Macro:2", "Macro:3", "Macro:4",
        "Press 1:0", "Press 2:0", "Press 3:0", "Press 4:0",
        "Strike 1:0", "Strike 2:0", "Strike 3:0", "Strike 4:0",
        "Keytracking 1:0", "Keytracking 2:0", "Keytracking 3:0", "Keytracking 4:0",
        "Note On Randomise 1:0", "Note On Randomise 2:0",
        "Note On Randomise 3:0", "Note On Randomise 4:0",
        "Multi-mod 1:0", "Multi-mod 2:0", "Note On Flip Flop 1:0",
        "Slide 1:0", "Slide 2:0", "Slide 3:0", "Slide 4:0",
        "Glide 1:0", "Glide 2:0", "Glide 3:0", "Glide 4:0",
        "Lift 1:0", "Lift 2:0", "Lift 3:0", "Lift 4:0", "Glidetracking:0",
        "Envelope 2:0", "Envelope 3:0", "Envelope 4:0", "Envelope 5:0",
        "LFO 1:0", "LFO 2:0", "LFO 3:0", "LFO 4:0", "LFO 5:0",
        "Math 1:0", "Math 2:0", "Math 3:0", "Math 4:0"};
}

TEST_CASE("every independent source drives all four live Amp Envelope controls")
{
    const GeneratedAssets assets;
    constexpr auto sources = independentModulationSources();
    constexpr std::array destinations {
        "Amp Envelope:0", "Amp Envelope:3",
        "Amp Envelope:2", "Amp Envelope:4"};
    static_assert (sources.size() == 50);
    std::size_t livePairs = 0;
    for (const auto source : sources)
    {
        for (const auto destination : destinations)
        {
            CAPTURE(source);
            CAPTURE(destination);
            const auto document = withRoute (
                *graphDocument(), source, destination, "1");
            const auto compiled = compileRuntimePreset (*document, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            REQUIRE(compiled.preset->modulationRouteCount == 1);
            ++livePairs;
        }
    }
    CHECK(livePairs == 200);
}

TEST_CASE("Amp feedback keeps fallback only for inherited routes")
{
    const GeneratedAssets assets;
    constexpr std::array destinations {
        "Amp Envelope:0", "Amp Envelope:3",
        "Amp Envelope:2", "Amp Envelope:4"};
    for (const auto destination : destinations)
    {
        CAPTURE(destination);
        const auto current = withRoute (
            *graphDocument(), "Amp Envelope:0", destination);
        CHECK_FALSE(compileRuntimePreset (*current, assets).preset);

        auto bytes = replaceOnce (
            *graphDocument()->bytes(), "2.0.11", "2.0.9");
        bytes.insert (
            bytes.find ("</MODMATRIX>"),
            connection ("Amp Envelope:0", destination));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->modulationRouteCount == 0);
    }

    auto liveBytes = replaceOnce (
        *graphDocument()->bytes(), "2.0.11", "2.0.9");
    liveBytes.insert (
        liveBytes.find ("</MODMATRIX>"),
        connection ("Macro:0", "Amp Envelope:2"));
    const auto inherited = preset::parse (std::move (liveBytes));
    REQUIRE(inherited.document);
    const auto live = compileRuntimePreset (*inherited.document, assets);
    REQUIRE(live.preset);
    CHECK(live.preset->modulationRouteCount == 1);

    const auto curvedEnvelope = graphDocument (
        0x3FU, "1", "1", "0", {{"Envelope 2 Attack Slope", "0.2"}});
    const auto currentEnvelopeRoute = withRoute (
        *curvedEnvelope, "Macro:0", "Envelope 2:2");
    const auto currentEnvelopeResult = compileRuntimePreset (
        *currentEnvelopeRoute, assets);
    REQUIRE(currentEnvelopeResult.preset);
    CHECK(currentEnvelopeResult.preset->modulationRouteCount == 1);

    auto inheritedEnvelopeBytes = replaceOnce (
        *curvedEnvelope->bytes(), "2.0.11", "2.0.9");
    inheritedEnvelopeBytes.insert (
        inheritedEnvelopeBytes.find ("</MODMATRIX>"),
        connection ("Macro:0", "Envelope 2:2"));
    const auto inheritedEnvelope = preset::parse (
        std::move (inheritedEnvelopeBytes));
    REQUIRE(inheritedEnvelope.document);
    const auto inheritedEnvelopeResult = compileRuntimePreset (
        *inheritedEnvelope.document, assets);
    REQUIRE(inheritedEnvelopeResult.preset);
    CHECK(inheritedEnvelopeResult.preset->modulationRouteCount == 1);
}

TEST_CASE("an upgrade keeps existing routes without accepting new unsupported routes")
{
    const GeneratedAssets assets;
    const auto base = replaceOnce (*graphDocument()->bytes(), "2.0.11", "2.0.9");
    const auto upgrade = [&] (const std::string& route)
    {
        auto bytes = base;
        bytes.insert (bytes.find ("</MODMATRIX>"), route + connection ("Glidetracking:0", "Source 1:1"));
        const auto older = preset::parse (std::move (bytes));
        REQUIRE(older.document);
        const auto upgraded = preset::upgradeTo2011 (*older.document);
        REQUIRE(upgraded.valid());
        return graphEdit (*upgraded.document, "Source 1 Level", "0.5");
    };

    const auto route = connection ("LFO 1:0", "Source 1:1");
    const auto edited = upgrade (route);
    const auto compiled = compileRuntimePreset (*edited, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->modulationRouteCount == 2);
    CHECK(compiled.preset->modulationRoutes[0].source
          == solstice::synth::RuntimeModulationSource::Lfo);
    CHECK(compiled.preset->modulationRoutes[1].source
          == solstice::synth::RuntimeModulationSource::Glide);
    auto current = *edited->bytes();
    current.insert (
        current.find ("</MODMATRIX>"),
        connection ("Multi-mod 1:0", "Multi-mod 2:0"));
    const auto changed = preset::parse (std::move (current));
    REQUIRE(changed.valid());
    const auto rejected = compileRuntimePreset (*changed.document, assets);
    REQUIRE_FALSE(rejected.preset);
    CHECK(rejected.diagnostics.front().error == RuntimePresetError::UnsupportedRoute);

    // Returns an empty string when the document compiles.
    const auto failure = [&assets] (const preset::PresetDocument& document)
    {
        const auto result = compileRuntimePreset (document, assets);
        return result.preset ? std::string {} : result.errorMessage (document);
    };
    const auto invalid = upgrade (connection ("LFO 1:0", "Source 99:1"));
    CHECK_FALSE(failure (*invalid).empty());
    const auto curved = upgrade (replaceOnce (route, "coef=\"0.0\"", "coef=\"0.5\""));
    CHECK(failure (*curved) == "");
    const auto overBent = upgrade (replaceOnce (route, "coef=\"0.0\"", "coef=\"1.5\""));
    CHECK_FALSE(failure (*overBent).empty());
    const auto duplicate = upgrade (route + route);
    CHECK_FALSE(failure (*duplicate).empty());

    const auto olderSources = upgrade (connection ("Note On Randomise 4:0", "Source 1:2")
        + connection ("Keytracking 1:0", "Source 1:7") + connection ("Multi-mod 1:0", "Source 2:6")
        + connection ("Note On Flip Flop 1:0", "Source 1:4") + connection ("Lift 1:0", "No Modulation:0")
        + connection ("No Modulation:0", "Source 1:15"));
    CHECK(failure (*olderSources) == "");
    const auto bothEmpty = upgrade (connection ("No Modulation:0", "No Modulation:0"));
    CHECK_FALSE(failure (*bothEmpty).empty());
}

TEST_CASE("inherited empty endpoints stay byte-stable and produce no runtime route")
{
    const GeneratedAssets assets;
    const auto old = replaceOnce (*graphDocument()->bytes(), "2.0.11", "2.0.9");
    const auto constantConnection = [] (
        std::string_view source, std::string_view destination, std::string_view weight)
    {
        return "    <CONNECTION source=\"" + std::string (source)
            + "\" dest=\"" + std::string (destination) + "\" weight=\"" + std::string (weight)
            + "\">\r\n"
            + "      <CURVE_STATE>\r\n"
            + "        <NODE x=\"0.0\" y=\"1.0\" coef=\"0.5\"/>\r\n"
            + "        <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
            + "      </CURVE_STATE>\r\n"
            + "    </CONNECTION>\r\n";
    };
    const auto upgrade = [&] (const std::string& routes)
    {
        auto bytes = old;
        bytes.insert (bytes.find ("</MODMATRIX>"), routes);
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.document);
        const auto upgraded = preset::upgradeTo2011 (*parsed.document);
        REQUIRE(upgraded.valid());
        return upgraded.document;
    };
    const auto placeholders =
        constantConnection ("Lift 1:0", "No Modulation:0", "0.75")
        + constantConnection ("No Modulation:0", "Source 1:15", "-0.5");
    const auto glide = connection ("Glidetracking:0", "Source 1:1");
    const auto withPlaceholders = upgrade (placeholders + glide);
    const auto withoutPlaceholders = upgrade (glide);
    const auto compiled = compileRuntimePreset (*withPlaceholders, assets);
    const auto reference = compileRuntimePreset (*withoutPlaceholders, assets);
    REQUIRE(compiled.preset);
    REQUIRE(reference.preset);
    CHECK(compiled.preset->modulationRouteCount == 1);
    CHECK(renderGraph (*compiled.preset).left == renderGraph (*reference.preset).left);
    CHECK(renderGraph (*compiled.preset).right == renderGraph (*reference.preset).right);
    REQUIRE(withPlaceholders->connections().size() == 3);
    CHECK(withPlaceholders->bytes()->find (placeholders) != std::string::npos);
    CHECK(withPlaceholders->connections()[0].inherited);
    CHECK(withPlaceholders->connections()[1].inherited);

    const auto failure = [&assets] (const preset::PresetDocument& document)
    {
        const auto result = compileRuntimePreset (document, assets);
        CHECK_FALSE(result.preset);
        REQUIRE_FALSE(result.diagnostics.empty());
        return result.diagnostics.front();
    };
    for (const auto& bad : {
             constantConnection ("Unknown:0", "No Modulation:0", "0.5"),
             constantConnection ("No Modulation:0", "Unknown:0", "0.5"),
             constantConnection ("No Modulation:0", "Source 99:1", "0.5"),
             constantConnection ("No Modulation:1", "Source 1:1", "0.5"),
             constantConnection ("No Modulation:0", "No Modulation:0", "0.5"),
             replaceOnce (constantConnection ("Lift 1:0", "No Modulation:0", "0.5"),
                 "coef=\"0.5\"", "coef=\"1.1\""),
         })
    {
        INFO(bad);
        const auto diagnostic = failure (*upgrade (bad));
        CHECK((diagnostic.error == RuntimePresetError::UnsupportedRoute
            || diagnostic.error == RuntimePresetError::UnsupportedCurveShape));
        CHECK(diagnostic.route == 1);
    }

    const auto current = preset::parse (withPlaceholders->bytes()->substr (0));
    REQUIRE(current.valid());
    const auto reopened = failure (*current.document);
    CHECK(reopened.error == RuntimePresetError::UnsupportedRoute);
    CHECK(reopened.route == 1);

    const auto duplicate = upgrade (constantConnection (
        "Lift 1:0", "No Modulation:0", "0.5") + constantConnection (
        "Lift 1:0", "No Modulation:0", "0.5"));
    const auto duplicateResult = compileRuntimePreset (*duplicate, assets);
    REQUIRE_FALSE(duplicateResult.preset);
    CHECK(duplicateResult.diagnostics.back().error == RuntimePresetError::DuplicateRoute);
    CHECK(duplicateResult.diagnostics.back().route == 2);
}

TEST_CASE("zero-weight empty routes do not bypass route validation")
{
    const GeneratedAssets assets;
    const std::string empty =
        "    <CONNECTION source=\"Amp Envelope:0\" dest=\"Output Mixer Gain:0\" weight=\"-0.0\">\r\n"
        "      <CURVE_STATE/>\r\n"
        "    </CONNECTION>\r\n";
    const auto compile = [&assets] (const std::string& route)
    {
        auto bytes = *graphDocument()->bytes();
        bytes.insert (bytes.find ("</MODMATRIX>"), route);
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        return compileRuntimePreset (*parsed.document, assets);
    };
    const auto omitted = compile (empty);
    REQUIRE(omitted.preset);
    CHECK(omitted.preset->modulationRouteCount == 0);
    const auto duplicate = compile (empty + empty);
    REQUIRE_FALSE(duplicate.preset);
    CHECK(duplicate.diagnostics.back().error == RuntimePresetError::DuplicateRoute);
    CHECK(duplicate.diagnostics.back().route == 2);

    const auto nonzero = compile (replaceOnce (empty, "weight=\"-0.0\"", "weight=\"1\""));
    REQUIRE_FALSE(nonzero.preset);
    CHECK(nonzero.diagnostics.front().error == RuntimePresetError::UnsupportedCurveShape);
    const auto unsupported = compile (replaceOnce (
        empty, "Amp Envelope:0\" dest=", "Unknown:0\" dest="));
    REQUIRE_FALSE(unsupported.preset);
    CHECK(unsupported.diagnostics.front().error == RuntimePresetError::UnsupportedRoute);
    const auto onePoint = compile (replaceOnce (empty, "<CURVE_STATE/>",
        "<CURVE_STATE><NODE x=\"0.0\" y=\"0.0\"/></CURVE_STATE>"));
    REQUIRE_FALSE(onePoint.preset);
    CHECK(onePoint.diagnostics.front().error == RuntimePresetError::UnsupportedCurveShape);
    const auto invalidZero = compile (replaceOnce (empty, "<CURVE_STATE/>",
        "<CURVE_STATE><NODE x=\"0.0\" y=\"0.0\" coef=\"1.1\"/>"
        "<NODE x=\"1.0\" y=\"1.0\"/></CURVE_STATE>"));
    REQUIRE_FALSE(invalidZero.preset);
    CHECK(invalidZero.diagnostics.front().error == RuntimePresetError::UnsupportedCurveShape);
}

TEST_CASE("the compiler reports unsupported route curves and route rules")
{
    const GeneratedAssets assets;
    auto bytes = withAmpEnvelopeRoutes (*graphDocument()->bytes());
    bytes = replaceOnce (
        bytes, "coef=\"0.0\"", "coef=\"1.5\"");
    const auto curved = preset::parse (std::move (bytes));
    REQUIRE(curved.valid());
    const auto curveResult = compileRuntimePreset (*curved.document, assets);
    REQUIRE_FALSE(curveResult.preset);
    CHECK(curveResult.diagnostics.front().curve == ModulationCurveError::UnsupportedCoefficient);
    CHECK(curveResult.errorMessage (*curved.document)
        == "Modulation route 1 (Amp Envelope:0 to Output Mixer Gain:0) has an unsupported curve or amount.");

    const auto roundedCoefficient = preset::parse (replaceOnce (
        withAmpEnvelopeRoutes (*graphDocument()->bytes()),
        "coef=\"0.0\"", "coef=\"1.000000001\""));
    REQUIRE(roundedCoefficient.valid());
    CHECK_FALSE(compileRuntimePreset (*roundedCoefficient.document, assets).preset);

    const auto expressionCoefficient = preset::parse (replaceOnce (
        *graphDocument()->bytes(), "coef=\"0.0\"", "coef=\"1.000000001\""));
    REQUIRE(expressionCoefficient.valid());
    CHECK_FALSE(compileRuntimePreset (*expressionCoefficient.document, assets).preset);

    bytes = *graphDocument()->bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close, connection ("Amp Envelope:0", "Amp Envelope:0"));
    const auto invalidRoute = preset::parse (std::move (bytes));
    REQUIRE(invalidRoute.valid());
    const auto routeResult = compileRuntimePreset (*invalidRoute.document, assets);
    REQUIRE_FALSE(routeResult.preset);
    REQUIRE(routeResult.diagnostics.size() == 1);
    CHECK(routeResult.diagnostics.front().error == RuntimePresetError::UnsupportedRoute);
    CHECK(routeResult.diagnostics.front().field == "pair");
}

TEST_CASE("Trombone Ensemble Brass 2.0.9 route 32 keeps Fine until the Random source plays")
{
    const GeneratedAssets assets;
    auto bytes = replaceOnce (*graphDocument()->bytes(), "2.0.11", "2.0.9");
    std::string routes;
    for (int n = 0; n < 31; ++n)
        routes += connection ("Macro:" + std::to_string (n / 7),
            "Source 1:" + std::to_string (n % 7));
    routes += connection ("Note On Randomise 1:0", "Source 3:2");
    bytes.insert (bytes.find ("</MODMATRIX>"), routes);
    const auto parsed = preset::parse (std::move (bytes));
    const auto inherited = compileRuntimePreset (*parsed.document, assets);
    CHECK(inherited.diagnostics.empty());
    CHECK(inherited.preset);

    // A current pair has no inherited fallback.
    auto current = *graphDocument()->bytes();
    current.insert (current.find ("</MODMATRIX>"), connection ("Note On Randomise 1:0", "Source 3:2"));
    const auto reopened = preset::parse (std::move (current));
    const auto result = compileRuntimePreset (*reopened.document, assets);
    REQUIRE(result.preset);
    CHECK(result.diagnostics.empty());
    CHECK(result.preset->modulationRouteCount == 1);
    CHECK(result.preset->modulationRoutes[0].source
          == solstice::synth::RuntimeModulationSource::Randomise);
}

TEST_CASE("the compiler distinguishes duplicate routes from the route limit")
{
    const GeneratedAssets assets;
    std::string manyRoutes;
    std::size_t storedRoutes = 0;
    const auto addRoute = [&] (const std::string& source, const std::string& destination)
    {
        manyRoutes += connection (source, destination);
        ++storedRoutes;
    };
    for (std::size_t macro = 0; macro < 5; ++macro)
    {
        const auto source = "Macro:" + std::to_string (macro);
        addRoute (source, "Amp Envelope:0");
        addRoute (source, "Amp Envelope:3");
        for (std::size_t envelope = 2; envelope <= 5; ++envelope)
            addRoute (source, "Envelope " + std::to_string (envelope) + ":2");
        for (std::size_t lfo = 1; lfo <= 5; ++lfo)
        {
            addRoute (source, "LFO " + std::to_string (lfo) + ":0");
            addRoute (source, "LFO " + std::to_string (lfo) + ":1");
        }
        for (std::size_t sourceSlot = 1; sourceSlot <= 6; ++sourceSlot)
            addRoute (source, "Source " + std::to_string (sourceSlot) + ":0");
        for (std::size_t multi = 1; multi <= 2; ++multi)
            addRoute (source, "Multi-mod " + std::to_string (multi) + ":1");
    }
    for (std::size_t press = 1; press <= 4; ++press)
    {
        const auto source = "Press " + std::to_string (press) + ":0";
        addRoute (source, "Amp Envelope:0");
        addRoute (source, "Math 1:0");
        addRoute (source, "Math 2:0");
    }
    REQUIRE(storedRoutes == 132);
    auto manyBytes = *graphDocument()->bytes();
    manyBytes.insert (manyBytes.find ("</MODMATRIX>"), manyRoutes);
    const auto preserved = manyBytes;
    const auto many = preset::parse (std::move (manyBytes));
    REQUIRE(many.valid());
    const auto manyResult = compileRuntimePreset (*many.document, assets);
    REQUIRE_MESSAGE(manyResult.preset, manyResult.errorMessage (*many.document));
    CHECK(manyResult.preset->modulationRouteCount == storedRoutes);
    CHECK(*many.document->bytes() == preserved);
    const auto manyAudio = renderGraph (*manyResult.preset);
    CHECK((hasAudio (manyAudio.left) || hasAudio (manyAudio.right)));

    auto bytes = *graphDocument()->bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    const auto route = connection ("Amp Envelope:0", "Output Mixer Gain:2");
    bytes.insert (close, route + route);
    const auto duplicate = preset::parse (bytes);
    REQUIRE(duplicate.valid());
    const auto duplicateResult = compileRuntimePreset (*duplicate.document, assets);
    REQUIRE_FALSE(duplicateResult.preset);
    CHECK(duplicateResult.errorMessage (*duplicate.document)
        == "Modulation route 2 (Amp Envelope:0 to Output Mixer Gain:2) duplicates an earlier route.");

    for (std::size_t count = 2; count < solstice::synth::maxRuntimeRoutes; ++count)
        bytes.insert (close, route);
    bytes.insert (bytes.find ("</MODMATRIX>"), connection ("LFO 1:0", "Source 1:1"));
    const auto overLimit = preset::parse (std::move (bytes));
    REQUIRE(overLimit.valid());
    const auto limitResult = compileRuntimePreset (*overLimit.document, assets);
    REQUIRE_FALSE(limitResult.preset);
    CHECK(limitResult.errorMessage (*overLimit.document)
        == "Modulation route 257 (LFO 1:0 to Source 1:1) exceeds the limit of 256 routes.");
}

TEST_CASE("the compiler reads exponent parameters and route weights")
{
    const GeneratedAssets assets;
    const auto decimal = withRoute (
        *graphDocument (0x01U, "1", "0", "0", {{"Source 1 Level", "0.5"}}),
        "Macro:0", "Source 1:0", "0.5");
    const auto exponent = withRoute (
        *graphDocument (0x01U, "1", "0", "0", {{"Source 1 Level", "5e-1"}}),
        "Macro:0", "Source 1:0", "5e-1");
    const auto decimalCompiled = compileRuntimePreset (*decimal, assets);
    const auto exponentCompiled = compileRuntimePreset (*exponent, assets);
    REQUIRE_MESSAGE(decimalCompiled.preset, decimalCompiled.errorMessage (*decimal));
    REQUIRE_MESSAGE(exponentCompiled.preset, exponentCompiled.errorMessage (*exponent));
    const auto expected = renderGraph (*decimalCompiled.preset);
    const auto actual = renderGraph (*exponentCompiled.preset);
    CHECK(actual.left == expected.left);
    CHECK(actual.right == expected.right);
}

TEST_CASE("Strike can modulate the decay of every native envelope")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U);
    document = withRoute (*document, "Strike 1:0", "Envelope 3:1", "0.5");
    document = withRoute (*document, "Strike 1:0", "Envelope 3:4", "0.25");
    document = withRoute (*document, "Envelope 3:0", "Source 1:0", "1.0");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
    REQUIRE(compiled.preset->modulationRouteCount == 3);
    CHECK(compiled.preset->noteSources);
    CHECK(compiled.preset->noteSources->envelopeCompiled[1]);
    CHECK(compiled.preset->modulationRoutes[0].destination
        == RuntimeModulationDestination::EnvelopeDecay);
    CHECK(compiled.preset->modulationRoutes[0].target == 1);
    CHECK(compiled.preset->modulationRoutes[1].destination
        == RuntimeModulationDestination::EnvelopeLevel);
    const auto rendered = renderGraph (*compiled.preset);
    CHECK(hasAudio (rendered.left));
}

TEST_CASE("the compiler reads descending Keytracking curves without changing bytes")
{
    auto bytes = *graphDocument()->bytes();
    const auto start = bytes.find ("  <KEYTRACKING1");
    const auto close = bytes.find ("  </KEYTRACKING1>", start);
    REQUIRE(start != std::string::npos);
    REQUIRE(close != std::string::npos);
    const std::string curve =
        "  <KEYTRACKING1 mode=\"2\">\r\n"
        "    <NODE pitch=\"1.0\" amount=\"0.25\"/>\r\n"
        "    <NODE pitch=\"0.5\" amount=\"0.75\"/>\r\n"
        "    <NODE pitch=\"0.0\" amount=\"1.0\"/>\r\n"
        "  </KEYTRACKING1>";
    bytes.replace (
        start, close + std::string_view {"  </KEYTRACKING1>"}.size() - start,
        curve);
    bytes.insert (
        bytes.find ("</MODMATRIX>"),
        connection ("Keytracking 1:0", "Source 1:0"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto original = *parsed.document->bytes();
    const GeneratedAssets assets;
    const auto compiled = compileRuntimePreset (
        *parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    CHECK(compiled.preset->modulationRouteCount == 1);
    CHECK(*parsed.document->bytes() == original);
    const auto rendered = renderGraph (*compiled.preset);
    CHECK(hasAudio (rendered.left));
}

TEST_CASE("Equator 1 empty Keytracking uses the legacy linear default")
{
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"00000000000000000000000000000047\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Keytracking 1:0\" dest=\"Filter 1 Cutoff:0\" weight=\"0.4\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <UNKNOWN data=\"kept\"/>\n"
        "  <KEYTRACKING mode=\"0\"/>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 1Filter 1\" value=\"1\"/>\n"
        "  <PARAM id=\"Filter 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"Filter 1CutOff\" value=\"0.2\"/>\n"
        "  <PARAM id=\"Filter 1 to Dry\" value=\"1\"/>\n"
        "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.document);
    REQUIRE(preset::playable (*parsed.document));
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    REQUIRE(compiled.preset->noteSources);
    REQUIRE(compiled.preset->modulationRouteCount == 1);
    const auto& lane = compiled.preset->noteSources->keytracking[0];
    CHECK(lane.mode == solstice::synth::KeytrackingMode::Add);
    CHECK(lane.curve.pointCount == 2);
    CHECK(evaluateModulationCurve (lane.curve, 0.0F) == doctest::Approx (0.0F));
    CHECK(evaluateModulationCurve (lane.curve, 0.5F) == doctest::Approx (0.5F));
    CHECK(evaluateModulationCurve (lane.curve, 1.0F) == doctest::Approx (1.0F));
    CHECK(*parsed.document->bytes() == bytes);

    const auto scale = preset::parse (
        replaceOnce (bytes, "mode=\"0\"", "mode=\"1\""));
    REQUIRE(scale.document);
    // Studio Player uses the key position for an empty curve in every mode.
    const auto scaled = compileRuntimePreset (*scale.document, assets);
    REQUIRE_MESSAGE(scaled.preset, scaled.errorMessage (*scale.document));
    const auto& scaleLane = scaled.preset->noteSources->keytracking[0];
    CHECK(scaleLane.mode == solstice::synth::KeytrackingMode::Scale);
    CHECK(evaluateModulationCurve (scaleLane.curve, 0.5F) == doctest::Approx (0.5F));

    auto current = *graphDocument()->bytes();
    const auto start = current.find ("  <KEYTRACKING1");
    const auto close = current.find ("  </KEYTRACKING1>", start);
    REQUIRE(start != std::string::npos);
    REQUIRE(close != std::string::npos);
    current.replace (
        start, close + std::string_view {"  </KEYTRACKING1>"}.size() - start,
        "  <KEYTRACKING1 mode=\"0\"/>");
    current.insert (
        current.find ("</MODMATRIX>"),
        connection ("Keytracking 1:0", "Source 1:0"));
    const auto modern = preset::parse (std::move (current));
    REQUIRE(modern.valid());
    CHECK_FALSE(compileRuntimePreset (
                    *modern.document, GeneratedAssets {}).preset);
}

TEST_CASE("Equator 1 Ring Mod plays Source 2 times Source 1 through its own sends")
{
    // Studio Player upgrades RingModEnabled to Source 2 Ring Mod Source 0 at amount 1.
    const auto document = [] (const char* enabled, const char* dry)
    {
        return std::string (
            "<EQUATOR_PRESET version=\"1.9.7\" uuid=\"00000000000000000000000000000050\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n"
            "  </MODMATRIX>\n"
            "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Level\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 1Dry\" value=\"0\"/>\n"
            "  <PARAM id=\"OSC 2Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 2Level\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 2Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 2Dry\" value=\"0\"/>\n"
            "  <PARAM id=\"RingModEnabled\" value=\"") + enabled + "\"/>\n"
            "  <PARAM id=\"RingModDry\" value=\"" + dry + "\"/>\n"
            "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeLevel\" value=\"1\"/>\n"
            "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
            "</EQUATOR_PRESET>\n";
    };
    Equator1Assets assets;
    const auto render = [&assets] (const std::string& bytes)
    {
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        CHECK(*parsed.document->bytes() == bytes);
        return rms (renderGraph (*compiled.preset).left);
    };
    CHECK(render (document ("1", "1")) > 0.0);
    CHECK(render (document ("0", "1")) == 0.0);
    CHECK(render (document ("1", "0")) == 0.0);
}

TEST_CASE("an Equator 1 voice with no output route ends with its Amp Envelope")
{
    // Studio Player fades and ends Equator 1 sources that no route connects to the Amp Envelope.
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"00000000000000000000000000000048\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
        "  <PARAM id=\"Amp EnvelopeLevel\" value=\"1\"/>\n"
        "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
        "  <PARAM id=\"Amp EnvelopeRelease\" value=\"0.03\"/>\n"
        "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.document);
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    REQUIRE(compiled.preset->modulationRouteCount == 0);
    PresetProcessor processor (*compiled.preset, 48000.0);
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0};
    std::vector<StereoBlock> blocks (40);
    for (std::size_t block = 0; block < blocks.size(); ++block)
    {
        const auto* event = block == 0 ? &graphNote : block == 10 ? &off : nullptr;
        processor.processBlock (blocks[block], event, event == nullptr ? 0 : 1);
    }
    CHECK(hasAudio (blocks[5].left));
    CHECK(std::all_of (blocks.back().left.begin(), blocks.back().left.end(),
                       [] (float value) { return value == 0.0F; }));
}

TEST_CASE("Equator 1 envelope times use the Equator 1 time range")
{
    // Equator2 plays an Equator 1 time at 5/32 of the Equator2 time for the same value.
    // A synced Attack keeps its beat division. Release ignores BPM Sync.
    const auto compile = [] (const char* sync)
    {
        const auto bytes = std::string (
            "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000053\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n"
            "    <CONNECTION source=\"Strike 1:0\" dest=\"Envelope 4:1\" weight=\"0.5\" mapping=\"0\"/>\n"
            "  </MODMATRIX>\n"
            "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeAttack\" value=\"0.4\"/>\n"
            "  <PARAM id=\"Amp EnvelopeRelease\" value=\"0.4\"/>\n"
            "  <PARAM id=\"Amp EnvelopeBPM Sync Enabled\" value=\"") + sync + "\"/>\n"
            "</EQUATOR_PRESET>\n";
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        Equator1Assets assets;
        auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return std::move (compiled.preset);
    };
    const auto free = compile ("0");
    const auto synced = compile ("1");
    // 0.0001 + 31.9999 * (0.4 * sqrt (5 / 32))^2 is about 5 * 0.4^2 seconds.
    CHECK(free->sources[0].config.attackSeconds == doctest::Approx (0.8F).epsilon (0.01));
    CHECK(free->sources[0].config.releaseSeconds == doctest::Approx (0.805F).epsilon (0.01));
    CHECK(synced->sources[0].config.releaseSeconds
          == doctest::Approx (free->sources[0].config.releaseSeconds));
    CHECK(synced->sources[0].config.attackSeconds
          != doctest::Approx (free->sources[0].config.attackSeconds));
    REQUIRE(free->modulationRouteCount == 1);
    CHECK(free->modulationRoutes[0].weight == doctest::Approx (0.5F * 0.3952847F));
}

TEST_CASE("Equator 1 Amp Envelope Level sets the gain once through the level route")
{
    // In Equator2, Amp Envelope Level 0.5 gives the same level as a route weight of 0.5.
    const auto document = [] (const char* weight, const char* level)
    {
        return std::string (
            "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000052\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n"
            "    <CONNECTION source=\"Amp Envelope:0\" dest=\"Oscillator Level:0\" weight=\"") + weight
            + "\" mapping=\"0\"/>\n"
            "  </MODMATRIX>\n"
            "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Level\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeLevel\" value=\"" + level + "\"/>\n"
            "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
            "</EQUATOR_PRESET>\n";
    };
    Equator1Assets assets;
    const auto render = [&assets] (const std::string& bytes)
    {
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return rms (renderGraph (*compiled.preset).left);
    };
    const auto full = render (document ("1", "1"));
    const auto weighted = render (document ("0.5", "1"));
    const auto lowered = render (document ("1", "0.5"));
    REQUIRE(full > 0.0);
    CHECK(weighted < full);
    CHECK(lowered == doctest::Approx (weighted).epsilon (0.01));
}

TEST_CASE("Equator 1 Noise plays at the same level for each note velocity")
{
    // Equator2 renders an Equator 1 Noise or Sampler source at the same level at velocity 50 and 100.
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000054\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Amp Envelope:0\" dest=\"Noise Level:0\" weight=\"1\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"NoiseEnabled\" value=\"1\"/>\n"
        "  <PARAM id=\"NoiseLevel\" value=\"1\"/>\n"
        "  <PARAM id=\"NoiseDry\" value=\"1\"/>\n"
        "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
        "  <PARAM id=\"Amp EnvelopeLevel\" value=\"1\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.document);
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    const auto render = [&compiled] (int velocity)
    {
        PresetProcessor processor (*compiled.preset, 48000.0);
        const MidiEvent note {MidiEvent::Type::NoteOn, 16, 60, velocity};
        std::vector<StereoBlock> blocks (8);
        for (std::size_t block = 0; block < blocks.size(); ++block)
            processor.processBlock (blocks[block], block == 0 ? &note : nullptr, block == 0 ? 1 : 0);
        double sum = 0.0;
        for (const auto& block : blocks)
            sum += rms (block.left);
        return sum;
    };
    const auto loud = render (100);
    REQUIRE(loud > 0.0);
    CHECK(render (50) == doctest::Approx (loud).epsilon (0.01));
}

TEST_CASE("Equator 1 Samplers use the +12 dB boost")
{
    // Equator2 turns on Sampler Normalisation Gain when it opens an Equator 1 preset.
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000055\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
        "  <PARAM id=\"Sampler 1Enabled\" value=\"0\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.document);
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    CHECK(compiled.preset->sources[3].config.normalizeSample);
    CHECK(compiled.preset->sources[4].config.normalizeSample);
    CHECK_FALSE(compiled.preset->sources[0].config.normalizeSample);
}

TEST_CASE("Equator 1 Keytracking points accept stored-number exponents")
{
    const auto legacyDocument = [] (const std::string& point)
    {
        return std::string {
            "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"0000000000000000000000000000004a\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n"
            "    <CONNECTION source=\"Keytracking 1:0\" dest=\"Filter 1 Cutoff:0\" weight=\"0.4\" mapping=\"0\"/>\n"
            "  </MODMATRIX>\n"
            "  <KEYTRACKING mode=\"1\">\n"
            + point
            + "    <NODE pitch=\"1\" amount=\"1\"/>\n"
              "  </KEYTRACKING>\n"
              "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
              "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
              "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
              "  <PARAM id=\"OSC 1Filter 1\" value=\"1\"/>\n"
              "  <PARAM id=\"Filter 1Enabled\" value=\"1\"/>\n"
              "  <PARAM id=\"Filter 1CutOff\" value=\"0.2\"/>\n"
              "  <PARAM id=\"Filter 1 to Dry\" value=\"1\"/>\n"
              "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
              "</EQUATOR_PRESET>\n"};
    };
    const std::string decimal =
        "    <NODE pitch=\"0.0001\" amount=\"0.25\"/>\n"
        "    <NODE pitch=\"0.9999\" amount=\"0.75\"/>\n";
    const std::string exponent =
        "    <NODE pitch=\"1e-4\" amount=\"2.5e-1\"/>\n"
        "    <NODE pitch=\"9.999e-1\" amount=\"7.5e-1\"/>\n";
    const auto decimalBytes = legacyDocument (decimal);
    const auto exponentBytes = legacyDocument (exponent);
    const auto decimalDocument = preset::parse (decimalBytes);
    const auto exponentDocument = preset::parse (exponentBytes);
    REQUIRE(preset::playable (*decimalDocument.document));
    REQUIRE(preset::playable (*exponentDocument.document));
    Equator1Assets assets;
    const auto decimalPreset = compileRuntimePreset (
        *decimalDocument.document, assets);
    const auto exponentPreset = compileRuntimePreset (
        *exponentDocument.document, assets);
    REQUIRE_MESSAGE(
        decimalPreset.preset,
        decimalPreset.errorMessage (*decimalDocument.document));
    REQUIRE_MESSAGE(
        exponentPreset.preset,
        exponentPreset.errorMessage (*exponentDocument.document));
    CHECK(*decimalDocument.document->bytes() == decimalBytes);
    CHECK(*exponentDocument.document->bytes() == exponentBytes);
    REQUIRE(decimalPreset.preset->noteSources);
    REQUIRE(exponentPreset.preset->noteSources);
    for (const float input : {0.0F, 0.0001F, 0.5F, 0.9999F, 1.0F})
        CHECK(evaluateModulationCurve (
                  exponentPreset.preset->noteSources->keytracking[0].curve,
                  input)
              == doctest::Approx (evaluateModulationCurve (
                  decimalPreset.preset->noteSources->keytracking[0].curve,
                  input)));
}

TEST_CASE("Equator 1 legacy Expression curves accept stored-number exponents")
{
    const auto legacyDocument = [] (const std::string& version,
                                    const std::string& strike,
                                    const std::string& slide)
    {
        return std::string {
            "<EQUATOR_PRESET version=\"" + version
            + "\" uuid=\"00000000000000000000000000000049\" tags=\"fixture\">\n"
              "  <MODMATRIX/>\n"
              "  <STRIKE0>\n"
              "    <Point X=\"0\" Y=\"0\"/>\n"
              + strike
              + "    <Point X=\"1\" Y=\"1\"/>\n"
                "  </STRIKE0>\n"
                "  <SLIDE0>\n"
                + slide
                + "    <Point X=\"1\" Y=\"1\"/>\n"
                "  </SLIDE0>\n"
                "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
                "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
                "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
                "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
                "  <PARAM id=\"Amp EnvelopeAttack\" value=\"0\"/>\n"
                "  <PARAM id=\"Amp EnvelopeDecay\" value=\"0\"/>\n"
                "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
                "  <PARAM id=\"Amp EnvelopeRelease\" value=\"0\"/>\n"
                "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
                "  <PARAM id=\"Slide Absolute To Relative Mode Enabled\" value=\"1\"/>\n"
                "</EQUATOR_PRESET>\n"};
    };
    const std::string decimalStrike =
        "    <Point X=\"0.0001\" Y=\"0.25\" "
        "Coefficient=\"-0.000000059604644775390625\"/>\n";
    const std::string exponentStrike =
        "    <Point X=\"1e-4\" Y=\"2.5e-1\" "
        "Coefficient=\"-5.9604644775390625e-08\"/>\n";
    const std::string decimalSlide =
        "    <Point X=\"-1\" Y=\"-1\" Coefficient=\"0\"/>\n";
    const std::string exponentSlide =
        "    <Point X=\"-1e0\" Y=\"-1e0\" Coefficient=\"0e0\"/>\n";
    const auto decimalBytes =
        legacyDocument ("1.9.6", decimalStrike, decimalSlide);
    const auto exponentBytes =
        legacyDocument ("1.9.6", exponentStrike, exponentSlide);
    const auto decimal = preset::parse (decimalBytes);
    const auto exponent = preset::parse (exponentBytes);
    REQUIRE(decimal.document);
    REQUIRE(preset::playable (*decimal.document));
    REQUIRE(preset::playable (*exponent.document));
    Equator1Assets assets;
    const auto decimalCompiled =
        compileRuntimePreset (*decimal.document, assets);
    const auto exponentCompiled =
        compileRuntimePreset (*exponent.document, assets);
    REQUIRE_MESSAGE(
        decimalCompiled.preset, decimalCompiled.errorMessage (*decimal.document));
    REQUIRE_MESSAGE(
        exponentCompiled.preset, exponentCompiled.errorMessage (*exponent.document));
    CHECK(*decimal.document->bytes() == decimalBytes);
    CHECK(*exponent.document->bytes() == exponentBytes);
    for (const float input : {0.0F, 0.0001F, 0.5F, 1.0F})
    {
        CHECK(evaluateModulationCurve (
                  exponentCompiled.preset->mpeCurves.strike[0], input)
              == evaluateModulationCurve (
                  decimalCompiled.preset->mpeCurves.strike[0], input));
    }
    for (const float input : {-1.0F, -0.5F, 0.0F, 0.5F, 1.0F})
    {
        CHECK(evaluateModulationCurve (
                  exponentCompiled.preset->mpeCurves.slide[0], input)
              == evaluateModulationCurve (
                  decimalCompiled.preset->mpeCurves.slide[0], input));
    }

    const auto outOfRange = preset::parse (legacyDocument (
        "1.9.6",
        "    <Point X=\"0.25\" Y=\"1.1e0\"/>\n",
        decimalSlide));
    REQUIRE(preset::playable (*outOfRange.document));
    CHECK_FALSE(compileRuntimePreset (*outOfRange.document, assets).preset);

    const auto malformed = preset::parse (legacyDocument (
        "1.9.6",
        "    <Point X=\"1e\" Y=\"0.25\"/>\n",
        decimalSlide));
    REQUIRE(malformed.document);
    CHECK_FALSE(compileRuntimePreset (*malformed.document, assets).preset);

    const auto modern = preset::parse (
        legacyDocument ("2.0.11", exponentStrike, exponentSlide));
    REQUIRE(modern.document);
    CHECK_FALSE(compileRuntimePreset (*modern.document, assets).preset);
}

TEST_CASE("Equator 1 Keytracking limits interpolated amounts to 0 to 1")
{
    // Studio Player interpolates the stored amounts and then limits the result.
    const auto document = [] (const std::string& nodes)
    {
        return
            "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"00000000000000000000000000000048\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n"
            "    <CONNECTION source=\"Keytracking 1:0\" dest=\"Oscillator Level:0\" weight=\"1\" mapping=\"0\"/>\n"
            "    <CONNECTION source=\"Amp Envelope:0\" dest=\"Oscillator Level:0\" weight=\"0.25\" mapping=\"0\"/>\n"
            "  </MODMATRIX>\n"
            "  <KEYTRACKING mode=\"1\">\n" + nodes + "  </KEYTRACKING>\n"
            "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Level\" value=\"0.5\"/>\n"
            "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeAttack\" value=\"0\"/>\n"
            "  <PARAM id=\"Amp EnvelopeDecay\" value=\"0\"/>\n"
            "  <PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeRelease\" value=\"0.1\"/>\n"
            "  <PARAM id=\"Amp EnvelopeLevel\" value=\"1\"/>\n"
            "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
            "</EQUATOR_PRESET>\n";
    };
    const auto nodes = [] (std::initializer_list<std::pair<const char*, const char*>> points)
    {
        std::string text;
        for (const auto& [pitch, amount] : points)
            text += "    <NODE pitch=\"" + std::string (pitch) + "\" amount=\""
                + std::string (amount) + "\"/>\n";
        return text;
    };
    Equator1Assets assets;
    const auto render = [&assets] (const std::string& bytes, const int note)
    {
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        CHECK(*parsed.document->bytes() == bytes);
        const MidiEvent event {MidiEvent::Type::NoteOn, 0, note, 127};
        auto processor = std::make_unique<PresetProcessor> (*compiled.preset, 48000.0);
        StereoBlock output;
        processor->processBlock (output, &event, 1);
        return output.left;
    };
    const auto high = document (nodes ({{"0", "0"}, {"0.5", "2"}, {"1", "0"}}));
    const auto limited = document (nodes ({{"0", "0"}, {"0.25", "1"}, {"0.75", "1"}, {"1", "0"}}));
    const auto clipped = document (nodes ({{"0", "0"}, {"0.5", "1"}, {"1", "0"}}));
    const auto low = document (nodes ({{"0", "-1"}, {"1", "1"}}));
    const auto floor = document (nodes ({{"0", "0"}, {"0.5", "0"}, {"1", "1"}}));
    for (const int note : {15, 45, 60, 90})
    {
        CHECK(render (high, note) == render (limited, note));
        CHECK(render (low, note) == render (floor, note));
    }
    CHECK(render (high, 15) != render (clipped, 15));
}

TEST_CASE("shared and source Comb filters keep the dry input and move the echo to the fixed delay")
{
    const Equator1Assets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "6"},
        {"Filter 1 Comb Delay", "0.25"}, {"Filter 1 Comb Mix", "1"},
        {"Filter 1 Comb Feedback", "0.35"}});
    const auto impulse = [&] (const preset::PresetDocument& document, float offset, std::size_t source = 0)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        const auto& config = source == 0 ? compiled.preset->filters[0]
                                         : compiled.preset->sources[source - 1].config.filter;
        solstice::synth::FilterProcessor filter (config, 48000.0);
        filter.modulateCombDelay (offset);
        std::array<float, 800> left {}, right {};
        left[0] = 1.0F;
        filter.processBlock (left.data(), right.data(), left.size());
        return left;
    };
    const auto low = impulse (*base, 0.0F);
    const auto high = impulse (*base, 0.5F);
    CHECK(low[0] == 1.0F);
    CHECK(high[0] == 1.0F);
    CHECK(std::all_of (low.begin() + 1, low.begin() + 248, [] (float x) { return x == 0; }));
    CHECK(std::all_of (high.begin() + 1, high.begin() + 723, [] (float x) { return x == 0; }));
    CHECK(low[248] == doctest::Approx (2.0 / 3.0));
    CHECK(high[723] == doctest::Approx (3.0 / 7.0));
    CHECK(high == impulse (*graphEdit (*base, "Filter 1 Comb Delay", "0.75"), 0.0F));

    const auto legacy = preset::parse (
        "<EQUATOR_PRESET version=\"1.9.0\" uuid=\"00000000000000000000000000000049\" tags=\"fixture\">"
        "<MODMATRIX/>"
        "<PARAM id=\"OSC 1Enabled\" value=\"1\"/>"
        "<PARAM id=\"OSC 1Waveform\" value=\"1\"/>"
        "<PARAM id=\"OSC 1Level\" value=\"1\"/>"
        "<PARAM id=\"OSC 1Filter 1\" value=\"1\"/>"
        "<PARAM id=\"Filter 1Enabled\" value=\"1\"/>"
        "<PARAM id=\"Filter 1Type\" value=\"6\"/>"
        "<PARAM id=\"Filter 1CombDelay\" value=\"0.25\"/>"
        "<PARAM id=\"Filter 1CombMix\" value=\"1\"/>"
        "<PARAM id=\"Filter 1CombFeedback\" value=\"0.35\"/>"
        "<PARAM id=\"Sampler Filter 1Enabled\" value=\"1\"/>"
        "<PARAM id=\"Sampler Filter 1Type\" value=\"6\"/>"
        "<PARAM id=\"Sampler Filter 1CombDelay\" value=\"0.25\"/>"
        "<PARAM id=\"Sampler Filter 1CombMix\" value=\"1\"/>"
        "<PARAM id=\"Sampler Filter 1CombFeedback\" value=\"0.35\"/>"
        "<PARAM id=\"Noise FilterEnabled\" value=\"1\"/>"
        "<PARAM id=\"Noise FilterType\" value=\"6\"/>"
        "<PARAM id=\"Noise FilterCombDelay\" value=\"0.25\"/>"
        "<PARAM id=\"Noise FilterCombMix\" value=\"-1\"/>"
        "<PARAM id=\"Input 1 to FX\" value=\"1\"/>"
        "</EQUATOR_PRESET>");
    REQUIRE(legacy.document);
    CHECK(impulse (*legacy.document, 0.0F) == low);
    CHECK(impulse (*legacy.document, 0.5F) == high);
    CHECK(impulse (*legacy.document, 0.0F, 4) == low);
    const auto noise = impulse (*legacy.document, 0.5F, 6);
    CHECK(noise[0] == 1.0F);
    CHECK(noise[723] == doctest::Approx (-3.0 / 7.0));
}

TEST_CASE("Filter 1 and Filter 2 controls modulate their own voice filters")
{
    const GeneratedAssets assets;
    struct Case { std::size_t filter; std::size_t index; const char* type; const char* base; const char* value; };
    const std::array<Case, 9> cases {{
        {1, 3, "6", "Comb Delay", "0.5"}, {1, 4, "6", "Comb Mix", "0"},
        {1, 5, "6", "Comb Feedback", "0"}, {1, 6, "14", "Waveshaper Bias", "0"},
        {1, 7, "14", "Waveshaper Level", "0.5"}, {1, 8, "0", "Tone HPF", "0"},
        {2, 1, "0", "Resonance", "0.1"}, {2, 8, "0", "Tone HPF", "0"},
        {2, 9, "0", "Tone LPF", "0.5"}}};
    for (const auto& item : cases)
    {
        CAPTURE(item.filter);
        CAPTURE(item.index);
        const auto prefix = "Filter " + std::to_string (item.filter);
        auto base = graphDocument (0x01U, "1", "1", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to Filter 2 Mixer Gain", "0"},
            {"Source 1 Wavetable Symmetry", "0"}, {"Source 1 Wavetable Unison", "1"},
            {"Filter 1 Enabled", "1"}, {"Filter 2 Enabled", "1"},
            {"Filter 1 Comb Delay", "0.1"}, {"Filter 1 Comb Mix", "1"},
            {"Filter 1 Tone Enabled", "1"}, {"Filter 2 Tone Enabled", "1"},
            {"Filter 1 Cutoff", "0.75"}, {"Filter 2 Cutoff", "0.75"},
            {"Filter 1 Drive", "0.5"}, {"Filter 2 Drive", "0.5"}});
        base = graphEdit (*base, "Source 1 to " + prefix + " Mixer Gain", "1");
        base = graphEdit (*base, prefix + " Type", item.type);
        base = graphEdit (*base, prefix + " " + item.base, item.value);
        const auto endpoint = prefix + ":" + std::to_string (item.index);
        const auto route = withRoute (*base, "Macro:0", endpoint, "0.5");
        const auto control = withRoute (*base, "Macro:0", endpoint, "0");
        const auto active = compileRuntimePreset (*route, assets);
        const auto quiet = compileRuntimePreset (*control, assets);
        REQUIRE_MESSAGE(active.preset, active.errorMessage (*route));
        REQUIRE_MESSAGE(quiet.preset, quiet.errorMessage (*control));
        REQUIRE(active.preset->modulationRouteCount == 1);
        CHECK(active.preset->modulationRoutes[0].destination
              == solstice::synth::sharedFilterDestination (item.filter - 1, item.index));
        CHECK(active.preset->modulationRoutes[0].target == item.filter - 1);
        const auto baseline = renderGraph (*active.preset);
        const auto reference = renderGraph (*quiet.preset, PerformanceSnapshot {1.0F});
        const auto changed = renderGraph (*active.preset, PerformanceSnapshot {1.0F});
        REQUIRE((hasAudio (baseline.left) || hasAudio (baseline.right)));
        CHECK(baseline.left == reference.left);
        CHECK(baseline.right == reference.right);
        CHECK((changed.left != reference.left || changed.right != reference.right));
        CHECK(changed.left == renderGraph (*active.preset, PerformanceSnapshot {1.0F}).left);
    }
}

TEST_CASE("Filter 2 Mixer Gain routes each bus and keeps both filters independent")
{
    const GeneratedAssets assets;
    constexpr std::array<const char*, 3> buses {"FX 1", "FX 2", "Dry"};
    for (std::size_t bus = 0; bus < buses.size(); ++bus)
    {
        CAPTURE(bus);
        auto base = graphDocument (0x01U, "0", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"}, {"Source 1 to Filter 2 Mixer Gain", "1"}});
        base = graphEdit (*base, "Input 2 to " + std::string (buses[bus]) + " Mixer Gain", "0");
        const auto endpoint = "Filter 2 Mixer Gain:" + std::to_string (bus);
        const auto route = withRoute (*base, "Macro:0", endpoint);
        const auto compiled = compileRuntimePreset (*route, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*route));
        CHECK(compiled.preset->modulationRoutes[0].destination == RuntimeModulationDestination::Filter2Send);
        CHECK(compiled.preset->modulationRoutes[0].target == 1);
        CHECK(compiled.preset->modulationRoutes[0].parameter == bus);
        const auto quiet = renderGraph (*compiled.preset);
        const auto opened = renderGraph (*compiled.preset, PerformanceSnapshot {1.0F});
        CHECK_FALSE((hasAudio (quiet.left) || hasAudio (quiet.right)));
        CHECK((hasAudio (opened.left) || hasAudio (opened.right)));

        const auto slide = withRoute (*base, "Slide 1:0", endpoint);
        const auto noteRoute = compileRuntimePreset (*slide, assets);
        REQUIRE_MESSAGE(noteRoute.preset, noteRoute.errorMessage (*slide));
        const MidiEvent events[] {graphNote, {MidiEvent::Type::ControlChange, 128, 0, 0, 1, 74, 127}};
        const auto still = renderGraph (*noteRoute.preset);
        const auto moved = renderGraph (*noteRoute.preset, events, 2);
        CHECK(std::equal (still.left.begin(), still.left.begin() + 128, moved.left.begin()));
        CHECK(moved.left != still.left);
    }
    const auto base = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "1"}, {"Source 1 to Filter 2 Mixer Gain", "1"}});
    auto both = withRoute (*base, "Macro:0", "Filter 1 Mixer Gain:2");
    both = withRoute (*both, "Macro:1", "Filter 2 Mixer Gain:2");
    const auto compiled = compileRuntimePreset (*both, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*both));
    const auto first = renderGraph (*compiled.preset, PerformanceSnapshot {1.0F});
    const auto second = renderGraph (*compiled.preset, PerformanceSnapshot {0.0F, 1.0F});
    CHECK(first.left == second.left);
}

TEST_CASE("LFO Fade modulates each lane before its output reaches a destination")
{
    const GeneratedAssets assets;
    for (std::size_t lane = 1; lane <= 5; ++lane)
    {
        CAPTURE(lane);
        const auto prefix = "LFO " + std::to_string (lane);
        auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Pan", "0"}, {"Source 1 Wavetable Symmetry", "0"}});
        base = graphEdit (*base, prefix + " Frequency", "0");
        base = graphEdit (*base, prefix + " Wave Shape", "2");
        base = graphEdit (*base, prefix + " Polarity", "1");
        base = graphEdit (*base, prefix + " Trigger", "1");
        base = graphEdit (*base, prefix + " Level", "1");
        base = graphEdit (*base, prefix + " Fade", "0");
        auto route = withRoute (*base, "Macro:0", prefix + ":2", "0.5");
        route = withRoute (*route, prefix + ":0", "Source 1:3", "0.8");
        auto control = withRoute (*base, "Macro:0", prefix + ":2", "0");
        control = withRoute (*control, prefix + ":0", "Source 1:3", "0.8");
        const auto active = compileRuntimePreset (*route, assets);
        const auto quiet = compileRuntimePreset (*control, assets);
        REQUIRE_MESSAGE(active.preset, active.errorMessage (*route));
        REQUIRE_MESSAGE(quiet.preset, quiet.errorMessage (*control));
        CHECK(active.preset->modulationRoutes[0].destination == RuntimeModulationDestination::LfoFade);
        const auto changed = renderGraph (*active.preset, PerformanceSnapshot {1.0F});
        const auto reference = renderGraph (*quiet.preset, PerformanceSnapshot {1.0F});
        REQUIRE((hasAudio (changed.left) || hasAudio (changed.right)));
        CHECK(changed.left != reference.left);
        CHECK(changed.right != reference.right);
    }
}

TEST_CASE("Math Scale Quantise and Lag change their own downstream output")
{
    const GeneratedAssets assets;
    for (std::size_t lane = 1; lane <= 4; ++lane)
    {
        CAPTURE(lane);
        const auto prefix = "Math " + std::to_string (lane);
        for (std::size_t control = 2; control <= 4; ++control)
        {
            CAPTURE(control);
            auto base = graphDocument (0x01U, "1", "0", "0", {
                {"Source 1 Pan", "0"}, {"Source 1 Wavetable Symmetry", "0"}});
            base = graphEdit (*base, prefix + " Mode", control == 2 ? "0" : control == 3 ? "2" : "5");
            base = graphEdit (*base, prefix + " Source 1 Amount", control == 2 ? "0.5" : control == 3 ? "0.35" : "0");
            base = graphEdit (*base, prefix + " Source 2 Amount", "0.5");
            base = graphEdit (*base, prefix + " Scale Factor", "0.25");
            base = graphEdit (*base, prefix + " Quantise Resolution", "0");
            base = graphEdit (*base, prefix + " Lag Amount", "0");
            auto route = withRoute (*base, "Macro:0", prefix + ":" + std::to_string (control));
            auto reference = withRoute (*base, "Macro:0", prefix + ":" + std::to_string (control), "0");
            if (control == 4)
            {
                route = withRoute (*route, "Press 1:0", prefix + ":0");
                reference = withRoute (*reference, "Press 1:0", prefix + ":0");
            }
            route = withRoute (*route, prefix + ":0", "Source 1:3", "0.8");
            reference = withRoute (*reference, prefix + ":0", "Source 1:3", "0.8");
            const auto active = compileRuntimePreset (*route, assets);
            const auto quiet = compileRuntimePreset (*reference, assets);
            REQUIRE_MESSAGE(active.preset, active.errorMessage (*route));
            REQUIRE_MESSAGE(quiet.preset, quiet.errorMessage (*reference));
            CHECK(active.preset->modulationRoutes[0].destination
                  == (control == 2 ? RuntimeModulationDestination::MathScale
                      : control == 3 ? RuntimeModulationDestination::MathQuantise
                                     : RuntimeModulationDestination::MathLag));
            const MidiEvent events[] {graphNote, {MidiEvent::Type::ChannelPressure, 16, 0, 0, 1, 0, 127}};
            const auto changed = renderGraph (*active.preset, events, 2, PerformanceSnapshot {1.0F});
            const auto expected = renderGraph (*quiet.preset, events, 2, PerformanceSnapshot {1.0F});
            REQUIRE((hasAudio (changed.left) || hasAudio (changed.right)));
            CHECK((changed.left != expected.left || changed.right != expected.right));
        }
    }
}

TEST_CASE("Amp Envelope moves Pulse Width Symmetry Unison and Stereo Spread live")
{
    solstice::synth::LocalAssetResolver assets ({}, {});
    auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Amp Envelope Attack", "0"}, {"Amp Envelope Decay", "0.1"}, {"Amp Envelope Sustain", "0.2"},
        {"Source 1 Wavetable Symmetry", "-0.375"}, {"Source 1 Wavetable Unison", "0"},
        {"Source 1 Wavetable Detune", "0.5"}, {"Source 1 Wavetable Stereo Spread", "0.25"}});
    const auto choice = preset::planWavetableChoice (*base, 1, "pulse", "Pulse");
    REQUIRE(choice.valid());
    const auto selected = preset::apply (*base, choice.plan);
    REQUIRE(selected.valid());
    base = selected.document;
    for (const auto index : {5, 6, 7, 9})
    {
        CAPTURE(index);
        if (index == 9)
            base = graphEdit (*base, "Source 1 Wavetable Unison", "0.5");
        const auto endpoint = "Source 1:" + std::to_string (index);
        const auto route = withRoute (*base, "Amp Envelope:0", endpoint);
        const auto reference = withRoute (*base, "Amp Envelope:0", endpoint, "0");
        const auto active = compileRuntimePreset (*route, assets);
        const auto quiet = compileRuntimePreset (*reference, assets);
        REQUIRE_MESSAGE(active.preset, active.errorMessage (*route));
        REQUIRE_MESSAGE(quiet.preset, quiet.errorMessage (*reference));
        CHECK(active.preset->modulationRoutes[0].source == RuntimeModulationSource::AmpEnvelope);
        CHECK(active.preset->modulationRoutes[0].target == 0);
        const auto changed = routeTimeline (*active.preset, 16000, {graphNote});
        const auto expected = routeTimeline (*quiet.preset, 16000, {graphNote});
        const auto repeated = routeTimeline (*active.preset, 16000, {graphNote});
        REQUIRE(rms (changed.left) > 0.001);
        CHECK(changed.left == repeated.left);
        CHECK(changed.right == repeated.right);
        CHECK((changed.left != expected.left || changed.right != expected.right));
    }
}

TEST_CASE("the new filter and modulation consumers allocate no audio memory")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U, "1", "1", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "6"}, {"Filter 2 Enabled", "1"},
        {"LFO 1 Fade", "0"}, {"Math 1 Scale Factor", "0.5"}});
    document = withRoute (*document, "Macro:0", "Filter 1:3");
    document = withRoute (*document, "Macro:0", "Filter 2:1");
    document = withRoute (*document, "Macro:0", "Filter 2 Mixer Gain:2");
    document = withRoute (*document, "Macro:0", "LFO 1:2");
    document = withRoute (*document, "Macro:0", "Math 1:2");
    document = withRoute (*document, "Amp Envelope:0", "Source 1:6");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock block;
    PerformanceSnapshot performance {1.0F};
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (block, &graphNote, 1, StereoBlock::frames, performance);
    processor.processBlock (block, nullptr, 0, StereoBlock::frames, performance);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(hasAudio (block.left));
}

TEST_CASE("the compiler keeps five MPE curve families and proven route rules")
{
    const GeneratedAssets assets;
    const auto plain = compileRuntimePreset (*graphDocument(), assets);
    REQUIRE(plain.preset);
    CHECK(plain.preset->mpeCurves.strike[0].pointCount == 2);
    CHECK(plain.preset->mpeCurves.glide[0].points[0].x == -1.0F);
    CHECK(plain.preset->mpeCurves.slide[0].points[0].x == -1.0F);
    CHECK(plain.preset->mpeCurves.press[0].pointCount == 2);
    CHECK(plain.preset->mpeCurves.lift[0].pointCount == 2);

    auto bytes = *graphDocument (0x02U)->bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close,
        connection ("Strike 1:0", "Amp Envelope:4", "0.75")
        + connection ("Glidetracking:0", "Source 2:1", "0.5"));
    const auto proven = preset::parse (std::move (bytes));
    REQUIRE(proven.valid());
    const auto routed = compileRuntimePreset (*proven.document, assets);
    REQUIRE(routed.preset);
    REQUIRE(routed.preset->modulationRouteCount == 2);
    CHECK(routed.preset->modulationRoutes[0].source
        == solstice::synth::RuntimeModulationSource::Strike);
    CHECK(routed.preset->modulationRoutes[0].destination
        == solstice::synth::RuntimeModulationDestination::AmpEnvelopeLevel);
    CHECK(routed.preset->modulationRoutes[1].source
        == solstice::synth::RuntimeModulationSource::Glide);
    CHECK(routed.preset->modulationRoutes[1].destination
        == solstice::synth::RuntimeModulationDestination::SourceCoarse);
    CHECK(routed.preset->modulationRoutes[1].target == 1);

    bytes = *graphDocument()->bytes();
    const auto secondClose = bytes.find ("</MODMATRIX>");
    REQUIRE(secondClose != std::string::npos);
    bytes.insert (secondClose,
        connection ("Slide 1:0", "Amp Envelope:4"));
    const auto slide = preset::parse (std::move (bytes));
    REQUIRE(slide.valid());
    const auto slideRoute = compileRuntimePreset (*slide.document, assets);
    REQUIRE(slideRoute.preset);
    CHECK(slideRoute.preset->modulationRoutes[0].source
        == solstice::synth::RuntimeModulationSource::Slide);
    CHECK(slideRoute.preset->modulationRoutes[0].destination
        == solstice::synth::RuntimeModulationDestination::AmpEnvelopeLevel);
}

TEST_CASE("the runtime converts stored Slide curves to the preset mode")
{
    const GeneratedAssets assets;
    const auto relative = compileRuntimePreset (*graphDocument(), assets);
    REQUIRE(relative.preset);
    CHECK(relative.preset->mpeCurves.slide[0].points[0].x == -1.0F);

    const auto absoluteDocument = graphEdit (
        *graphDocument(), "Slide Absolute To Relative Mode Enabled", "0");
    const auto absolute = compileRuntimePreset (*absoluteDocument, assets);
    REQUIRE(absolute.preset);
    CHECK(absolute.preset->mpeCurves.slide[0].points[0].x == 0.0F);
    CHECK(absolute.preset->mpeCurves.slide[0].points[2].x == 1.0F);

    auto bytes = *graphDocument()->bytes();
    const auto block = bytes.find ("<SLIDE0>");
    REQUIRE(block != std::string::npos);
    const auto point = bytes.find ("x=\"-1.0\"", block);
    REQUIRE(point != std::string::npos);
    bytes.replace (point, 8, "x=\"-0.5\"");
    const auto unsupported = preset::parse (std::move (bytes));
    REQUIRE(unsupported.valid());
    const auto result = compileRuntimePreset (*unsupported.document, assets);
    CHECK_FALSE(result.preset);
    CHECK(std::any_of (
        result.diagnostics.begin(), result.diagnostics.end(),
        [] (const auto& diagnostic)
        {
            return diagnostic.error == RuntimePresetError::UnsupportedCurveShape;
        }));
}

TEST_CASE("compiled Amp Envelope routes retain endpoints and change rendered output")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* base, std::size_t destination, const char* weight)
    {
        const auto baseDocument = graphDocument (0x02U, "0", "0", "1", {
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Output to FX 1 Mixer Gain", "0"},
            {"Output to FX 2 Mixer Gain", "0"},
            {"Output to Dry Mixer Gain", base},
            {"Amp Envelope Attack", "0"},
            {"Amp Envelope Decay", "0"},
            {"Amp Envelope Sustain", "1"}
        });
        const auto document = preset::parse (withAmpEnvelopeRoute (
            *baseDocument->bytes(), destination, weight));
        REQUIRE(document.valid());
        auto result = compileRuntimePreset (*document.document, assets);
        REQUIRE(result.preset);
        REQUIRE(result.preset->modulationRouteCount == 1);
        return result;
    };

    // A zero route keeps the same Amp Envelope start as the routed renders.
    const auto base = compile ("0.5", 2, "0");
    REQUIRE(base.preset);
    const auto baseRender = renderGraph (*base.preset);
    REQUIRE(hasAudio (baseRender.left));
    constexpr std::size_t sustainedSample = 256;
    REQUIRE(std::abs (baseRender.left[sustainedSample]) > 0.0001F);

    SUBCASE("a positive route adds to the base gain")
    {
        const auto positive = compile ("0.5", 2, "0.25");
        CHECK(positive.preset->modulationRoutes[0].source
            == solstice::synth::RuntimeModulationSource::AmpEnvelope);
        CHECK(positive.preset->modulationRoutes[0].destination
            == solstice::synth::RuntimeModulationDestination::OutputDry);
        const auto render = renderGraph (*positive.preset);
        const auto baseGain = mixerGain (positive.preset->outputGains[2]);
        const auto ratio = (baseGain + 0.25F) / baseGain;
        CHECK(render.left[sustainedSample]
            == doctest::Approx (baseRender.left[sustainedSample] * ratio).epsilon (0.0001));
    }

    SUBCASE("a negative route subtracts from the base gain")
    {
        const auto negative = compile ("0.5", 2, "-0.25");
        const auto render = renderGraph (*negative.preset);
        const auto baseGain = mixerGain (negative.preset->outputGains[2]);
        const auto ratio = (baseGain - 0.25F) / baseGain;
        CHECK(render.left[sustainedSample]
            == doctest::Approx (baseRender.left[sustainedSample] * ratio).epsilon (0.0001));
    }

    SUBCASE("negative gain clamps before the output mix")
    {
        const auto negative = compile ("0.25", 2, "-1.0");
        const auto render = renderGraph (*negative.preset);
        CHECK(render.left[sustainedSample] == 0.0F);
        CHECK(render.right[sustainedSample] == 0.0F);
    }

    SUBCASE("a route only changes its named destination bus")
    {
        const auto other = compile ("0.0", 0, "1.0");
        const auto render = renderGraph (*other.preset);
        CHECK_FALSE(hasAudio (render.left));
        CHECK_FALSE(hasAudio (render.right));
    }
}

TEST_CASE("live inputs move Amp Attack Release Sustain and Level")
{
    const GeneratedAssets assets;
    const auto document = withAmpEnvelopeOutput (*graphDocument (0x01U, "1", "0", "0", {
        {"Amp Envelope Level", "1"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "0"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}}));
    const auto render = [&] (
        const solstice::synth::RuntimePreset& runtime, const bool release)
    {
        PresetProcessor processor (runtime, 48000.0);
        PerformanceSnapshot performance;
        performance.macro1 = 1.0F;
        const std::array<MidiEvent, 2> events {{
            {MidiEvent::Type::NoteOn, 0, 60, 127},
            {MidiEvent::Type::NoteOff, release ? 100U : 511U, 60, 64}
        }};
        StereoBlock output;
        processor.processBlock (
            output, events.data(), events.size(),
            StereoBlock::frames, performance);
        double energy = 0.0;
        for (const auto sample : output.left)
            energy += static_cast<double> (sample) * sample;
        return std::sqrt (energy);
    };
    constexpr std::array destinations {
        "Amp Envelope:0", "Amp Envelope:3",
        "Amp Envelope:2", "Amp Envelope:4"};
    for (std::size_t index = 0; index < destinations.size(); ++index)
    {
        CAPTURE(destinations[index]);
        auto routedDocument = withRoute (
            *document, "Macro:0", destinations[index], "1");
        auto controlDocument = withRoute (
            *document, "Macro:0", destinations[index], "0");
        if (index == 2)
        {
            routedDocument = graphEdit (
                *routedDocument, "Amp Envelope Sustain", "0");
            controlDocument = graphEdit (
                *controlDocument, "Amp Envelope Sustain", "0");
        }
        else if (index == 3)
        {
            routedDocument = graphEdit (
                *routedDocument, "Amp Envelope Level", "0");
            controlDocument = graphEdit (
                *controlDocument, "Amp Envelope Level", "0");
        }
        const auto routed = compileRuntimePreset (*routedDocument, assets);
        const auto control = compileRuntimePreset (*controlDocument, assets);
        REQUIRE(routed.preset);
        REQUIRE(control.preset);
        const auto changed = render (*routed.preset, index == 1);
        const auto reference = render (*control.preset, index == 1);
        CHECK(changed != doctest::Approx (reference).epsilon (0.001));
    }
}

TEST_CASE("preset level and live master scale the final mix independently")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* level)
    {
        auto result = compileRuntimePreset (*graphDocument (0x02U, "0", "0", "1", {
            {"Preset Level", level},
        }), assets);
        REQUIRE(result.preset);
        return *result.preset;
    };
    const auto unity = renderGraph (compile ("0.6615158319473267"));
    const auto loud = compile ("1");
    const auto full = renderGraph (loud);
    PerformanceSnapshot performance;
    performance.master = 0.5F;
    performance.masterEnabled = true;
    const auto half = renderGraph (loud, performance);
    const auto silence = renderGraph (compile ("0"));
    const auto level = [] (const auto& output)
    {
        return rms (std::vector<float> (output.left.begin(), output.left.end()));
    };
    REQUIRE(level (unity) > 0.0);
    CHECK(level (full) / level (unity) == doctest::Approx (1.9952623).epsilon (0.00001));
    CHECK(level (half) / level (full)
          == doctest::Approx (2.0 * mixerGain (0.5F)).epsilon (0.00001));
    CHECK(level (silence) == 0.0);
}

TEST_CASE("Strike replaces the default velocity gain")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x02U, "0", "0", "1", {
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
    });
    const auto unrouted = graphDocument (0x02U, "0", "0", "1", {
        {"Output to Dry Mixer Gain", "1"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
    });
    const auto renderAt = [&] (int velocity, const bool strike, const bool routed = true)
    {
        auto bytes = routed ? withAmpEnvelopeRoute (*base->bytes(), 2, "1")
                            : std::string (*unrouted->bytes());
        if (strike)
            bytes.insert (bytes.find ("</MODMATRIX>"),
                connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
        const auto document = preset::parse (std::move (bytes));
        REQUIRE(document.valid());
        const auto compiled = compileRuntimePreset (*document.document, assets);
        REQUIRE(compiled.preset);
        REQUIRE(compiled.preset->sources[1].config.noiseType == solstice::synth::NoiseType::Pink);
        const MidiEvent note {MidiEvent::Type::NoteOn, 16, 60, velocity};
        const auto output = renderGraph (*compiled.preset, &note, 1);
        return rms (std::vector<float> (output.left.begin(), output.left.end()));
    };
    const auto fullVelocity = renderAt (127, false);
    REQUIRE(fullVelocity > 0.0);
    CHECK(renderAt (48, false) / fullVelocity == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(renderAt (112, false) / fullVelocity == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(renderAt (48, true) / fullVelocity == doctest::Approx (1.7500458).epsilon (0.000001));
    CHECK(renderAt (64, true) / fullVelocity == doctest::Approx (2.0000610).epsilon (0.000001));
    CHECK(renderAt (112, true) / fullVelocity == doctest::Approx (2.7618263).epsilon (0.000001));
    CHECK(renderAt (127, true) / fullVelocity == doctest::Approx (3.0).epsilon (0.000001));

    const auto unroutedFull = renderAt (127, false, false);
    REQUIRE(unroutedFull > 0.0);
    // Without an Amp Envelope output route, Equator2 ignores velocity for Noise.
    CHECK(renderAt (48, false, false) / unroutedFull
          == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(renderAt (112, false, false) / unroutedFull
          == doctest::Approx (1.0).epsilon (0.00001));
}

TEST_CASE("without an Amp Envelope output route the voice plays at full level")
{
    // Equator2 renders the same full level for each of these notes, also after note-off.
    const GeneratedAssets assets;
    const auto render = [&] (
        const int velocity, std::initializer_list<std::pair<const char*, const char*>> envelope)
    {
        auto document = graphDocument (0x02U, "0", "0", "1", {
            {"Output to FX 1 Mixer Gain", "0"},
            {"Output to FX 2 Mixer Gain", "0"},
            {"Output to Dry Mixer Gain", "1"},
            {"Amp Envelope Attack", "0"},
            {"Amp Envelope Release", "0.05"}});
        for (const auto& [id, value] : envelope)
            document = graphEdit (*document, id, value);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 0);
        PresetProcessor processor (*compiled.preset, 48000.0);
        const std::array<MidiEvent, 2> events {{
            {MidiEvent::Type::NoteOn, 0, 60, velocity},
            {MidiEvent::Type::NoteOff, 0, 60, 64}}};
        std::vector<float> output;
        for (std::size_t block = 0; block < 96; ++block)
        {
            StereoBlock samples;
            const auto* event = block == 0 ? &events[0] : block == 24 ? &events[1] : nullptr;
            processor.processBlock (samples, event, event == nullptr ? 0 : 1);
            output.insert (output.end(), samples.left.begin(), samples.left.end());
        }
        return output;
    };
    const auto full = render (127, {});
    const auto released = std::vector<float> (full.begin() + 72 * StereoBlock::frames, full.end());
    REQUIRE(rms (released) > 0.0);
    CHECK(rms (released) == doctest::Approx (rms (std::vector<float> (
        full.begin(), full.begin() + 24 * StereoBlock::frames))).epsilon (0.1));
    CHECK(render (48, {}) == full);
    CHECK(render (127, {{"Amp Envelope Level", "0.25"}}) == full);
    CHECK(render (127, {{"Amp Envelope Sustain", "0"}, {"Amp Envelope Decay", "0.05"}}) == full);
    CHECK(render (127, {{"Amp Envelope Attack", "0.5"}}) == full);
}

TEST_CASE("an Equator 2 Sampler without a Strike route plays at unity velocity")
{
    // Equator2 gave the same level at velocity 40, 100 and 127 for a Sampler with an output route.
    const GeneratedAssets assets;
    const auto base = graphDocument (0x08U, "0", "0", "0", {
        {"Source 4 to FX 2 Mixer Gain", "0"},
        {"Source 4 to Dry Mixer Gain", "1"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Sustain", "1"},
    });
    const auto document = preset::parse (withAmpEnvelopeRoute (*base->bytes(), 2, "1"));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    const auto renderAt = [&] (int velocity)
    {
        const MidiEvent note {MidiEvent::Type::NoteOn, 16, 60, velocity};
        const auto output = renderGraph (*compiled.preset, &note, 1);
        return rms (std::vector<float> (output.left.begin(), output.left.end()));
    };
    const auto full = renderAt (127);
    REQUIRE(full > 0.0);
    CHECK(renderAt (40) / full == doctest::Approx (1.0).epsilon (0.00001));
    CHECK(renderAt (100) / full == doctest::Approx (1.0).epsilon (0.00001));
}

TEST_CASE("Wavetable velocity is unity without changing Saw or other sources")
{
    auto table = twoCycleTable();
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.envelopeLevel = 1.0F;
    const auto ratio = [&] (const int velocity)
    {
        const MidiEvent note {MidiEvent::Type::NoteOn, 16, 60, velocity};
        const MidiEvent full {MidiEvent::Type::NoteOn, 16, 60, 127};
        return rms (render (config, {note}, 4096).left)
            / rms (render (config, {full}, 4096).left);
    };
    table.id = "51e4c29db49544c3970d13482978978b";
    CHECK(ratio (48) == doctest::Approx (1.0F).epsilon (0.00001));
    CHECK(ratio (112) == doctest::Approx (1.0F).epsilon (0.00001));
    table.id = "other-wavetable";
    CHECK(ratio (48) == doctest::Approx (1.0F).epsilon (0.00001));
    config.source = SourceType::Sine;
    CHECK(ratio (112) == doctest::Approx (1.0F).epsilon (0.00001));
    config.source = SourceType::Saw;
    CHECK(ratio (48) == doctest::Approx (48.0F / 127.0F).epsilon (0.00001));
}

TEST_CASE("a fast Lift ends a keytracked Strike-routed Amp Envelope immediately")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x02U, "0", "0", "1", {
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "1"},
    });
    auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
    const auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    constexpr std::array<MidiEvent, 2> events {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
        MidiEvent {MidiEvent::Type::NoteOff, 128, 60, 64}
    }};
    auto tracked = renderGraph (*compiled.preset, events.data(), events.size());
    CHECK(tracked.left[256] == 0.0F);

    auto fixed = *compiled.preset;
    fixed.sources[1].config.pitchKeytracking = false;
    const auto fixedRender = renderGraph (fixed, events.data(), events.size());
    CHECK(std::abs (fixedRender.left[256]) > 0.0F);
}

TEST_CASE("a fast Lift mutes a Noise modulator and keeps its FM input in the release")
{
    const GeneratedAssets assets;
    const auto render = [&] (const char* amount, int liftVelocity)
    {
        const auto base = graphDocument (0x03U, "1", "0", "0", {
            {"Output to Dry Mixer Gain", "0"},
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 FM Modulator 1", "2"},
            {"Source 1 FM Source Amount 1", amount},
            {"Amp Envelope Level", "0.25"},
            {"Amp Envelope Sustain", "1"},
            {"Amp Envelope Release", "1"},
        });
        auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
        bytes.insert (bytes.find ("</MODMATRIX>"),
            connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
        const auto document = preset::parse (std::move (bytes));
        REQUIRE(document.valid());
        const auto compiled = compileRuntimePreset (*document.document, assets);
        REQUIRE(compiled.preset);
        REQUIRE(compiled.preset->sources[1].config.source == SourceType::Noise);
        const std::array<MidiEvent, 2> events {{
            MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
            MidiEvent {MidiEvent::Type::NoteOff, 128, 60, liftVelocity}
        }};
        return renderGraph (*compiled.preset, events.data(), events.size());
    };
    // Lift 64 is above the Strike, so the Noise output ends at once. Lift 0 is a normal release.
    const auto fast = render ("0.5", 64);
    const auto slow = render ("0.5", 0);
    const auto plain = render ("0", 64);
    CHECK(fast.left == slow.left);
    CHECK(std::abs (fast.left[256]) > 0.0F);
    CHECK(fast.left[256] != plain.left[256]);
}

TEST_CASE("ring modulation keeps its Noise input through a fast Lift and ignores source pan")
{
    const GeneratedAssets assets;
    const auto render = [&] (const char* pan, int liftVelocity)
    {
        const auto base = graphDocument (0x03U, "0", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"},
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 Ring Mod Source", "1"},
            {"Source 1 Ring Mod Amount", "0.5"},
            {"Source 2 Pan", pan},
            {"Ring Mod to Dry Mixer Gain", "1"},
            {"Output to Dry Mixer Gain", "0"},
            {"Amp Envelope Level", "0.25"},
            {"Amp Envelope Sustain", "1"},
            {"Amp Envelope Release", "1"},
        });
        auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
        bytes.insert (bytes.find ("</MODMATRIX>"),
            connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
        const auto document = preset::parse (std::move (bytes));
        REQUIRE(document.valid());
        const auto compiled = compileRuntimePreset (*document.document, assets);
        REQUIRE(compiled.preset);
        REQUIRE(compiled.preset->sources[1].config.source == SourceType::Noise);
        const std::array<MidiEvent, 2> events {{
            MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
            MidiEvent {MidiEvent::Type::NoteOff, 128, 60, liftVelocity}
        }};
        return renderGraph (*compiled.preset, events.data(), events.size());
    };
    const auto slow = render ("0.5", 0);
    const auto fast = render ("0.5", 64);
    const auto hardRight = render ("1", 64);
    CHECK(std::abs (fast.left[256]) > 0.0F);
    CHECK(fast.left == slow.left);
    CHECK(fast.right == slow.right);
    CHECK(fast.left == hardRight.left);
    CHECK(fast.right == hardRight.right);
}

TEST_CASE("a fast Lift keeps a generated Wavetable on its Release stage")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Output to Dry Mixer Gain", "0"},
        {"Source 1 Pitch Keytracking Enabled", "1"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "0.2"},
    });
    auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
    const auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->sources[0].config.source == SourceType::WavetableAsset);
    constexpr std::array<MidiEvent, 2> events {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
        MidiEvent {MidiEvent::Type::NoteOff, 128, 60, 64}
    }};
    const auto released = renderGraph (*compiled.preset, events.data(), events.size());
    CHECK(std::abs (released.left[256]) > 0.0F);
    CHECK(std::abs (released.left[384]) > 0.0F);
}

TEST_CASE("a fast Lift keeps a generated Granular source on its Release stage")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x04U, "0", "0", "0", {
        {"Output to Dry Mixer Gain", "0"},
        {"Source 3 Pitch Keytracking Enabled", "1"},
        {"Source 3 to FX 1 Mixer Gain", "0"},
        {"Source 3 to Dry Mixer Gain", "1"},
        {"Source 3 Granular Rate", "1"},
        {"Source 3 Granular Grain Size", "1"},
        {"Source 3 Granular Start Position Random Depth", "0"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "0.2"},
    });
    auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
    const auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->sources[2].config.source == SourceType::Granular);
    constexpr std::array<MidiEvent, 2> events {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
        MidiEvent {MidiEvent::Type::NoteOff, 128, 60, 64}
    }};
    const auto released = renderGraph (*compiled.preset, events.data(), events.size());
    CHECK(std::any_of (released.left.begin() + 256, released.left.end(),
                       [] (float sample) { return sample != 0.0F; }));
}

TEST_CASE("a fast Lift keeps the generated Sampler on its Release stage")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x08U, "0", "0", "0", {
        {"Output to Dry Mixer Gain", "0"},
        {"Source 4 Pitch Keytracking Enabled", "1"},
        {"Source 4 to FX 2 Mixer Gain", "0"},
        {"Source 4 to Dry Mixer Gain", "1"},
        {"Amp Envelope Level", "0.25"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "0.2"},
    });
    auto bytes = withAmpEnvelopeRoute (*base->bytes(), 2, "1");
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Amp Envelope:4", "0.5"));
    const auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    constexpr std::array<MidiEvent, 2> events {{
        MidiEvent {MidiEvent::Type::NoteOn, 0, 60, 48},
        MidiEvent {MidiEvent::Type::NoteOff, 128, 60, 64}
    }};
    const auto released = renderGraph (*compiled.preset, events.data(), events.size());
    CHECK(std::abs (released.left[256]) > 0.0F);
    CHECK(std::abs (released.left[384]) > 0.0F);
}

TEST_CASE("Strike reachability keeps a zero-base output source active")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x02U, "0", "0", "1", {
        {"Source 2 to Dry Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"}
    });
    auto bytes = *base->bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    auto strikeRoute = connection ("Strike 1:0", "Amp Envelope:4");
    strikeRoute = replaceOnce (
        strikeRoute,
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n",
        "        <NODE x=\"0.5\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"0.0\" coef=\"0.0\"/>\r\n");
    bytes.insert (close,
        strikeRoute
        + connection ("Amp Envelope:0", "Output Mixer Gain:2"));
    const auto document = preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE(compiled.preset);
    constexpr MidiEvent peakStrike {MidiEvent::Type::NoteOn, 16, 60, 64};
    REQUIRE(hasAudio (renderGraph (
        *compiled.preset, &peakStrike, 1).left));
}

TEST_CASE("a planned STRIKE0 point edit changes the Strike route output")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x02U, "0", "0", "1", {
        {"Source 2 to Dry Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Level", "0"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"}
    });
    auto bytes = *base->bytes();
    const auto close = bytes.find ("</MODMATRIX>");
    REQUIRE(close != std::string::npos);
    bytes.insert (close,
        connection ("Strike 1:0", "Amp Envelope:4")
        + connection ("Amp Envelope:0", "Output Mixer Gain:2"));
    const auto linear = preset::parse (std::move (bytes));
    REQUIRE(linear.valid());

    // STRIKE0 is empty, so the add writes (0, 0), (0.5, 1), and (1, 1).
    const auto plan = preset::planExpressionPointAdd (*linear.document, "STRIKE0", "0.5", "1.0");
    REQUIRE(plan.valid());
    const auto edited = preset::apply (*linear.document, plan.plan);
    REQUIRE(edited.valid());

    const auto peak = [&assets] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE(compiled.preset);
        constexpr MidiEvent halfStrike {MidiEvent::Type::NoteOn, 16, 60, 64};
        const auto output = renderGraph (*compiled.preset, &halfStrike, 1);
        float result = 0.0F;
        for (const auto sample : output.left)
            result = std::max (result, std::abs (sample));
        return result;
    };
    const auto linearPeak = peak (*linear.document);
    const auto editedPeak = peak (*edited.document);
    REQUIRE(linearPeak > 0.001F);
    // Velocity 64 maps to about 0.5 on the linear curve and to 1 on the edited curve.
    CHECK(editedPeak > linearPeak * 1.5F);
}

TEST_CASE("Amp Envelope output routes keep held and releasing voice envelopes separate")
{
    const GeneratedAssets assets;
    const auto sourceDocument = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"},
        {"Source 1 to Dry Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Amp Envelope Attack", "0"},
        {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "1"},
        {"Amp Envelope Release", "0.1"}
    });
    const auto routedBytes = withAmpEnvelopeRoute (
        *sourceDocument->bytes(), 2, "1.0");
    const auto routedDocument = preset::parse (routedBytes);
    REQUIRE(routedDocument.valid());
    const auto compiled = compileRuntimePreset (*routedDocument.document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->sources[0].enabled);
    CHECK(compiled.preset->sources[0].sends[4] == doctest::Approx (1.0F));
    REQUIRE(compiled.preset->modulationRouteCount == 1);
    CHECK(compiled.preset->modulationRoutes[0].destination
          == solstice::synth::RuntimeModulationDestination::OutputDry);
    CHECK(compiled.preset->outputGains[2] == 0.0F);

    constexpr MidiEvent heldOn {MidiEvent::Type::NoteOn, 0, 62, 100};
    constexpr MidiEvent releaseOn {MidiEvent::Type::NoteOn, 0, 60, 100};
    constexpr MidiEvent releaseOff {MidiEvent::Type::NoteOff, 100, 60, 0};
    constexpr std::array combined {heldOn, releaseOn, releaseOff};
    constexpr std::array held {heldOn};
    constexpr std::array releasing {releaseOn, releaseOff};
    const auto mixed = renderGraph (*compiled.preset, combined.data(), combined.size());
    const auto heldRender = renderGraph (*compiled.preset, held.data(), held.size());
    const auto releaseRender = renderGraph (
        *compiled.preset, releasing.data(), releasing.size());
    REQUIRE(hasAudio (mixed.left));
    REQUIRE(hasAudio (heldRender.left));
    REQUIRE(hasAudio (releaseRender.left));
    for (std::size_t sample = 120; sample < StereoBlock::frames; ++sample)
    {
        CHECK(mixed.left[sample]
            == doctest::Approx (heldRender.left[sample] + releaseRender.left[sample])
                .epsilon (0.0002));
        CHECK(mixed.right[sample]
            == doctest::Approx (heldRender.right[sample] + releaseRender.right[sample])
                .epsilon (0.0002));
    }
}

TEST_CASE("Envelope 2 follows each note through decay and releases from its current value")
{
    const solstice::synth::EnvelopeSettings shape {
        1.0F, 0.25F, 0.5F, 0.25F, 0.25F, EnvelopeCurve (0.5), EnvelopeCurve (-0.5)};
    solstice::synth::VoiceEnvelope held, released;
    CHECK(held.next (shape, 8, false) == 0.0F);
    CHECK(held.next (shape, 8, false) == 0.5F);
    CHECK(held.next (shape, 8, false) == 1.0F);
    CHECK(released.next (shape, 8, false) == 0.0F);
    CHECK(released.next (shape, 8, true) == 0.5F);
    CHECK(released.next (shape, 8, true) == doctest::Approx (0.5 * 0.075858));
    CHECK(released.next (shape, 8, true) == 0.0F);
    CHECK(held.next (shape, 8, false) == doctest::Approx (0.987330));
    CHECK(held.next (shape, 8, false) == doctest::Approx (0.943106));
    CHECK(held.next (shape, 8, false) == doctest::Approx (0.788751));
    CHECK(held.next (shape, 8, false) == 0.25F);
    auto slower = shape;
    slower.attackSeconds = 4.0F;
    CHECK(held.next (slower, 8, false) == 0.25F);
    solstice::synth::VoiceEnvelope attacking;
    CHECK(attacking.next (shape, 8, false) == 0.0F);
    CHECK(attacking.next (slower, 8, false) == 0.5F);
}

TEST_CASE("Strike and Envelope 2 move the active source controls and Filter 1 without allocation")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x05U, "1", "1", "0", {
        {"Source 1 Wavetable Morph", "1"}, {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.35"},
        {"Envelope 2 Level", "0.25"}, {"Envelope 2 Attack", "0.01"}, {"Envelope 2 Decay Slope", "-0.5"},
        {"Output to Dry Mixer Gain", "0"}, {"Output to FX 1 Mixer Gain", "0"}
    });
    auto bytes = *base->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Envelope 2:4", "0.5")
        + connection ("Envelope 2:0", "Source 1:4", "-0.65")
        + connection ("Strike 1:0", "Source 1:4", "0.1")
        + connection ("Envelope 2:0", "Source 3:18", "-0.3")
        + connection ("Strike 1:0", "Source 3:18", "0.2")
        + connection ("Strike 1:0", "Filter 1:0", "0.15")
        + connection ("Envelope 2:0", "Filter 1:0", "0.35")
        + connection ("Envelope 2:0", "Source 3:4") // Inactive on a Granular source.
        + connection ("Amp Envelope:0", "Output Mixer Gain:2")
        + connection ("Amp Envelope:0", "Output Mixer Gain:0"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    auto& runtime = *compiled.preset;
    REQUIRE(runtime.modulationRouteCount == 9);
    CHECK(runtime.envelope2.decayCurve.progress (0.5) == doctest::Approx (0.924142));
    CHECK(runtime.modulationRoutes[3].target == 2);
    PresetProcessor processor (runtime, 48000.0);
    StereoBlock reference;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (reference, &graphNote, 1);
    countAllocations = false;
    CHECK(allocationCount == 0);
    REQUIRE(hasAudio (reference.left));
    for (std::size_t i = 0; i < runtime.modulationRouteCount; ++i)
    {
        CAPTURE(i);
        auto& weight = runtime.modulationRoutes[i].weight;
        const auto saved = std::exchange (weight, 0.0F);
        CHECK(renderGraph (runtime).left != reference.left);
        weight = saved;
    }
    processor.reset();
    StereoBlock reset;
    processor.processBlock (reset, &graphNote, 1);
    CHECK(reset.left == reference.left);
}

TEST_CASE("overlapping notes keep separate Envelope 2 and Filter 1 state")
{
    const GeneratedAssets assets;
    auto bytes = *graphDocument (0x01U, "1", "1", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.3"}, {"Filter 1 Keytracking", "0.4"},
        {"Source 1 Wavetable Morph", "1"}, {"Envelope 2 Attack", "0.012"},
        {"Envelope 2 Release", "0"}, {"Amp Envelope Release", "0.2"}
    })->bytes();
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Envelope 2:0", "Source 1:4", "-0.5")
        + connection ("Strike 1:0", "Filter 1:0", "0.25")
        + connection ("Envelope 2:0", "Filter 1:0", "0.3"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE(compiled.preset);
    constexpr MidiEvent second {MidiEvent::Type::NoteOn, 80, 64, 52, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 160, 60, 0};
    constexpr std::array together {graphNote, second, off};
    constexpr std::array first {graphNote, off};
    const auto mix = renderGraph (*compiled.preset, together.data(), together.size());
    const auto released = renderGraph (*compiled.preset, first.data(), first.size());
    const auto held = renderGraph (*compiled.preset, &second, 1);
    REQUIRE(hasAudio (held.left));
    REQUIRE(hasAudio (released.left));
    for (std::size_t i = second.sampleOffset; i < StereoBlock::frames; ++i)
        CHECK(mix.left[i] == doctest::Approx (released.left[i] + held.left[i]).epsilon (0.00001));
}

TEST_CASE("Keytracking combines routes to Envelope 2 Decay before it moves Filter 1 Cutoff")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.1"},
        {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0"},
        {"Envelope 2 Decay", "0.04"}, {"Envelope 2 Sustain", "0"}
    });
    const auto render = [&] (char mode, std::string_view macro, std::string_view key)
    {
        auto bytes = *base->bytes();
        const auto pos = bytes.find ("<KEYTRACKING1 mode=\"");
        REQUIRE(pos != std::string::npos);
        bytes[pos + std::string_view {"<KEYTRACKING1 mode=\""}.size()] = mode;
        auto routes = connection ("Envelope 2:0", "Filter 1:0", "0.8");
        if (! macro.empty())
            routes += connection ("Macro:0", "Envelope 2:1", macro);
        if (! key.empty())
            routes += connection ("Keytracking 1:0", "Envelope 2:1", key);
        bytes.insert (bytes.find ("</MODMATRIX>"), routes);
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return routeTimeline (*compiled.preset, 8192, {graphNote}, PerformanceSnapshot {1.0F}).left;
    };
    const auto limited = render ('2', "", "0.125");
    const auto unrestricted = render ('0', "0.25", "");
    REQUIRE(limited != unrestricted);
    CHECK(render ('2', "0.25", "0.125") == limited);
    CHECK(render ('3', "0.25", "0.125") == unrestricted);
    CHECK(render ('1', "0.25", "0.125") == render ('0', "", "0.03125"));
}

TEST_CASE("the Filter 1 Cutoff destination value follows the applied envelope offset through release")
{
    const GeneratedAssets assets;
    const auto compile = [&] (const char* cutoff, const char* macroWeight)
    {
        auto bytes = *graphDocument (0x01U, "1", "1", "0", {
            {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", cutoff}, {"Source 1 Wavetable Morph", "1"},
            {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0.04"}, {"Envelope 2 Decay", "0.02"},
            {"Envelope 2 Sustain", "0.6"}, {"Envelope 2 Release", "0.05"}, {"Amp Envelope Release", "0.2"}
        })->bytes();
        bytes.insert (bytes.find ("</MODMATRIX>"),
            connection ("Envelope 2:0", "Filter 1:0", "0.5") + connection ("Macro:0", "Filter 1:0", macroWeight));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return std::move (*compiled.preset);
    };
    PerformanceSnapshot performance;
    performance.macro1 = 0.5F;
    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    // Blocks 0 to 3 are in the attack, 10 to 19 are on the plateau, and the note-off comes before block 20.
    const auto run = [&] (const solstice::synth::RuntimePreset& runtime, std::size_t blocks)
    {
        PresetProcessor processor (runtime, 48000.0);
        PresetProcessor untapped (runtime, 48000.0);
        std::vector<std::optional<float>> values;
        for (std::size_t block = 0; block < blocks; ++block)
        {
            const auto* event = block == 0 ? &note : block == 20 ? &off : nullptr;
            StereoBlock output, reference;
            allocationCount = 0;
            countAllocations = true;
            processor.processBlock (output, event, event != nullptr ? 1 : 0, StereoBlock::frames, performance);
            const auto value = processor.liveDestination();
            countAllocations = false;
            CHECK(allocationCount == 0);
            untapped.processBlock (reference, event, event != nullptr ? 1 : 0, StereoBlock::frames, performance);
            CHECK(output.left == reference.left);
            values.push_back (value.filter1Cutoff);
        }
        return values;
    };

    // The base 0.3, the envelope route 0.5 at sustain 0.6, and the macro route -0.2 at 0.5 give 0.5.
    const auto signed_ = run (compile ("0.3", "-0.2"), 30);
    for (std::size_t block = 0; block < 4; ++block)
    {
        CAPTURE(block);
        REQUIRE(signed_[block].has_value());
        CHECK(*signed_[block] > 0.2F);
        CHECK(*signed_[block] < 0.7F);
        if (block > 0)
            CHECK(*signed_[block] > *signed_[block - 1]);
    }
    for (std::size_t block = 10; block < 20; ++block)
    {
        CAPTURE(block);
        REQUIRE(signed_[block].has_value());
        CHECK(*signed_[block] == doctest::Approx (0.5).epsilon (0.002));
    }
    for (std::size_t block = 21; block < 24; ++block)
    {
        CAPTURE(block);
        REQUIRE(signed_[block].has_value());
        CHECK(*signed_[block] < *signed_[block - 1]);
        CHECK(*signed_[block] >= doctest::Approx (0.2));
    }

    // The envelope route takes 0.8 above the top on its own. The macro route then gives 0.6, not 0.5.
    const auto high = run (compile ("0.8", "-1"), 12);
    REQUIRE(high[11].has_value());
    CHECK(*high[11] == doctest::Approx (0.8 + 0.3 - 0.5).epsilon (0.002));
    // Without the macro route, the value stops at the end of the dial.
    performance.macro1 = 0.0F;
    const auto clipped = run (compile ("0.8", "-1"), 12);
    REQUIRE(clipped[11].has_value());
    CHECK(*clipped[11] == 1.0F);
}

TEST_CASE("route source lanes follow the newest voice through release and clear when it ends")
{
    const GeneratedAssets assets;
    auto bytes = withAmpEnvelopeRoutes (*graphDocument (0x01U, "1", "1", "0", {
        {"Source 1 Wavetable Morph", "1"}, {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0.04"},
        {"Envelope 2 Decay", "0.02"}, {"Envelope 2 Sustain", "0.6"}, {"Envelope 2 Release", "0.05"},
        {"Amp Envelope Release", "0.05"}, {"Output to Dry Mixer Gain", "0"},
        {"Output to FX 1 Mixer Gain", "0"}, {"Output to FX 2 Mixer Gain", "0"}
    })->bytes());
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Envelope 2:0", "Source 1:1", "0.5") + connection ("Envelope 2:0", "LFO 1:0", "0.5"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    const auto lane = solstice::synth::liveRouteInput ("Envelope 2:0");
    REQUIRE(lane == std::optional<std::size_t> {1});
    CHECK(solstice::synth::liveRouteInput ("LFO 3:0") == std::optional<std::size_t> {7});
    CHECK(solstice::synth::liveRouteInput ("Glidetracking:0") == std::optional<std::size_t> {36});
    CHECK(solstice::synth::liveRouteInput ("Macro:4") == std::optional<std::size_t> {41});
    CHECK(solstice::synth::liveRouteInput ("Note On Flip Flop 1:0") == std::optional<std::size_t> {50});
    CHECK_FALSE(solstice::synth::liveRouteInput ("Unknown:0").has_value());

    PresetProcessor processor (*compiled.preset, 48000.0);
    PresetProcessor untapped (*compiled.preset, 48000.0);
    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    std::vector<std::optional<float>> values;
    solstice::synth::LiveSourceSnapshot traces;
    for (std::size_t block = 0; block < 80; ++block)
    {
        const auto* event = block == 0 ? &note : block == 20 ? &off : nullptr;
        StereoBlock output, reference;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (output, event, event != nullptr ? 1 : 0, StereoBlock::frames, PerformanceSnapshot {});
        const auto value = processor.liveDestination();
        (void) processor.liveSources (traces);
        countAllocations = false;
        CHECK(allocationCount == 0);
        untapped.processBlock (reference, event, event != nullptr ? 1 : 0, StereoBlock::frames, PerformanceSnapshot {});
        CHECK(output.left == reference.left);
        values.push_back (value.routeInputs[*lane]);
        CHECK_FALSE(value.routeInputBipolar[*lane]);
    }
    for (std::size_t block = 1; block < 4; ++block)
    {
        CAPTURE(block);
        REQUIRE(values[block].has_value());
        CHECK(*values[block] > *values[block - 1]);
    }
    REQUIRE(values[15].has_value());
    CHECK(*values[15] == doctest::Approx (0.6).epsilon (0.002));
    REQUIRE(values[22].has_value());
    CHECK(*values[22] < *values[15]);
    // The lanes stay with the voice until its release ends.
    bool cleared = false;
    for (std::size_t block = 0; block < 4000 && ! cleared; ++block)
    {
        StereoBlock output;
        processor.processBlock (output, nullptr, 0, StereoBlock::frames, PerformanceSnapshot {});
        cleared = ! processor.liveDestination().routeInputs[*lane].has_value();
    }
    CHECK(cleared);
}

TEST_CASE("each source trace shows only its own output")
{
    const GeneratedAssets assets;
    // Source 1 plays the generated wavetable and Source 2 plays nothing, so only the first trace moves.
    const auto document = graphDocument (0x01U, "1", "1", "0", {{"Source 1 Wavetable Morph", "1"}});
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    solstice::synth::LiveSourceSnapshot traces;
    StereoBlock output;
    processor.processBlock (output, &note, 1, StereoBlock::frames, PerformanceSnapshot {});
    for (std::size_t block = 0; block < 4; ++block)
        processor.processBlock (output, nullptr, 0, StereoBlock::frames, PerformanceSnapshot {});
    allocationCount = 0;
    countAllocations = true;
    REQUIRE(processor.liveSources (traces));
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(traces.peaks[0] > 0.01F);
    for (std::size_t source = 1; source < traces.peaks.size(); ++source)
        CHECK(traces.peaks[source] == 0.0F);
    // A second copy waits for new frames.
    CHECK_FALSE(processor.liveSources (traces));
    processor.reset();
    for (std::size_t block = 0; block < 2; ++block)
        processor.processBlock (output, nullptr, 0, StereoBlock::frames, PerformanceSnapshot {});
    REQUIRE(processor.liveSources (traces));
    CHECK(traces.peaks[0] == 0.0F);
}

TEST_CASE("Sampler and Granular sources publish their own traces")
{
    const GeneratedAssets assets;
    // Source 1 is a wavetable, Source 3 is Granular, and Source 4 is a Sampler in the generated graph.
    const auto document = graphDocument (0x0DU, "1", "1", "0", {
        {"Source 1 Wavetable Morph", "1"},
        {"Source 3 Granular Rate", "1"}, {"Source 3 Granular Grain Size", "1"},
        {"Source 3 Granular Start Position Random Depth", "0"}});
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->sources[2].config.source == SourceType::Granular);
    REQUIRE(compiled.preset->sources[3].config.source == SourceType::Sampler);
    PresetProcessor processor (*compiled.preset, 48000.0);
    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    solstice::synth::LiveSourceSnapshot traces;
    StereoBlock output;
    processor.processBlock (output, &note, 1, StereoBlock::frames, PerformanceSnapshot {});
    for (std::size_t block = 0; block < 4; ++block)
        processor.processBlock (output, nullptr, 0, StereoBlock::frames, PerformanceSnapshot {});
    allocationCount = 0;
    countAllocations = true;
    REQUIRE(processor.liveSources (traces));
    countAllocations = false;
    CHECK(allocationCount == 0);
    for (const std::size_t source : {0U, 2U, 3U})
    {
        CAPTURE(source);
        CHECK(traces.peaks[source] > 0.001F);
    }
    for (const std::size_t source : {1U, 4U, 5U})
        CHECK(traces.peaks[source] == 0.0F);
    // Each trace holds its own source, not a copy of another source.
    CHECK(traces.samples[2] != traces.samples[3]);
    CHECK(traces.samples[0] != traces.samples[3]);
}

TEST_CASE("cutoff destinations publish the applied envelope and macro coordinates without allocations")
{
    const GeneratedAssets assets;
    const std::array<const char*, 8> routeDestinations {
        "Filter 1:0", "Filter 2:0", "Source 1 Filter:0", "Source 2 Filter:0",
        "Source 3 Filter:0", "Source 4 Filter:0", "Source 5 Filter:0", "Source 6 Filter:0"};
    std::vector<std::pair<std::string, std::string>> settings {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.3"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "0"}, {"Filter 2 Cutoff", "0.3"},
        {"Source 1 Wavetable Morph", "1"}, {"Envelope 2 Level", "1"},
        {"Envelope 2 Attack", "0.04"}, {"Envelope 2 Decay", "0.02"},
        {"Envelope 2 Sustain", "0.6"}, {"Envelope 2 Release", "0.05"},
        {"Amp Envelope Release", "0.2"}};
    for (std::size_t source = 0; source < 6; ++source)
    {
        const auto prefix = "Source " + std::to_string(source + 1) + " Filter ";
        settings.emplace_back(prefix + "Enabled", "1");
        settings.emplace_back(prefix + "Type", "0");
        settings.emplace_back(prefix + "Cutoff", "0.3");
    }
    auto document = graphDocument(0x3FU, "1", "1", "0");
    for (const auto& [id, value] : settings)
        document = graphEdit(*document, id, value);
    auto bytes = *document->bytes();
    auto routes = std::string {};
    for (const auto* destination : routeDestinations)
        routes += connection("Envelope 2:0", destination, "0.5")
            + connection("Macro:0", destination, "-0.2");
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset(*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage(*parsed.document));

    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    PerformanceSnapshot performance;
    performance.macro1 = 0.5F;
    PresetProcessor processor(*compiled.preset, 48000.0);
    PresetProcessor reference(*compiled.preset, 48000.0);
    CHECK(processor.liveSourceCutoffReadsForTesting() == 0);
    std::size_t sourceCutoffReads = 0;
    std::array<std::optional<float>, 8> held {};
    std::array<std::optional<float>, 8> released {};
    for (std::size_t block = 0; block < 26; ++block)
    {
        const MidiEvent* event = block == 0 ? &note : block == 20 ? &off : nullptr;
        StereoBlock output, untapped;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock(output, event, event != nullptr ? 1 : 0,
                               StereoBlock::frames, performance);
        const auto destination = processor.liveDestination();
        countAllocations = false;
        CHECK(allocationCount == 0);
        reference.processBlock(untapped, event, event != nullptr ? 1 : 0,
                                StereoBlock::frames, performance);
        CHECK(output.left == untapped.left);
        const std::array values {
            destination.filter1Cutoff, destination.filter2Cutoff,
            destination.sourceFilterCutoffs[0], destination.sourceFilterCutoffs[1],
            destination.sourceFilterCutoffs[2], destination.sourceFilterCutoffs[3],
            destination.sourceFilterCutoffs[4], destination.sourceFilterCutoffs[5]};
        CHECK(destination.voiceSerial != 0);
        std::size_t publishedSources = 0;
        for (std::size_t index = 0; index < values.size(); ++index)
        {
            CAPTURE(index);
            CAPTURE(block);
            if (index >= 2 && values[index])
                ++publishedSources;
            if (block < 6)
                REQUIRE(values[index].has_value());
            if (block == 19)
                held[index] = values[index];
            if (block == 23)
                released[index] = values[index];
        }
        CHECK(processor.liveSourceCutoffReadsForTesting()
              == sourceCutoffReads + publishedSources);
        sourceCutoffReads += publishedSources;
    }
    for (std::size_t index = 0; index < held.size(); ++index)
    {
        CAPTURE(index);
        if (index < 2)
        {
            REQUIRE(held[index].has_value());
            REQUIRE(released[index].has_value());
        }
        if (held[index] && released[index])
        {
            CHECK(*held[index] == doctest::Approx(0.5).epsilon(0.002));
            CHECK(*released[index] < *held[index]);
        }
    }

    document = graphEdit(*document, "Source 6 Filter Enabled", "0");
    bytes = *document->bytes();
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto disabledParsed = preset::parse(std::move(bytes));
    REQUIRE(disabledParsed.valid());
    const auto disabled = compileRuntimePreset(*disabledParsed.document, assets);
    REQUIRE_MESSAGE(disabled.preset, disabled.errorMessage(*disabledParsed.document));
    PresetProcessor disabledProcessor(*disabled.preset, 48000.0);
    StereoBlock disabledOutput;
    disabledProcessor.processBlock(disabledOutput, &note, 1, StereoBlock::frames, performance);
    CHECK(disabledProcessor.liveSourceCutoffReadsForTesting() == 5);
    CHECK_FALSE(disabledProcessor.liveDestination().sourceFilterCutoffs[5].has_value());
}

TEST_CASE("filter Resonance and Drive publish displayed applied positions without allocations")
{
    const GeneratedAssets assets;
    const std::array<const char*, 16> routeDestinations {
        "Filter 1:1", "Filter 1:2", "Filter 2:1", "Filter 2:2",
        "Source 1 Filter:1", "Source 1 Filter:2",
        "Source 2 Filter:1", "Source 2 Filter:2",
        "Source 3 Filter:1", "Source 3 Filter:2",
        "Source 4 Filter:1", "Source 4 Filter:2",
        "Source 5 Filter:1", "Source 5 Filter:2",
        "Source 6 Filter:1", "Source 6 Filter:2"};
    std::vector<std::pair<std::string, std::string>> settings {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Resonance", "0.3"}, {"Filter 1 Drive", "0.3"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "0"},
        {"Filter 2 Resonance", "0.3"}, {"Filter 2 Drive", "0.3"},
        {"Source 1 Wavetable Morph", "1"}, {"Envelope 2 Level", "1"},
        {"Envelope 2 Attack", "0.04"}, {"Envelope 2 Decay", "0.02"},
        {"Envelope 2 Sustain", "0.6"}, {"Envelope 2 Release", "0.05"},
        {"Amp Envelope Release", "0.2"}};
    for (std::size_t source = 0; source < 6; ++source)
    {
        const auto prefix = "Source " + std::to_string(source + 1) + " Filter ";
        settings.emplace_back(prefix + "Enabled", "1");
        settings.emplace_back(prefix + "Type", "0");
        settings.emplace_back(prefix + "Resonance", "0.3");
        settings.emplace_back(prefix + "Drive", "0.3");
    }
    auto document = graphDocument(0x3FU, "1", "1", "0");
    for (const auto& [id, value] : settings)
        document = graphEdit(*document, id, value);
    auto bytes = *document->bytes();
    std::string routes;
    for (const auto* destination : routeDestinations)
        routes += connection("Envelope 2:0", destination, "0.5");
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileGraph(*parsed.document, assets);

    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    auto processor = std::make_unique<PresetProcessor>(*compiled, 48000.0);
    auto reference = std::make_unique<PresetProcessor>(*compiled, 48000.0);
    std::array<std::optional<float>, 16> held {}, released {};
    std::size_t sourceResonanceReads = 0;
    std::size_t sourceDriveReads = 0;
    for (std::size_t block = 0; block < 26; ++block)
    {
        const MidiEvent* event = block == 0 ? &note : block == 20 ? &off : nullptr;
        StereoBlock output, untapped;
        allocationCount = 0;
        countAllocations = true;
        processor->processBlock(output, event, event != nullptr ? 1 : 0);
        const auto destination = processor->liveDestination();
        countAllocations = false;
        CHECK(allocationCount == 0);
        reference->processBlock(untapped, event, event != nullptr ? 1 : 0);
        CHECK(output.left == untapped.left);
        const std::array values {
            destination.filter1Resonance, destination.filter1Drive,
            destination.filter2Resonance, destination.filter2Drive,
            destination.sourceFilterResonances[0], destination.sourceFilterDrives[0],
            destination.sourceFilterResonances[1], destination.sourceFilterDrives[1],
            destination.sourceFilterResonances[2], destination.sourceFilterDrives[2],
            destination.sourceFilterResonances[3], destination.sourceFilterDrives[3],
            destination.sourceFilterResonances[4], destination.sourceFilterDrives[4],
            destination.sourceFilterResonances[5], destination.sourceFilterDrives[5]};
        CHECK(destination.voiceSerial != 0);
        std::size_t publishedSources = 0;
        for (std::size_t index = 0; index < values.size(); ++index)
        {
            CAPTURE(index);
            CAPTURE(block);
            if (block < 6)
                REQUIRE(values[index].has_value());
            if (index >= 4 && values[index] && index % 2 == 0)
                ++publishedSources;
            if (block == 19)
                held[index] = values[index];
            if (block == 23)
                released[index] = values[index];
        }
        CHECK(processor->liveSourceResonanceReadsForTesting()
              == sourceResonanceReads + publishedSources);
        CHECK(processor->liveSourceDriveReadsForTesting()
              == sourceDriveReads + publishedSources);
        sourceResonanceReads += publishedSources;
        sourceDriveReads += publishedSources;
    }
    for (std::size_t index = 0; index < held.size(); ++index)
    {
        CAPTURE(index);
        if (index < 4)
        {
            REQUIRE(held[index].has_value());
            REQUIRE(released[index].has_value());
        }
        if (held[index] && released[index])
        {
            CHECK(*held[index] == doctest::Approx(0.6).epsilon(0.002));
            CHECK(*released[index] < *held[index]);
        }
    }

    document = graphEdit(*document, "Source 6 Filter Enabled", "0");
    bytes = *document->bytes();
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto disabledParsed = preset::parse(std::move(bytes));
    REQUIRE(disabledParsed.valid());
    const auto disabled = compileGraph(*disabledParsed.document, assets);
    auto disabledProcessor = std::make_unique<PresetProcessor>(*disabled, 48000.0);
    StereoBlock disabledOutput;
    disabledProcessor->processBlock(disabledOutput, &note, 1);
    CHECK(disabledProcessor->liveSourceResonanceReadsForTesting() == 5);
    CHECK(disabledProcessor->liveSourceDriveReadsForTesting() == 5);
    CHECK_FALSE(disabledProcessor->liveDestination().sourceFilterResonances[5].has_value());
    CHECK_FALSE(disabledProcessor->liveDestination().sourceFilterDrives[5].has_value());

    const auto unroutedParsed = preset::parse(std::move(*document->bytes()));
    REQUIRE(unroutedParsed.valid());
    const auto unrouted = compileGraph(*unroutedParsed.document, assets);
    auto unroutedProcessor = std::make_unique<PresetProcessor>(*unrouted, 48000.0);
    StereoBlock unroutedOutput;
    unroutedProcessor->processBlock(unroutedOutput, &note, 1);
    CHECK(unroutedProcessor->liveSourceResonanceReadsForTesting() == 0);
    CHECK(unroutedProcessor->liveSourceDriveReadsForTesting() == 0);
    CHECK_FALSE(unroutedProcessor->liveDestination().filter1Resonance.has_value());
    CHECK_FALSE(unroutedProcessor->liveDestination().sourceFilterDrives[0].has_value());
}

TEST_CASE("source Level and Pan publish their resolved envelope and macro positions without allocations")
{
    const GeneratedAssets assets;
    std::vector<std::pair<std::string, std::string>> settings {
        {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0.04"},
        {"Envelope 2 Decay", "0.02"}, {"Envelope 2 Sustain", "0.6"},
        {"Envelope 2 Release", "0.05"}, {"Amp Envelope Release", "0.2"},
        {"Source 1 Wavetable Morph", "1"}};
    std::string routes;
    for (std::size_t source = 0; source < 6; ++source)
    {
        const auto prefix = "Source " + std::to_string(source + 1);
        settings.emplace_back(prefix + " Level", "0.3");
        settings.emplace_back(prefix + " Pan", "0");
        routes += connection("Envelope 2:0", prefix + ":0", "0.5")
            + connection("Macro:0", prefix + ":0", "-0.2")
            + connection("Envelope 2:0", prefix + ":3", "0.5")
            + connection("Macro:0", prefix + ":3", "-0.2");
    }
    auto document = graphDocument(0x3FU, "1", "1", "0");
    for (const auto& [id, value] : settings)
        document = graphEdit(*document, id, value);
    for (std::size_t source = 2; source <= 6; ++source)
    {
        const auto type = preset::planSourceType(
            *document, source, preset::SourceType::Wavetable);
        REQUIRE(type.valid());
        const auto typed = preset::apply(*document, type.plan);
        REQUIRE(typed.valid());
        document = typed.document;
        const auto choice = preset::planWavetableChoice(
            *document, source, "graph-wt", "Generated");
        REQUIRE(choice.valid());
        const auto changed = preset::apply(*document, choice.plan);
        REQUIRE(changed.valid());
        document = changed.document;
    }
    auto bytes = *document->bytes();
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset(*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage(*parsed.document));

    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    PerformanceSnapshot performance;
    performance.macro1 = 0.5F;
    PresetProcessor processor(*compiled.preset, 48000.0);
    PresetProcessor reference(*compiled.preset, 48000.0);
    CHECK(processor.liveSourceLevelReadsForTesting() == 0);
    CHECK(processor.liveSourcePanReadsForTesting() == 0);
    std::array<std::optional<float>, 6> heldLevels {}, heldPans {};
    std::array<std::optional<float>, 6> releasedLevels {}, releasedPans {};
    for (std::size_t block = 0; block < 26; ++block)
    {
        const MidiEvent* event = block == 0 ? &note : block == 20 ? &off : nullptr;
        StereoBlock output, untapped;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock(output, event, event != nullptr ? 1 : 0,
                               StereoBlock::frames, performance);
        const auto destination = processor.liveDestination();
        countAllocations = false;
        CHECK(allocationCount == 0);
        reference.processBlock(untapped, event, event != nullptr ? 1 : 0,
                               StereoBlock::frames, performance);
        CHECK(output.left == untapped.left);
        CHECK(destination.voiceSerial != 0);
        CHECK(processor.liveSourceLevelReadsForTesting() == (block + 1) * 6);
        CHECK(processor.liveSourcePanReadsForTesting() == (block + 1) * 6);
        for (std::size_t source = 0; source < 6; ++source)
        {
            CAPTURE(source);
            CAPTURE(block);
            REQUIRE(destination.sourceLevels[source].has_value());
            REQUIRE(destination.sourcePans[source].has_value());
            if (block == 19)
            {
                heldLevels[source] = destination.sourceLevels[source];
                heldPans[source] = destination.sourcePans[source];
            }
            if (block == 23)
            {
                releasedLevels[source] = destination.sourceLevels[source];
                releasedPans[source] = destination.sourcePans[source];
            }
        }
    }
    for (std::size_t source = 0; source < 6; ++source)
    {
        CAPTURE(source);
        REQUIRE(heldLevels[source].has_value());
        REQUIRE(heldPans[source].has_value());
        REQUIRE(releasedLevels[source].has_value());
        REQUIRE(releasedPans[source].has_value());
        CHECK(*heldLevels[source] == doctest::Approx(0.5).epsilon(0.002));
        CHECK(*heldPans[source] == doctest::Approx(0.6).epsilon(0.002));
        CHECK(*releasedLevels[source] < *heldLevels[source]);
        CHECK(*releasedPans[source] < *heldPans[source]);
    }
    processor.reset();
    CHECK(processor.liveSourceLevelReadsForTesting() == 0);
    CHECK(processor.liveSourcePanReadsForTesting() == 0);
    for (std::size_t source = 0; source < 6; ++source)
    {
        CHECK_FALSE(processor.liveDestination().sourceLevels[source].has_value());
        CHECK_FALSE(processor.liveDestination().sourcePans[source].has_value());
    }
}

TEST_CASE("source Wavetable Position and Symmetry publish applied envelope and macro positions without allocations")
{
    const GeneratedAssets assets;
    std::vector<std::pair<std::string, std::string>> settings {
        {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0.04"},
        {"Envelope 2 Decay", "0.02"}, {"Envelope 2 Sustain", "0.6"},
        {"Envelope 2 Release", "0.05"}, {"Amp Envelope Level", "1"},
        {"Amp Envelope Attack", "0.04"}, {"Amp Envelope Decay", "0.02"},
        {"Amp Envelope Sustain", "0.6"}, {"Amp Envelope Release", "0.2"},
        {"Source 1 Wavetable Position", "0.3"},
        {"Source 1 Wavetable Symmetry", "0"},
        {"Source 1 Wavetable Morph", "1"}};
    std::string routes;
    auto document = graphDocument(0x3FU, "1", "1", "0");
    for (std::size_t source = 0; source < 6; ++source)
    {
        const auto prefix = "Source " + std::to_string(source + 1);
        settings.emplace_back(prefix + " Wavetable Position", "0.3");
        settings.emplace_back(prefix + " Wavetable Symmetry", "0");
        settings.emplace_back(prefix + " Wavetable Morph", "1");
        routes += connection("Envelope 2:0", prefix + ":4", "0.5")
            + connection("Macro:0", prefix + ":4", "-0.2")
            + connection("Amp Envelope:0", prefix + ":6", "0.5")
            + connection("Macro:0", prefix + ":6", "-0.2");
    }
    for (std::size_t source = 2; source <= 6; ++source)
    {
        const auto type = preset::planSourceType(
            *document, source, preset::SourceType::Wavetable);
        REQUIRE(type.valid());
        const auto typed = preset::apply(*document, type.plan);
        REQUIRE(typed.valid());
        document = typed.document;
        const auto choice = preset::planWavetableChoice(
            *document, source, "graph-wt", "Generated");
        REQUIRE(choice.valid());
        const auto changed = preset::apply(*document, choice.plan);
        REQUIRE(changed.valid());
        document = changed.document;
    }
    for (const auto& [id, value] : settings)
    {
        const auto plan = preset::planParamValue(*document, id, value);
        REQUIRE_MESSAGE(plan.valid(), id);
        const auto edited = preset::apply(*document, plan.plan);
        REQUIRE(edited.valid());
        document = edited.document;
    }
    auto bytes = *document->bytes();
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset(*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage(*parsed.document));

    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 0, 60, 0, 2};
    PerformanceSnapshot performance;
    performance.macro1 = 0.5F;
    PresetProcessor processor(*compiled.preset, 48000.0);
    PresetProcessor reference(*compiled.preset, 48000.0);
    std::array<std::optional<float>, 6> heldPositions {}, heldSymmetries {};
    std::array<std::optional<float>, 6> releasedPositions {}, releasedSymmetries {};
    for (std::size_t block = 0; block < 26; ++block)
    {
        const MidiEvent* event = block == 0 ? &note : block == 20 ? &off : nullptr;
        StereoBlock output, untapped;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock(output, event, event != nullptr ? 1 : 0,
                               StereoBlock::frames, performance);
        const auto destination = processor.liveDestination();
        countAllocations = false;
        CHECK(allocationCount == 0);
        reference.processBlock(untapped, event, event != nullptr ? 1 : 0,
                                StereoBlock::frames, performance);
        CHECK(output.left == untapped.left);
        CHECK(output.right == untapped.right);
        CHECK(destination.voiceSerial != 0);
        CHECK(processor.liveSourceWavetablePositionReadsForTesting() == (block + 1) * 6);
        CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == (block + 1) * 6);
        for (std::size_t source = 0; source < 6; ++source)
        {
            CAPTURE(source);
            CAPTURE(block);
            REQUIRE(destination.sourceWavetablePositions[source].has_value());
            REQUIRE(destination.sourceWavetableSymmetries[source].has_value());
            if (block == 19)
            {
                heldPositions[source] = destination.sourceWavetablePositions[source];
                heldSymmetries[source] = destination.sourceWavetableSymmetries[source];
            }
            if (block == 23)
            {
                releasedPositions[source] = destination.sourceWavetablePositions[source];
                releasedSymmetries[source] = destination.sourceWavetableSymmetries[source];
            }
        }
    }
    for (std::size_t source = 0; source < 6; ++source)
    {
        CAPTURE(source);
        REQUIRE(heldPositions[source].has_value());
        REQUIRE(heldSymmetries[source].has_value());
        REQUIRE(releasedPositions[source].has_value());
        REQUIRE(releasedSymmetries[source].has_value());
        CHECK(*heldPositions[source] == doctest::Approx(0.5).epsilon(0.002));
        CHECK(*heldSymmetries[source] == doctest::Approx(0.6).epsilon(0.002));
        CHECK(*releasedPositions[source] < *heldPositions[source]);
        CHECK(*releasedSymmetries[source] < *heldSymmetries[source]);
    }

    processor.reset();
    CHECK(processor.liveSourceWavetablePositionReadsForTesting() == 0);
    CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == 0);
    for (std::size_t source = 0; source < 6; ++source)
    {
        CHECK_FALSE(processor.liveDestination().sourceWavetablePositions[source].has_value());
        CHECK_FALSE(processor.liveDestination().sourceWavetableSymmetries[source].has_value());
    }
}

TEST_CASE("source Wavetable feedback skips disabled unrouted and unavailable controls")
{
    const GeneratedAssets assets;
    const auto base = graphDocument(0x01U, "1", "1", "0", {
        {"Source 1 Wavetable Position", "0.3"},
        {"Source 1 Wavetable Symmetry", "0"},
        {"Source 1 Wavetable Morph", "1"}});
    const auto routes =
        connection("Strike 1:0", "Source 1:4", "0.5")
        + connection("Strike 1:0", "Source 1:6", "0.5");
    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    const auto check = [&] (
        const preset::PresetDocument& document, const std::string& added,
        const std::size_t reads)
    {
        auto bytes = *document.bytes();
        if (!added.empty())
            bytes.insert(bytes.find("</MODMATRIX>"), added);
        const auto parsed = preset::parse(std::move(bytes));
        REQUIRE(parsed.valid());
        const auto compiled = compileRuntimePreset(*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage(*parsed.document));
        PresetProcessor processor(*compiled.preset, 48000.0);
        StereoBlock output;
        processor.processBlock(output, &note, 1);
        CHECK(processor.liveSourceWavetablePositionReadsForTesting() == reads);
        CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == reads);
        CHECK(processor.liveDestination().sourceWavetablePositions[0].has_value()
              == (reads != 0));
        CHECK(processor.liveDestination().sourceWavetableSymmetries[0].has_value()
              == (reads != 0));
    };

    check(*base, routes, 1);
    check(*base, "", 0);

    const auto disabledPlan = preset::planParamValue(
        *base, "Source 1 Enabled", "0");
    REQUIRE(disabledPlan.valid());
    const auto disabled = preset::apply(*base, disabledPlan.plan);
    REQUIRE(disabled.valid());
    check(*disabled.document, routes, 0);

    const auto noisePlan = preset::planSourceType(
        *base, 1, preset::SourceType::Noise);
    REQUIRE(noisePlan.valid());
    const auto noise = preset::apply(*base, noisePlan.plan);
    REQUIRE(noise.valid());
    check(*noise.document, routes, 0);
}

TEST_CASE("source destination values follow the newest rendered voice")
{
    const GeneratedAssets assets;
    auto bytes = withAmpEnvelopeRoutes (*graphDocument (0x01U, "1", "1", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.3"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Cutoff", "0.4"}, {"Filter 2 Type", "0"},
        {"Source 1 Filter Enabled", "1"}, {"Source 1 Filter Type", "0"},
        {"Source 1 Filter Cutoff", "0.5"}, {"Source 1 Level", "0.2"},
        {"Source 1 Pan", "-0.5"}, {"Source 1 Wavetable Morph", "1"},
        {"Amp Envelope Release", "0.05"},
        {"Output to FX 1 Mixer Gain", "0"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}
    })->bytes());
    bytes.insert (bytes.find ("</MODMATRIX>"),
        connection ("Strike 1:0", "Filter 1:0", "0.5")
        + connection ("Strike 1:0", "Filter 1:1", "0.5")
        + connection ("Strike 1:0", "Filter 1:2", "0.5")
        + connection ("Strike 1:0", "Filter 2:0", "0.5")
        + connection ("Strike 1:0", "Filter 2:1", "0.5")
        + connection ("Strike 1:0", "Filter 2:2", "0.5")
        + connection ("Strike 1:0", "Source 1 Filter:0", "0.5")
        + connection ("Strike 1:0", "Source 1 Filter:1", "0.5")
        + connection ("Strike 1:0", "Source 1 Filter:2", "0.5")
        + connection ("Strike 1:0", "Source 1:0", "0.5")
        + connection ("Strike 1:0", "Source 1:3", "0.5")
        + connection ("Strike 1:0", "Source 1:4", "0.5")
        + connection ("Strike 1:0", "Source 1:6", "0.5"));
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    constexpr MidiEvent first {MidiEvent::Type::NoteOn, 0, 72, 127, 2};
    constexpr MidiEvent second {MidiEvent::Type::NoteOn, 0, 60, 40, 3};
    constexpr MidiEvent secondOff {MidiEvent::Type::NoteOff, 0, 60, 0, 3};
    constexpr MidiEvent firstOff {MidiEvent::Type::NoteOff, 0, 72, 0, 2};
    const auto process = [] (PresetProcessor& processor, StereoBlock& output,
                             const MidiEvent* event, const std::size_t eventCount)
    {
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (output, event, eventCount);
        countAllocations = false;
        CHECK(allocationCount == 0);
    };
    const auto values = [] (const solstice::synth::LiveDestinationValue& destination)
    {
        return std::array<std::optional<float>, 13> {
            destination.filter1Cutoff, destination.filter2Cutoff,
            destination.filter1Resonance, destination.filter2Resonance,
            destination.filter1Drive, destination.filter2Drive,
            destination.sourceFilterCutoffs[0], destination.sourceFilterResonances[0],
            destination.sourceFilterDrives[0], destination.sourceLevels[0],
            destination.sourcePans[0], destination.sourceWavetablePositions[0],
            destination.sourceWavetableSymmetries[0]};
    };
    const auto alone = [&] (const MidiEvent& event)
    {
        PresetProcessor processor (*compiled.preset, 48000.0);
        StereoBlock output;
        process (processor, output, &event, 1);
        process (processor, output, nullptr, 0);
        return processor.liveDestination();
    };
    const auto high = alone (first);
    const auto low = alone (second);
    const auto highValues = values(high);
    const auto lowValues = values(low);
    for (std::size_t index = 0; index < highValues.size(); ++index)
    {
        REQUIRE(highValues[index].has_value());
        REQUIRE(lowValues[index].has_value());
        CHECK(*lowValues[index] < *highValues[index]);
    }

    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock output;
    process (processor, output, nullptr, 0);
    CHECK_FALSE(processor.liveDestination().filter1Cutoff.has_value());
    process (processor, output, &first, 1);
    const auto firstSerial = processor.liveDestination().voiceSerial;
    CHECK(values(processor.liveDestination()) == highValues);
    CHECK(processor.liveSourceCutoffReadsForTesting() == 1);
    CHECK(processor.liveSourceResonanceReadsForTesting() == 1);
    CHECK(processor.liveSourceDriveReadsForTesting() == 1);
    CHECK(processor.liveSourceLevelReadsForTesting() == 1);
    CHECK(processor.liveSourcePanReadsForTesting() == 1);
    CHECK(processor.liveSourceWavetablePositionReadsForTesting() == 1);
    CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == 1);
    process (processor, output, &second, 1);
    const auto secondSerial = processor.liveDestination().voiceSerial;
    CHECK(secondSerial > firstSerial);
    CHECK(values(processor.liveDestination()) == lowValues);
    CHECK(processor.liveSourceCutoffReadsForTesting() == 2);
    CHECK(processor.liveSourceResonanceReadsForTesting() == 2);
    CHECK(processor.liveSourceDriveReadsForTesting() == 2);
    CHECK(processor.liveSourceLevelReadsForTesting() == 2);
    CHECK(processor.liveSourcePanReadsForTesting() == 2);
    CHECK(processor.liveSourceWavetablePositionReadsForTesting() == 2);
    CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == 2);

    // The second note keeps the value through its release. Then the value returns to the first note.
    process (processor, output, &secondOff, 1);
    std::size_t releaseBlocks = 0;
    while (processor.liveDestination().voiceSerial == secondSerial && releaseBlocks < 400)
    {
        CHECK(values(processor.liveDestination()) == lowValues);
        process (processor, output, nullptr, 0);
        ++releaseBlocks;
    }
    CHECK(releaseBlocks > 1);
    CHECK(processor.liveDestination().voiceSerial == firstSerial);
    CHECK(values(processor.liveDestination()) == highValues);

    process (processor, output, &firstOff, 1);
    for (std::size_t block = 0; block < 400 && processor.liveDestination().voiceSerial != 0; ++block)
        process (processor, output, nullptr, 0);
    for (const auto value : values(processor.liveDestination()))
        CHECK_FALSE(value.has_value());
    CHECK(processor.liveDestination().voiceSerial == 0);

    process (processor, output, &first, 1);
    REQUIRE(processor.liveDestination().filter1Cutoff.has_value());
    processor.reset();
    CHECK(processor.liveSourceCutoffReadsForTesting() == 0);
    CHECK(processor.liveSourceResonanceReadsForTesting() == 0);
    CHECK(processor.liveSourceDriveReadsForTesting() == 0);
    CHECK(processor.liveSourceLevelReadsForTesting() == 0);
    CHECK(processor.liveSourcePanReadsForTesting() == 0);
    CHECK(processor.liveSourceWavetablePositionReadsForTesting() == 0);
    CHECK(processor.liveSourceWavetableSymmetryReadsForTesting() == 0);
    for (const auto value : values(processor.liveDestination()))
        CHECK_FALSE(value.has_value());
}

TEST_CASE("source destination feedback ignores a selected voice outside a source sample zone")
{
    const GeneratedAssets assets;
    auto bytes = *graphDocument (0x05U, "1", "1", "0", {
        {"Source 1 Filter Enabled", "1"}, {"Source 1 Filter Cutoff", "0.4"},
        {"Source 3 Filter Enabled", "1"}, {"Source 3 Filter Cutoff", "0.5"},
        {"Source 1 Level", "0.3"}, {"Source 3 Level", "0.4"},
        {"Source 1 Pan", "-0.2"}, {"Source 3 Pan", "0.2"},
        {"Source 1 Wavetable Morph", "1"}
    })->bytes();
    bytes.insert(bytes.find("</MODMATRIX>"),
        connection("Strike 1:0", "Source 1 Filter:0", "0.25")
        + connection("Strike 1:0", "Source 3 Filter:0", "0.25")
        + connection("Strike 1:0", "Source 1:0", "0.25")
        + connection("Strike 1:0", "Source 3:0", "0.25")
        + connection("Strike 1:0", "Source 1:3", "0.25")
        + connection("Strike 1:0", "Source 3:3", "0.25"));
    const auto parsed = preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset(*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage(*parsed.document));

    constexpr MidiEvent note {MidiEvent::Type::NoteOn, 0, 72, 127, 2};
    PresetProcessor processor(*compiled.preset, 48000.0);
    StereoBlock output;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock(output, &note, 1);
    countAllocations = false;
    CHECK(allocationCount == 0);
    const auto value = processor.liveDestination();
    REQUIRE(value.sourceFilterCutoffs[0].has_value());
    CHECK_FALSE(value.sourceFilterCutoffs[2].has_value());
    REQUIRE(value.sourceLevels[0].has_value());
    CHECK_FALSE(value.sourceLevels[2].has_value());
    REQUIRE(value.sourcePans[0].has_value());
    CHECK_FALSE(value.sourcePans[2].has_value());
    CHECK(value.voiceSerial != 0);
    CHECK(processor.liveSourceCutoffReadsForTesting() == 1);
    CHECK(processor.liveSourceLevelReadsForTesting() == 1);
    CHECK(processor.liveSourcePanReadsForTesting() == 1);
}

TEST_CASE("Press lane routes change only the held note on their own channel")
{
    const GeneratedAssets assets;
    const auto base = withAmpEnvelopeOutput (*graphDocument (0x01U, "1", "1", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.5"}, {"Amp Envelope Level", "0.5"},
        {"Source 1 Wavetable Morph", "1"},
        {"Output to FX 1 Mixer Gain", "0"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}
    }));
    const auto routed = [&] (std::string_view level, std::string_view cutoff)
    {
        auto bytes = *base->bytes();
        bytes.insert (bytes.find ("</MODMATRIX>"),
            connection ("Press 2:0", "Amp Envelope:4", level)
            + connection ("Press 2:0", "Filter 1:0", cutoff));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        REQUIRE(compiled.preset->modulationRouteCount == 5);
        return compiled;
    };
    const auto compiled = routed ("0.25", "-0.25");
    const auto& both = *compiled.preset;
    constexpr MidiEvent held {MidiEvent::Type::NoteOn, 0, 60, 100, 2};
    constexpr MidiEvent other {MidiEvent::Type::NoteOn, 0, 64, 100, 3};
    constexpr MidiEvent press {MidiEvent::Type::ChannelPressure, 64, 60, 100, 2, 0, 127};
    constexpr std::array heldPressed {held, press};
    constexpr std::array bothPressed {held, other, press};
    // Some routes update once per block, so the checks also use the next block.
    const auto render = [] (const solstice::synth::RuntimePreset& preset, const MidiEvent* events, std::size_t count)
    {
        PresetProcessor processor (preset, 48000.0);
        std::array<StereoBlock, 2> blocks;
        processor.processBlock (blocks[0], events, count);
        processor.processBlock (blocks[1], nullptr, 0);
        return blocks;
    };
    const auto pressed = render (both, heldPressed.data(), heldPressed.size());
    const auto plain = render (both, &held, 1);
    const auto alone = render (both, &other, 1);
    const auto mix = render (both, bothPressed.data(), bothPressed.size());
    REQUIRE(hasAudio (plain[1].left));
    REQUIRE(hasAudio (alone[1].left));
    // Pressure on channel 2 changes the held note after the event and not before it.
    for (std::size_t i = 0; i < press.sampleOffset; ++i)
        CHECK(pressed[0].left[i] == plain[0].left[i]);
    CHECK(pressed[1].left != plain[1].left);
    // The channel 3 note is the same as when it plays alone.
    for (const std::size_t block : {std::size_t {0}, std::size_t {1}})
        for (std::size_t i = 0; i < StereoBlock::frames; ++i)
            CHECK(mix[block].left[i] - pressed[block].left[i]
                  == doctest::Approx (alone[block].left[i]).epsilon (0.00001));
    // Each of the two routes changes the pressed note.
    CHECK(render (*routed ("0", "-0.25").preset, heldPressed.data(), heldPressed.size())[1].left != pressed[1].left);
    CHECK(render (*routed ("0.25", "0").preset, heldPressed.data(), heldPressed.size())[1].left != pressed[1].left);
}

TEST_CASE("a Strike 2 cutoff route keeps the Strike 1 cutoff route")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "1", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.35"}, {"Source 1 Wavetable Morph", "1"}
    });
    const auto render = [&] (const std::string& routes)
    {
        auto bytes = *base->bytes();
        bytes.insert (bytes.find ("</MODMATRIX>"), routes);
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return renderGraph (*compiled.preset);
    };
    const auto strike1 = connection ("Strike 1:0", "Filter 1:0", "0.5");
    const auto alone = render (strike1);
    CHECK(alone.left != render ("").left);
    CHECK(render (strike1 + connection ("Strike 2:0", "Filter 1:0", "0")).left == alone.left);
}

TEST_CASE("the compiler reports unsupported Amp Envelope rules and slopes")
{
    const GeneratedAssets assets;
    const auto synced = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Amp Envelope BPM Sync Enabled", "1"},
            {"Amp Envelope Release", "0.4"}
        }), assets);
    REQUIRE(synced.preset);
    CHECK(synced.preset->ampEnvelope.sync);
    CHECK(synced.preset->ampEnvelope.repeat == EnvelopeRepeat::AdsR);
    CHECK(synced.preset->sources[0].config.releaseSeconds
          == doctest::Approx (0.005 + 31.995 * 0.4 * 0.4));

    const auto sloped = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Amp Envelope Attack Slope", "0.5"}
        }), assets);
    REQUIRE(sloped.preset);
    CHECK(sloped.preset->ampEnvelope.attackCurve.progress (0.5)
          > 0.92);

    const auto invalid = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Amp Envelope Repeat Type", "1.5"}
        }), assets);
    REQUIRE_FALSE(invalid.preset);
    REQUIRE(invalid.diagnostics.size() == 1);
    CHECK(invalid.diagnostics.front().error == RuntimePresetError::UnsupportedEnvelopeRule);
    CHECK(invalid.diagnostics.front().field == "Amp Envelope Repeat Type");
    CHECK(invalid.errorMessage (
        *graphDocument (0x3FU, "1", "1", "0"))
        == "The Amp Envelope field Amp Envelope Repeat Type has an unsupported value.");
}

TEST_CASE("the compiler plays every native Envelope 2 through 5 rule")
{
    const GeneratedAssets assets;
    for (std::size_t envelope = 2; envelope <= 5; ++envelope)
        for (std::size_t repeat = 0; repeat <= 3; ++repeat)
        {
            CAPTURE(envelope);
            CAPTURE(repeat);
            const auto prefix = "Envelope " + std::to_string (envelope) + " ";
            const auto base = graphDocument (0x01U, "1", "0", "0", {
                {(prefix + "Repeat Type").c_str(), std::to_string (repeat).c_str()},
                {(prefix + "Attack Slope").c_str(), "0.25"},
                {(prefix + "BPM Sync Enabled").c_str(), "1"}});
            const auto document = withRoute (
                *base, prefix.substr (0, prefix.size() - 1) + ":0", "Source 1:0");
            const auto compiled = compileRuntimePreset (*document, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            const auto& settings =
                compiled.preset->noteSources->envelopes[envelope - 2];
            CHECK(settings.repeat == static_cast<EnvelopeRepeat> (repeat));
            CHECK(settings.sync);
            CHECK_FALSE(settings.attackCurve.linear());
        }
}

TEST_CASE("Envelope 2 through 5 apply live Attack Release Level and Pluck routes from independent sources")
{
    const GeneratedAssets assets;
    const std::array<RuntimeModulationDestination, 5> destinations {
        RuntimeModulationDestination::EnvelopeAttack, RuntimeModulationDestination::EnvelopeRelease,
        RuntimeModulationDestination::EnvelopeLevel, RuntimeModulationDestination::EnvelopePluckLevel,
        RuntimeModulationDestination::EnvelopePluckWidth};
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOff, 4096, 60, 0}};
    for (std::size_t lane = 0; lane < 4; ++lane)
    {
        CAPTURE(lane);
        const auto prefix = "Envelope " + std::to_string (lane + 2);
        const auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Level", "0.5"}, {"Source 1 Pan", "0"}, {"Source 1 Wavetable Symmetry", "0"},
            {"Amp Envelope Attack", "0"}, {"Amp Envelope Release", "0.2"},
            {(prefix + " Attack").c_str(), "0"}, {(prefix + " Decay").c_str(), "0"},
            {(prefix + " Sustain").c_str(), "0.25"}, {(prefix + " Level").c_str(), "0.5"},
            {(prefix + " Release").c_str(), "0.1"}, {(prefix + " Repeat Type").c_str(), "3"},
            {(prefix + " Pluck Off Level").c_str(), "0"}, {(prefix + " Pluck Off Width").c_str(), "0.15"}});
        const auto source = prefix + ":0";
        for (std::size_t control = 0; control < destinations.size(); ++control)
        {
            CAPTURE(control);
            const auto index = std::array<std::size_t, 5> {0, 3, 4, 5, 6}[control];
            const auto input = lane == 0 && control == 0 ? "Macro:0"
                : lane == 0 && control == 2 ? "Strike 2:0" : "Macro:1";
            auto document = withRoute (*base, input, prefix + ":" + std::to_string (index), "0.5");
            document = withRoute (*document, source, "Source 1:0");
            const auto compiled = compileRuntimePreset (*document, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            REQUIRE(compiled.preset->modulationRouteCount == 2);
            CHECK(compiled.preset->modulationRoutes[0].destination == destinations[control]);
            CHECK(compiled.preset->modulationRoutes[0].target == lane);
            CHECK(compiled.preset->noteSources->envelopeCompiled[lane]);
            auto disabled = withRoute (*base, input, prefix + ":" + std::to_string (index), "0");
            disabled = withRoute (*disabled, source, "Source 1:0");
            const auto controlPreset = compileRuntimePreset (*disabled, assets);
            REQUIRE(controlPreset.preset);
            PerformanceSnapshot performance;
            performance.macro1 = 1.0F;
            performance.macro2 = 1.0F;
            const auto changed = routeTimeline (*compiled.preset, 8192, events, performance);
            const auto reference = routeTimeline (*controlPreset.preset, 8192, events, performance);
            CHECK(changed.left != reference.left);
            CHECK(changed.right != reference.right);
            CHECK(routeTimeline (*compiled.preset, 8192, events, performance).left == changed.left);
            PresetProcessor processor (*compiled.preset, 48000.0);
            StereoBlock block;
            allocationCount = 0;
            countAllocations = true;
            processor.processBlock (block, &graphNote, 1, StereoBlock::frames, performance);
            countAllocations = false;
            CHECK(allocationCount == 0);
        }
    }
    for (const auto* input : {"Macro:2", "Strike 1:0", "Press 2:0", "Envelope 3:0"})
    {
        auto document = withRoute (*graphDocument (0x01U), input, "Envelope 2:0");
        document = withRoute (*document, "Macro:0", "Envelope 2:4");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        CHECK(compiled.preset->modulationRoutes[0].destination == RuntimeModulationDestination::EnvelopeAttack);
        CHECK(compiled.preset->modulationRoutes[1].destination == RuntimeModulationDestination::EnvelopeLevel);
    }
}

TEST_CASE("Envelope 5 releases on the voice timing grid, as in Equator2")
{
    // Equator2 starts an Envelope 2 to 5 release at the second tick after note-off and rounds
    // its time down to whole ticks. A 305-frame release thus starts at 561 and lasts 218 frames.
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"Amp Envelope Release", "0.2"},
        {"Envelope 5 Attack", "0"}, {"Envelope 5 Decay", "0"}, {"Envelope 5 Sustain", "1"},
        {"Envelope 5 Level", "1"}, {"Envelope 5 Release", "0.006502"}});
    const auto routed = compileRuntimePreset (
        *withRoute (*base, "Envelope 5:0", "Source 1:0"), assets);
    const auto fixed = compileRuntimePreset (*graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "1"}, {"Amp Envelope Release", "0.2"}}), assets);
    REQUIRE(routed.preset);
    REQUIRE(fixed.preset);
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 16, 60, 127}, {MidiEvent::Type::NoteOff, 416, 60, 64}};
    const auto moving = routeTimeline (*routed.preset, 1024, events);
    const auto still = routeTimeline (*fixed.preset, 1024, events);
    const auto ratio = [&] (std::size_t begin, std::size_t end)
    {
        float movingSum = 0.0F, stillSum = 0.0F;
        for (auto frame = begin; frame < end; ++frame)
        {
            movingSum += std::abs (moving.left[frame]);
            stillSum += std::abs (still.left[frame]);
        }
        REQUIRE(stillSum > 0.0F);
        return movingSum / stillSum;
    };
    const auto held = ratio (380, 410);
    CHECK(held > 0.5F);
    CHECK(ratio (530, 560) == doctest::Approx (held).epsilon (0.01));
    CHECK(ratio (600, 620) < held);
    CHECK(ratio (770, 778) > 0.0F);
    // Source Level routes update every 16 frames, so allow one update after the release ends.
    CHECK(ratio (800, 830) == 0.0F);
}

TEST_CASE("Envelope 5 moves Source Level to its value at the end of each tick, as in Equator2")
{
    // A short attack reaches full level in the first tick, so the gain ramps over that tick.
    // A longer attack starts one tick after note-on, so the first tick stays silent.
    const GeneratedAssets assets;
    const auto render = [&] (const char* attack)
    {
        const auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Level", "0"}, {"Envelope 5 Attack", attack}, {"Envelope 5 Decay", "0"},
            {"Envelope 5 Sustain", "1"}, {"Envelope 5 Level", "1"}});
        const auto compiled = compileRuntimePreset (
            *withRoute (*base, "Envelope 5:0", "Source 1:0"), assets);
        REQUIRE(compiled.preset);
        return routeTimeline (*compiled.preset, 1024, {{MidiEvent::Type::NoteOn, 16, 60, 127}});
    };
    const auto fixedPreset = compileRuntimePreset (*graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "1"}}), assets);
    REQUIRE(fixedPreset.preset);
    const auto fixed = routeTimeline (*fixedPreset.preset, 1024, {{MidiEvent::Type::NoteOn, 16, 60, 127}});
    const auto ratio = [&] (const Render& moving, std::size_t begin, std::size_t end)
    {
        float movingSum = 0.0F, fixedSum = 0.0F;
        for (auto frame = begin; frame < end; ++frame)
        {
            movingSum += std::abs (moving.left[frame]);
            fixedSum += std::abs (fixed.left[frame]);
        }
        REQUIRE(fixedSum > 0.0F);
        return movingSum / fixedSum;
    };
    const auto shortAttack = render ("0");
    CHECK(ratio (shortAttack, 16 + 44, 16 + 64) == doctest::Approx (0.5).epsilon (0.05));
    CHECK(ratio (shortAttack, 16 + 109, 16 + 218) == doctest::Approx (1.0).epsilon (0.001));
    const auto longAttack = render ("0.02");
    CHECK(ratio (longAttack, 16, 16 + 109) == 0.0F);
    CHECK(ratio (longAttack, 16 + 109, 16 + 218) > 0.0F);
}
TEST_CASE("Amp Envelope Decay and Pluck routes change live output")
{
    const GeneratedAssets assets;
    const std::vector<MidiEvent> events {
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOff, 4096, 60, 0}};
    const auto base = withAmpEnvelopeOutput (*graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Pan", "0"}, {"Source 1 Wavetable Symmetry", "0"},
        {"Amp Envelope Attack", "0"}, {"Amp Envelope Decay", "0"},
        {"Amp Envelope Sustain", "0.25"}, {"Amp Envelope Release", "0.15"},
        {"Amp Envelope Repeat Type", "3"}, {"Amp Envelope Pluck Off Level", "0"},
        {"Amp Envelope Pluck Off Width", "0.1"},
        {"Output to FX 1 Mixer Gain", "0"}, {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"}}));
    const std::array<RuntimeModulationDestination, 3> destinations {
        RuntimeModulationDestination::AmpEnvelopeDecay, RuntimeModulationDestination::AmpEnvelopePluckLevel,
        RuntimeModulationDestination::AmpEnvelopePluckWidth};
    for (std::size_t index = 0; index < destinations.size(); ++index)
    {
        CAPTURE(index);
        const auto field = std::array<std::size_t, 3> {1, 5, 6}[index];
        const auto input = index == 0 ? "Macro:0" : "Macro:1";
        const auto document = withRoute (
            *base, input, "Amp Envelope:" + std::to_string (field), "0.5");
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 4);
        CHECK(compiled.preset->modulationRoutes[3].destination == destinations[index]);
        const auto disabled = withRoute (
            *base, input, "Amp Envelope:" + std::to_string (field), "0");
        const auto control = compileRuntimePreset (*disabled, assets);
        REQUIRE(control.preset);
        PerformanceSnapshot performance;
        performance.macro1 = 1.0F;
        performance.macro2 = 1.0F;
        const auto changed = routeTimeline (*compiled.preset, 8192, events, performance);
        const auto reference = routeTimeline (*control.preset, 8192, events, performance);
        CHECK(changed.left != reference.left);
        CHECK(changed.right != reference.right);
        if (index == 0)
        {
            for (std::size_t frame = 0; frame < 2048; ++frame)
                CHECK(std::abs (changed.left[frame]) >= std::abs (reference.left[frame]) * 0.99F);
        }
        else
        {
            for (std::size_t frame = 0; frame < 4096; ++frame)
                CHECK(changed.left[frame] == reference.left[frame]);
        }
        CHECK(routeTimeline (*compiled.preset, 8192, events, performance).left == changed.left);
        PresetProcessor processor (*compiled.preset, 48000.0);
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (block, &graphNote, 1, StereoBlock::frames, performance);
        countAllocations = false;
        CHECK(allocationCount == 0);
    }
    const auto all = withRoute (*graphDocument(), "Macro:0", "Amp Envelope:1");
    const auto allCompiled = compileRuntimePreset (*all, assets);
    REQUIRE(allCompiled.preset);
    for (const auto& source : allCompiled.preset->sources)
        CHECK(source.config.normalizedDecay == allCompiled.preset->ampEnvelope.normalizedDecay);
    for (const auto* destination : {"Amp Envelope:1", "Amp Envelope:5", "Amp Envelope:6"})
    {
        const auto self = withRoute (*base, "Amp Envelope:0", destination);
        CHECK_FALSE(compileRuntimePreset (*self, assets).preset);
    }
}

TEST_CASE("Source indexes 13 and 14 modulate Noise only and 12 stays Ring Mod Amount")
{
    using Dest = RuntimeModulationDestination;
    const GeneratedAssets assets;
    const auto base = graphDocument (0x20U, "0", "0", "0", {
        {"Source 6 Noise Type", "0"}, {"Source 6 Noise Width", "0"},
        {"Source 6 Noise Density", "0.25"}, {"Output to FX 1 Mixer Gain", "0"},
        {"Output to FX 2 Mixer Gain", "0"}, {"Output to Dry Mixer Gain", "1"}});
    const std::vector<MidiEvent> events {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    for (std::size_t index = 13; index <= 14; ++index)
    {
        CAPTURE(index);
        const auto destination = "Source 6:" + std::to_string (index);
        const auto document = withRoute (*base, "Macro:0", destination);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 1);
        CHECK(compiled.preset->modulationRoutes[0].destination
              == (index == 13 ? Dest::SourceNoiseWidth : Dest::SourceNoiseDensity));
        const auto disabled = withRoute (*base, "Macro:0", destination, "0");
        const auto control = compileRuntimePreset (*disabled, assets);
        REQUIRE(control.preset);
        PerformanceSnapshot performance;
        performance.macro1 = 1.0F;
        const auto changed = routeTimeline (*compiled.preset, 4096, events, performance);
        const auto reference = routeTimeline (*control.preset, 4096, events, performance);
        REQUIRE(rms (changed.left) > 0.0);
        CHECK(changed.left != reference.left);
        if (index == 13)
        {
            CHECK(reference.left == reference.right);
            CHECK(changed.left != changed.right);
        }
        else
        {
            CHECK(rms (changed.left) > rms (reference.left) * 2.0);
            CHECK(changed.left == changed.right);
        }
        for (const auto* nonNoise : {"Source 1", "Source 3", "Source 4"})
        {
            const auto wrong = withRoute (*base, "Macro:0",
                std::string (nonNoise) + ":" + std::to_string (index));
            const auto result = compileRuntimePreset (*wrong, assets);
            REQUIRE_MESSAGE(result.preset, result.errorMessage (*wrong));
            CHECK(result.preset->modulationRouteCount == 0);
        }
    }
    for (const auto* destination : {"Source 1:12", "Source 6:12"})
    {
        const auto document = withRoute (*base, "Macro:0", destination);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        REQUIRE(compiled.preset->modulationRouteCount == 1);
        CHECK(compiled.preset->modulationRoutes[0].destination == Dest::SourceRingModAmount);
    }
    const auto wrong = withRoute (*base, "Macro:0", "Source 6:12");
    const auto compiled = compileRuntimePreset (*wrong, assets);
    REQUIRE(compiled.preset);
    CHECK(renderGraph (*compiled.preset).left == renderGraph (*compiled.preset).right);
}

TEST_CASE("Equator 1 Noise Width imports as Source 6 index 13")
{
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.12.1\" uuid=\"00000000000000000000000000000043\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Macro:0\" dest=\"Noise Width:0\" weight=\"1\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"NoiseEnabled\" value=\"1\"/>\n"
        "  <PARAM id=\"NoiseDry\" value=\"1\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto document = preset::parse (bytes);
    REQUIRE(preset::playable (*document.document));
    const auto compiled = compileRuntimePreset (*document.document, Equator1Assets {});
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document.document));
    REQUIRE(compiled.preset->modulationRouteCount == 1);
    const auto& route = compiled.preset->modulationRoutes[0];
    CHECK(route.destination == RuntimeModulationDestination::SourceNoiseWidth);
    CHECK(route.target == 5);
    CHECK(*document.document->bytes() == bytes);
}

TEST_CASE("Equator 1 Reverb Wet modulates the FX and Reverb sends")
{
    std::string send;
    SUBCASE("FX send only") { send = "FX"; }
    SUBCASE("Reverb send only") { send = "Reverb"; }
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.12.1\" uuid=\"00000000000000000000000000000044\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"No Modulation:0\" dest=\"No Modulation:0\" weight=\"0\" mapping=\"0\"/>\n"
        "    <CONNECTION source=\"Macro:0\" dest=\"Reverb Wet:0\" weight=\"1\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <UNKNOWN data=\"kept\"/>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.8\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
        "  <PARAM id=\"OSC 1" + send + "\" value=\"1\"/>\n"
        "  <PARAM id=\"Output gain to " + send + "\" value=\"1\"/>\n"
        "  <PARAM id=\"ReverbEnabled\" value=\"1\"/>\n"
        "  <PARAM id=\"Reverb Wet\" value=\"0\"/>\n"
        "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(preset::playable (*parsed.document));
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    CHECK(*parsed.document->bytes() == bytes);
    REQUIRE(compiled.preset->modulationRouteCount == 1);
    const auto& route = compiled.preset->modulationRoutes[0];
    CHECK(route.destination == RuntimeModulationDestination::RoomReverbMix);
    CHECK(route.target == 6);
    CHECK(compiled.preset->effects.slots[6].type == solstice::synth::EffectType::RoomReverb);
    CHECK(compiled.preset->effects.slots[6].roomReverb.dryWet == 0.0F);

    const std::vector<MidiEvent> events {graphNote};
    const auto changed = routeTimeline (*compiled.preset, 4096, events, PerformanceSnapshot {1.0F});
    auto zeroWeight = replaceOnce (bytes, "weight=\"1\" mapping=\"0\"", "weight=\"0\" mapping=\"0\"");
    const auto controlDocument = preset::parse (std::move (zeroWeight));
    const auto control = compileRuntimePreset (*controlDocument.document, assets);
    REQUIRE_MESSAGE(control.preset, control.errorMessage (*controlDocument.document));
    CHECK(control.preset->modulationRouteCount == 0);
    const auto controlRender = routeTimeline (*control.preset, 4096, events, PerformanceSnapshot {1.0F});
    REQUIRE((rms (changed.left) > 0.0F || rms (changed.right) > 0.0F));
    CHECK(changed.left != controlRender.left);
    CHECK(changed.right != controlRender.right);
    CHECK(routeTimeline (*compiled.preset, 4096, events).left == controlRender.left);
    CHECK(routeTimeline (*compiled.preset, 4096, events).right == controlRender.right);

    const auto disabledDocument = preset::parse (
        replaceOnce (bytes, "id=\"ReverbEnabled\" value=\"1\"",
                            "id=\"ReverbEnabled\" value=\"0\""));
    const auto disabled = compileRuntimePreset (*disabledDocument.document, assets);
    REQUIRE_MESSAGE(disabled.preset, disabled.errorMessage (*disabledDocument.document));
    CHECK(disabled.preset->modulationRouteCount == 0);
    CHECK(routeTimeline (*disabled.preset, 4096, events).left
          == routeTimeline (*disabled.preset, 4096, events, PerformanceSnapshot {1.0F}).left);
}

TEST_CASE("the Amp Envelope uses measured musical divisions at the block tempo")
{
    CHECK(solstice::synth::envelopeBeats (0.0) == 0.0);
    CHECK(solstice::synth::envelopeBeats (0.5) == doctest::Approx (2.0 / 3.0));
    CHECK(solstice::synth::envelopeBeats (0.6) == doctest::Approx (4.0 / 3.0));
    CHECK(solstice::synth::envelopeBeats (0.7) == doctest::Approx (8.0 / 3.0));
    CHECK(solstice::synth::envelopeBeats (0.8) == doctest::Approx (4.0));
    CHECK(solstice::synth::envelopeBeats (0.9) == doctest::Approx (8.0));
    CHECK(solstice::synth::envelopeBeats (1.0) == doctest::Approx (16.0));
    CHECK(solstice::synth::syncedEnvelopeSeconds (0.6, 120.0)
          == doctest::Approx (2.0 / 3.0));
    CHECK(solstice::synth::syncedEnvelopeSeconds (0.6, 60.0)
          == doctest::Approx (4.0 / 3.0));
    CHECK(solstice::synth::syncedEnvelopeSeconds (0.6, 0.0)
          == doctest::Approx (2.0 / 3.0));
}

TEST_CASE("BPM-synced Granular Rate uses the measured Equator2 launch divisions")
{
    // Grain onsets from Equator2 renders at 120 BPM.
    const std::array<std::pair<double, double>, 14> measured {{
        {1.0, 1.0 / 32.0}, {0.99, 1.0 / 32.0}, {0.9642857, 1.0 / 24.0},
        {0.9285714, 3.0 / 64.0}, {0.8928571, 3.0 / 64.0}, {0.8571429, 1.0 / 16.0},
        {0.8, 1.0 / 12.0}, {0.65, 1.0 / 6.0}, {0.5, 1.0 / 3.0}, {0.35, 3.0 / 4.0},
        {0.2, 1.5}, {0.1, 8.0 / 3.0}, {0.03, 3.0}, {0.0, 4.0}}};
    for (const auto& [rate, beats] : measured)
    {
        INFO(rate);
        CHECK(solstice::synth::granularSyncBeats (rate) == doctest::Approx (beats));
    }
}

TEST_CASE("BPM-synced Multi-mod Frequency follows the measured pan cycles")
{
    const std::array<std::pair<double, double>, 14> measured {{
        {0.0, 0.0}, {0.017, 0.0}, {0.018, 16.0}, {1.0 / 28.0, 16.0},
        {0.1071429, 32.0 / 3.0}, {0.237626, 4.0}, {0.2674141, 4.0},
        {0.3571429, 2.0}, {0.375, 1.5}, {0.5, 0.75}, {0.75, 1.0 / 6.0},
        {0.875, 1.0 / 16.0}, {0.9285714, 3.0 / 64.0}, {1.0, 1.0 / 32.0}}};
    for (const auto& [frequency, beats] : measured)
    {
        INFO(frequency);
        CHECK(solstice::synth::multiModSyncBeats (frequency) == doctest::Approx (beats));
    }
}

TEST_CASE("BPM-synced LFO Frequency uses the measured Equator2 cycle lengths")
{
    // LFO cycles from Equator2 renders at 300, 120 and 40 BPM.
    const std::array<std::pair<double, double>, 14> measured {{
        {1.0, 1.0 / 32.0}, {0.9844, 1.0 / 24.0}, {0.9375, 3.0 / 64.0}, {0.75, 1.0 / 4.0},
        {0.7656, 3.0 / 16.0}, {0.5, 1.5}, {0.5156, 4.0 / 3.0}, {0.29, 8.0},
        {0.2656, 32.0 / 3.0}, {0.25, 12.0}, {0.125, 32.0}, {0.0625, 48.0},
        {0.03, 64.0}, {0.0, 0.0}}};
    for (const auto& [frequency, beats] : measured)
    {
        INFO(frequency);
        CHECK(solstice::synth::lfoSyncBeats (frequency) == doctest::Approx (beats));
    }
}

TEST_CASE("a tempo step keeps the Amp Envelope stage position")
{
    DecodedAudio audio;
    audio.sampleRate = 48000.0;
    audio.channels = {std::vector<float> (50000, 1.0F)};
    solstice::synth::RuntimePreset preset;
    auto& source = preset.sources[0];
    source.enabled = true;
    source.sends[4] = 1.0F;
    source.config.source = SourceType::Sampler;
    source.config.sampleAudio = &audio;
    source.config.level = 1.0F;
    source.config.envelopeSync = true;
    source.config.normalizedAttack = 16.0F / 28.0F;
    source.config.attackSeconds = 0.5F;
    source.config.decaySeconds = 0.0F;
    source.config.sustainLevel = 1.0F;
    // Equator2 applies the Amp Envelope to the output only through an output route.
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F}, {1.0F, 1.0F, 0.0F}
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    preset.modulationRoutes[0] = {solstice::synth::RuntimeModulationSource::AmpEnvelope,
        solstice::synth::RuntimeModulationDestination::OutputDry, 0, 1.0F, curve.curve};
    preset.modulationRouteCount = 1;

    solstice::synth::PresetProcessor processor (preset, 48000.0);
    std::array<float, 37000> envelope {};
    constexpr MidiEvent on {MidiEvent::Type::NoteOn, 0, 60, 127};
    PerformanceSnapshot performance;
    for (std::size_t frame = 0; frame < envelope.size(); frame += StereoBlock::frames)
    {
        performance.tempoBpm = frame < 12000 ? 120.0 : 60.0;
        StereoBlock block;
        const auto count = std::min (
            StereoBlock::frames, envelope.size() - frame);
        processor.processBlock (
            block, frame == 0 ? &on : nullptr, frame == 0 ? 1 : 0,
            count, performance);
        std::copy (block.left.begin(), block.left.begin() + count,
                   envelope.begin() + frame);
    }
    // The routed attack plays its first step 109 frames after note-on. The tempo step comes with
    // the block at frame 12288. The attack keeps its progress, and the rest of it takes twice as long.
    // Frame 23980 starts a tick, where the ticked gain equals the attack value.
    const auto step = 12288.0F;
    CHECK(envelope[12000] == doctest::Approx ((12000.0F - 108.0F) / 24000.0F * envelope.back()));
    CHECK(envelope[23980] == doctest::Approx (
        ((step - 108.0F) / 24000.0F + (23980.0F - step) / 48000.0F) * envelope.back()));
    CHECK(envelope[36000] == doctest::Approx (envelope.back()).epsilon (0.02));
}

TEST_CASE("all supported old preset formats map the Amp Envelope fields directly")
{
    const GeneratedAssets assets;
    const auto current = graphDocument (0x3FU, "1", "1", "0", {
        {"Amp Envelope Attack", "0.5"},
        {"Amp Envelope Attack Slope", "-0.5"},
        {"Amp Envelope Repeat Type", "3"},
        {"Amp Envelope BPM Sync Enabled", "1"}
    });
    for (const char* version : {"2.0.6", "2.0.7", "2.0.8", "2.0.9", "2.0.10"})
    {
        CAPTURE(version);
        const auto older = preset::parse (
            replaceOnce (*current->bytes(), "2.0.11", version));
        REQUIRE(older.document);
        REQUIRE(preset::playable (*older.document));
        const auto compiled = compileRuntimePreset (*older.document, assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->ampEnvelope.normalizedAttack
              == doctest::Approx (0.5));
        CHECK(compiled.preset->ampEnvelope.attackCurve.progress (0.5)
              < 0.1);
        CHECK(compiled.preset->ampEnvelope.repeat == EnvelopeRepeat::AdsPr);
        CHECK(compiled.preset->ampEnvelope.sync);
    }
}

TEST_CASE("the shared envelope graph repeats after reset without audio allocations")
{
    GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "1", "1", "0", {
        {"Amp Envelope Repeat Type", "2"},
        {"Amp Envelope Attack", "0.001"},
        {"Amp Envelope Decay", "0.001"},
        {"Amp Envelope Sustain", "0.4"},
        {"Amp Envelope Release", "0.1"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 80, 60, 0};
    const auto run = [&]
    {
        std::array<StereoBlock, 4> blocks;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (blocks[0], &graphNote, 1);
        for (std::size_t block = 1; block < blocks.size(); ++block)
            processor.processBlock (blocks[block], block == 1 ? &off : nullptr,
                block == 1 ? 1 : 0);
        countAllocations = false;
        CHECK(allocationCount == 0);
        return blocks;
    };
    const auto first = run();
    processor.reset();
    const auto second = run();
    for (std::size_t block = 0; block < first.size(); ++block)
    {
        CHECK(second[block].left == first[block].left);
        CHECK(second[block].right == first[block].right);
    }
}

TEST_CASE("curve evaluation allocates no memory")
{
    const std::array<ModulationCurveInput, 2> points {{
        {0.0F, 0.0F, 0.0F},
        {1.0F, 1.0F, 0.0F},
    }};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    allocationCount = 0;
    countAllocations = true;
    float value = 0.0F;
    for (std::size_t sample = 0; sample < 1024; ++sample)
        value = evaluateModulationRoute (
            curve.curve, 0.25F, static_cast<float> (sample) / 1024.0F);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(value > 0.24F);
}

TEST_CASE("the compiler reports all missing active assets and leaves inactive references unresolved")
{
    GeneratedAssets assets;
    assets.available = false;
    auto compiled = compileRuntimePreset (*graphDocument(), assets);
    REQUIRE_FALSE(compiled.preset);
    REQUIRE(compiled.diagnostics.size() == 4);
    CHECK(compiled.diagnostics[0].error == RuntimePresetError::MissingAsset);
    CHECK(compiled.diagnostics[0].source == 1);
    CHECK(compiled.diagnostics[0].assetId == "graph-wt");
    CHECK(compiled.diagnostics[1].source == 3);
    CHECK(compiled.diagnostics[1].assetId == granularId);

    assets.requests = 0;
    compiled = compileRuntimePreset (*graphDocument (0x01U, "0"), assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->sources[0].enabled);
    CHECK(compiled.preset->sources[0].wavetableId == "graph-wt");
    CHECK(compiled.preset->sources[2].instrumentId == granularId);
    CHECK(assets.requests == 0);
    const auto silent = renderGraph (*compiled.preset);
    CHECK(silent.left == StereoBlock {}.left);
    CHECK(silent.right == StereoBlock {}.right);
}

TEST_CASE("the compiler leaves missing local assets nonblocking when no path reaches the output")
{
    const solstice::synth::LocalAssetResolver assets(
        std::vector<std::filesystem::path> {}, std::vector<std::filesystem::path> {});
    const auto compiled = compileRuntimePreset(*graphDocument(0x02U), assets);
    REQUIRE(compiled.preset);
    CHECK(hasAudio(renderGraph(*compiled.preset).left));
}

TEST_CASE("pulse width leaves a sample-based wavetable unchanged")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x01U);
    const auto baseline = compileRuntimePreset (*document, assets);
    const auto edited = graphEdit (*document, "Source 1 Wavetable Pulse Width", "1");
    const auto changed = compileRuntimePreset (*edited, assets);
    REQUIRE(baseline.preset);
    REQUIRE(changed.preset);
    const auto expected = renderGraph (*baseline.preset);
    const auto actual = renderGraph (*changed.preset);
    REQUIRE(hasAudio (expected.left));
    CHECK(actual.left == expected.left);
    CHECK(actual.right == expected.right);
}

TEST_CASE("pulse width sets the duty cycle of the native pulse waveform")
{
    DecodedWavetable table;
    table.id = "pulse";
    table.cycleLength = 2048;
    table.samples.assign (table.cycleLength, -1.0F);
    std::fill_n (table.samples.begin(), table.cycleLength / 4, 1.0F);
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    config.wavetablePulseWidth = 0.25F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto quarter = render (config, on, 8192);
    config.wavetablePulseWidth = 0.5F;
    const auto half = render (config, on, 8192);
    REQUIRE(rms (quarter.left) > 0.0);
    REQUIRE(rms (half.left) > 0.0);
    const auto mean = std::accumulate (quarter.left.begin(), quarter.left.end(), 0.0) / quarter.left.size();
    CHECK(std::abs (mean) < 0.02 * rms (quarter.left));
    CHECK(rms (quarter.left) < rms (half.left));

    config.wavetablePulse = true;
    config.wavetablePulseWidth = 0.25F;
    constexpr auto period = 128;
    const std::vector<MidiEvent> a4 {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    const auto pulse = render (config, a4, period, 440.0 * period);
    CHECK(pulse.left[period / 8] < 0.0F);
    CHECK(pulse.left[7 * period / 8] > 0.0F);

    table.id = "0";
    const auto legacy = render (config, a4, period, 440.0 * period);
    CHECK(legacy.left[period / 8] < 0.0F);
    CHECK(legacy.left[7 * period / 8] > 0.0F);
}

TEST_CASE("Equator 1 pulse starts low and keeps a short high time at minimum width")
{
    DecodedWavetable table;
    table.id = "0";
    table.cycleLength = 2048;
    table.samples.assign (table.cycleLength, 1.0F);
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.wavetablePulse = true;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    config.wavetablePulseWidth = 0.25F;
    const auto quarter = render (config, on, 9600);
    // At 440 Hz, frame 4800 starts cycle 45.
    CHECK(quarter.left[4812] < 0.0F);
    CHECK(quarter.left[4896] > 0.0F);
    const auto mean = std::accumulate (quarter.left.begin() + 4800, quarter.left.end(), 0.0) / 4800;
    CHECK(std::abs (mean) < 0.01 * rms (quarter.left));
    config.wavetablePulseWidth = 0.0F;
    const auto narrow = render (config, on, 9600);
    CHECK(rms (narrow.left) > 0.0);
    CHECK(rms (narrow.left) < rms (quarter.left));
}

TEST_CASE("Granular BPM Sync uses tempo for grain launches")
{
    const GeneratedAssets assets;
    const auto document = graphEdit (
        *graphEdit (*graphDocument(), "Source 3 Granular BPM Sync Enabled", "1"),
        "Source 3 Granular Rate", "0.8");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    auto runtime = *compiled.preset;
    for (std::size_t source = 0; source < runtime.sources.size(); ++source)
        runtime.sources[source].enabled = source == 2;
    PerformanceSnapshot fast {0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, false, 120.0};
    PerformanceSnapshot slow = fast;
    slow.tempoBpm = 60.0;
    const auto fastRender = renderGraph (runtime, fast);
    const auto slowRender = renderGraph (runtime, slow);
    REQUIRE(hasAudio (fastRender.left));
    REQUIRE(hasAudio (slowRender.left));
    CHECK(fastRender.left != slowRender.left);
}

TEST_CASE("Granular BPM Sync launches grains at the top of the Rate range")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x04U, "1", "1", "0", {
        {"Source 3 Granular BPM Sync Enabled", "1"}, {"Source 3 Granular Rate", "1"},
        {"Source 3 Granular Start Position Random Depth", "0"}});
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.preset->sources[2].config.grainBpmSync);
    CHECK(hasAudio (renderGraph (*compiled.preset).left));
}

TEST_CASE("the compiler enables Granular BPM Sync")
{
    const GeneratedAssets assets;
    const auto document = graphEdit (
        *graphDocument(), "Source 3 Granular BPM Sync Enabled", "1");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->sources[2].config.grainBpmSync);
}

TEST_CASE("the Amp Envelope moves Granular Scan Rate before each new grain")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
        for (std::size_t frame = 0; frame < channel.size(); ++frame)
            channel[frame] = static_cast<float> (frame) / channel.size();
    const auto base = graphDocument (0x04U, "1", "1", "0", {
        {"Source 3 Granular Rate", "1"}, {"Source 3 Granular Grain Size", "0"},
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Scan Rate", "0.75"},
        {"Source 3 Granular Pitch Random Depth", "0"}, {"Source 3 Granular Start Position Random Depth", "0"},
        {"Amp Envelope Level", "0.5"}, {"Amp Envelope Sustain", "1"}
    });
    const auto play = [&] (bool routed)
    {
        auto bytes = *base->bytes();
        if (routed)
            bytes.insert (bytes.find ("</MODMATRIX>"), connection ("Amp Envelope:0", "Source 3:24", "-0.5"));
        const auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.valid());
        auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        PresetProcessor processor (*compiled.preset, 48000.0);
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (block, &graphNote, 1);
        countAllocations = false;
        CHECK(allocationCount == 0);
        return block.left;
    };
    const auto moving = play (false);
    const auto slowed = play (true);
    REQUIRE(hasAudio (moving));
    CHECK(std::equal (moving.begin(), moving.begin() + 479, slowed.begin()));
    CHECK(moving[508] > slowed[508]);
}

TEST_CASE("grain size scales with the time between launches")
{
    const GeneratedAssets assets;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto atMinimumSize = [&] (const char* rate, int frames)
    {
        const auto document = graphDocument (0x04U, "1", "1", "0", {
            {"Source 3 Granular Rate", rate},
            {"Source 3 Granular Grain Size", "0"},
            {"Source 3 Granular Grain Direction", "1"},
            {"Source 3 Granular Position", "0.5"},
        });
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        auto output = render (compiled.preset->sources[2].config, on, frames);
        // The default Stereo Width puts the two grains of each launch on opposite sides.
        for (std::size_t i = 0; i < output.left.size(); ++i)
            output.left[i] += output.right[i];
        return output;
    };
    const auto standard = atMinimumSize ("0.1515151560306549", 3400);
    // Grain Size 0 makes each grain one tenth of the launch interval, so the output is silent
    // between grains.
    CHECK(standard.left[150] > 0.0F);
    CHECK(standard.left[350] == 0.0F);
    CHECK(standard.left[1585] == 0.0F);
    CHECK(standard.left[3150] > 0.0F);

    const auto fastest = atMinimumSize ("1", 550);
    CHECK(fastest.left[24] > 0.0F);
    CHECK(fastest.left[60] == 0.0F);
    CHECK(fastest.left[240] == 0.0F);
    CHECK(fastest.left[504] != 0.0F);
}

TEST_CASE("the two grains of a launch read the left and right sample channels")
{
    auto audio = rampSample (48000.0);
    audio.channels = {std::vector<float> (48000, 1.0F), std::vector<float> (48000, 0.0F)};
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 20.0F;
    config.grainSizeSeconds = 0.04F;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    config.grainWidth = 1.0F;
    const auto wide = render (config, on, 9600);
    REQUIRE(*std::max_element (wide.left.begin(), wide.left.end()) > 0.0F);
    CHECK(std::all_of (wide.right.begin(), wide.right.end(), [] (float v) { return v == 0.0F; }));
    config.grainWidth = 0.0F;
    const auto narrow = render (config, on, 9600);
    REQUIRE(*std::max_element (narrow.left.begin(), narrow.left.end()) > 0.0F);
    CHECK(narrow.left == narrow.right);
}
TEST_CASE("Granular grain starts follow the Equator2 scan range")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
    {
        channel.resize (96000);
        for (std::size_t i = 0; i < channel.size(); ++i)
            channel[i] = static_cast<float> (i) / static_cast<float> (channel.size());
    }
    // A ramp sample, so each output value shows the read position of the grain.
    const auto play = [&] (const char* position, const char* scan, const char* depth,
                           bool right = false, const char* direction = "1", const char* pitch = "0")
    {
        const auto document = graphDocument (0x04U, "1", "1", "0", {
            {"Source 3 Granular Rate", "0.1515151560306549"}, {"Source 3 Granular Grain Size", "0"},
            {"Source 3 Granular Grain Tilt", "0"}, {"Source 3 Granular Grain Shape", "0"},
            {"Source 3 Granular Grain Direction", direction}, {"Source 3 Granular Position", position},
            {"Source 3 Granular Scan Rate", scan},
            {"Source 3 Granular Start Position Random Depth", depth},
            {"Source 3 Granular Pitch Random Depth", pitch}, {"Source 3 Granular Stereo Width", "1"}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        PresetProcessor processor (*compiled.preset, 48000.0);
        std::vector<float> samples;
        for (int block = 0; block < 40; ++block)
        {
            StereoBlock output;
            const MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 127, 2};
            processor.processBlock (output, &note, block == 0 ? 1 : 0);
            const auto& channel = right ? output.right : output.left;
            samples.insert (samples.end(), channel.begin(), channel.end());
        }
        return samples;
    };
    // At Position 1, Scan Rate 1 moves the first start past the range, so Equator2 plays no
    // first grain. The scan then wraps to the start of the sample.
    const auto wrapped = play ("1", "1", "0");
    CHECK(std::all_of (wrapped.begin(), wrapped.begin() + 2999, [] (float v) { return v == 0.0F; }));
    CHECK(wrapped[3000 + 48] > 0.0F);
    for (const bool right : {false, true})
    {
        const auto end = play ("1", "0.5", "0", right);
        const auto randomEnd = play ("1", "0.5", "0.1", right);
        REQUIRE(end[1] > 0.0F);
        CHECK(randomEnd == end);
        // The two ends of the ramp remove the window and output gains from each measurement.
        const auto zero = play ("0", "0.5", "0", right);
        const auto middle = play ("0.5", "0.5", "0.1", right);
        const auto forward = play ("0", "0.5", "0.1", right);
        const auto mixed = play ("0", "0.5", "0.1", right, "0.5");
        const auto reverse = play ("0", "0.5", "0.1", right, "0");
        const auto spread = play ("0", "0.5", "0.1", right, "1", "1");
        const auto range = end[48] - zero[48];
        REQUIRE(range > 0.0F);
        CHECK((forward[48] - zero[48]) / range
              == doctest::Approx (right ? 0.07935105 : 0.07312212).epsilon (0.00001));
        CHECK(middle[48] == doctest::Approx (0.5 * (forward[48] + end[48])));
        // At frame 48 the reverse reader has moved 48 frames from the 300-frame lead.
        CHECK((reverse[48] - forward[48]) * 95699.0 / range == doctest::Approx (204.0).epsilon (0.0001));
        const auto speed = 1.0 + (spread[48] - forward[48]) * 95699.0 / (48.0 * range);
        CHECK(speed == doctest::Approx (right ? 1.046219 : 1.808130).epsilon (0.0005));
        for (std::size_t pair = 0; pair < 6; ++pair)
        {
            const auto frame = 1 + 2999 * pair + 48;
            const bool backward = pair == (right ? 5U : 4U);
            REQUIRE(forward[frame] != reverse[frame]);
            CHECK(mixed[frame] == (backward ? reverse[frame] : forward[frame]));
        }
        const auto nearEnd = play ("0.99", "0.5", "0", right);
        REQUIRE(nearEnd[48] > 0.0F);
        for (const auto* scan : {"0", "0.03125", "0.375"})
        {
            CAPTURE(scan);
            CAPTURE(right);
            const auto backward = play ("0", scan, "0", right);
            CHECK(backward[1] > 0.0F);
            CHECK(backward[48] > nearEnd[48]);
        }
        const auto negativeFixed = play ("0.25", "0", "0", right);
        const auto negativeRandom = play ("0.25", "0", "0.1", right);
        const auto positiveFixed = play ("0.25", "1", "0", right);
        const auto positiveRandom = play ("0.25", "1", "0.1", right);
        CHECK(negativeRandom[48] > 0.0F);
        CHECK(negativeRandom[48] < negativeFixed[48]);
        CHECK(positiveRandom[48] > positiveFixed[48]);
    }
    // At the center Scan Rate, the random offset stays forward.
    const auto fixed = play ("0.5", "0.5", "0");
    const auto random = play ("0.5", "0.5", "0.4");
    double widest = 0.0;
    for (std::size_t grain = 0; grain < 6; ++grain)
    {
        const auto frame = 1 + 2999 * grain + 48;
        REQUIRE(fixed[frame] > 0.0F);
        if (random[frame] == 0.0F)
            continue;
        const auto ratio = static_cast<double> (random[frame]) / fixed[frame];
        CHECK(ratio > 0.999);
        widest = std::max (widest, ratio);
    }
    CHECK(widest > 1.2);
}
TEST_CASE("Granular interpolates long samples at single precision without rounding each phase advance")
{
    GeneratedAssets assets;
    assets.audio.sampleRate = 44100;
    // Position 0.5 leaves 2^19 frames on each side of a 300-frame grain.
    constexpr std::size_t frames = (1U << 20) + 301;
    assets.audio.channels[0].resize (frames);
    assets.audio.channels[1].assign (frames, 1.0F);
    for (std::size_t i = 0; i < frames; ++i)
        assets.audio.channels[0][i] = static_cast<float> (i % 2);
    const auto document = graphDocument (0x04U, "1", "1", "0", {
        {"Source 3 Granular Rate", "0.1515151560306549"}, {"Source 3 Granular Grain Size", "0"},
        {"Source 3 Granular Position", "0.5"}, {"Source 3 Granular Scan Rate", "0.5"},
        {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Stereo Width", "1"},
        {"Source 3 Granular Start Position Random Depth", "0"}, {"Source 3 Granular Pitch Random Depth", "0"}});
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    const MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 127, 2};
    StereoBlock output;
    processor.processBlock (output, &note, 1);
    // The first shared offset rounds to 1/16 frame. After 48 steps of 0.91875,
    // the left channel reads 3/16 of the way from frame 524332 to 524333.
    REQUIRE(output.right[48] > 0.0F);
    CHECK(output.left[48] / output.right[48] == doctest::Approx (0.1875));
}
TEST_CASE("Granular launches on the Equator2 frame grid with a 1 ms minimum window side")
{
    GeneratedAssets assets;
    for (auto& channel : assets.audio.channels)
        std::fill (channel.begin(), channel.end(), 1.0F);

    // Returns the start and length of each sounding run of frames.
    const auto grains = [&] (const char* tilt)
    {
        const auto document = graphDocument (0x04U, "1", "1", "0", {
            {"Source 3 Granular Rate", "0.1515151560306549"}, {"Source 3 Granular Grain Size", "0"},
            {"Source 3 Granular Grain Tilt", tilt}, {"Source 3 Granular Grain Shape", "0"},
            {"Source 3 Granular Grain Direction", "1"}, {"Source 3 Granular Position", "0.5"},
            {"Source 3 Granular Start Position Random Depth", "0"},
            {"Source 3 Granular Pitch Random Depth", "0"}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        PresetProcessor processor (*compiled.preset, 48000.0);
        std::vector<float> left;
        for (int block = 0; block < 14; ++block)
        {
            StereoBlock output;
            const MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 127, 2};
            processor.processBlock (output, &note, block == 0 ? 1 : 0);
            left.insert (left.end(), output.left.begin(), output.left.end());
        }
        const auto& output = left;
        std::vector<std::pair<std::size_t, std::size_t>> runs;
        for (std::size_t i = 0; i < output.size(); ++i)
            if (output[i] != 0.0F && (i == 0 || output[i - 1] == 0.0F))
            {
                auto end = i;
                while (end < output.size() && output[end] != 0.0F)
                    ++end;
                runs.push_back ({i, end - i});
            }
        return std::make_pair (runs, left);
    };
    const auto [early, earlyLevels] = grains ("0");
    REQUIRE(early.size() >= 3);
    // Equator2 launches a 16 Hz grain every 2999 frames at 48 kHz, and the first grain sounds at frame 1.
    CHECK(early[0].first == 1);
    CHECK(early[1].first - early[0].first == 2999);
    CHECK(early[2].first - early[1].first == 2999);
    // Tilt 0 still rises over 48 frames.
    CHECK(earlyLevels[1] < 0.5F * earlyLevels[48]);
    const auto [late, lateLevels] = grains ("1");
    REQUIRE(late.size() >= 2);
    // Tilt 1 adds a 48-frame fall after the grain size.
    CHECK(late[0].second == early[0].second + 48);
}
TEST_CASE("Granular plays a pair of grains with their own random pitch on each launch")
{
    // A 1 kHz sine at the region root, so each grain plays at 1 kHz times its random pitch.
    DecodedAudio audio;
    audio.sampleRate = 48000.0;
    audio.channels = {std::vector<float> (96000)};
    for (std::size_t i = 0; i < audio.channels[0].size(); ++i)
        audio.channels[0][i] = static_cast<float> (std::sin (2.0 * 3.14159265358979323846 * 1000.0 * i / 48000.0));
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 20.0F;
    config.grainSizeSeconds = 0.04F;
    config.grainShape = 0.0F;
    config.grainPosition = 0.25F;
    config.grainWidth = 1.0F;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    // Returns the pitch of each grain in semitones from 1 kHz. Stereo Width 1 puts the first
    // grain of each pair only in the left channel and the second grain only in the right channel.
    const auto grainPitches = [] (const std::vector<float>& channel)
    {
        std::vector<double> pitches;
        std::size_t index = 0;
        while (index < channel.size())
        {
            while (index < channel.size() && channel[index] == 0.0F)
                ++index;
            const auto begin = index;
            while (index < channel.size() && channel[index] != 0.0F)
                ++index;
            double first = -1.0, last = -1.0;
            int crossings = 0;
            for (auto i = begin + 1; i < index; ++i)
                if ((channel[i - 1] < 0.0F) != (channel[i] < 0.0F))
                {
                    const auto at = static_cast<double> (i - 1)
                        + channel[i - 1] / (channel[i - 1] - channel[i]);
                    first = first < 0.0 ? at : first;
                    last = at;
                    ++crossings;
                }
            if (index - begin > 1500 && crossings > 10)
                pitches.push_back (12.0 * std::log2 (
                    0.5 * (crossings - 1) / (last - first) * 48000.0 / 1000.0));
        }
        return pitches;
    };
    const auto spread = [&] (float depth)
    {
        config.grainRandomDepth = depth;
        const auto output = render (config, on, 96000);
        const auto left = grainPitches (output.left);
        const auto right = grainPitches (output.right);
        REQUIRE(left.size() > 30);
        REQUIRE(left.size() == right.size());
        double widest = 0.0;
        bool differ = false;
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            widest = std::max ({widest, std::abs (left[i]), std::abs (right[i])});
            differ = differ || std::abs (left[i] - right[i]) > 1.0;
        }
        CHECK(differ == (depth > 0.0F));
        return widest;
    };
    CHECK(spread (0.0F) < 0.01);
    // Equator2 2.0.11 renders reach 3.83, 6.97 and 11.93 semitones at depth 0.25, 0.5 and 1.
    const auto quarter = spread (0.25F);
    CHECK(quarter <= 12.0 * std::log2 (1.25) + 0.05);
    CHECK(quarter > 3.3);
    const auto half = spread (0.5F);
    CHECK(half <= 12.0 * std::log2 (1.5) + 0.05);
    CHECK(half > 6.3);
    const auto full = spread (1.0F);
    CHECK(full <= 12.05);
    CHECK(full > 10.5);
}
TEST_CASE("Granular divides by the overlap only above two grains")
{
    auto audio = rampSample (48000.0);
    audio.channels = {std::vector<float> (96000, 1.0F)};
    SampleRegion region {&audio};
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 50.0F;
    config.level = 1.0F;
    const std::vector<MidiEvent> on {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    // Mean level over ten launch intervals after the grains reach their steady overlap.
    const auto level = [&] (float intervals)
    {
        config.grainSizeSeconds = intervals / config.grainRateHz;
        const auto output = render (config, on, 24000).left;
        double sum = 0.0;
        for (std::size_t i = 14400; i < 24000; ++i)
            sum += output[i];
        return sum / 9600.0;
    };
    const auto one = level (1.0F);
    REQUIRE(one > 0.0);
    CHECK(level (2.0F) == doctest::Approx (2.0 * one).epsilon (0.01));
    CHECK(level (4.0F) == doctest::Approx (2.0 * one).epsilon (0.01));
    CHECK(level (8.0F) == doctest::Approx (2.0 * one).epsilon (0.01));
}
TEST_CASE("mute and solo exclude sources from asset resolution and the mix")
{
    GeneratedAssets assets;
    assets.available = false;
    const auto noiseOnly = compileRuntimePreset (*graphDocument (0x02U), assets);
    REQUIRE(noiseOnly.preset);
    const auto expected = renderGraph (*noiseOnly.preset);
    REQUIRE(hasAudio (expected.left));

    SUBCASE("a muted wavetable needs no asset")
    {
        const auto muted = graphEdit (*graphDocument (0x03U), "Source 1 Mute", "1");
        const auto compiled = compileRuntimePreset (*muted, assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->sources[0].muted);
        CHECK(assets.requests == 0);
        const auto rendered = renderGraph (*compiled.preset);
        CHECK(rendered.left == expected.left);
        CHECK(rendered.right == expected.right);
    }

    SUBCASE("solo suppresses earlier and later sources")
    {
        const auto solo = graphEdit (*graphDocument(), "Source 2 Solo", "1");
        const auto compiled = compileRuntimePreset (*solo, assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->sources[1].solo);
        CHECK(assets.requests == 0);
        const auto rendered = renderGraph (*compiled.preset);
        CHECK(rendered.left == expected.left);
        CHECK(rendered.right == expected.right);

        const auto secondSolo = graphEdit (*solo, "Source 3 Solo", "1");
        const auto blocked = compileRuntimePreset (*secondSolo, assets);
        REQUIRE_FALSE(blocked.preset);
        REQUIRE(blocked.diagnostics.size() == 1);
        CHECK(blocked.diagnostics.front().source == 3);
        CHECK(blocked.diagnostics.front().assetId == granularId);
    }

    SUBCASE("muted or disabled solo sources do not suppress the active source")
    {
        const auto muted = graphEdit (*graphDocument (0x03U), "Source 1 Mute", "1");
        const auto solo = graphEdit (*muted, "Source 1 Solo", "1");
        const auto disabledSolo = graphEdit (*solo, "Source 3 Solo", "1");
        const auto compiled = compileRuntimePreset (*disabledSolo, assets);
        REQUIRE(compiled.preset);
        CHECK(assets.requests == 0);
        CHECK(renderGraph (*compiled.preset).left == expected.left);
    }
}

TEST_CASE("pitch keytracking changes pitch but not sample region selection")
{
    const auto lowNote = std::vector<MidiEvent> {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    const auto highNote = std::vector<MidiEvent> {{MidiEvent::Type::NoteOn, 0, 72, 127}};
    const GeneratedAssets assets;
    const auto compiled = compileRuntimePreset (*graphDocument (0x01U), assets);
    REQUIRE(compiled.preset);
    auto config = compiled.preset->sources[0].config;
    REQUIRE_FALSE(config.pitchKeytracking);
    const auto fixed = render (config, lowNote, 512).left;
    REQUIRE(rms (fixed) > 0.001);
    CHECK(render (config, highNote, 512).left == fixed);
    config.pitchKeytracking = true;
    CHECK(render (config, lowNote, 512).left == fixed);
    CHECK(render (config, highNote, 512).left != fixed);

    const auto audio = rampSample (1000.0);
    const SampleRegion region {&audio, 60, 60, 72};
    const std::vector<MidiEvent> outside {{MidiEvent::Type::NoteOn, 0, 59, 127}};
    for (const auto type : {SourceType::Sampler, SourceType::Granular})
    {
        CAPTURE(static_cast<int> (type));
        config = {};
        config.source = type;
        config.sampleRegions = &region;
        config.sampleRegionCount = 1;
        config.grainSizeSeconds = 0.01F;
        config.pitchKeytracking = false;
        const auto fixedSample = render (config, lowNote, 16, 1000.0).left;
        REQUIRE(rms (fixedSample) > 0.001);
        CHECK(render (config, highNote, 16, 1000.0).left == fixedSample);
        CHECK(rms (render (config, outside, 16, 1000.0).left) == 0.0);
        config.pitchKeytracking = true;
        CHECK(render (config, lowNote, 16, 1000.0).left == fixedSample);
        CHECK(render (config, highNote, 16, 1000.0).left != fixedSample);
    }
}

TEST_CASE("Sampler with pitch keytracking off plays each layer at middle C")
{
    const auto audio = rampSample (1000.0);
    const SampleRegion regions[] {{&audio, 72, 60, 72}, {&audio, 48, 60, 72}};
    SourceProcessorConfig config;
    config.source = SourceType::Sampler;
    config.sampleRegions = regions;
    config.sampleRegionCount = 2;
    const auto middleC = render (config, {{MidiEvent::Type::NoteOn, 0, 60, 127}}, 16, 1000.0).left;
    REQUIRE(rms (middleC) > 0.001);
    config.pitchKeytracking = false;
    CHECK(render (config, {{MidiEvent::Type::NoteOn, 0, 72, 127}}, 16, 1000.0).left == middleC);
}

TEST_CASE("wavetable symmetry reshapes a cycle")
{
    DecodedWavetable table;
    table.cycleLength = 64;
    table.samples.resize (table.cycleLength);
    for (std::size_t index = 0; index < table.cycleLength; ++index)
        table.samples[index] = static_cast<float> (index) / table.cycleLength;
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.pan = -1.0F;
    config.level = 1.0F;
    const std::vector<MidiEvent> note {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    const auto neutral = render (config, note, 2, 880.0);
    REQUIRE(neutral.left[1] != 0.0F);
    const std::array<std::pair<float, double>, 4> measured {{
        {-1.0F, 0.875},
        {-0.5F, 0.73076923},
        {0.5F, 0.26923077},
        {1.0F, 0.125}}};
    for (const auto& [symmetry, address] : measured)
    {
        CAPTURE(symmetry);
        config.wavetableSymmetry = symmetry;
        const auto shifted = render (config, note, 2, 880.0);
        CHECK(static_cast<double> (shifted.left[1]) / neutral.left[1]
            == doctest::Approx (0.998691932 * address / 0.5).epsilon (0.0001));
    }
}

TEST_CASE("fixed and moving wavetable symmetry use the same phase law")
{
    const auto table = twoCycleTable();
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.level = 1.0F;
    const std::vector<MidiEvent> note {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    solstice::synth::RuntimeModulationRoute route;
    route.source = RuntimeModulationSource::Macro1;
    route.destination = RuntimeModulationDestination::WavetableSymmetry;
    for (const auto symmetry : {-0.755F, 0.303F})
    {
        config.wavetableSymmetry = symmetry;
        config.noteModulationRoutes = nullptr;
        config.noteModulationRouteCount = 0;
        const auto cached = render (config, note, 4096);
        config.noteModulationRoutes = &route;
        config.noteModulationRouteCount = 1;
        const auto direct = render (config, note, 4096);
        double maximum = 0.0;
        for (std::size_t frame = 0; frame < cached.left.size(); ++frame)
            maximum = std::max (maximum, static_cast<double> (
                std::abs (cached.left[frame] - direct.left[frame])));
        CHECK(maximum < 0.00001);
    }
}

TEST_CASE("wavetable unison detunes and spreads its oscillators deterministically")
{
    const auto table = twoCycleTable();
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &table;
    config.wavetableDetune = 0.0F;
    const std::vector<MidiEvent> note {{MidiEvent::Type::NoteOn, 0, 69, 127}};
    const auto single = render (config, note, 1024);
    config.wavetableUnison = 2;
    const auto pair = render (config, note, 1024);
    CHECK(rms (pair.left) == doctest::Approx (2.0 * rms (single.left)));
    config.wavetableUnison = 5;
    const auto centered = render (config, note, 1024);
    CHECK(centered.left != single.left);
    CHECK(centered.left == centered.right);

    config.wavetableDetune = 1.0F;
    const auto detuned = render (config, note, 1024);
    CHECK(detuned.left[0] == centered.left[0]);
    CHECK(detuned.left != centered.left);
    CHECK(detuned.left == detuned.right);

    config.wavetableStereoSpread = 1.0F;
    const auto spread = render (config, note, 1024);
    CHECK(spread.left != spread.right);
    CHECK(render (config, note, 1024).left == spread.left);
}

struct SineWavetableAssets final : AssetResolver
{
    SineWavetableAssets()
    {
        table.cycleLength = 2048;
        table.samples.resize (table.cycleLength);
        for (std::size_t i = 0; i < table.cycleLength; ++i)
            table.samples[i] = static_cast<float> (
                std::sin (6.283185307179586 * static_cast<double> (i) / table.cycleLength));
    }
    const DecodedWavetable* resolveWavetable (std::string_view) const override { return &table; }
    ResolvedSample resolveSample (std::string_view) const override { return {}; }
    DecodedWavetable table;
};

TEST_CASE("full unison spread keeps the root on the left and raises the second oscillator")
{
    const SineWavetableAssets assets;
    SourceProcessorConfig config;
    config.source = SourceType::WavetableAsset;
    config.wavetable = &assets.table;
    config.wavetableUnison = 2;
    config.wavetableDetune = 1.0F;
    config.wavetableStereoSpread = 1.0F;
    constexpr auto period = 128;
    const auto audio = render (config, {{MidiEvent::Type::NoteOn, 0, 69, 127}},
                               21 * period, 440.0 * period);
    // At 5% detune the right channel gains a quarter cycle in five root cycles.
    CHECK(std::abs (audio.left[5 * period]) < 0.01 * rms (audio.left));
    CHECK(audio.right[5 * period] > rms (audio.right));
    CHECK(std::abs (audio.right[20 * period]) < 0.01 * rms (audio.right));
}

std::shared_ptr<const preset::PresetDocument> sineWavetables (
    std::shared_ptr<const preset::PresetDocument> document, int lastSlot)
{
    for (int slot = 1; slot <= lastSlot; ++slot)
    {
        const auto plan = preset::planWavetableChoice (*document, slot, "graph-wt", "Generated");
        REQUIRE(plan.valid());
        const auto edited = preset::apply (*document, plan.plan);
        REQUIRE(edited.valid());
        document = edited.document;
    }
    return document;
}

std::vector<float> renderLeft (const RuntimePreset& runtime, std::size_t blocks)
{
    PresetProcessor processor (runtime, 48000.0);
    std::vector<float> left;
    for (std::size_t block = 0; block < blocks; ++block)
    {
        StereoBlock output;
        processor.processBlock (output, &graphNote, block == 0 ? 1 : 0);
        left.insert (left.end(), output.left.begin(), output.left.end());
    }
    return left;
}

TEST_CASE("live source traces keep the sine and saw separate and the powered-off source silent")
{
    const SineWavetableAssets assets;
    auto saw = assets.table;
    for (std::size_t i = 0; i < saw.cycleLength; ++i)
        saw.samples[i] = 2.0F * static_cast<float> (i) / static_cast<float> (saw.cycleLength) - 1.0F;
    const auto document = sineWavetables (graphDocument (0x03U, "1", "0", "1", {
        {"Source 1 Coarse", "0"}, {"Source 1 Fine", "0"}, {"Source 1 Wavetable Unison", "0"},
        {"Source 1 Wavetable Pulse Width", "0.5"}, {"Source 1 Wavetable Symmetry", "0"},
        {"Source 2 Type", "0"}, {"Source 2 Wavetable Unison", "0"}, {"Source 3 Type", "0"}}), 3);
    auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
    compiled.preset->sources[1].config.wavetable = &saw;
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock output;
    for (std::size_t block = 0; block < 16; ++block)
        processor.processBlock (output, &graphNote, block == 0 ? 1 : 0);
    solstice::synth::LiveSourceSnapshot traces;
    REQUIRE(processor.liveSources (traces));
    const auto largestStep = [&] (std::size_t source)
    {
        const auto& samples = traces.samples[source];
        float step = 0;
        for (std::size_t i = 1; i < samples.size(); ++i)
            step = std::max (step, std::abs (samples[i] - samples[i - 1]));
        return step / traces.peaks[source];
    };
    REQUIRE(traces.peaks[0] > 0.01F);
    REQUIRE(traces.peaks[1] > 0.01F);
    // At middle C, the sine changes smoothly. The saw resets once per cycle.
    CHECK(largestStep (0) < 0.1F);
    CHECK(largestStep (1) > 0.5F);
    CHECK(traces.peaks[2] == 0.0F);
}

TEST_CASE("source pitch uses the Equator2 exponential approximation")
{
    const SineWavetableAssets assets;
    const auto frequency = [&] (const char* coarse)
    {
        const auto document = sineWavetables (graphDocument (0x01U, "1", "0", "0", {
            {"Source 1 Coarse", coarse}, {"Source 1 Fine", "0"},
            {"Source 1 Wavetable Position", "0"}, {"Source 1 Wavetable Pulse Width", "0.5"},
            {"Source 1 Wavetable Symmetry", "0"}, {"Source 1 Wavetable Unison", "0"},
            {"Source 1 Wavetable Detune", "0"}, {"Source 1 Wavetable Stereo Spread", "0"}}), 1);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        const auto left = renderLeft (*compiled.preset, 48000 / StereoBlock::frames);
        std::vector<double> times;
        for (std::size_t i = 4096; i < left.size(); ++i)
            if (left[i - 1] < 0.0F && left[i] >= 0.0F)
                times.push_back (static_cast<double> (i - 1) + left[i - 1] / (left[i - 1] - left[i]));
        REQUIRE(times.size() > 100);
        return static_cast<double> (times.size() - 1) / (times.back() - times.front());
    };
    // ((128 + x) / (128 - x))^64 with x = 4 ln 2 puts four octaves 434 ppm above a ratio of 16.
    // The float phase accumulator adds a few ppm, so the test uses the largest Coarse offset.
    const auto ratio = frequency ("1") / frequency ("0");
    CHECK((ratio / 16.0 - 1.0) * 1.0e6 == doctest::Approx (433.85).epsilon (0.02));
}

TEST_CASE("FM input follows the linear ramp of a routed minimum attack")
{
    const SineWavetableAssets assets;
    const auto render = [&] (bool routed, const char* fmAmount)
    {
        auto document = sineWavetables (graphDocument (0x03U, "1", "0", "0", {
            {"Source 1 Coarse", "-1"}, {"Source 1 Fine", "0"}, {"Source 1 Pan", "0"},
            {"Source 1 Wavetable Position", "0"}, {"Source 1 Wavetable Pulse Width", "0.5"},
            {"Source 1 Wavetable Symmetry", "0"}, {"Source 1 Wavetable Unison", "0"},
            {"Source 1 Wavetable Detune", "0"}, {"Source 1 Wavetable Stereo Spread", "0"},
            {"Source 2 Type", "0"}, {"Source 2 Coarse", "0"}, {"Source 2 Pan", "0"},
            {"Source 2 Wavetable Unison", "0"}, {"Source 2 Wavetable Stereo Spread", "0"},
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 FM Modulator 1", "2"}, {"Source 1 FM Source Amount 1", fmAmount},
            {"Amp Envelope Attack", "0"}, {"Amp Envelope Decay", "0"},
            {"Amp Envelope Sustain", "1"},
            {"Output to Dry Mixer Gain", routed ? "0" : "1"}}), 2);
        if (routed)
        {
            auto bytes = *document->bytes();
            bytes.insert (bytes.find ("</MODMATRIX>"),
                connection ("Strike 1:0", "Amp Envelope:4", "0.5")
                    + connection ("Amp Envelope:0", "Output Mixer Gain:2"));
            auto parsed = preset::parse (std::move (bytes));
            REQUIRE(parsed.valid());
            document = parsed.document;
        }
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        const auto attack = compiled.preset->sources[0].config.attackSeconds;
        REQUIRE(attack > 0.0F);
        REQUIRE(attack < 0.00225F);
        return renderLeft (*compiled.preset, 1);
    };
    // A slow carrier and a small FM amount keep the change from FM linear in the FM input.
    const auto plainRouted = render (true, "0");
    const auto fmRouted = render (true, "0.002");
    const auto plainFree = render (false, "0");
    const auto fmFree = render (false, "0.002");
    const auto start = graphNote.sampleOffset;
    const auto end = start + 160;
    float largestChange = 0.0F;
    for (std::size_t i = start; i < end; ++i)
        largestChange = std::max (largestChange, std::abs (fmFree[i] - plainFree[i]));
    REQUIRE(largestChange > 0.0F);
    std::size_t checked = 0, ramped = 0;
    for (std::size_t i = start + 8; i < end; ++i)
    {
        // The routed output gain is the square of a linear ramp.
        const auto gain = plainRouted[i] / plainFree[i];
        const auto freeChange = fmFree[i] - plainFree[i];
        if (std::abs (freeChange) < 0.25F * largestChange || gain < 1.0e-3F)
            continue;
        const auto ramp = (fmRouted[i] - plainRouted[i]) / (gain * freeChange);
        INFO("frame " << i - start);
        CHECK(ramp == doctest::Approx (std::sqrt (gain)).epsilon (0.03));
        ++checked;
        ramped += gain < 0.9F ? 1U : 0U;
    }
    CHECK(checked > 80);
    CHECK(ramped > 40);
}

TEST_CASE("FM moves a mono carrier by 16 cycles per unit of modulator input")
{
    struct SineAssets final : AssetResolver
    {
        SineAssets()
        {
            table.cycleLength = 2048;
            table.samples.resize (table.cycleLength);
            for (std::size_t i = 0; i < table.cycleLength; ++i)
                table.samples[i] = static_cast<float> (
                    std::sin (6.283185307179586 * static_cast<double> (i) / table.cycleLength));
        }
        const DecodedWavetable* resolveWavetable (std::string_view) const override { return &table; }
        ResolvedSample resolveSample (std::string_view) const override { return {}; }
        DecodedWavetable table;
    } assets;
    // A center-panned single sine modulator at full level gives a pre-pan peak of
    // 0.5 * sqrt(2) * 0.7014678. This FM amount puts the carrier at the first zero of J0.
    constexpr auto firstBesselZero = 2.404825557695773;
    constexpr auto modulatorPeak = 0.5 * 1.4142135623730951 * 0.7014678;
    const auto amount = firstBesselZero / (6.283185307179586 * 16.0 * modulatorPeak);
    const auto render = [&] (double fmAmount, const char* modulatorLevel)
    {
        auto document = graphDocument (0x03U, "1", "0", "0", {
            {"Source 1 Pan", "0"}, {"Source 1 Wavetable Position", "0"},
            {"Source 1 Wavetable Pulse Width", "0.5"}, {"Source 1 Wavetable Symmetry", "0"},
            {"Source 1 Wavetable Unison", "0"}, {"Source 1 Wavetable Detune", "0"},
            {"Source 1 Wavetable Stereo Spread", "0"},
            {"Source 2 Type", "0"}, {"Source 2 Level", modulatorLevel},
            {"Source 2 Coarse", "0.75"}, {"Source 2 Pan", "0"},
            {"Source 2 Wavetable Unison", "0"}, {"Source 2 Wavetable Stereo Spread", "0"},
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 FM Modulator 1", "2"}});
        const auto plan = preset::planWavetableChoice (*document, 2, "graph-wt", "Generated");
        REQUIRE(plan.valid());
        const auto edited = preset::apply (*document, plan.plan);
        REQUIRE(edited.valid());
        document = graphEdit (*edited.document, "Source 1 FM Source Amount 1",
                              std::to_string (fmAmount));
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        PresetProcessor processor (*compiled.preset, 48000.0);
        std::vector<float> left;
        for (int block = 0; block < 16; ++block)
        {
            StereoBlock output;
            processor.processBlock (output, &graphNote, block == 0 ? 1 : 0);
            left.insert (left.end(), output.left.begin(), output.left.end());
        }
        return std::vector<float> (left.begin() + 2048, left.end());
    };
    const auto magnitude = [] (const std::vector<float>& audio, double cycles)
    {
        std::complex<double> sum;
        for (std::size_t i = 0; i < audio.size(); ++i)
        {
            const auto window = 0.5 - 0.5 * std::cos (6.283185307179586 * i / audio.size());
            sum += window * audio[i] * std::polar (1.0, -6.283185307179586 * cycles * i);
        }
        return std::abs (sum);
    };
    const auto plain = render (0.0, "1");
    const auto silentFm = render (amount, "0");
    const auto fm = render (amount, "1");
    double carrier = 0.0, peak = 0.0;
    for (double cycles = 0.002; cycles < 0.02; cycles += 0.00001)
        if (const auto value = magnitude (silentFm, cycles); value > peak)
            peak = value, carrier = cycles;
    REQUIRE(peak > 0.0);
    // FM renders the carrier stack in mono, without the stereo-stack pan gain.
    CHECK(rms (silentFm) / rms (plain) == doctest::Approx (1.0 / (1.4142135623730951 * 0.7014678)).epsilon (0.0005));
    CHECK(magnitude (fm, carrier) / peak < 0.01);
}

TEST_CASE("FM and Ring Mod use an enabled source without a direct send")
{
    const GeneratedAssets assets;
    const auto renderPreset = [&] (
        const std::initializer_list<std::pair<const char*, const char*>> edits)
    {
        const auto document = graphDocument (
            0x03U, "1", "0", "0", edits);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        return renderGraph (*compiled.preset);
    };
    const auto fmControl = renderPreset ({
        {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 FM Modulator 1", "2"},
        {"Source 1 FM Source Amount 1", "0"}});
    const auto fm = renderPreset ({
        {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 FM Modulator 1", "2"},
        {"Source 1 FM Source Amount 1", "1"}});
    CHECK(hasAudio (fm.left));
    CHECK(fm.left != fmControl.left);
    const auto ringControl = renderPreset ({
        {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 Ring Mod Source", "1"},
        {"Source 1 Ring Mod Amount", "0"} ,
        {"Ring Mod to Dry Mixer Gain", "1"}});
    const auto ring = renderPreset ({
        {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 Ring Mod Source", "1"},
        {"Source 1 Ring Mod Amount", "1"},
        {"Ring Mod to Dry Mixer Gain", "1"}});
    CHECK(hasAudio (ring.left));
    CHECK(ring.left != ringControl.left);

    const auto ringRouteDocument = graphDocument (
        0x03U, "1", "0", "0", {
            {"Source 2 to Filter 2 Mixer Gain", "0"},
            {"Source 1 Ring Mod Source", "1"},
            {"Source 1 Ring Mod Amount", "0"},
            {"Ring Mod to Dry Mixer Gain", "1"}});
    auto ringRouteBytes = *ringRouteDocument->bytes();
    const auto matrixEnd = ringRouteBytes.find ("</MODMATRIX>");
    REQUIRE(matrixEnd != std::string::npos);
    ringRouteBytes.insert (
        matrixEnd, connection ("Strike 1:0", "Source 1:12"));
    const auto parsedRingRoute = preset::parse (std::move (ringRouteBytes));
    REQUIRE(parsedRingRoute.valid());
    const auto ringRouted = compileRuntimePreset (
        *parsedRingRoute.document, assets);
    REQUIRE_MESSAGE(ringRouted.preset,
                    ringRouted.errorMessage (*parsedRingRoute.document));
    CHECK(renderGraph (*ringRouted.preset).left != ringControl.left);

    const auto ringSelfControl = renderPreset ({
        {"Source 1 Ring Mod Source", "0"},
        {"Source 1 Ring Mod Amount", "0"},
        {"Ring Mod to Dry Mixer Gain", "1"}});
    const auto ringSelf = renderPreset ({
        {"Source 1 Ring Mod Source", "0"},
        {"Source 1 Ring Mod Amount", "1"},
        {"Ring Mod to Dry Mixer Gain", "1"}});
    CHECK(ringSelf.left == ringSelfControl.left);
    CHECK(ringSelf.right == ringSelfControl.right);
}

TEST_CASE("each grain varies its start inside the selected sample region")
{
    auto audio = rampSample (1000.0);
    for (std::size_t i = 0; i < audio.channels[0].size(); ++i)
        if (i < 8 || i >= 24)
            audio.channels[0][i] = audio.channels[1][i] = -10.0F;
    SampleRegion region {&audio};
    region.startFrame = 8;
    region.endFrame = 24;
    SourceProcessorConfig config;
    config.source = SourceType::Granular;
    config.sampleRegions = &region;
    config.sampleRegionCount = 1;
    config.grainRateHz = 125.0F;
    config.grainSizeSeconds = 0.005F;
    config.grainPosition = 0.5F;
    const std::vector<MidiEvent> note {{MidiEvent::Type::NoteOn, 0, 60, 127}};
    for (const auto direction : {GrainDirection::Forward, GrainDirection::Reverse})
    {
        config.grainDirection = direction;
        config.grainStartRandomDepth = 0.0F;
        const auto fixed = render (config, note, 64, 1000.0);
        REQUIRE(fixed.left[1] > 0.0F);
        CHECK(fixed.left[1] == fixed.left[9]);

        config.grainStartRandomDepth = 1.0F;
        const auto randomized = render (config, note, 64, 1000.0);
        CHECK(randomized.left[1] != randomized.left[9]);
        CHECK(randomized.left != fixed.left);
        CHECK(std::all_of (randomized.left.begin(), randomized.left.end(),
            [] (float value) { return value >= 0.0F; }));
        CHECK(render (config, note, 64, 1000.0).left == randomized.left);
    }
}

TEST_CASE("a direct send bypasses a filter and its output sends")
{
    const GeneratedAssets assets;
    const auto filtered = compileRuntimePreset (*graphDocument (0x02U), assets);
    const auto attenuated = compileRuntimePreset (*graphDocument (0x02U, "1", "0.5"), assets);
    const auto bypass = compileRuntimePreset (*graphDocument (0x02U, "1", "0", "1"), assets);
    const auto both = compileRuntimePreset (*graphDocument (0x02U, "1", "1", "1"), assets);
    REQUIRE(filtered.preset);
    REQUIRE(attenuated.preset);
    REQUIRE(bypass.preset);
    REQUIRE(both.preset);

    const auto original = renderGraph (*filtered.preset);
    const auto quieter = renderGraph (*attenuated.preset);
    const auto direct = renderGraph (*bypass.preset);
    const auto added = renderGraph (*both.preset);
    REQUIRE(hasAudio (original.left));
    CHECK(direct.left == original.left);
    CHECK(direct.right == original.right);
    for (std::size_t sample = 0; sample < StereoBlock::frames; ++sample)
    {
        CHECK(added.left[sample] == 2.0F * original.left[sample]);
        CHECK(std::abs (quieter.left[sample] - 0.33387048F * original.left[sample]) < 0.00001F);
    }
}

TEST_CASE("half source sends produce half output on each destination")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "1", "1", "0", {
        {"Source 2 to Filter 2 Mixer Gain", "0"}, {"Effect Routing Type", "1"}
    });
    for (const auto* destination : {"Filter 1", "Filter 2", "FX 1", "FX 2", "Dry"})
    {
        CAPTURE(destination);
        const auto send = std::string ("Source 2 to ") + destination + " Mixer Gain";
        const auto full = compileRuntimePreset (*graphEdit (*document, send, "1"), assets);
        const auto half = compileRuntimePreset (*graphEdit (*document, send, "0.5"), assets);
        REQUIRE(full.preset);
        REQUIRE(half.preset);
        const auto atFull = renderGraph (*full.preset);
        const auto atHalf = renderGraph (*half.preset);
        REQUIRE(hasAudio (atFull.left));
        for (std::size_t i = 0; i < StereoBlock::frames; ++i)
        {
            CHECK(atHalf.left[i] == 0.5F * atFull.left[i]);
            CHECK(atHalf.right[i] == 0.5F * atFull.right[i]);
        }
    }
}

// The delay-only Comb marks one lane for these routing tests.
void useDelayComb (solstice::synth::FilterConfig& filter)
{
    filter.additiveComb = false;
    filter.combDelaySeconds = 0.005;
}

TEST_CASE("the source filter processes both direct and shared filter sends")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "0", "0", "1", {
        {"Amp Envelope Attack", "0"}, {"Amp Envelope Sustain", "1"},
        {"Source 2 Filter Enabled", "1"}, {"Source 2 Filter Type", "6"},
        {"Source 2 Filter Comb Delay", "0.5"}, {"Source 2 Filter Comb Mix", "1"}
    });
    auto dry = compileRuntimePreset (*document, assets);
    const auto bypass = compileRuntimePreset (*graphEdit (*document, "Source 2 Filter Enabled", "0"), assets);
    REQUIRE(dry.preset);
    REQUIRE(bypass.preset);
    useDelayComb (dry.preset->sources[1].config.filter);

    const auto direct = renderGraph (*dry.preset);
    const auto unfiltered = renderGraph (*bypass.preset);
    REQUIRE(hasAudio (unfiltered.left));
    CHECK(direct.left[graphNote.sampleOffset] == 0.0F);
    const auto sustained = graphNote.sampleOffset + 16;
    REQUIRE(unfiltered.left[sustained] != 0.0F);
    CHECK(direct.left[sustained + 240] == doctest::Approx (std::sqrt (2.0) * unfiltered.left[sustained]));

    auto shared = *dry.preset;
    shared.sources[1].sends.back() = 0.0F;
    shared.filterSends[1][2] = 1.0F;
    CHECK(renderGraph (shared).left == direct.left);
}

TEST_CASE("both compiled filter lanes process their sends without changing the direct path")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "0", "1", "1", {
        {"Source 2 to Filter 1 Mixer Gain", "1"},
        {"Input 1 to FX 1 Mixer Gain", "0.5"},
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "14"},
        {"Filter 1 Drive", "0.75"}, {"Filter 1 Waveshaper Bias", "0.25"},
        {"Filter 1 Waveshaper Level", "0.5"}, {"Filter 1 Tone Enabled", "1"},
        {"Filter 1 Tone Post Mode Enabled", "1"}, {"Filter 1 Tone HPF", "0.25"},
        {"Filter 1 Tone LPF", "0.75"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6"},
        {"Filter 2 Comb Delay", "0.5"}, {"Filter 2 Comb Mix", "1"},
        {"Filter 2 Comb Feedback", "-0.5"}, {"Filter 2 Cutoff", "0.5"},
        {"Filter 2 Resonance", "0.75"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& config = *compiled.preset;
    const auto& wavefolder = config.filters[0];
    CHECK(wavefolder.enabled);
    CHECK(wavefolder.type == FilterType::Wavefolder);
    CHECK(wavefolder.drive == 0.75);
    CHECK(wavefolder.waveshaperBias == 0.25);
    CHECK(wavefolder.waveshaperLevel == doctest::Approx (0.33387048));
    CHECK(wavefolder.toneEnabled);
    CHECK(wavefolder.tonePost);
    CHECK(wavefolder.toneHighpassHz == doctest::Approx (62.2332977));
    CHECK(wavefolder.toneLowpassHz == doctest::Approx (2410.28526));
    const auto& comb = config.filters[1];
    CHECK(comb.type == FilterType::Comb);
    CHECK(comb.combMix == 1.0);
    CHECK(comb.combFeedback == -0.5);
    CHECK(comb.cutoffHz == doctest::Approx (547.7225575));
    CHECK(comb.resonance == 0.75);

    auto delayConfig = config;
    useDelayComb (delayConfig.filters[1]);
    auto branch = delayConfig;
    branch.filterSends = {};
    const auto direct = renderGraph (branch);
    REQUIRE(hasAudio (direct.left));
    branch.sources[1].sends.back() = 0.0F;
    branch.filterSends[0][0] = 1.0F;
    const auto shaped = renderGraph (branch);
    REQUIRE(hasAudio (shaped.left));
    CHECK(shaped.left != direct.left);
    branch.filterSends[0][0] = 0.0F;
    branch.filterSends[1][1] = 1.0F;
    const auto delayed = renderGraph (branch);
    CHECK(delayed.left[graphNote.sampleOffset] == 0.0F);
    CHECK(delayed.left[graphNote.sampleOffset + 240]
          == doctest::Approx (std::sqrt (2.0) * direct.left[graphNote.sampleOffset]));

    const auto mixed = renderGraph (delayConfig);
    constexpr float sendGain = 0.33387048F;
    for (std::size_t i = 0; i < StereoBlock::frames; ++i)
    {
        CHECK(std::abs (mixed.left[i] - (direct.left[i] + sendGain * shaped.left[i] + delayed.left[i])) < 0.00001F);
        CHECK(std::abs (mixed.right[i] - (direct.right[i] + sendGain * shaped.right[i] + delayed.right[i])) < 0.00001F);
    }
}

TEST_CASE("the output VCA scales a shared waveshaper without changing its drive")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "0", "0", "0", {
        {"Source 2 to Filter 1 Mixer Gain", "1"},
        {"Input 1 to Dry Mixer Gain", "1"}, {"Filter 1 Enabled", "1"},
        {"Filter 1 Type", "13"}, {"Filter 1 Drive", "0.5"},
        {"Output to Dry Mixer Gain", "1"}
    });
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    auto half = *compiled.preset;
    half.outputGains[2] = 0.5F;
    const auto full = renderGraph (*compiled.preset);
    const auto quieter = renderGraph (half);
    REQUIRE(hasAudio (full.left));
    for (std::size_t i = 0; i < StereoBlock::frames; ++i)
        CHECK(quieter.left[i] == doctest::Approx (full.left[i] * 0.33387048F));
}

TEST_CASE("a new shared comb voice starts without delay history")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "0", "1", "0", {
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6"},
        {"Filter 2 Comb Delay", "0.5"}, {"Filter 2 Comb Mix", "1"},
        {"Amp Envelope Attack", "0"}, {"Amp Envelope Sustain", "1"}
    });
    auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    useDelayComb (compiled.preset->filters[1]);
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock first;
    processor.processBlock (first, &graphNote, 1);
    REQUIRE(hasAudio (first.left));

    auto note = graphNote;
    note.sampleOffset = 0;
    StereoBlock second;
    processor.processBlock (second, &note, 1, 128);
    CHECK_FALSE(hasAudio (second.left));
}

TEST_CASE("source and shared filter cutoff follow the voice note")
{
    const GeneratedAssets assets;
    auto note = graphNote;
    note.note = 72;
    for (const bool source : {false, true})
    {
        const auto doc = graphDocument (0x02U, "0", source ? "0" : "1", source ? "1" : "0", {
            {"Source 2 to Filter 2 Mixer Gain", source ? "0" : "1"},
            {"Filter 2 Enabled", source ? "0" : "1"},
            {"Source 2 Filter Enabled", source ? "1" : "0"}
        });
        const auto field = source ? "Source 2 Filter Keytracking" : "Filter 2 Keytracking";
        auto base = compileRuntimePreset (*graphEdit (*doc, field, "0"), assets);
        const auto positive = compileRuntimePreset (*graphEdit (*doc, field, "1"), assets);
        const auto negative = compileRuntimePreset (*graphEdit (*doc, field, "-1"), assets);
        REQUIRE(base.preset);
        REQUIRE(positive.preset);
        REQUIRE(negative.preset);
        CHECK(renderGraph (*positive.preset).left == renderGraph (*base.preset).left);
        const auto middle = renderGraph (*base.preset, &note, 1);
        REQUIRE(hasAudio (middle.left));
        auto& filter = source ? base.preset->sources[1].config.filter : base.preset->filters[1];
        filter.cutoffHz *= 2.0;
        const auto higher = renderGraph (*base.preset, &note, 1);
        CHECK(higher.left != middle.left);
        CHECK(renderGraph (*positive.preset, &note, 1).left == higher.left);
        filter.cutoffHz *= 0.25;
        const auto lower = renderGraph (*base.preset, &note, 1);
        CHECK(lower.left != middle.left);
        CHECK(renderGraph (*negative.preset, &note, 1).left == lower.left);
    }
}

TEST_CASE("an unknown stored filter type leaves its output sends intact")
{
    const GeneratedAssets assets;
    const auto bypass = compileRuntimePreset (*graphDocument (0x02U), assets);
    const auto unknown = compileRuntimePreset (*graphDocument (0x02U, "1", "1", "0", {
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6.5"}
    }), assets);
    REQUIRE(bypass.preset);
    REQUIRE(unknown.preset);
    const auto expected = renderGraph (*bypass.preset);
    const auto actual = renderGraph (*unknown.preset);
    REQUIRE(hasAudio (expected.left));
    CHECK(actual.left == expected.left);
    CHECK(actual.right == expected.right);
}

TEST_CASE("serial filters cascade on the first filter mixer path")
{
    const GeneratedAssets assets;
    const auto document = graphDocument (0x02U, "1", "1", "0", {
        {"Filter Routing Type", "0"}, {"Source 2 to Filter 1 Mixer Gain", "1"},
        {"Amp Envelope Attack", "0"}, {"Amp Envelope Sustain", "1"},
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "6"}, {"Filter 1 Comb Mix", "1"},
        {"Filter 1 Comb Delay", "0.1"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6"}, {"Filter 2 Comb Mix", "1"}
    });
    auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    useDelayComb (compiled.preset->filters[1]);
    const auto block = renderGraph (*compiled.preset);
    REQUIRE(hasAudio (block.left));
    auto secondOnly = *compiled.preset;
    secondOnly.filters[0].enabled = false;
    const auto dry = renderGraph (secondOnly);
    // Filter 2 delays both the dry signal and the echo from Filter 1.
    CHECK(std::all_of (block.left.begin(), block.left.begin() + 240,
                       [] (float value) { return value == 0.0F; }));
    CHECK(std::equal (block.left.begin(), block.left.begin() + 345, dry.left.begin()));
    CHECK(block.left != dry.left);
    auto gain = *compiled.preset;
    gain.filterSends[1] = {};
    gain.sources[1].sends[1] = 0.0F;
    CHECK(renderGraph (gain).left == block.left);
    gain.sources[1].sends[0] = 0.0F;
    gain.sources[1].sends[1] = 1.0F;
    CHECK_FALSE(hasAudio (renderGraph (gain).left));
}

TEST_CASE("summed and mixed filters route audio to the correct mixer input")
{
    const GeneratedAssets assets;
    const auto summed = compileRuntimePreset (*graphDocument (0x02U, "0", "0", "0", {
        {"Filter Routing Type", "2"}, {"Source 2 to Filter 2 Mixer Gain", "1"},
        {"Input 1 to Dry Mixer Gain", "1"}, {"Input 2 to Dry Mixer Gain", "0"}
    }), assets);
    REQUIRE(summed.preset);
    REQUIRE(hasAudio (renderGraph (*summed.preset).left));
    auto gain = *summed.preset;
    gain.filterSends[1] = gain.filterSends[0];
    gain.filterSends[0] = {};
    CHECK_FALSE(hasAudio (renderGraph (gain).left));

    const auto mixed = compileRuntimePreset (*graphDocument (0x02U, "0", "0", "0", {
        {"Filter Routing Type", "3"}, {"Source 2 to Filter 1 Mixer Gain", "1"},
        {"Input 1 to Dry Mixer Gain", "0"}, {"Input 2 to Dry Mixer Gain", "1"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6"}, {"Filter 2 Comb Mix", "1"}
    }), assets);
    REQUIRE(mixed.preset);
    auto mixedDelay = *mixed.preset;
    useDelayComb (mixedDelay.filters[1]);
    const auto delayed = renderGraph (mixedDelay);
    REQUIRE(hasAudio (delayed.left));
    CHECK(std::all_of (delayed.left.begin(), delayed.left.begin() + 240,
                       [] (float value) { return value == 0.0F; }));
}

TEST_CASE("the compiler rejects invalid filter routing")
{
    const GeneratedAssets assets;
    const auto compiled = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
        {"Filter Routing Type", "1.5"}
    }), assets);
    CHECK_FALSE(compiled.preset);
    REQUIRE(compiled.diagnostics.size() == 1);
    CHECK(compiled.diagnostics.front().error == RuntimePresetError::UnsupportedFilterRouting);
    CHECK(compiled.diagnostics.front().source == 0);
}

TEST_CASE("the compiler accepts the four native note modulation source families")
{
    const GeneratedAssets assets;
    const auto base = graphDocument();
    const std::array<std::pair<const char*, const char*>, 4> routes {{
        {"Keytracking 1:0", "Source 1:4"},
        {"Note On Randomise 4:0", "Source 1:2"},
        {"Multi-mod 1:0", "Filter 1 Mixer Gain:1"},
        {"Note On Flip Flop 1:0", "Source 1:3"},
    }};
    for (const auto& route : routes)
    {
        const auto document = withRoute (*base, route.first, route.second);
        const auto compiled = compileRuntimePreset (*document, assets);
        CAPTURE(route.first);
        CAPTURE(compiled.errorMessage (*document));
        REQUIRE(compiled.preset);
        REQUIRE(compiled.preset->modulationRouteCount == 1);
    }

    const auto self = withRoute (
        *base, "Multi-mod 1:0", "Multi-mod 1:0", "0.0");
    const auto compiled = compileRuntimePreset (*self, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.preset->modulationRouteCount == 1);

    const auto free = graphEdit (
        *base, "Multi-mod 1 Trigger Enabled", "0");
    const auto perNoteRate = withRoute (
        *free, "Strike 1:0", "Multi-mod 1:0", "0.5");
    const auto blocked = compileRuntimePreset (*perNoteRate, assets);
    REQUIRE_FALSE(blocked.preset);
    CHECK(blocked.diagnostics.front().error
          == RuntimePresetError::UnsupportedRoute);
}

TEST_CASE("Slide Strike and Press reach both Multi-mod destinations through Expression")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"Source 1 Wavetable Position", "0.5"},
        {"Multi-mod 1 Mode", "2"}, {"Multi-mod 1 Trigger Enabled", "1"},
        {"Multi-mod 1 BPM Sync Enabled", "0"},
        {"Multi-mod 2 Mode", "2"}, {"Multi-mod 2 Trigger Enabled", "1"},
        {"Multi-mod 2 BPM Sync Enabled", "0"}});
    const std::array<std::pair<const char*, solstice::synth::RuntimeModulationSource>, 3>
        sources {{
            {"Strike 1:0", solstice::synth::RuntimeModulationSource::Strike},
            {"Slide 1:0", solstice::synth::RuntimeModulationSource::Slide},
            {"Press 1:0", solstice::synth::RuntimeModulationSource::Press}}};
    for (std::size_t lane = 0; lane < 2; ++lane)
        for (std::size_t destination = 0; destination < 2; ++destination)
            for (const auto& source : sources)
            {
                CAPTURE(source.first);
                CAPTURE(lane);
                CAPTURE(destination);
                const auto document = withRoute (
                    *base, source.first,
                    "Multi-mod " + std::to_string (lane + 1) + ":"
                        + std::to_string (destination), "0.5");
                const auto compiled = compileRuntimePreset (*document, assets);
                REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
                REQUIRE(compiled.preset->modulationRouteCount == 1);
                CHECK(compiled.preset->modulationRoutes[0].source == source.second);
                CHECK(compiled.preset->modulationRoutes[0].target == lane);
                CHECK(compiled.preset->modulationRoutes[0].destination
                    == (destination == 0
                        ? solstice::synth::RuntimeModulationDestination::MultiModFrequency
                        : solstice::synth::RuntimeModulationDestination::MultiModLevel));
            }

    const auto render = [&] (
        const RuntimePreset& preset, const MidiEvent* events, std::size_t eventCount)
    {
        PresetProcessor processor (preset, 48000.0);
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (block, events, eventCount);
        countAllocations = false;
        CHECK(allocationCount == 0);
        return block;
    };
    const auto pointsFor = [] (std::string_view source)
    {
        const auto slide = source == "Slide 1:0";
        const auto firstX = slide ? "-1.0" : "0.0";
        const auto y = slide ? "1.0" : "0.0";
        return std::string {"      <NODE x=\""} + firstX + "\" y=\"" + y
            + "\" coef=\"0.0\"/>\r\n"
            + "      <NODE x=\"1.0\" y=\"" + y + "\" coef=\"0.0\"/>\r\n";
    };
    for (std::size_t lane = 0; lane < 2; ++lane)
        for (std::size_t destination = 0; destination < 2; ++destination)
            for (const auto& source : sources)
            {
                CAPTURE(source.first);
                CAPTURE(lane);
                CAPTURE(destination);
                const auto laneName = "Multi-mod " + std::to_string (lane + 1);
                auto document = graphDocument (0x01U, "1", "0", "0", {
                    {"Source 1 Pan", "0"}, {"Source 1 Wavetable Position", "0.5"},
                    {"Multi-mod 1 Mode", "2"},
                    {"Multi-mod 1 Trigger Enabled", "1"},
                    {"Multi-mod 1 BPM Sync Enabled", "0"},
                    {"Multi-mod 1 Frequency", destination == 0 ? "0" : "0.25"},
                    {"Multi-mod 1 Level", destination == 0 ? "1" : "0"},
                    {"Multi-mod 2 Mode", "2"},
                    {"Multi-mod 2 Trigger Enabled", "1"},
                    {"Multi-mod 2 BPM Sync Enabled", "0"},
                    {"Multi-mod 2 Frequency", destination == 0 ? "0" : "0.25"},
                    {"Multi-mod 2 Level", destination == 0 ? "1" : "0"}});
                document = withRoute (
                    *document, source.first,
                    laneName + ":" + std::to_string (destination));
                document = withRoute (
                    *document, laneName + ":0", "Source 1:3");
                const auto expression = source.second == RuntimeModulationSource::Strike
                    ? "STRIKE0"
                    : source.second == RuntimeModulationSource::Slide ? "SLIDE0" : "PRESS0";
                const auto mutePlan = preset::planModMatrixWeight (*document, 0, "0.0");
                REQUIRE(mutePlan.valid());
                const auto muted = preset::apply (*document, mutePlan.plan);
                REQUIRE(muted.valid());
                const auto control = compileRuntimePreset (*muted.document, assets);
                auto identity = compileRuntimePreset (*document, assets);
                auto shaped = compileRuntimePreset (
                    *withExpressionCurve (
                        *document, expression, pointsFor (source.first)), assets);
                REQUIRE(control.preset);
                REQUIRE_MESSAGE(identity.preset, identity.errorMessage (*document));
                REQUIRE(shaped.preset);

                const MidiEvent note {MidiEvent::Type::NoteOn, 0, 60, 127};
                MidiEvent expressionEvent {
                    source.second == RuntimeModulationSource::Press
                        ? MidiEvent::Type::ChannelPressure : MidiEvent::Type::ControlChange,
                    32, 0, 0, 1, 74, 127};
                const std::array<MidiEvent, 2> events {note, expressionEvent};
                const auto eventCount = source.second == RuntimeModulationSource::Strike
                    ? std::size_t {1} : events.size();
                const auto controlAudio = render (
                    *control.preset, events.data(), eventCount);
                const auto identityAudio = render (
                    *identity.preset, events.data(), eventCount);
                const auto shapedAudio = render (
                    *shaped.preset, events.data(), eventCount);
                REQUIRE(hasAudio (identityAudio.left));
                REQUIRE(hasAudio (shapedAudio.left));
                CHECK(identityAudio.left != controlAudio.left);
                if (source.second == RuntimeModulationSource::Slide)
                    CHECK(shapedAudio.left != controlAudio.left);
                else
                {
                    CHECK(shapedAudio.left == controlAudio.left);
                    CHECK(shapedAudio.right == controlAudio.right);
                }
            }
}

TEST_CASE("the validated macro pairs drive Source Level and Multi-mod Level")
{
    const GeneratedAssets assets;
    const auto performance = [] (std::size_t macro)
    {
        PerformanceSnapshot value;
        std::array<float*, 5> controls {
            &value.macro1, &value.macro2, &value.macro3, &value.x, &value.y};
        *controls[macro] = 1.0F;
        return value;
    };
    const auto base = graphDocument (0x3FU, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"Multi-mod 1 Level", "0"},
        {"Multi-mod 2 Level", "0"}, {"Multi-mod 1 Frequency", "0.25"},
        {"Multi-mod 2 Frequency", "0.25"}, {"Multi-mod 1 Mode", "2"},
        {"Multi-mod 2 Mode", "2"}, {"Multi-mod 1 Trigger Enabled", "1"},
        {"Multi-mod 2 Trigger Enabled", "1"}});
    for (std::size_t macro = 0; macro < 5; ++macro)
        for (std::size_t source = 0; source < 6; ++source)
        {
            CAPTURE(macro);
            CAPTURE(source);
            const auto document = withRoute (
                *base, "Macro:" + std::to_string (macro),
                "Source " + std::to_string (source + 1) + ":0");
            const auto compiled = compileRuntimePreset (*document, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            CHECK(compiled.preset->modulationRouteCount == 1);
        }
    const auto audioBase = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Level", "0"}, {"Multi-mod 1 Level", "0"},
        {"Multi-mod 2 Level", "0"}, {"Multi-mod 1 Frequency", "0.25"},
        {"Multi-mod 2 Frequency", "0.25"}, {"Multi-mod 1 Mode", "2"},
        {"Multi-mod 2 Mode", "2"}, {"Multi-mod 1 Trigger Enabled", "1"},
        {"Multi-mod 2 Trigger Enabled", "1"}});
    for (std::size_t macro = 0; macro < 5; ++macro)
    {
        const auto direct = withRoute (
            *audioBase, "Macro:" + std::to_string (macro), "Source 1:0");
        const auto compiled = compileRuntimePreset (*direct, assets);
        REQUIRE(compiled.preset);
        CHECK_FALSE(hasAudio (renderGraph (*compiled.preset).left));
        CHECK(hasAudio (renderGraph (*compiled.preset, performance (macro)).left));
        for (std::size_t lane = 0; lane < 2; ++lane)
        {
            const auto laneName = "Multi-mod " + std::to_string (lane + 1);
            auto throughLane = withRoute (
                *audioBase, "Macro:" + std::to_string (macro), laneName + ":1");
            throughLane = withRoute (*throughLane, laneName + ":0", "Source 1:0");
            const auto compiledLane = compileRuntimePreset (*throughLane, assets);
            REQUIRE(compiledLane.preset);
            CHECK_FALSE(hasAudio (renderGraph (*compiledLane.preset).left));
            CHECK(hasAudio (
                renderGraph (*compiledLane.preset, performance (macro)).left));
        }
    }
}

TEST_CASE("nonzero Multi-mod feedback routes remain blocked")
{
    const GeneratedAssets assets;
    const auto base = graphDocument();
    for (std::size_t source = 0; source < 2; ++source)
        for (std::size_t destination = 0; destination < 2; ++destination)
            for (std::size_t parameter = 0; parameter < 2; ++parameter)
            {
                const auto document = withRoute (
                    *base, "Multi-mod " + std::to_string (source + 1) + ":0",
                    "Multi-mod " + std::to_string (destination + 1) + ":"
                        + std::to_string (parameter), "0.5");
                const auto compiled = compileRuntimePreset (*document, assets);
                REQUIRE_FALSE(compiled.preset);
                CHECK(std::any_of (
                    compiled.diagnostics.begin(), compiled.diagnostics.end(),
                    [] (const RuntimePresetResult::Diagnostic& diagnostic)
                    {
                        return diagnostic.error == RuntimePresetError::UnsupportedRoute;
                    }));
            }
}

TEST_CASE("Keytracking mode edit combines curve 2 with the summed offset like Equator2")
{
    const GeneratedAssets assets;
    const auto setLane = [] (std::string bytes, int lane, const char* mode, const char* amount)
    {
        const auto tag = "<KEYTRACKING" + std::to_string (lane);
        const auto start = bytes.find (tag);
        REQUIRE(start != std::string::npos);
        const auto closeTag = "</KEYTRACKING" + std::to_string (lane) + ">";
        const auto open = bytes.find ('>', start);
        const auto end = bytes[open - 1] == '/'
            ? open + 1
            : bytes.find (closeTag, start) + closeTag.size();
        bytes.replace (start, end - start,
            tag + " mode=\"" + mode + "\"><NODE pitch=\"0\" amount=\"" + amount
                + "\"/><NODE pitch=\"1\" amount=\"" + amount + "\"/>" + closeTag);
        return bytes;
    };
    const auto base = graphEdit (*graphDocument (0x01U), "Source 1 Level", "0.2");
    const auto level = [&] (const std::string& bytes)
    {
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.valid());
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return rms (renderGraph (*compiled.preset).left);
    };
    const auto routed = [&] (int mode, bool add)
    {
        auto bytes = setLane (setLane (*base->bytes(), 1, "0", "0.1"), 2, mode == 0 ? "1" : "0", "0.5");
        auto document = preset::parse (std::move (bytes)).document;
        document = withRoute (*document, "Keytracking 2:0", "Source 1:0");
        if (add)
            document = withRoute (*document, "Keytracking 1:0", "Source 1:0");
        const auto plan = preset::planKeytrackingMode (*document, 2, mode);
        REQUIRE(plan.valid());
        const auto edited = preset::apply (*document, plan.plan);
        REQUIRE(edited.valid());
        return level (*edited.document->bytes());
    };
    const auto fixed = [&] (const char* value)
    {
        return level (*graphEdit (*base, "Source 1 Level", value)->bytes());
    };
    CHECK(routed (0, true) == doctest::Approx (fixed ("0.8")).epsilon (1e-5));
    // Scale alone gives the product. Scale with an addition multiplies the sum.
    CHECK(routed (1, false) == doctest::Approx (fixed ("0.7")).epsilon (1e-5));
    CHECK(routed (1, true) == doctest::Approx (fixed ("0.25")).epsilon (1e-5));
    // Limit MAX keeps the smaller offset. Alone, it gives its own value.
    CHECK(routed (2, false) == doctest::Approx (fixed ("0.7")).epsilon (1e-5));
    CHECK(routed (2, true) == doctest::Approx (fixed ("0.3")).epsilon (1e-5));
    // Limit MIN keeps the larger offset.
    CHECK(routed (3, true) == doctest::Approx (fixed ("0.7")).epsilon (1e-5));
}

TEST_CASE("Equator 1 oscillators round stored Coarse to the nearest semitone")
{
    const Equator1Assets assets;
    const auto render = [&] (const char* coarse)
    {
        const auto parsed = preset::parse (std::string (
            "<EQUATOR_PRESET version=\"1.9.0\" uuid=\"00000000000000000000000000000049\" tags=\"fixture\">"
            "<MODMATRIX><CONNECTION source=\"Amp Envelope:0\" dest=\"Oscillator Level:0\" weight=\"1\" mapping=\"0\"/></MODMATRIX>"
            "<PARAM id=\"OSC 1Enabled\" value=\"1\"/>"
            "<PARAM id=\"OSC 1Level\" value=\"0.8\"/>"
            "<PARAM id=\"OSC 1Waveform\" value=\"7\"/>"
            "<PARAM id=\"OSC 1Dry\" value=\"1\"/>"
            "<PARAM id=\"OSC 1Coarse\" value=\"") + coarse + "\"/>"
            "<PARAM id=\"PresetLevel\" value=\"0.8\"/>"
            "</EQUATOR_PRESET>");
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return renderLeft (*compiled.preset, 16);
    };
    const auto octaveDown = render ("-0.25");
    CHECK(render ("-0.2559") == octaveDown);
    CHECK(render ("-0.2411") == octaveDown);
    CHECK(render ("-0.239") != octaveDown);
}

TEST_CASE("Equator 1 oscillator Keytracking limits and scales envelope level routes")
{
    const auto document = [] (const char* mode, const char* weight,
                              const std::string& envelope = "Amp Envelope", const char* level = "0.8")
    {
        return std::string (
            "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"00000000000000000000000000000049\" tags=\"fixture\">\n"
            "  <MODMATRIX>\n")
            + (mode == nullptr ? "" :
               "    <CONNECTION source=\"Keytracking 1:0\" dest=\"Oscillator Level:0\" weight=\"1\" mapping=\"0\"/>\n")
            + "    <CONNECTION source=\"" + envelope + ":0\" dest=\"Oscillator Level:0\" weight=\""
            + weight + "\" mapping=\"0\"/>\n"
            "  </MODMATRIX>\n"
            "  <KEYTRACKING mode=\"" + (mode == nullptr ? "2" : mode) + "\">\n"
            "    <NODE pitch=\"0\" amount=\"0.5\"/>\n"
            "    <NODE pitch=\"1\" amount=\"0.5\"/>\n"
            "  </KEYTRACKING>\n"
            "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
            "  <PARAM id=\"OSC 1Level\" value=\"" + level + "\"/>\n"
            "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
            "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
            "  <PARAM id=\"" + envelope + "Decay\" value=\"0\"/>\n"
            "  <PARAM id=\"" + envelope + "Sustain\" value=\"0.9\"/>\n"
            "  <PARAM id=\"" + envelope + "Level\" value=\"1\"/>\n"
            "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
            "</EQUATOR_PRESET>\n";
    };
    Equator1Assets assets;
    const auto render = [&assets] (const std::string& bytes)
    {
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        return rms (renderGraph (*compiled.preset).left);
    };
    const auto quiet = render (document (nullptr, "0.25"));
    const auto loud = render (document (nullptr, "1"));
    CHECK(render (document ("2", "0.25")) == doctest::Approx (quiet));
    const auto capped = render (document ("2", "1"));
    CHECK(capped > quiet);
    CHECK(capped < loud);
    CHECK(render (document ("1", "1")) == doctest::Approx (render (document (nullptr, "0.4"))));
    for (const std::string envelope : { "Envelope 2", "Envelope 4" })
    {
        CAPTURE(envelope);
        const auto expected = render (document ("1", "0.64", envelope, "1"));
        REQUIRE(expected > 0.0);
        CHECK(render (document ("1", "1", envelope)) == doctest::Approx (expected));
    }
}

TEST_CASE("Equator 1 Sampler Level scales routes before Keytracking")
{
    const GeneratedAssets assets;
    const auto level = [&assets] (const std::string& mode, const std::string& ampWeight)
    {
        const auto keytracking = [&mode] (std::string block)
        {
            return "<" + block + " mode=\"" + mode + "\">"
                "<NODE pitch=\"0\" amount=\"0.5\"/><NODE pitch=\"1\" amount=\"0.5\"/></" + block + ">";
        };
        const auto keyRoute = [] (std::string lane)
        {
            return "<CONNECTION source=\"Keytracking " + lane + ":0\" dest=\"Sampler Level:0\" weight=\"1\" mapping=\"0\"/>";
        };
        const auto bytes = std::string {
            "<EQUATOR_PRESET version=\"1.9.4\" uuid=\"00000000000000000000000000000053\" tags=\"fixture\">"
            "<MODMATRIX><CONNECTION source=\"Amp Envelope:0\" dest=\"Sampler Level:0\" weight=\""}
            + ampWeight + "\" mapping=\"0\"/>"
            + (mode.empty() ? "" : keyRoute ("1") + keyRoute ("2"))
            + "</MODMATRIX>"
              "<PARAM id=\"Sampler 1Enabled\" value=\"1\"/><PARAM id=\"Sampler 1Level\" value=\"0.5\"/>"
              "<PARAM id=\"Sampler 1Dry\" value=\"1\"/><PARAM id=\"Amp EnvelopeAttack\" value=\"0\"/>"
              "<PARAM id=\"Amp EnvelopeDecay\" value=\"0\"/><PARAM id=\"Amp EnvelopeSustain\" value=\"1\"/>"
              "<PARAM id=\"Amp EnvelopeLevel\" value=\"0.2\"/><PARAM id=\"PresetLevel\" value=\"0.8\"/>"
              "<SAMPLER><Module_0><Instrument Name=\"Fixture\" UUID=\"" + mappedId + "\"/></Module_0></SAMPLER>"
            + (mode.empty() ? "" : keytracking ("KEYTRACKING") + keytracking ("KEYTRACKING2"))
            + "</EQUATOR_PRESET>";
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        const auto samples = renderGraph (*compiled.preset).left;
        return rms (std::vector<float> (samples.end() - 128, samples.end()));
    };
    const auto plain = level ("", "1");
    const auto scaled = level ("", "0.0625");
    REQUIRE(plain > scaled);
    REQUIRE(scaled > 0.0);
    CHECK(level ("1", "1") == doctest::Approx (scaled).epsilon (0.001));
    CHECK(level ("2", "1") == doctest::Approx (plain).epsilon (0.001));
}

TEST_CASE("Equator2 sampler region selection follows stored semitone tuning with or without pitch keytracking")
{
    const GeneratedAssets assets;
    const auto samples = [&] (int note, const char* coarse, const char* octave, const char* transpose,
                              const char* tracking = "1")
    {
        const auto document = graphDocument (0x10U, "0", "0", "0", {
            {"Source 5 Coarse", coarse}, {"Source 5 Pitch Keytracking Enabled", tracking},
            {"Octave Shift", octave}, {"Transpose", transpose}});
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        auto event = graphNote;
        event.note = note;
        return renderGraph (*compiled.preset, &event, 1).left;
    };
    const auto middleC = samples (60, "0", "0", "0");
    REQUIRE(hasAudio (middleC));
    CHECK(samples (72, "-0.25", "0", "0") == middleC);
    CHECK(samples (58, "0.25", "-1", "2") == middleC);
    CHECK_FALSE(hasAudio (samples (60, "-0.25", "0", "0")));
    CHECK_FALSE(hasAudio (samples (60, "-0.25", "0", "0", "0")));
    const auto fixed = samples (72, "-0.25", "0", "0", "0");
    REQUIRE(hasAudio (fixed));
    CHECK(fixed != middleC);
}

TEST_CASE("Equator 1 semitone tuning selects the sampler region and playback pitch")
{
    const GeneratedAssets assets;
    const auto samples = [&] (const char* octave, const char* transpose, const char* coarse, int note)
    {
        const auto bytes = std::string {
            "<EQUATOR_PRESET version=\"1.9.4\" uuid=\"00000000000000000000000000000054\" tags=\"fixture\">"
            "<MODMATRIX><CONNECTION source=\"Amp Envelope:0\" dest=\"Sampler Level:0\" weight=\"1\" mapping=\"0\"/></MODMATRIX>"
            "<PARAM id=\"Sampler 1Enabled\" value=\"1\"/><PARAM id=\"Sampler 1Level\" value=\"0.5\"/>"
            "<PARAM id=\"Sampler 1Dry\" value=\"1\"/><PARAM id=\"Amp EnvelopeAttack\" value=\"0\"/>"
            "<PARAM id=\"Octave Shift\" value=\""}
            + octave + "\"/><PARAM id=\"Transpose\" value=\"" + transpose + "\"/>"
            "<PARAM id=\"Sampler 1Coarse\" value=\"" + coarse + "\"/>"
            "<SAMPLER><Module_0><Instrument Name=\"Fixture\" UUID=\"" + mappedId + "\"/></Module_0></SAMPLER>"
            "</EQUATOR_PRESET>";
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        auto event = graphNote;
        event.note = note;
        return renderGraph (*compiled.preset, &event, 1).left;
    };
    const auto middleC = samples ("0", "0", "0", 60);
    REQUIRE(hasAudio (middleC));
    CHECK(samples ("-1", "-2", "0", 74) == middleC);
    CHECK(samples ("0", "0", "-0.25", 72) == middleC);
    CHECK(samples ("0", "0", "-0.248", 72) == middleC);
    CHECK(samples ("0", "0", "0.257", 48) == middleC);
    CHECK_FALSE(hasAudio (samples ("-1", "-2", "0", 60)));
}

TEST_CASE("Keytracking uses the full MIDI range for direct and envelope routes")
{
    const GeneratedAssets assets;
    auto bytes = *graphDocument (0x01U, "1", "0", "0", {
        {"Filter 1 Enabled", "1"}, {"Filter 1 Cutoff", "0.1"},
        {"Envelope 2 Level", "1"}, {"Envelope 2 Attack", "0"},
        {"Envelope 2 Decay", "0.02"}, {"Envelope 2 Sustain", "0"}
    })->bytes();
    const auto start = bytes.find ("<KEYTRACKING1 ");
    const auto end = bytes.find ("</KEYTRACKING1>", start);
    REQUIRE(end != std::string::npos);
    bytes.replace (start, end - start,
        "<KEYTRACKING1 mode=\"0\"><NODE pitch=\"0\" amount=\"0\"/>"
        "<NODE pitch=\"0.568\" amount=\"0\"/><NODE pitch=\"1\" amount=\"1\"/>");
    SUBCASE("Pan")
    {
        bytes.insert (bytes.find ("</MODMATRIX>"), connection ("Keytracking 1:0", "Source 1:3"));
    }
    SUBCASE("Envelope 2 Decay")
    {
        bytes.insert (bytes.find ("</MODMATRIX>"),
            connection ("Keytracking 1:0", "Envelope 2:1", "0.2")
            + connection ("Envelope 2:0", "Filter 1:0", "0.8"));
    }
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    const auto play = [&] (int note)
    {
        auto event = graphNote;
        event.note = note;
        return routeTimeline (*compiled.preset, 4096, {event}).left;
    };
    CHECK(play (68) == play (72));
    CHECK(play (72) != play (73));
    CHECK(play (120) != play (127));
}

TEST_CASE("Keytracking keeps the note result per voice")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U);
    const auto document = withRoute (
        *base, "Keytracking 1:0", "Source 1:4", "-0.5");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);

    auto low = graphNote;
    auto high = graphNote;
    low.note = 60;
    high.note = 120;
    CHECK(renderGraph (*compiled.preset, &low, 1).left
          != renderGraph (*compiled.preset, &high, 1).left);

    const auto muted = withRoute (
        *base, "Keytracking 1:0", "Source 1:4", "0.0");
    const auto control = compileRuntimePreset (*muted, assets);
    REQUIRE(control.preset);
    CHECK(renderGraph (*control.preset, &low, 1).left
          == renderGraph (*control.preset, &high, 1).left);
}

TEST_CASE("Randomise and Flip Flop reset deterministically and survive block splits")
{
    const GeneratedAssets assets;
    const std::array<MidiEvent, 4> strikes {{
        {MidiEvent::Type::NoteOn, 0, 60, 127},
        {MidiEvent::Type::NoteOn, 128, 60, 127},
        {MidiEvent::Type::NoteOn, 256, 60, 127},
        {MidiEvent::Type::NoteOn, 384, 60, 127}}};
    const auto render = [&] (
        const solstice::synth::RuntimePreset& preset, bool split)
    {
        PresetProcessor processor (preset, 48000.0);
        std::vector<float> samples;
        if (! split)
        {
            StereoBlock block;
            processor.processBlock (block, strikes.data(), strikes.size());
            samples.assign (block.left.begin(), block.left.end());
        }
        else
        {
            for (std::size_t part = 0; part < 4; ++part)
            {
                MidiEvent event = strikes[part];
                event.sampleOffset = 0;
                StereoBlock block;
                processor.processBlock (
                    block, &event, 1, StereoBlock::frames / 4);
                samples.insert (
                    samples.end(), block.left.begin(),
                    block.left.begin() + StereoBlock::frames / 4);
            }
        }
        return samples;
    };
    const std::array<std::pair<const char*, const char*>, 2> routes {{
        {"Note On Randomise 1:0", "Source 1:3"},
        {"Note On Flip Flop 1:0", "Source 1:3"}}};
    for (const auto& route : routes)
    {
        const auto document = withRoute (
            *graphDocument (0x01U), route.first, route.second);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE(compiled.preset);
        const auto whole = render (*compiled.preset, false);
        CHECK(whole == render (*compiled.preset, false));
        CHECK(whole == render (*compiled.preset, true));
        REQUIRE(std::abs (whole[32]) + std::abs (whole[160]) > 0.0F);
        CHECK(whole[32] != whole[160]);
        PresetProcessor processor (*compiled.preset, 48000.0);
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (block, strikes.data(), strikes.size());
        countAllocations = false;
        CHECK(allocationCount == 0);
    }

    const auto flip = withRoute (
        *graphDocument (0x01U), "Note On Flip Flop 1:0", "Source 1:3");
    const auto compiled = compileRuntimePreset (*flip, assets);
    REQUIRE(compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    StereoBlock block;
    processor.processBlock (block, strikes.data(), 2);
    CHECK(std::abs (block.left[64]) > std::abs (block.right[64]));
    CHECK(std::abs (block.right[192]) > std::abs (block.left[192]));
    processor.reset();
    StereoBlock repeated;
    processor.processBlock (repeated, strikes.data(), 2);
    CHECK(block.left == repeated.left);
    CHECK(block.right == repeated.right);

    PresetProcessor held (*compiled.preset, 48000.0);
    const MidiEvent heldStrikes[] {
        {MidiEvent::Type::NoteOn, 0, 60, 127, 2},
        {MidiEvent::Type::NoteOn, 128, 72, 127, 3}};
    StereoBlock chord;
    held.processBlock (chord, heldStrikes, 2);
    CHECK(std::abs (chord.left[64]) > 0.001F);
    CHECK(std::abs (chord.right[64]) < 0.000001F);
    CHECK(std::abs (chord.left[192]) > 0.001F);
    CHECK(std::abs (chord.right[192]) > 0.001F);
}

TEST_CASE("Multi-mod playback follows only the stored nodes of the lane routed to Source Pan")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x01U, "1", "0", "0", {{"Source 1 Pan", "0"}});
    const auto render = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset);
    };
    const auto unmodulated = render (*base);
    REQUIRE(hasAudio (unmodulated.left));
    REQUIRE(hasAudio (unmodulated.right));
    for (std::size_t lane = 0; lane < 2; ++lane)
    {
        CAPTURE(lane);
        const auto routed = withRoute (
            *base, "Multi-mod " + std::to_string (lane + 1) + ":0", "Source 1:3");
        const auto triangle = render (*routed);
        CHECK(rms (triangle.left) < 0.95 * rms (unmodulated.left));
        CHECK(rms (triangle.right) > 1.05 * rms (unmodulated.right));

        // Change only the middle Y of one stored triangle in each copy.
        const auto& curves = routed->multiModCurves();
        REQUIRE(curves.size() == 2);
        const auto flatten = [&] (std::size_t index)
        {
            REQUIRE(curves[index].instance == index + 1);
            REQUIRE(curves[index].points.size() == 3);
            const auto move = preset::planMultiModPointMove (*routed, index + 1, 1, 0.5, 0.0);
            REQUIRE(move.valid());
            REQUIRE(move.plan.edits.size() == 1);
            const auto reopened = preset::apply (*routed, move.plan);
            REQUIRE(reopened.valid());
            return render (*reopened.document);
        };
        const auto flat = flatten (lane);
        CHECK(flat.left == unmodulated.left);
        CHECK(flat.right == unmodulated.right);
        const auto other = flatten (1 - lane);
        CHECK(other.left == triangle.left);
        CHECK(other.right == triangle.right);
    }
}

TEST_CASE("Multi-mod advances one shared lane and keeps phase on adoption")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x01U, "1", "0", "0", {
        {"Source 1 Wavetable Position", "0"},
        {"Multi-mod 1 Mode", "2"},
        {"Multi-mod 1 Trigger Enabled", "1"},
        {"Multi-mod 1 BPM Sync Enabled", "0"},
        {"Multi-mod 1 Frequency", "0.05"}});
    document = withRoute (
        *document, "Multi-mod 1:0", "Source 1:4");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    PresetProcessor original (*compiled.preset, 48000.0);
    StereoBlock start;
    allocationCount = 0;
    countAllocations = true;
    original.processBlock (start, &graphNote, 1);
    countAllocations = false;
    CHECK(allocationCount == 0);
    for (std::size_t block = 0; block < 31; ++block)
        original.processBlock (start);

    PresetProcessor transferred (*compiled.preset, 48000.0);
    transferred.adoptVoicesFrom (original);
    StereoBlock next, expected;
    original.processBlock (expected);
    transferred.processBlock (next);
    CHECK(next.left == expected.left);
    CHECK(next.right == expected.right);
    CHECK(rms (std::vector<float> (next.left.begin(), next.left.end())) > 0.001);
}

TEST_CASE("Multi-mod compiler accepts proven modes and rejects unproven state")
{
    const GeneratedAssets assets;
    for (const auto* mode : {"0", "1", "2"})
    {
        const auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Multi-mod 1 Mode", mode},
            {"Multi-mod 1 Trigger Enabled", "1"}});
        const auto document = withRoute (
            *base, "Multi-mod 1:0", "Filter 1:0");
        const auto compiled = compileRuntimePreset (*document, assets);
        CAPTURE(mode);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->noteSources->multiMods[0].mode
              == static_cast<solstice::synth::MultiModMode> (
                  std::stoi (mode)));
        const auto freeBase = graphDocument (0x01U, "1", "0", "0", {
            {"Multi-mod 1 Mode", mode},
            {"Multi-mod 1 Trigger Enabled", "0"}});
        const auto freeDocument = withRoute (
            *freeBase, "Multi-mod 1:0", "Filter 1:0");
        const auto free = compileRuntimePreset (*freeDocument, assets);
        REQUIRE_MESSAGE(free.preset, free.errorMessage (*freeDocument));
        CHECK(free.preset->noteSources->multiMods[0].trigger == (std::string (mode) == "0"));
    }
    for (const auto* mode : {"3", "4"})
    {
        const auto base = graphDocument (0x01U, "1", "0", "0", {
            {"Multi-mod 1 Mode", mode},
            {"Multi-mod 1 Trigger Enabled", "1"}});
        const auto document = withRoute (
            *base, "Multi-mod 1:0", "Filter 1:0");
        const auto blocked = compileRuntimePreset (*document, assets);
        REQUIRE_FALSE(blocked.preset);
        CHECK(blocked.diagnostics.front().error
              == RuntimePresetError::UnsupportedModulationRule);
    }
    const auto invalid = graphDocument (0x01U, "1", "0", "0", {
        {"Multi-mod 1 Loop Start Position", "0.75"},
        {"Multi-mod 1 Loop End Position", "0.5"}});
    const auto document = withRoute (
        *invalid, "Multi-mod 1:0", "Filter 1:0");
    CHECK_FALSE(compileRuntimePreset (*document, assets).preset);
}

TEST_CASE("the compiler creates typed metadata for active and bypassed effect slots")
{
    const GeneratedAssets assets;
    auto document = graphDocument();
    for (std::size_t slot = 1; slot <= 12; ++slot)
        document = graphEffect (*document, slot, preset::EffectType::UtilityGain);
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    REQUIRE(compiled.diagnostics.empty());
    for (std::size_t slot = 0; slot < compiled.preset->effects.slots.size(); ++slot)
    {
        CAPTURE(slot);
        CHECK(compiled.preset->effects.slots[slot].type == solstice::synth::EffectType::UtilityGain);
        CHECK(compiled.preset->effects.slots[slot].enabled);
        CHECK(compiled.preset->effects.slots[slot].utilityGain == doctest::Approx (1.0F));
        CHECK(compiled.preset->effects.slots[slot].utilityPanAngle
              == doctest::Approx (0.7853981634F));
        CHECK(compiled.preset->effects.slots[slot].utilitySide == doctest::Approx (1.0F));
    }

    const auto poweredOff = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 1 Type", "1"}, {"Effect 1 Enabled", "0"},
        {"Effect 2 Type", "0"}, {"Effect 2 Enabled", "1"}
    }), assets);
    REQUIRE(poweredOff.preset);
    CHECK(poweredOff.preset->effects.slots[0].type == solstice::synth::EffectType::Bitcrusher);
    CHECK_FALSE(poweredOff.preset->effects.slots[0].enabled);
    CHECK(poweredOff.preset->effects.slots[1].type == solstice::synth::EffectType::Empty);
    CHECK(poweredOff.preset->effects.slots[1].enabled);
}

TEST_CASE("the compiler keeps stored settings and defaults for every supported tone effect")
{
    const GeneratedAssets assets;
    auto document = graphDocument();
    document = graphEffect (*document, 1, preset::EffectType::Bitcrusher);
    document = graphEffect (*document, 2, preset::EffectType::SimpleDist);
    document = graphEffect (*document, 3, preset::EffectType::Eq);
    document = graphEffect (*document, 4, preset::EffectType::Filter);
    document = graphEffect (*document, 5, preset::EffectType::RoomReverb);
    document = graphEffect (*document, 6, preset::EffectType::BigReverb);
    const std::initializer_list<std::pair<const char*, const char*>> edits {
        {"Effect 1 Bitcrusher Drive", "0.11"}, {"Effect 1 Bitcrusher Crush", "0.22"},
        {"Effect 1 Bitcrusher Reduce", "0.33"}, {"Effect 1 Bitcrusher Tone", "0.44"},
        {"Effect 1 Bitcrusher Dry / Wet", "0.55"}, {"Effect 1 Bitcrusher Level", "0.66"},
        {"Effect 2 Simple Distortion Drive", "0.12"}, {"Effect 2 Simple Distortion Bass", "0.23"},
        {"Effect 2 Simple Distortion Tone", "0.34"}, {"Effect 2 Simple Distortion Fuzz", "0.45"},
        {"Effect 2 Simple Distortion Bite", "0.56"},
        {"Effect 2 Simple Distortion Dry / Wet", "0.67"},
        {"Effect 2 Simple Distortion Level", "0.78"},
        {"Effect 3 EQ Frequency 1", "0.13"}, {"Effect 3 EQ Gain 1", "-0.24"},
        {"Effect 3 EQ Q 1", "0.35"},
        {"Effect 3 EQ Frequency 5", "0.86"}, {"Effect 3 EQ Gain 5", "0.47"},
        {"Effect 3 EQ Q 5", "0.58"},
        {"Effect 4 Filter Type", "6"}, {"Effect 4 Filter Cutoff", "0.14"},
        {"Effect 4 Filter Resonance", "0.25"}, {"Effect 4 Filter Drive", "0.36"},
        {"Effect 4 Filter Comb Delay", "0.47"}, {"Effect 4 Filter Comb Mix", "-0.58"},
        {"Effect 4 Filter Comb Feedback", "0.69"}, {"Effect 4 Filter Waveshaper Bias", "0.7"},
        {"Effect 4 Filter Waveshaper Level", "0.81"}, {"Effect 4 Filter Tone Enabled", "1"},
        {"Effect 4 Filter Tone Post Mode Enabled", "1"}, {"Effect 4 Filter Tone HPF", "0.22"},
        {"Effect 4 Filter Tone LPF", "0.92"}, {"Effect 4 Filter Dry / Wet", "0.63"},
        {"Effect 5 Room Reverb Delay", "0.12"}, {"Effect 5 Room Reverb Size", "0.34"},
        {"Effect 5 Room Reverb Damping", "0.56"},
        {"Effect 5 Room Reverb Dry / Wet", "0.78"},
        {"Effect 6 Big Reverb Room Size", "0.13"},
        {"Effect 6 Big Reverb Decay", "0.24"},
        {"Effect 6 Big Reverb Density", "0.35"},
        {"Effect 6 Big Reverb Damping Gain", "0.46"},
        {"Effect 6 Big Reverb Damping Frequency", "0.57"},
        {"Effect 6 Big Reverb Pre Delay", "0.68"},
        {"Effect 6 Big Reverb Early Gain", "0.79"},
        {"Effect 6 Big Reverb Late Gain", "0.8"},
        {"Effect 6 Big Reverb Stereo Width", "0.91"},
        {"Effect 6 Big Reverb Dry / Wet", "0.92"}
    };
    for (const auto& edit : edits)
        document = graphEdit (*document, edit.first, edit.second);
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.diagnostics.empty());
    CHECK(compiled.preset->effects.slots[0].bitcrusher.drive == doctest::Approx (0.11F));
    CHECK(compiled.preset->effects.slots[0].bitcrusher.level == doctest::Approx (0.66F));
    CHECK(compiled.preset->effects.slots[1].simpleDistortion.bass == doctest::Approx (0.23F));
    CHECK(compiled.preset->effects.slots[1].simpleDistortion.level == doctest::Approx (0.78F));
    CHECK(compiled.preset->effects.slots[2].equalizer.bands[0].gain
          == doctest::Approx (-0.24F));
    CHECK(compiled.preset->effects.slots[2].equalizer.bands[0].type
          == solstice::synth::EqualizerBandType::Peak);
    CHECK(compiled.preset->effects.slots[2].equalizer.bands[4].frequency
          == doctest::Approx (0.86F));
    CHECK(compiled.preset->effects.slots[2].equalizer.bands[4].type
          == solstice::synth::EqualizerBandType::Peak);
    CHECK(compiled.preset->effects.slots[3].filter.filter.type
          == solstice::synth::FilterType::Comb);
    CHECK(compiled.preset->effects.slots[3].filter.filter.combMix
          == doctest::Approx (-0.58));
    CHECK(compiled.preset->effects.slots[3].filter.filter.tonePost);
    CHECK(compiled.preset->effects.slots[3].filter.dryWet == doctest::Approx (0.63F));
    CHECK(compiled.preset->effects.slots[4].roomReverb.delay == doctest::Approx (0.12F));
    CHECK(compiled.preset->effects.slots[4].roomReverb.size == doctest::Approx (0.34F));
    CHECK(compiled.preset->effects.slots[4].roomReverb.damping == doctest::Approx (0.56F));
    CHECK(compiled.preset->effects.slots[4].roomReverb.dryWet == doctest::Approx (0.78F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.roomSize == doctest::Approx (0.13F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.decay == doctest::Approx (0.24F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.density == doctest::Approx (0.35F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.dampingGain == doctest::Approx (0.46F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.dampingFrequency
          == doctest::Approx (0.57F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.preDelay == doctest::Approx (0.68F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.earlyGain == doctest::Approx (0.79F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.lateGain == doctest::Approx (0.8F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.stereoWidth == doctest::Approx (0.91F));
    CHECK(compiled.preset->effects.slots[5].bigReverb.dryWet == doctest::Approx (0.92F));

    const auto defaults = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 1 Type", "1"}, {"Effect 1 Enabled", "1"}
    }), assets);
    REQUIRE(defaults.preset);
    CHECK(defaults.preset->effects.slots[0].bitcrusher.drive == 0.0F);
    CHECK(defaults.preset->effects.slots[0].bitcrusher.tone == 1.0F);
    CHECK(defaults.preset->effects.slots[0].bitcrusher.level == 1.0F);

    const auto filterDocument = graphEffect (
        *graphDocument(), 4, preset::EffectType::Filter);
    auto bytes = *filterDocument->bytes();
    const auto resonance = bytes.find (
        "  <PARAM id=\"Effect 4 Filter Resonance\" value=\"0.0\"/>");
    REQUIRE(resonance != std::string::npos);
    bytes.erase (resonance, bytes.find ('\n', resonance) + 1 - resonance);
    const auto missingResonance = preset::parse (std::move (bytes));
    REQUIRE(missingResonance.valid());
    const auto omitted = compileRuntimePreset (*missingResonance.document, assets);
    REQUIRE(omitted.preset);
    CHECK(omitted.preset->effects.slots[3].filter.filter.resonance == 0.0F);
}

TEST_CASE("the compiler reads Chorus settings for the active slot and uses omitted defaults")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument(), 8, preset::EffectType::Chorus);
    document = graphEdit (*document, "Effect 8 Chorus Depth", "0.81");
    document = graphEdit (*document, "Effect 8 Chorus Speed", "0.23");
    document = graphEdit (*document, "Effect 8 Chorus Stereo Width", "0.91");
    document = graphEdit (*document, "Effect 8 Chorus Dry / Wet", "0.62");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& slot = compiled.preset->effects.slots[7];
    REQUIRE(slot.type == solstice::synth::EffectType::Chorus);
    REQUIRE(slot.enabled);
    CHECK(slot.chorus.depth == doctest::Approx (0.81F));
    CHECK(slot.chorus.speed == doctest::Approx (0.23F));
    CHECK(slot.chorus.stereoWidth == doctest::Approx (0.91F));
    CHECK(slot.chorus.dryWet == doctest::Approx (0.62F));

    const auto omitted = graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 8 Type", "4"}, {"Effect 8 Enabled", "1"}
    });
    const auto defaults = compileRuntimePreset (*omitted, assets);
    REQUIRE(defaults.preset);
    const auto& chorus = defaults.preset->effects.slots[7].chorus;
    CHECK(chorus.depth == 0.3F);
    CHECK(chorus.speed == 0.3F);
    CHECK(chorus.stereoWidth == 0.5F);
    CHECK(chorus.dryWet == 0.25F);
}

TEST_CASE("the compiler reads all Phaser settings and rejects invalid choices")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument(), 8, preset::EffectType::Phaser);
    for (const auto& [field, value] : {
             std::pair {"Effect 8 Phaser Pitch", "0.11"},
             std::pair {"Effect 8 Phaser Resonance", "0.22"},
             std::pair {"Effect 8 Phaser Depth", "0.33"},
             std::pair {"Effect 8 Phaser Rate", "0.44"},
             std::pair {"Effect 8 Phaser Phase Offset", "0.55"},
             std::pair {"Effect 8 Phaser Dry / Wet", "0.66"},
             std::pair {"Effect 8 Phaser Sync", "0"},
             std::pair {"Effect 8 Phaser Feedback", "1"},
             std::pair {"Effect 8 Phaser Stages", "3"}})
        document = graphEdit (*document, field, value);
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& slot = compiled.preset->effects.slots[7];
    REQUIRE(slot.type == solstice::synth::EffectType::Phaser);
    REQUIRE(slot.enabled);
    CHECK(slot.phaser.pitch == doctest::Approx (0.11F));
    CHECK(slot.phaser.resonance == doctest::Approx (0.22F));
    CHECK(slot.phaser.depth == doctest::Approx (0.33F));
    CHECK(slot.phaser.rate == doctest::Approx (0.44F));
    CHECK(slot.phaser.phaseOffset == doctest::Approx (0.55F));
    CHECK(slot.phaser.dryWet == doctest::Approx (0.66F));
    CHECK_FALSE(slot.phaser.sync);
    CHECK(slot.phaser.feedback);
    CHECK(slot.phaser.stages == 3);

    document = graphEdit (*document, "Effect 8 Phaser Stages", "1.5");
    const auto invalid = compileRuntimePreset (*document, assets);
    CHECK_FALSE(invalid.preset);
    REQUIRE(invalid.diagnostics.size() == 1);
    CHECK(invalid.diagnostics.front().error
          == RuntimePresetError::UnsupportedEffectSetting);
    CHECK(invalid.diagnostics.front().effectSlot == 8);

    document = graphEdit (*document, "Effect 8 Phaser Stages", "2");
    document = graphEdit (*document, "Effect 8 Phaser Sync", "0.5");
    const auto invalidToggle = compileRuntimePreset (*document, assets);
    CHECK_FALSE(invalidToggle.preset);
    REQUIRE(invalidToggle.diagnostics.size() == 1);
    CHECK(invalidToggle.diagnostics.front().field == "Effect 8 Phaser Sync");

    const auto omitted = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Effect 8 Type", "14"}, {"Effect 8 Enabled", "1"}}),
        assets);
    REQUIRE(omitted.preset);
    const auto& defaults = omitted.preset->effects.slots[7].phaser;
    CHECK(defaults.pitch == doctest::Approx (0.56632334F));
    CHECK(defaults.resonance == 0.3F);
    CHECK(defaults.depth == doctest::Approx (0.52083331F));
    CHECK(defaults.rate == 0.36F);
    CHECK(defaults.sync);
    CHECK_FALSE(defaults.feedback);
    CHECK(defaults.stages == 2);
}

TEST_CASE("the compiler reads every Flanger setting and rejects invalid Mode")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument(), 1, preset::EffectType::Flanger);
    for (const auto& [field, value] : {
             std::pair {"Effect 1 Flanger Rate", "0.11"},
             std::pair {"Effect 1 Flanger Depth", "0.22"},
             std::pair {"Effect 1 Flanger Position", "0.33"},
             std::pair {"Effect 1 Flanger Feedback", "0.44"},
             std::pair {"Effect 1 Flanger Stereo Width", "0.55"},
             std::pair {"Effect 1 Flanger Phase", "0.66"},
             std::pair {"Effect 1 Flanger Mode", "1"},
             std::pair {"Effect 1 Flanger Dry / Wet", "0.77"}})
        document = graphEdit (*document, field, value);
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& flanger = compiled.preset->effects.slots[0].flanger;
    CHECK(flanger.rate == doctest::Approx (0.11F));
    CHECK(flanger.depth == doctest::Approx (0.22F));
    CHECK(flanger.position == doctest::Approx (0.33F));
    CHECK(flanger.feedback == doctest::Approx (0.44F));
    CHECK(flanger.stereoWidth == doctest::Approx (0.55F));
    CHECK(flanger.phase == doctest::Approx (0.66F));
    CHECK(flanger.mode);
    CHECK(flanger.dryWet == doctest::Approx (0.77F));

    const auto invalid = compileRuntimePreset (
        *graphEdit (*document, "Effect 1 Flanger Mode", "0.5"), assets);
    CHECK_FALSE(invalid.preset);
    REQUIRE(invalid.diagnostics.size() == 1);
    CHECK(invalid.diagnostics.front().error
          == RuntimePresetError::UnsupportedEffectSetting);
    CHECK(invalid.diagnostics.front().effectSlot == 1);
    CHECK(invalid.diagnostics.front().field == "Effect 1 Flanger Mode");

    const auto omitted = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Effect 1 Type", "13"}, {"Effect 1 Enabled", "1"}}),
        assets);
    REQUIRE(omitted.preset);
    const auto& defaults = omitted.preset->effects.slots[0].flanger;
    CHECK(defaults.rate == doctest::Approx (0.4099999964237213F));
    CHECK(defaults.depth == 0.25F);
    CHECK(defaults.position == doctest::Approx (0.300000011920929F));
    CHECK(defaults.feedback == doctest::Approx (0.6499999761581421F));
    CHECK(defaults.stereoWidth == 1.0F);
    CHECK(defaults.phase == 0.0F);
    CHECK_FALSE(defaults.mode);
    CHECK(defaults.dryWet == 0.5F);

    auto dormant = graphEffect (*graphDocument(), 1, preset::EffectType::Flanger);
    dormant = graphEdit (*dormant, "Effect 1 Flanger Mode", "0.5");
    dormant = graphEdit (*dormant, "Effect 1 Enabled", "0");
    REQUIRE(compileRuntimePreset (*dormant, assets).preset);
}

TEST_CASE("the compiler reads all Compressor settings and the older Mix field")
{
    const auto base = graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 10 Type", "11"}, {"Effect 10 Enabled", "1"}
    });
    auto document = graphEffect (*base, 12, preset::EffectType::Compressor);
    document = graphEdit (*document, "Effect 12 Compressor In Gain", "0.1");
    document = graphEdit (*document, "Effect 12 Compressor Threshold", "0.2");
    document = graphEdit (*document, "Effect 12 Compressor Ratio", "0.3");
    document = graphEdit (*document, "Effect 12 Compressor Attack", "0.4");
    document = graphEdit (*document, "Effect 12 Compressor Release", "0.5");
    document = graphEdit (*document, "Effect 12 Compressor Out Gain", "0.6");
    document = graphEdit (*document, "Effect 12 Compressor Dry / Wet", "0.7");
    auto bytes = *document->bytes();
    bytes.insert (bytes.find ("  <PARAM "), "  <PARAM id=\"Effect 10 Compressor Mix\" value=\"0.25\"/>\r\n");
    const auto parsed = preset::parse (std::move (bytes));
    REQUIRE(parsed.valid());
    const auto compiled = compileRuntimePreset (*parsed.document, GeneratedAssets {});
    REQUIRE(compiled.preset);
    const auto& slots = compiled.preset->effects.slots;
    CHECK(slots[9].compressor.dryWet == 0.25F);
    CHECK(slots[9].compressor.threshold == 0.8F);
    const auto& c = slots[11].compressor;
    CHECK(c.inGain == 0.1F);
    CHECK(c.threshold == 0.2F);
    CHECK(c.ratio == 0.3F);
    CHECK(c.attack == 0.4F);
    CHECK(c.release == 0.5F);
    CHECK(c.outGain == 0.6F);
    CHECK(c.dryWet == 0.7F);
}

TEST_CASE("the compiler reads all Noise Gate settings and omitted defaults")
{
    auto document = graphEffect (
        *graphDocument(), 12, preset::EffectType::NoiseGate);
    const std::initializer_list<std::pair<const char*, const char*>> edits {
        {"Effect 12 Noise Gate Attack", "0.1"},
        {"Effect 12 Noise Gate Hold", "0.2"},
        {"Effect 12 Noise Gate Release", "0.3"},
        {"Effect 12 Noise Gate Threshold", "0.4"},
        {"Effect 12 Noise Gate Hysteresis", "0.5"},
        {"Effect 12 Noise Gate Dry / Wet", "0.6"},
        {"Effect 12 Noise Gate Low Pass", "0.7"},
        {"Effect 12 Noise Gate High Pass", "0.8"}};
    for (const auto& edit : edits)
        document = graphEdit (*document, edit.first, edit.second);
    const auto compiled = compileRuntimePreset (*document, GeneratedAssets {});
    REQUIRE(compiled.preset);
    CHECK(compiled.diagnostics.empty());
    const auto& slot = compiled.preset->effects.slots[11];
    REQUIRE(slot.type == solstice::synth::EffectType::NoiseGate);
    REQUIRE(slot.enabled);
    CHECK(slot.noiseGate.attack == 0.1F);
    CHECK(slot.noiseGate.hold == 0.2F);
    CHECK(slot.noiseGate.release == 0.3F);
    CHECK(slot.noiseGate.threshold == 0.4F);
    CHECK(slot.noiseGate.hysteresis == 0.5F);
    CHECK(slot.noiseGate.dryWet == 0.6F);
    CHECK(slot.noiseGate.lowPass == 0.7F);
    CHECK(slot.noiseGate.highPass == 0.8F);

    const auto omitted = graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 2 Type", "15"}, {"Effect 2 Enabled", "1"}});
    const auto defaults = compileRuntimePreset (*omitted, GeneratedAssets {});
    REQUIRE(defaults.preset);
    const auto& gate = defaults.preset->effects.slots[1].noiseGate;
    CHECK(gate.attack == doctest::Approx (0.045F));
    CHECK(gate.hold == 0.0F);
    CHECK(gate.release == doctest::Approx (0.315F));
    CHECK(gate.threshold == 0.5F);
    CHECK(gate.hysteresis == 0.0F);
    CHECK(gate.dryWet == 0.5F);
    CHECK(gate.lowPass == 1.0F);
    CHECK(gate.highPass == 0.0F);
}

TEST_CASE("an older preset plays its Reverb2 settings as Big Reverb, and Reverb2 Mix 0 adds no wet sound")
{
    const GeneratedAssets assets;
    const auto older = [] (const char* enabled, const char* mix, const char* canonical = nullptr)
    {
        const auto base = graphDocument (0x3FU, "1", "1", "0", {
            {"Effect 12 Type", "9"}, {"Effect 12 Enabled", enabled}
        });
        auto bytes = replaceOnce (*base->bytes(), "version=\"2.0.11\"", "version=\"2.0.8\"");
        std::string records = std::string ("  <PARAM id=\"Effect 12 Reverb2 Mix\" value=\"") + mix + "\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Room Size\" value=\"0.21\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Decay\" value=\"0.37\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Density\" value=\"0.04\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Damping Gain\" value=\"0.9\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Damping Frequency\" value=\"0.63\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Pre Delay\" value=\"0.0\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Early Gain\" value=\"0.49\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Late Gain\" value=\"0.25\"/>\r\n"
            "  <PARAM id=\"Effect 12 Reverb2 Stereo Width\" value=\"0.74\"/>\r\n";
        if (canonical != nullptr)
            records += std::string ("  <PARAM id=\"Effect 12 Big Reverb Dry / Wet\" value=\"") + canonical + "\"/>\r\n";
        bytes.insert (bytes.find ("  <PARAM "), records);
        auto parsed = preset::parse (std::move (bytes));
        REQUIRE(parsed.document);
        REQUIRE_FALSE(parsed.valid());
        return parsed.document;
    };
    const auto compile = [&] (const preset::PresetDocument& document)
    {
        auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        CHECK(compiled.diagnostics.empty());
        return std::move (*compiled.preset);
    };
    const auto play = [] (const solstice::synth::RuntimePreset& runtime)
    {
        PresetProcessor processor (runtime, 48000.0);
        std::vector<float> samples;
        for (int block = 0; block < 48; ++block)
        {
            StereoBlock output;
            processor.processBlock (output, block == 0 ? &graphNote : nullptr, block == 0 ? 1 : 0);
            samples.insert (samples.end(), output.left.begin(), output.left.end());
            samples.insert (samples.end(), output.right.begin(), output.right.end());
        }
        return samples;
    };

    const auto silent = compile (*older ("1", "0.0"));
    const auto& reverb = silent.effects.slots[11];
    REQUIRE(reverb.type == solstice::synth::EffectType::BigReverb);
    REQUIRE(reverb.enabled);
    CHECK(reverb.bigReverb.dryWet == 0.0F);
    CHECK(reverb.bigReverb.roomSize == 0.21F);
    CHECK(reverb.bigReverb.decay == 0.37F);
    CHECK(reverb.bigReverb.density == 0.04F);
    CHECK(reverb.bigReverb.dampingGain == 0.9F);
    CHECK(reverb.bigReverb.dampingFrequency == 0.63F);
    CHECK(reverb.bigReverb.preDelay == 0.0F);
    CHECK(reverb.bigReverb.earlyGain == 0.49F);
    CHECK(reverb.bigReverb.lateGain == 0.25F);
    CHECK(reverb.bigReverb.stereoWidth == 0.74F);
    CHECK(compile (*older ("1", "0.0", "0.6")).effects.slots[11].bigReverb.dryWet == 0.6F);

    const auto dry = play (compile (*older ("0", "0.0")));
    REQUIRE(std::any_of (dry.begin(), dry.end(), [] (float value) { return std::abs (value) > 0.001F; }));
    CHECK(play (silent) == dry);
    CHECK(play (compile (*older ("1", "0.5"))) != dry);
}

TEST_CASE("the compiler models the measured delay length load state")
{
    const GeneratedAssets assets;
    auto document = graphEffect (
        *graphDocument(), 1, preset::EffectType::SimpleDelay);
    document = graphEdit (*document, "Effect 1 Delay Left Length", "0.1");
    document = graphEdit (*document, "Effect 1 Delay Right Length", "0.7");
    document = graphEdit (*document, "Effect 1 LR Delay Link Enabled", "0");
    document = graphEdit (*document, "Effect 1 Simple Delay Left Feedback", "0.2");
    document = graphEdit (*document, "Effect 1 Simple Delay Right Feedback", "0.8");
    document = graphEdit (*document, "Effect 1 Simple Delay Left Wet", "0.3");
    document = graphEdit (*document, "Effect 1 Simple Delay Right Wet", "0.9");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& length = compiled.preset->effects.slots[0].delay.length;
    CHECK(length[0] == doctest::Approx (0.7));
    CHECK(length[1] == doctest::Approx (0.7));
    CHECK_FALSE(compiled.preset->effects.slots[0].delay.link);
    CHECK(compiled.preset->effects.slots[0].simpleDelay.feedback[0]
          == doctest::Approx (0.8));
    CHECK(compiled.preset->effects.slots[0].simpleDelay.wet[0]
          == doctest::Approx (0.9));
}

TEST_CASE("Equator 1 Simple Delay plays the stored echoes separately when unlinked")
{
    const GeneratedAssets assets;
    for (const std::string link : {"", " value=\"0\"", " value=\"1\""})
    {
        CAPTURE(link);
        const auto bytes = std::string {
            "<EQUATOR_PRESET version=\"1.12.1\" uuid=\"00000000000000000000000000000054\" tags=\"fixture\">"
            "<PARAM id=\"NoiseEnabled\" value=\"0\"/>"
            "<PARAM id=\"DelayEnabled\" value=\"1\"/><PARAM id=\"LRLinkEnabled\""}
            + link + "/>"
            "<PARAM id=\"DelayLeft\" value=\"0.125\"/><PARAM id=\"DelayRight\" value=\"0.0625\"/>"
            "<PARAM id=\"LevelLeft\" value=\"0.25\"/><PARAM id=\"LevelRight\" value=\"0.75\"/>"
            "<PARAM id=\"FeedbackLeft\" value=\"0.5\"/><PARAM id=\"FeedbackRight\" value=\"0.25\"/>"
            "</EQUATOR_PRESET>";
        const auto document = preset::parse (bytes).document;
        REQUIRE(document);
        const auto compiled = compileRuntimePreset (*document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
        solstice::synth::EffectRack rack (compiled.preset->effects, 1000.0);
        std::array<float, 512> fxLeft {}, fxRight {}, left {}, right {};
        fxLeft[0] = fxRight[0] = 1.0F;
        rack.processBlock (fxLeft.data(), fxRight.data(), left.data(), right.data(), left.size());
        CHECK(right[126] == 0.75F);
        CHECK(right[252] == 0.1875F);
        if (link == " value=\"1\"")
        {
            CHECK(left == right);
        }
        else
        {
            CHECK(left[126] == 0.0F);
            CHECK(left[251] == 0.25F);
            CHECK(left[502] == 0.125F);
        }
    }
}

TEST_CASE("the compiler translates an Equator 1 oscillator and mapped route in memory")
{
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.12.1\" uuid=\"00000000000000000000000000000043\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Amp Envelope:0\" dest=\"Oscillator Level:0\" weight=\"1\" mapping=\"0.25\"/>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"Source 1 Type\" value=\"7\"/>\n"
        "  <PARAM id=\"Source 4 Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.8\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"7\"/>\n"
        "  <PARAM id=\"OSC 1PulseWidth\" value=\"0.3\"/>\n"
        "  <PARAM id=\"OSC 1Dry\" value=\"1\"/>\n"
        "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
        "</EQUATOR_PRESET>\n";
    const auto parsed = preset::parse (bytes);
    REQUIRE(preset::playable (*parsed.document));
    Equator1Assets assets;
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE(compiled.preset);
    CHECK(assets.lastWavetable == "7");
    CHECK(*parsed.document->bytes() == bytes);
    CHECK(compiled.preset->sources[0].enabled);
    CHECK(compiled.preset->sources[0].config.source == SourceType::WavetableAsset);
    CHECK_FALSE(compiled.preset->sources[1].enabled);
    CHECK_FALSE(compiled.preset->sources[2].enabled);
    CHECK(compiled.preset->sources[1].config.source == SourceType::WavetableAsset);
    CHECK(compiled.preset->sources[2].config.source == SourceType::WavetableAsset);
    CHECK_FALSE(compiled.preset->sources[3].enabled);
    CHECK_FALSE(compiled.preset->sources[4].enabled);
    CHECK(compiled.preset->sources[3].config.source == SourceType::Sampler);
    CHECK(compiled.preset->sources[4].config.source == SourceType::Sampler);
    CHECK_FALSE(compiled.preset->sources[5].enabled);
    CHECK(compiled.preset->sources[5].config.source == SourceType::Noise);
    REQUIRE(compiled.preset->modulationRouteCount == 1);
    const auto& curve = compiled.preset->modulationRoutes[0].curve;
    CHECK(evaluateModulationCurve (curve, 0.5F) != doctest::Approx (0.5F));
    const auto render = renderGraph (*compiled.preset);
    CHECK(hasAudio (render.left));
    CHECK(hasAudio (render.right));
    CHECK(*parsed.document->bytes() == bytes);

    auto negativeBytes = bytes;
    negativeBytes.replace (
        negativeBytes.find ("mapping=\"0.25\""),
        std::string_view {"mapping=\"0.25\""}.size(),
        "mapping=\"-0.25\"");
    const auto negative = preset::parse (std::move (negativeBytes));
    const auto negativeCompiled = compileRuntimePreset (*negative.document, assets);
    REQUIRE(negativeCompiled.preset);
    CHECK(evaluateModulationCurve (
              negativeCompiled.preset->modulationRoutes[0].curve, 0.5F)
        != evaluateModulationCurve (curve, 0.5F));
}

TEST_CASE("Equator 1 FM configurations map the measured oscillator networks")
{
    const std::string zeroBytes =
        "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000045\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Macro:2\" dest=\"FM Depth A:0\" weight=\"0.4\" mapping=\"0\"/>\n"
        "    <CONNECTION source=\"Macro:1\" dest=\"FM Depth B:0\" weight=\"0.3\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"FMEnabled\" value=\"1\"/>\n"
        "  <PARAM id=\"FM Configuration\" value=\"0\"/>\n"
        "  <PARAM id=\"FM Depth A\" value=\"0.25\"/>\n"
        "  <PARAM id=\"FM Depth B\" value=\"0.5\"/>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 2Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 2Waveform\" value=\"2\"/>\n"
        "  <PARAM id=\"OSC 2Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 2Dry\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 3Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 3Waveform\" value=\"3\"/>\n"
        "  <PARAM id=\"OSC 3Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 3Dry\" value=\"1\"/>\n"
        "  <PARAM id=\"PresetLevel\" value=\"0.8\"/>\n"
        "</EQUATOR_PRESET>\n";
    struct Path
    {
        std::size_t carrier;
        std::size_t amount;
        int modulator;
    };
    struct Case
    {
        const char* configuration;
        std::array<Path, 2> paths;
    };
    // Studio Player gives Depth A first and Depth B second.
    const std::array<Case, 4> cases {{
        {"0", {{{1, 0, 1}, {2, 0, 2}}}},
        {"1", {{{0, 0, 2}, {2, 0, 1}}}},
        {"2", {{{2, 0, 1}, {2, 1, 2}}}},
        {"3", {{{1, 0, 1}, {2, 0, 1}}}}}};
    Equator1Assets assets;
    for (const auto& entry : cases)
    {
        CAPTURE(entry.configuration);
        auto bytes = zeroBytes;
        bytes.replace (
            bytes.find ("FM Configuration\" value=\"0"),
            std::string_view {"FM Configuration\" value=\"0"}.size(),
            std::string ("FM Configuration\" value=\"") + entry.configuration);
        const auto parsed = preset::parse (bytes);
        REQUIRE(parsed.document);
        REQUIRE(preset::playable (*parsed.document));
        const auto compiled = compileRuntimePreset (*parsed.document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
        REQUIRE(compiled.preset->modulationRouteCount == 2);
        std::array<std::array<int, 2>, 3> modulators {};
        for (const auto& path : entry.paths)
            modulators[path.carrier][path.amount] = path.modulator;
        for (std::size_t source = 0; source < modulators.size(); ++source)
            for (std::size_t amount = 0; amount < 2; ++amount)
                CHECK(compiled.preset->sources[source].config.fmModulators[amount]
                      == modulators[source][amount]);
        for (std::size_t depth = 0; depth < entry.paths.size(); ++depth)
        {
            const auto& path = entry.paths[depth];
            CHECK(compiled.preset->sources[path.carrier].config.fmAmounts[path.amount]
                  == doctest::Approx (depth == 0 ? 0.25F : 0.5F));
            CHECK(compiled.preset->modulationRoutes[depth].destination
                  == (path.amount == 0
                          ? RuntimeModulationDestination::SourceFmAmount1
                          : RuntimeModulationDestination::SourceFmAmount2));
            CHECK(compiled.preset->modulationRoutes[depth].target == path.carrier);
        }
        CHECK(*parsed.document->bytes() == bytes);

        auto zero = parsed.document;
        for (std::size_t route = 0; route < parsed.document->connections().size(); ++route)
        {
            const auto plan = preset::planModMatrixWeight (*zero, route, "0");
            REQUIRE(plan.valid());
            const auto applied = preset::apply (*zero, plan.plan);
            REQUIRE(applied.document);
            zero = applied.document;
        }
        const auto control = compileRuntimePreset (*zero, assets);
        REQUIRE_MESSAGE(control.preset, control.errorMessage (*zero));
        const std::vector<MidiEvent> events {
            {MidiEvent::Type::NoteOn, 0, 60, 127}};
        const auto controlled = routeTimeline (
            *control.preset, 4096, events, {});
        const auto zeroRouted = routeTimeline (
            *compiled.preset, 4096, events, {});
        CHECK(zeroRouted.left == controlled.left);
        CHECK(zeroRouted.right == controlled.right);
        PerformanceSnapshot performance;
        performance.macro2 = 1.0F;
        performance.macro3 = 1.0F;
        const auto response = routeTimeline (
            *compiled.preset, 4096, events, performance);
        CHECK(response.left != controlled.left);
        CHECK(response.right != controlled.right);
        CHECK(routeTimeline (
                  *compiled.preset, 4096, events, performance).left
              == response.left);
    }

    auto unsupportedBytes = zeroBytes;
    unsupportedBytes.replace (
        unsupportedBytes.find ("FM Configuration\" value=\"0"),
        std::string_view {"FM Configuration\" value=\"0"}.size(),
        "FM Configuration\" value=\"4");
    const auto unsupported = preset::parse (std::move (unsupportedBytes));
    REQUIRE(unsupported.document);
    const auto unmeasured =
        compileRuntimePreset (*unsupported.document, assets);
    CHECK_FALSE(unmeasured.preset);
    CHECK(std::any_of (
        unmeasured.diagnostics.begin(), unmeasured.diagnostics.end(),
        [] (const RuntimePresetResult::Diagnostic& item)
        {
            return item.error
                == RuntimePresetError::UnsupportedModulationRule
                && item.field == "FM Configuration";
        }));
}

TEST_CASE("an inactive negative legacy FM route keeps a missing modulator inactive")
{
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.3\" uuid=\"00000000000000000000000000000046\" tags=\"fixture\">\n"
        "  <MODMATRIX>\n"
        "    <CONNECTION source=\"Macro:2\" dest=\"FM Depth A:0\" weight=\"-0.4\" mapping=\"0\"/>\n"
        "  </MODMATRIX>\n"
        "  <PARAM id=\"FMEnabled\" value=\"1\"/>\n"
        "  <PARAM id=\"FM Configuration\" value=\"0\"/>\n"
        "  <PARAM id=\"FM Depth A\" value=\"0\"/>\n"
        "  <PARAM id=\"FM Depth B\" value=\"0\"/>\n"
        "  <PARAM id=\"OSC 1Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Waveform\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 2Enabled\" value=\"1\"/>\n"
        "  <PARAM id=\"OSC 2Waveform\" value=\"2\"/>\n"
        "  <PARAM id=\"OSC 2Level\" value=\"0.7\"/>\n"
        "  <PARAM id=\"OSC 2Dry\" value=\"1\"/>\n"
        "</EQUATOR_PRESET>\n";
    struct Assets final : AssetResolver
    {
        const DecodedWavetable* resolveWavetable (std::string_view id) const override
        {
            return id == "2" ? &table : nullptr;
        }
        ResolvedSample resolveSample (std::string_view) const override { return {}; }
        DecodedWavetable table = twoCycleTable();
    } assets;
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.document);
    const auto compiled = compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    CHECK(compiled.preset->modulationRouteCount == 1);

    const auto plan = preset::planModMatrixWeight (*parsed.document, 0, "0.4");
    REQUIRE(plan.valid());
    const auto positive = preset::apply (*parsed.document, plan.plan);
    REQUIRE(positive.document);
    const auto active = compileRuntimePreset (*positive.document, assets);
    REQUIRE_FALSE(active.preset);
    REQUIRE(active.diagnostics.size() == 1);
    CHECK(active.diagnostics.front().error == RuntimePresetError::MissingAsset);
    CHECK(active.diagnostics.front().source == 1);
}

TEST_CASE("all 51 modulation inputs compile to both Equator2 FM amounts")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x03U, "1", "0", "0", {
        {"Source 1 FM Modulator 1", "2"}, {"Source 1 FM Modulator 2", "2"},
        {"Source 2 to Filter 2 Mixer Gain", "0"}});
    const auto check = [&] (const char* source)
    {
        CAPTURE(source);
        for (const auto* destination : {"Source 1:10", "Source 1:11"})
        {
            CAPTURE(destination);
            const auto document = withRoute (*base, source, destination, "0.5");
            const auto compiled = compileRuntimePreset (*document, assets);
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document));
            REQUIRE(compiled.preset->modulationRouteCount == 1);
            const auto& route = compiled.preset->modulationRoutes[0];
            CHECK(route.target == 0);
            CHECK(route.destination == (std::string_view (destination) == "Source 1:10"
                ? RuntimeModulationDestination::SourceFmAmount1
                : RuntimeModulationDestination::SourceFmAmount2));
        }
    };
    for (const auto* source : independentModulationSources())
        check (source);
    check ("Amp Envelope:0");
}

TEST_CASE("Macro and Strike match the stored FM amount without a direct modulator send")
{
    const GeneratedAssets assets;
    const auto base = graphDocument (0x03U, "1", "0", "0", {
        {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 FM Modulator 1", "2"}, {"Source 1 FM Modulator 2", "2"},
        {"Source 1 FM Source Amount 1", "0"}, {"Source 1 FM Source Amount 2", "0"}});
    const auto renderPreset = [&] (const preset::PresetDocument& document, float macro)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset, PerformanceSnapshot {macro});
    };
    const auto dry = renderPreset (*base, 0);
    for (const auto* destination : {"Source 1:10", "Source 1:11"})
    {
        CAPTURE(destination);
        const auto* field = std::string_view (destination) == "Source 1:10"
            ? "Source 1 FM Source Amount 1" : "Source 1 FM Source Amount 2";
        const auto fixed = renderPreset (*graphEdit (*base, field, "0.5"), 0);
        REQUIRE(fixed.left != dry.left);
        const auto routed = withRoute (*base, "Macro:0", destination, "0.5");
        CHECK(renderPreset (*routed, 0).left == dry.left);
        const auto active = renderPreset (*routed, 1);
        CHECK(active.left == fixed.left);
        CHECK(active.right == fixed.right);
        CHECK(renderPreset (*withRoute (*base, "Strike 1:0", destination, "0.5"), 0).left
              == fixed.left);
        const auto silent = graphEdit (*routed, "Source 2 Level", "0");
        // A silent modulator adds no phase, but FM still renders the carrier in mono.
        CHECK(renderPreset (*silent, 1).left
              == renderPreset (*graphEdit (*graphEdit (*base, field, "0.5"), "Source 2 Level", "0"), 0).left);
        CHECK(renderPreset (*withRoute (*silent, "Macro:0", "Source 2:0"), 1).left
              == fixed.left);
    }
}

TEST_CASE("a zero-depth FM link does not block the active modulator")
{
    const GeneratedAssets assets;
    const auto initial = graphDocument (0x03U, "1", "0", "0", {
        {"Source 2 Type", "0"}, {"Source 2 to Filter 2 Mixer Gain", "0"},
        {"Source 1 FM Modulator 1", "2"}, {"Source 1 FM Source Amount 1", "0"},
        {"Source 2 FM Modulator 2", "0"}, {"Source 2 FM Source Amount 2", "0"}});
    const auto plan = preset::planWavetableChoice (*initial, 2, "graph-wt", "Generated");
    REQUIRE(plan.valid());
    const auto base = preset::apply (*initial, plan.plan);
    REQUIRE(base.valid());
    const auto render = [&] (const preset::PresetDocument& document)
    {
        const auto compiled = compileRuntimePreset (document, assets);
        REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
        return renderGraph (*compiled.preset, PerformanceSnapshot {1});
    };
    for (const bool routed : {false, true})
    {
        CAPTURE(routed);
        const auto active = routed ? withRoute (*base.document, "Macro:0", "Source 1:10", "0.2")
                                   : graphEdit (*base.document, "Source 1 FM Source Amount 1", "0.2");
        const auto expected = render (*active);
        const auto silent = render (*graphEdit (*active, "Source 2 Level", "0"));
        REQUIRE(expected.left != silent.left);
        const auto reciprocal = render (*graphEdit (*active, "Source 2 FM Modulator 2", "1"));
        CHECK(reciprocal.left == expected.left);
        CHECK(reciprocal.right == expected.right);
    }
}

TEST_CASE("only reachable FM inputs require a missing sample")
{
    const auto base = graphDocument (0x09U, "1", "0", "0", {
        {"Source 1 FM Modulator 1", "4"},
        {"Source 1 FM Source Amount 1", "0"},
        {"Source 4 to FX 2 Mixer Gain", "0"}});
    struct OneAsset final : AssetResolver
    {
        const DecodedWavetable* resolveWavetable (std::string_view) const override
        {
            return requests++ == 0 ? &table : nullptr;
        }
        ResolvedSample resolveSample (std::string_view) const override { ++requests; return {}; }
        DecodedWavetable table = twoCycleTable();
        mutable std::size_t requests = 0;
    } oneAsset;
    const auto check = [&] (const preset::PresetDocument& document, bool reachable)
    {
        oneAsset.requests = 0;
        const auto compiled = compileRuntimePreset (document, oneAsset);
        if (reachable)
        {
            REQUIRE_FALSE(compiled.preset);
            REQUIRE(compiled.diagnostics.size() == 1);
            CHECK(compiled.diagnostics.front().error == RuntimePresetError::MissingAsset);
            CHECK(oneAsset.requests == 2);
        }
        else
        {
            REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (document));
            CHECK(oneAsset.requests == 1);
        }
    };
    check (*withRoute (*base, "Macro:0", "Source 1:10", "0"), false);
    check (*withRoute (*base, "Macro:0", "Source 1:10", "-0.5"), false);
    check (*withRoute (*base, "Glide 1:0", "Source 1:10", "-0.5"), true);
    const auto macro = withRoute (*base, "Macro:0", "Source 1:10");
    check (*macro, true);
    auto flat = *macro->bytes();
    const auto node = flat.find ("x=\"1.0\" y=\"1.0\"", flat.find ("<MODMATRIX>"));
    REQUIRE(node != std::string::npos);
    flat.replace (node, std::string_view {"x=\"1.0\" y=\"1.0\""}.size(), "x=\"1.0\" y=\"0.0\"");
    const auto zeroCurve = preset::parse (std::move (flat));
    REQUIRE(zeroCurve.valid());
    check (*zeroCurve.document, false);
    auto scaled = *withRoute (*base, "Keytracking 1:0", "Source 1:10")->bytes();
    const auto mode = scaled.find ("<KEYTRACKING1 mode=\"");
    REQUIRE(mode != std::string::npos);
    scaled[mode + std::string_view {"<KEYTRACKING1 mode=\""}.size()] = '1';
    const auto scaleOnly = preset::parse (std::move (scaled));
    REQUIRE(scaleOnly.valid());
    // Equator2 uses the Scale product as the offset when no additive input exists.
    check (*scaleOnly.document, true);
    const auto silent = graphEdit (*macro, "Source 4 Level", "0");
    check (*withRoute (*silent, "Macro:0", "Source 4:0", "-1"), false);
    check (*withRoute (*silent, "Macro:0", "Source 4:0", "1"), true);
    const auto noModulator = graphEdit (*base, "Source 1 FM Modulator 1", "0");
    check (*withRoute (*noModulator, "Strike 1:0", "Source 1:10"), false);
}

TEST_CASE("the compiler models the measured Model Delay length load state")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument(), 1, preset::EffectType::ModelDelay);
    document = graphEdit (*document, "Effect 1 Delay Left Length", "0.1");
    document = graphEdit (*document, "Effect 1 Delay Right Length", "0.7");
    document = graphEdit (*document, "Effect 1 LR Delay Link Enabled", "0");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& length = compiled.preset->effects.slots[0].delay.length;
    CHECK(length[0] == doctest::Approx (0.7));
    CHECK(length[1] == doctest::Approx (0.7));
    CHECK_FALSE(compiled.preset->effects.slots[0].delay.link);
}

TEST_CASE("the compiler reads Model Distortion settings and checks Kind")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument(), 5, preset::EffectType::ModelDist);
    document = graphEdit (*document, "Effect 5 Model Distortion Drive", "0.11");
    document = graphEdit (*document, "Effect 5 Model Distortion Kind", "24");
    document = graphEdit (*document, "Effect 5 Model Distortion Low Cut", "0.33");
    document = graphEdit (*document, "Effect 5 Model Distortion High Cut", "0.44");
    document = graphEdit (*document, "Effect 5 Model Distortion Input Gain", "0.55");
    document = graphEdit (*document, "Effect 5 Model Distortion Output Gain", "0.66");
    document = graphEdit (*document, "Effect 5 Model Distortion Dry / Wet", "0.77");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto& model = compiled.preset->effects.slots[4].modelDistortion;
    CHECK(model.drive == doctest::Approx (0.11F));
    CHECK(model.kind == 24);
    CHECK(model.lowCut == doctest::Approx (0.33F));
    CHECK(model.highCut == doctest::Approx (0.44F));
    CHECK(model.inputGain == doctest::Approx (0.55F));
    CHECK(model.outputGain == doctest::Approx (0.66F));
    CHECK(model.dryWet == doctest::Approx (0.77F));

    for (const auto* invalidKind : {"-1", "1.5", "25"})
    {
        const auto invalid = graphEdit (*document, "Effect 5 Model Distortion Kind", invalidKind);
        const auto rejected = compileRuntimePreset (*invalid, assets);
        CHECK_FALSE(rejected.preset);
        REQUIRE(rejected.diagnostics.size() == 1);
        CHECK(rejected.diagnostics.front().error
              == RuntimePresetError::UnsupportedEffectSetting);
        CHECK(rejected.diagnostics.front().effectSlot == 5);
        CHECK(rejected.diagnostics.front().field == "Effect 5 Model Distortion Kind");
    }

    const auto omitted = compileRuntimePreset (
        *graphDocument (0x3FU, "1", "1", "0", {
            {"Effect 5 Type", "12"}, {"Effect 5 Enabled", "1"}}),
        assets);
    REQUIRE(omitted.preset);
    const auto& defaults = omitted.preset->effects.slots[4].modelDistortion;
    CHECK(defaults.drive == 0.2F);
    CHECK(defaults.kind == 2);
    CHECK(defaults.lowCut == 1.0F);
    CHECK(defaults.highCut == 0.0F);
    CHECK(defaults.inputGain == doctest::Approx (0.3F));
    CHECK(defaults.outputGain == doctest::Approx (0.9F));
    CHECK(defaults.dryWet == 1.0F);
}

TEST_CASE("the compiler reports every unsupported active effect type and setting")
{
    const GeneratedAssets assets;
    const auto unsupported = graphDocument (0x3FU, "1", "1", "0", {
        {"Effect 1 Type", "9"}, {"Effect 1 Enabled", "1"},
        {"Effect 6 Type", "17"}, {"Effect 6 Enabled", "1"}
    });
    const auto compiled = compileRuntimePreset (*unsupported, assets);
    CHECK_FALSE(compiled.preset);
    REQUIRE(compiled.diagnostics.size() == 1);
    for (std::size_t i = 0; i < compiled.diagnostics.size(); ++i)
    {
        CHECK(compiled.diagnostics[i].error == RuntimePresetError::UnsupportedEffectType);
        CHECK(compiled.diagnostics[i].source == 0);
        CHECK(compiled.diagnostics[i].effectSlot == 6);
    }

    auto utility = graphEffect (*graphDocument(), 4, preset::EffectType::UtilityGain);
    utility = graphEdit (*utility, "Effect 4 Utility Output Config", "1.5");
    const auto setting = compileRuntimePreset (*utility, assets);
    CHECK_FALSE(setting.preset);
    REQUIRE(setting.diagnostics.size() == 1);
    CHECK(setting.diagnostics.front().error == RuntimePresetError::UnsupportedEffectSetting);
    CHECK(setting.diagnostics.front().effectSlot == 4);
    CHECK(setting.diagnostics.front().field == "Effect 4 Utility Output Config");
}

TEST_CASE("Utility Gain clamps continuous values without writing preset bytes")
{
    const GeneratedAssets assets;
    auto document = graphEffect (
        *graphDocument(), 1, preset::EffectType::UtilityGain);
    document = graphEdit (*document, "Effect 1 Utility Gain", "2");
    document = graphEdit (*document, "Effect 1 Utility Pan", "2");
    document = graphEdit (*document, "Effect 1 Utility Width", "2");
    const auto original = *document->bytes();
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.diagnostics.empty());
    const auto& slot = compiled.preset->effects.slots[0];
    CHECK(slot.utilityGain == doctest::Approx (63.09573444801933).epsilon (1e-6));
    CHECK(slot.utilityPanAngle == doctest::Approx (1.5707963267948966F));
    CHECK(slot.utilitySide == doctest::Approx (2.0F));
    CHECK(*document->bytes() == original);
}

TEST_CASE("a bypassed effect rack ignores unsupported effect settings and routing")
{
    const GeneratedAssets assets;
    auto document = graphDocument (0x3FU, "1", "1", "0", {
        {"Effects Bypass", "1"},
        {"Effect Routing Type", "3"},
        {"Effect 1 Type", "15"}, {"Effect 1 Enabled", "1"}
    });
    document = graphEffect (*document, 1, preset::EffectType::UtilityGain);
    document = graphEdit (*document, "Effect 1 Utility Output Config", "1.5");
    const auto bypassed = compileRuntimePreset (*document, assets);
    REQUIRE(bypassed.preset);
    CHECK(bypassed.diagnostics.empty());
    CHECK(bypassed.preset->effects.bypass);
}

TEST_CASE("the delay graph changes tempo and resets without audio allocations")
{
    using solstice::synth::EffectType;
    const GeneratedAssets assets;
    auto runtime = compileRuntimePreset (*graphDocument(), assets);
    REQUIRE(runtime.preset);
    constexpr std::array types {
        EffectType::SimpleDelay, EffectType::ModelDelay,
        EffectType::GrainDelay, EffectType::Flanger};
    for (std::size_t i = 0; i < types.size(); ++i)
    {
        auto& slot = runtime.preset->effects.slots[5 + i];
        slot.type = types[i];
        slot.enabled = true;
        slot.delay.sync = true;
    }
    PresetProcessor processor (*runtime.preset, 384000.0);
    StereoBlock output;
    PerformanceSnapshot performance;
    performance.tempoBpm = 30.0;
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (output, &graphNote, 1, StereoBlock::frames, performance);
    performance.tempoBpm = 180.0;
    processor.processBlock (output, nullptr, 0, StereoBlock::frames, performance);
    processor.reset();
    processor.processBlock (output, nullptr, 0, StereoBlock::frames, performance);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK_FALSE(std::any_of (output.left.begin(), output.left.end(), [] (float value) { return value != 0.0F; }));
}

TEST_CASE("twelve Simple Delay rings at 30 BPM and 384 kHz stop before allocation")
{
    using namespace solstice::synth;
    EffectRackConfig config;
    for (auto& slot : config.slots)
    {
        slot.type = EffectType::SimpleDelay;
        slot.enabled = true;
        slot.delay.length = {1.0, 1.0};
        slot.delay.sync = true;
        slot.delay.link = true;
    }
    EffectRackConfig one;
    one.slots[0] = config.slots[0];
    const auto single = planSimpleDelayStorage (one, 384000.0);
    REQUIRE(single.valid);
    CHECK(single.totalFrames == maximumSimpleDelayRingFrames);
    const auto twelve = planSimpleDelayStorage (config, 384000.0);
    CHECK_FALSE(twelve.valid);
    CHECK(twelve.exceededSlot == 2);

    bool rejected = false;
    allocationCount = 0;
    countAllocations = true;
    try
    {
        EffectRack rack (config, 384000.0);
    }
    catch (const EffectRackStorageError&)
    {
        rejected = true;
    }
    countAllocations = false;
    CHECK(rejected);
    CHECK(allocationCount == 0);

    auto document = graphDocument();
    for (std::size_t slot = 1; slot <= config.slots.size(); ++slot)
    {
        document = graphEffect (*document, slot, preset::EffectType::SimpleDelay);
        const auto prefix = "Effect " + std::to_string (slot) + " ";
        document = graphEdit (*document, prefix + "Delay BPM Sync Enabled", "1");
        document = graphEdit (*document, prefix + "Delay Right Length", "1");
    }
    const auto compiled = compileRuntimePreset (*document, GeneratedAssets {});
    CHECK_FALSE(compiled.preset);
    REQUIRE(compiled.diagnostics.size() == 1);
    CHECK(compiled.diagnostics.front().error
          == RuntimePresetError::EffectStorageLimitExceeded);
    CHECK(compiled.diagnostics.front().effectSlot == 2);
}

TEST_CASE("stateful effects process and reset without audio allocations")
{
    using EffectRack = solstice::synth::EffectRack;
    for (const auto type : {
             solstice::synth::EffectType::NoiseGate,
             solstice::synth::EffectType::RoomReverb,
             solstice::synth::EffectType::BigReverb,
             solstice::synth::EffectType::Phaser,
             solstice::synth::EffectType::Flanger})
    {
        CAPTURE(static_cast<int> (type));
        solstice::synth::EffectRackConfig config;
        config.routing = solstice::synth::EffectRouting::Parallel;
        config.slots[0].type = type;
        config.slots[0].enabled = true;
        std::array<float, 512> left {}, right {}, otherLeft {}, otherRight {};
        left[0] = 1.0F;
        EffectRack rack (config);
        countAllocations = true;
        allocationCount = 0;
        rack.processBlock (left.data(), right.data(),
                           otherLeft.data(), otherRight.data(), left.size());
        rack.reset();
        rack.processBlock (left.data(), right.data(),
                           otherLeft.data(), otherRight.data(), left.size());
        countAllocations = false;
        CHECK(allocationCount == 0);
    }
}

TEST_CASE("feedback rack processes and resets without audio allocations")
{
    using solstice::synth::EffectRack;
    solstice::synth::EffectRackConfig config;
    config.routing = solstice::synth::EffectRouting::MixedFeedback;
    config.feedback = 1.0F;
    config.slots[0] = {
        solstice::synth::EffectType::UtilityGain, true, 0.5F};
    std::array<float, 512> fx1Left {}, fx1Right {}, fx2Left {}, fx2Right {};
    fx1Left[0] = 0.25F;
    fx1Right[0] = -0.125F;
    EffectRack rack (config);
    allocationCount = 0;
    countAllocations = true;
    rack.processBlock (
        fx1Left.data(), fx1Right.data(), fx2Left.data(), fx2Right.data(),
        fx1Left.size());
    rack.reset();
    rack.processBlock (
        fx1Left.data(), fx1Right.data(), fx2Left.data(), fx2Right.data(),
        fx1Left.size());
    countAllocations = false;
    CHECK(allocationCount == 0);
}

TEST_CASE("a silent Utility Gain lane does not require its source asset")
{
    GeneratedAssets assets;
    assets.available = false;
    auto document = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"},
        {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "1"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Effect Routing Type", "1"}
    });
    document = graphEffect (*document, 1, preset::EffectType::UtilityGain);
    document = graphEdit (*document, "Effect 1 Utility Gain", "0");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    CHECK(compiled.diagnostics.empty());
    CHECK(assets.requests == 0);
}

TEST_CASE("a bypassed or zero FX 1 VCA cannot feed FX 2 during Mixed asset reachability")
{
    for (const bool bypass : {false, true})
    {
        CAPTURE(bypass);
        GeneratedAssets assets;
        assets.available = false;
        const auto compiled = compileRuntimePreset (*graphDocument (0x01U, "0", "0", "0", {
            {"Source 1 to Filter 1 Mixer Gain", "0"},
            {"Source 1 to FX 1 Mixer Gain", "1"},
            {"Output to FX 1 Mixer Gain", "0"},
            {"Output to FX 2 Mixer Gain", "1"},
            {"Output to Dry Mixer Gain", "0"},
            {"Effect Routing Type", "0"},
            {"Effects Bypass", bypass ? "1" : "0"}
        }), assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.diagnostics.empty());
        CHECK(assets.requests == 0);
    }
}

TEST_CASE("a silent FX 2 return masks FX 1 assets in Mixed routing")
{
    auto document = graphDocument (0x01U, "0", "0", "0", {
        {"Source 1 to Filter 1 Mixer Gain", "0"},
        {"Source 1 to FX 1 Mixer Gain", "1"},
        {"Output to FX 1 Mixer Gain", "1"},
        {"Output to FX 2 Mixer Gain", "0"},
        {"Output to Dry Mixer Gain", "0"},
        {"Effect Routing Type", "0"}
    });
    document = graphEffect (*document, 7, preset::EffectType::UtilityGain);
    document = graphEdit (*document, "Effect 7 Utility Gain", "0");
    for (const auto routing : {"0", "2"})
    {
        GeneratedAssets assets;
        assets.available = false;
        const auto mixed = compileRuntimePreset (
            *graphEdit (*document, "Effect Routing Type", routing), assets);
        REQUIRE(mixed.preset);
        CHECK(assets.requests == 0);
    }
    for (const auto routing : {"1", "3"})
    {
        GeneratedAssets assets;
        assets.available = false;
        const auto parallel = compileRuntimePreset (
            *graphEdit (*document, "Effect Routing Type", routing), assets);
        CHECK_FALSE(parallel.preset);
        CHECK(assets.requests == 1);
    }
}

TEST_CASE("the compiler accepts all four effect routing modes")
{
    const GeneratedAssets assets;
    for (const auto routing : {"0", "1", "2", "3"})
    {
        CAPTURE(routing);
        const auto compiled = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
            {"Effect Routing Type", routing}
        }), assets);
        REQUIRE(compiled.preset);
        const auto expected = routing == std::string_view {"0"} ? solstice::synth::EffectRouting::Mixed
            : routing == std::string_view {"1"} ? solstice::synth::EffectRouting::Parallel
            : routing == std::string_view {"2"} ? solstice::synth::EffectRouting::MixedFeedback
                                                : solstice::synth::EffectRouting::ParallelFeedback;
        CHECK(compiled.preset->effects.routing == expected);
        CHECK(compiled.preset->effects.feedback == doctest::Approx (0.0F));
    }
    for (const auto routing : {"4", "-1", "1.5"})
    {
        CAPTURE(routing);
        const auto compiled = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
            {"Effect Routing Type", routing}
        }), assets);
        CHECK_FALSE(compiled.preset);
        REQUIRE(compiled.diagnostics.size() == 1);
        CHECK(compiled.diagnostics.front().error == RuntimePresetError::UnsupportedEffectRouting);
        CHECK(compiled.diagnostics.front().effectSlot == 0);
    }
}

TEST_CASE("the compiler clamps effect routing feedback to a unit gain")
{
    const GeneratedAssets assets;
    for (const auto [raw, expected] : {
             std::pair {"-1", 0.0F}, std::pair {"0.5", 0.5F}, std::pair {"2", 1.0F}})
    {
        CAPTURE(raw);
        const auto compiled = compileRuntimePreset (*graphDocument (0x3FU, "1", "1", "0", {
            {"Effect Routing Type", "2"},
            {"Effect Routing Feedback", raw}
        }), assets);
        REQUIRE(compiled.preset);
        CHECK(compiled.preset->effects.feedback == doctest::Approx (expected));
    }
}

TEST_CASE("Utility live adoption and reset allocate no audio-thread memory")
{
    const GeneratedAssets assets;
    auto document = graphEffect (
        *graphDocument (0x02U), 1, preset::EffectType::UtilityGain);
    document = graphEdit (*document, "Effect 1 Utility Gain", "0");
    const auto before = compileRuntimePreset (*document, assets);
    REQUIRE(before.preset);
    document = graphEdit (*document, "Effect 1 Utility Gain", "1");
    const auto after = compileRuntimePreset (*document, assets);
    REQUIRE(after.preset);
    PresetProcessor previous (*before.preset, 48000.0);
    PresetProcessor next (*after.preset, 48000.0);
    StereoBlock output;

    allocationCount = 0;
    countAllocations = true;
    next.adoptVoicesFrom (previous);
    next.processBlock (output, &graphNote, 1);
    next.reset();
    next.processBlock (output);
    countAllocations = false;
    CHECK(allocationCount == 0);
}

TEST_CASE("Utility Gain and output VCAs change output by the stored mappings")
{
    const GeneratedAssets assets;
    auto neutral = graphEffect (*graphDocument (0x02U), 7, preset::EffectType::UtilityGain);
    const auto neutralRender = compileRuntimePreset (*neutral, assets);
    REQUIRE(neutralRender.preset);
    const auto unity = renderGraph (*neutralRender.preset);

    neutral = graphEdit (*neutral, "Effect 7 Utility Gain", "0.25");
    const auto quieter = compileRuntimePreset (*neutral, assets);
    REQUIRE(quieter.preset);
    const auto changed = renderGraph (*quieter.preset);
    const auto expected = std::pow (10.0, (-100.0 + 136.0
                                           * std::pow (
                                               0.25, 1.0 / 2.254249334335327)) / 20.0);
    REQUIRE(hasAudio (unity.left));
    for (std::size_t sample = 0; sample < StereoBlock::frames; ++sample)
        CHECK(changed.left[sample] == doctest::Approx (expected * unity.left[sample]).epsilon (0.0001));

    const auto outputGain = compileRuntimePreset (*graphDocument (0x02U, "1", "0.5"), assets);
    REQUIRE(outputGain.preset);
    const auto vca = renderGraph (*outputGain.preset);
    CHECK(vca.left[graphNote.sampleOffset]
          == doctest::Approx (0.33387048 / 0.9920253 * unity.left[graphNote.sampleOffset]).epsilon (0.0001));
}

TEST_CASE("Utility Pan uses the quartic channel law and moves in the stored direction")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument (0x02U, "0", "1", "0",
        {{"Source 2 Pan", "-1"}}), 7, preset::EffectType::UtilityGain);
    const auto center = compileRuntimePreset (*document, assets);
    REQUIRE(center.preset);
    const auto centered = renderGraph (*center.preset);
    REQUIRE(hasAudio (centered.left));
    REQUIRE_FALSE(hasAudio (centered.right));
    const auto sample = std::find_if (
        centered.left.begin(), centered.left.end(),
        [] (float value) { return std::abs (value) > 0.001F; });
    REQUIRE(sample != centered.left.end());
    const auto sampleIndex =
        static_cast<std::size_t> (sample - centered.left.begin());

    const auto ratio = [] (const double pan)
    {
        constexpr double pi = 3.14159265358979323846;
        const auto curve = [] (const double angle)
        {
            const auto squared = static_cast<float> (angle * angle);
            return static_cast<float> (
                1.0F - squared * (0.510187924F - 0.0425156616F * squared));
        };
        const auto angle = static_cast<float> (
            ((static_cast<float> (pan) + 1.0F) * 0.5F) * static_cast<float> (pi * 0.5));
        constexpr float centerAngle = 0.7853981633974483F;
        return static_cast<double> (curve (angle) / curve (centerAngle));
    };
    const auto renderPan = [&] (const char* value)
    {
        const auto edited = graphEdit (*document, "Effect 7 Utility Pan", value);
        const auto compiled = compileRuntimePreset (*edited, assets);
        REQUIRE(compiled.preset);
        return renderGraph (*compiled.preset);
    };
    const auto left = renderPan ("-0.5");
    const auto right = renderPan ("0.5");
    const auto end = renderPan ("1");
    CHECK(left.left[sampleIndex]
          == doctest::Approx (ratio (-0.5) * centered.left[sampleIndex]).epsilon (1e-6));
    CHECK(right.left[sampleIndex]
          == doctest::Approx (ratio (0.5) * centered.left[sampleIndex]).epsilon (1e-6));
    CHECK(std::abs (left.left[sampleIndex]) > std::abs (centered.left[sampleIndex]));
    CHECK(std::abs (right.left[sampleIndex]) < std::abs (centered.left[sampleIndex]));
    CHECK(std::abs (end.left[sampleIndex]) < 1e-6F);
}

TEST_CASE("Utility applies width before output selection and phase")
{
    const GeneratedAssets assets;
    auto document = graphEffect (*graphDocument (0x02U, "0", "1", "0",
        {{"Source 2 Pan", "-1"}}), 7, preset::EffectType::UtilityGain);
    const auto neutral = compileRuntimePreset (*document, assets);
    REQUIRE(neutral.preset);
    const auto input = renderGraph (*neutral.preset);
    REQUIRE(hasAudio (input.left));
    REQUIRE_FALSE(hasAudio (input.right));

    document = graphEdit (*document, "Effect 7 Utility Width", "1");
    document = graphEdit (*document, "Effect 7 Utility Output Config", "1");
    document = graphEdit (*document, "Effect 7 Utility Phase Shift R", "1");
    const auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto output = renderGraph (*compiled.preset);
    float error = 0.0F;
    for (std::size_t sample = 0; sample < StereoBlock::frames; ++sample)
        error = std::max (error, std::abs (output.left[sample] - 1.5F * input.left[sample]));
    CHECK(error < 1e-6F);
    CHECK(std::equal (output.left.begin(), output.left.end(), output.right.begin(),
                      [] (float left, float right) { return left == -right; }));
}

TEST_CASE("Dry output bypasses the effect rack")
{
    const GeneratedAssets assets;
    const auto reference = graphDocument (0x02U, "1", "0", "1");
    auto dry = graphEffect (*reference, 1, preset::EffectType::UtilityGain);
    dry = graphEdit (*dry, "Effect 1 Utility Gain", "0");
    const auto bypassed = compileRuntimePreset (*dry, assets);
    REQUIRE(bypassed.preset);
    REQUIRE(bypassed.preset->effects.slots[0].enabled);
    const auto output = renderGraph (*bypassed.preset);
    const auto dryReference = compileRuntimePreset (*reference, assets);
    REQUIRE(dryReference.preset);
    CHECK(output.left == renderGraph (*dryReference.preset).left);

    auto withFx = graphEdit (*dry, "Source 2 to FX 1 Mixer Gain", "1");
    const auto affected = compileRuntimePreset (*withFx, assets);
    REQUIRE(affected.preset);
    CHECK(renderGraph (*affected.preset).left == output.left);
}

TEST_CASE("the graph owns its configuration and repeats fixed blocks without allocation")
{
    GeneratedAssets assets;
    auto document = graphDocument (0x3FU, "1", "1", "0", {
        {"Source 2 Filter Enabled", "1"}, {"Source 2 Filter Type", "6"},
        {"Filter 1 Enabled", "1"}, {"Filter 1 Type", "10"},
        {"Filter 2 Enabled", "1"}, {"Filter 2 Type", "6"},
        {"Filter 2 Comb Feedback", "0.75"},
        {"Effect 7 Type", "16"}, {"Effect 7 Enabled", "1"}
    });
    document = graphEffect (*document, 1, preset::EffectType::Bitcrusher);
    document = graphEffect (*document, 2, preset::EffectType::SimpleDist);
    document = graphEffect (*document, 3, preset::EffectType::Eq);
    document = graphEffect (*document, 4, preset::EffectType::Filter);
    document = graphEffect (*document, 5, preset::EffectType::RoomReverb);
    document = graphEffect (*document, 6, preset::EffectType::Chorus);
    auto compiled = compileRuntimePreset (*document, assets);
    REQUIRE(compiled.preset);
    const auto expected = renderGraph (*compiled.preset);
    PresetProcessor processor (*compiled.preset, 48000.0);
    compiled.preset.reset();
    assets.region = {};
    constexpr MidiEvent off {MidiEvent::Type::NoteOff, 80, 60, 0};
    const auto run = [&]
    {
        std::array<StereoBlock, 2> blocks;
        allocationCount = 0;
        countAllocations = true;
        processor.processBlock (blocks[0], &graphNote, 1);
        processor.processBlock (blocks[1], &off, 1);
        countAllocations = false;
        CHECK(allocationCount == 0);
        return blocks;
    };
    const auto first = run();
    CHECK(first[0].left == expected.left);
    CHECK(first[0].right == expected.right);
    REQUIRE(hasAudio (first[1].left));
    processor.reset();
    const auto second = run();
    for (std::size_t i = 0; i < first.size(); ++i)
    {
        CHECK(first[i].left == second[i].left);
        CHECK(first[i].right == second[i].right);
    }
}

TEST_CASE("route groups read each destination in document order")
{
    using solstice::synth::RuntimeModulationDestination;
    using solstice::synth::RuntimeModulationRoute;
    const auto positions = [] (const solstice::synth::RuntimeRouteGroups& groups,
                               const RuntimeModulationDestination destination)
    {
        std::vector<std::size_t> result;
        for (auto position = groups.begin (destination);
             position < groups.end (destination); ++position)
            result.push_back (groups.route (position));
        return result;
    };
    std::array<RuntimeModulationRoute, 5> routes {};
    routes[0].destination = RuntimeModulationDestination::SourceLevel;
    routes[1].destination = RuntimeModulationDestination::Filter1Cutoff;
    routes[2].destination = RuntimeModulationDestination::SourceLevel;
    routes[3].destination = RuntimeModulationDestination::SourcePan;
    routes[4].destination = RuntimeModulationDestination::SourceLevel;
    solstice::synth::RuntimeRouteGroups groups;
    CHECK(groups.begin (RuntimeModulationDestination::SourceLevel)
          == groups.end (RuntimeModulationDestination::SourceLevel));
    groups.build (routes.data(), routes.size());

    CHECK(positions (groups, RuntimeModulationDestination::SourceLevel)
          == std::vector<std::size_t> {0, 2, 4});
    CHECK(positions (groups, RuntimeModulationDestination::Filter1Cutoff)
          == std::vector<std::size_t> {1});
    CHECK(positions (groups, RuntimeModulationDestination::SourcePan)
          == std::vector<std::size_t> {3});
    CHECK(positions (groups, RuntimeModulationDestination::SourceFine).empty());

    const auto outside = static_cast<RuntimeModulationDestination> (256);
    CHECK(positions (groups, outside).empty());
    routes[1].destination = outside;
    groups.build (routes.data(), routes.size());
    CHECK(positions (groups, RuntimeModulationDestination::SourceFine)
          == std::vector<std::size_t> {0, 1, 2, 3, 4});

    // A route table larger than the group table keeps one scan of every route.
    std::vector<RuntimeModulationRoute> many (solstice::synth::maxRuntimeRoutes + 1);
    groups.build (many.data(), many.size());
    CHECK(positions (groups, RuntimeModulationDestination::SourceFine).size() == many.size());
    CHECK(groups.route (7) == 7);

    many.pop_back();
    groups.build (many.data(), many.size());
    CHECK(positions (groups, RuntimeModulationDestination::OutputFx1).size() == many.size());
    CHECK(positions (groups, RuntimeModulationDestination::SourceFine).empty());
    groups.build (nullptr, 0);
    CHECK(positions (groups, RuntimeModulationDestination::OutputFx1).empty());

    routes[0].destination = RuntimeModulationDestination::ChorusDepth;
    routes[1].destination = RuntimeModulationDestination::ChorusStereoWidth;
    routes[2].destination = RuntimeModulationDestination::EffectRoutingFeedback;
    routes[3].destination = RuntimeModulationDestination::ChorusDepth;
    routes[4].destination = RuntimeModulationDestination::EffectRoutingFeedback;
    groups.build (routes.data(), routes.size());
    CHECK(positions (groups, RuntimeModulationDestination::ChorusDepth) == std::vector<std::size_t> {0, 3});
    CHECK(positions (groups, RuntimeModulationDestination::ChorusStereoWidth) == std::vector<std::size_t> {1});
    CHECK(positions (groups, RuntimeModulationDestination::EffectRoutingFeedback) == std::vector<std::size_t> {2, 4});
}

TEST_CASE("audio thread finite test matches std::isfinite")
{
    using solstice::synth::detail::isFinite;
    for (const auto value : {0.0F, -0.0F, 1.0e-40F, -3.5F,
                             std::numeric_limits<float>::denorm_min(),
                             -std::numeric_limits<float>::denorm_min(),
                             std::numeric_limits<float>::min(),
                             std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::infinity(),
                             -std::numeric_limits<float>::infinity(),
                             std::numeric_limits<float>::quiet_NaN()})
        CHECK(isFinite (value) == std::isfinite (value));
    for (const auto value : {0.0, -0.0, 1.0e-300, -3.5,
                             std::numeric_limits<double>::denorm_min(),
                             -std::numeric_limits<double>::denorm_min(),
                             std::numeric_limits<double>::min(),
                             std::numeric_limits<double>::max(),
                             std::numeric_limits<double>::lowest(),
                             std::numeric_limits<double>::infinity(),
                             -std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()})
        CHECK(isFinite (value) == std::isfinite (value));
}

TEST_CASE("mixer gain table matches the pow formula across a sweep")
{
    // The table must give the same gains as the pow curve that it replaces.
    const auto reference = [] (const float value)
    {
        if (! std::isfinite (value))
            return 0.0F;
        constexpr int lastIndex = 127;
        const auto position = std::clamp (static_cast<double> (value), 0.0, 1.0) * lastIndex;
        const auto index = static_cast<int> (position);
        const auto gain = [] (const int sample)
        {
            const double minGain = std::pow (10.0, -0.6);
            return (std::pow (10.0, -0.6 * (1.0 - static_cast<double> (sample) / lastIndex))
                    - minGain) / (1.0 - minGain);
        };
        const auto lower = gain (index);
        const auto upper = gain (std::min (index + 1, lastIndex));
        return static_cast<float> (lower + (upper - lower) * (position - index));
    };
    for (int step = -10; step <= 1010; ++step)
    {
        const auto value = static_cast<float> (step) / 1000.0F;
        CHECK(solstice::synth::mixerGain (value) == reference (value));
    }
    CHECK(solstice::synth::mixerGain (std::numeric_limits<float>::quiet_NaN()) == 0.0F);
    CHECK(solstice::synth::mixerGain (std::numeric_limits<float>::infinity()) == 0.0F);
    CHECK(solstice::synth::mixerGain (-std::numeric_limits<float>::infinity()) == 0.0F);
}

