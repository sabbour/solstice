#include <doctest/doctest.h>

#include "SourceProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace
{
using solstice::synth::MidiEvent;
using solstice::synth::Processor;
using solstice::synth::SourceProcessor;
using solstice::synth::SourceProcessorConfig;
using solstice::synth::SourceType;

struct Render
{
    std::vector<float> left;
    std::vector<float> right;
};

double rms (const std::vector<float>& samples)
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

Render render (
    const SourceProcessorConfig& config,
    const std::vector<MidiEvent>& events,
    const std::size_t sampleCount)
{
    SourceProcessor concrete;
    Processor& processor = concrete;
    processor.prepare (48000.0);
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
} // namespace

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
    CHECK(rms (output.right) == 0.0);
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
