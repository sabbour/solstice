#include <doctest/doctest.h>

#include "MidiTransformer.h"
#include "PresetProcessorAdapter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <vector>

namespace
{
using namespace solstice::synth;
thread_local bool countAllocations = false;
thread_local std::size_t allocationCount = 0;
}

void* operator new (std::size_t size)
{
    if (countAllocations) ++allocationCount;
    if (auto* memory = std::malloc (std::max (size, std::size_t {1}))) return memory;
    throw std::bad_alloc {};
}
void* operator new[] (std::size_t size) { return ::operator new (size); }
void operator delete (void* memory) noexcept { std::free (memory); }
void operator delete[] (void* memory) noexcept { ::operator delete (memory); }
void operator delete (void* memory, std::size_t) noexcept { ::operator delete (memory); }
void operator delete[] (void* memory, std::size_t) noexcept { ::operator delete (memory); }
void* operator new (std::size_t size, std::align_val_t alignment)
{
    if (countAllocations) ++allocationCount;
    if (auto* memory = _aligned_malloc (std::max (size, std::size_t {1}), static_cast<std::size_t> (alignment)))
        return memory;
    throw std::bad_alloc {};
}
void* operator new[] (std::size_t size, std::align_val_t alignment) { return ::operator new (size, alignment); }
void operator delete (void* memory, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete[] (void* memory, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete (void* memory, std::size_t, std::align_val_t) noexcept { _aligned_free (memory); }
void operator delete[] (void* memory, std::size_t, std::align_val_t) noexcept { _aligned_free (memory); }

namespace
{
struct Result
{
    std::uint64_t frame = 0;
    MidiEvent event;
};

struct Harness
{
    MidiTransformer transformer;
    PerformanceConfig config;
    std::array<Result, 256> output {};
    std::size_t count = 0;
    std::uint64_t frame = 0;
    std::uint64_t block = 0;
    double tempo = 120.0;

    void begin (std::uint64_t at = 0)
    {
        block = at;
        transformer.beginBlock (48000.0, tempo, config, at, [this] (const MidiEvent& event) { save (event); });
    }
    void save (const MidiEvent& event)
    {
        if (count < output.size())
            output[count++] = {block + event.sampleOffset, event};
    }
    void input (const MidiEvent& event)
    {
        transformer.input (event, [this] (const MidiEvent& value) { save (value); });
    }
    void run (std::uint64_t until)
    {
        while (frame < until)
        {
            transformer.frame (frame, [this] (const MidiEvent& event) { save (event); });
            ++frame;
        }
    }
    std::vector<Result> notes (int layer = -2) const
    {
        std::vector<Result> result;
        for (std::size_t i = 0; i < count; ++i)
            if (output[i].event.type == MidiEvent::Type::NoteOn
                || output[i].event.type == MidiEvent::Type::NoteOff)
                if (layer == -2 || output[i].event.performanceLayer == layer)
                    result.push_back (output[i]);
        return result;
    }
};

MidiEvent note (std::size_t at, int pitch, int velocity = 96, int channel = 2)
{
    MidiEvent event;
    event.sampleOffset = at;
    event.note = pitch;
    event.velocity = velocity;
    event.channel = channel;
    event.stream = 0;
    return event;
}

MidiEvent off (std::size_t at, int pitch, int velocity = 80, int channel = 2)
{
    auto event = note (at, pitch, velocity, channel);
    event.type = MidiEvent::Type::NoteOff;
    return event;
}

MidiEvent gesture (MidiEvent::Type type, int value, std::size_t at = 0, int channel = 2)
{
    MidiEvent event;
    event.type = type;
    event.value = value;
    event.controller = type == MidiEvent::Type::ControlChange ? 74 : 0;
    event.sampleOffset = at;
    event.channel = channel;
    return event;
}

PerformanceConfig chords (bool arp = false)
{
    PerformanceConfig config;
    config.chords.enabled = true;
    config.chords.root = 0;
    config.chords.scale = PerformanceScale::Major;
    config.chords.shapes.fill (ChordShape::Triad);
    config.chords.bass = false;
    config.arpeggiator = arp;
    config.layers[0].hits = 24;
    config.layers[0].rate = 8;
    config.layers[0].feel = ArpFeel::Straight;
    config.layers[0].order = ArpOrder::Up;
    return config;
}

TEST_CASE("the performance grid shares the modulation divisions and rejects invalid timing")
{
    for (std::size_t index = 0; index < performanceDivisions.size(); ++index)
    {
        const auto& division = performanceDivisions[index];
        CHECK(modulationSyncBeats (static_cast<double> (index) / 16.0)
              == static_cast<double> (division.numerator) / division.denominator);
    }
    auto config = chords (true);
    CHECK(validPerformanceConfig (config));
    config.layers[0].fineSubdivision = 17;
    CHECK_FALSE(validPerformanceConfig (config));
    config.layers[0].fineSubdivision = -1;
    config.layers[0].rate = 3;
    CHECK_FALSE(validPerformanceConfig (config));
}

TEST_CASE("Smart Chords share tones and preserve independent MPE channels")
{
    Harness h;
    h.config = chords();
    h.begin();
    h.input (note (0, 60, 96));
    h.input (note (0, 64, 70));
    const auto initial = h.notes();
    REQUIRE(initial.size() == 4);
    CHECK(initial[0].event.note == 60);
    CHECK(initial[1].event.note == 64);
    CHECK(initial[2].event.note == 67);
    CHECK(initial[3].event.note == 71);
    const auto shared = initial[1].event.performanceSerial;
    h.input (gesture (MidiEvent::Type::ChannelPressure, 90));
    h.input (off (0, 60, 81));
    const auto released = h.notes();
    REQUIRE(released.size() == 5);
    CHECK(released[4].event.note == 60);
    h.input (note (0, 60, 100, 3));
    h.input (off (0, 64, 70));
    const auto end = h.notes();
    bool sharedRelease = false;
    bool independent = false;
    for (const auto& entry : end)
    {
        if (entry.event.type == MidiEvent::Type::NoteOff && entry.event.performanceSerial == shared)
            sharedRelease = true;
        if (entry.event.type == MidiEvent::Type::NoteOn && entry.event.channel == 3
            && entry.event.note == 60 && entry.event.velocity == 100)
            independent = true;
    }
    CHECK(sharedRelease);
    CHECK(independent);
    CHECK_FALSE(h.transformer.limitReached());
}

TEST_CASE("Smart Chords use bass and exact full and reverse Strum")
{
    for (const int strum : {-100, 0, 100})
    {
        Harness h;
        h.config = chords();
        h.config.chords.root = 9;
        h.config.chords.scale = PerformanceScale::Minor;
        h.config.chords.bass = true;
        h.config.chords.strum = strum;
        h.config.chords.subdivision = 0;
        h.begin();
        h.input (note (0, 57));
        h.run (600);
        const auto result = h.notes();
        REQUIRE(result.size() == 4);
        const std::array<int, 4> forward {{45, 57, 60, 64}};
        const std::array<int, 4> reverse {{64, 60, 57, 45}};
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            CHECK(result[i].event.note == (strum < 0 ? reverse[i] : forward[i]));
            CHECK(result[i].frame == (strum == 0 ? 0 : i == 0 ? 0 : i == 1 ? 188 : i == 2 ? 375 : 563));
        }
    }
    Harness h;
    h.config = chords();
    h.config.chords.strum = 100;
    h.config.chords.subdivision = 0;
    h.begin();
    h.input (note (0, 60));
    h.run (187);
    h.input (off (187, 60));
    h.run (400);
    CHECK(h.notes().size() == 2);
}

TEST_CASE("Auto Invert selects the nearest upward voicing")
{
    Harness h;
    h.config = chords();
    h.config.chords.invert = true;
    h.begin();
    h.input (note (0, 67));
    h.input (note (0, 60));
    const auto notes = h.notes();
    REQUIRE(notes.size() == 5);
    CHECK(notes[0].event.note == 67);
    CHECK(notes[1].event.note == 71);
    CHECK(notes[2].event.note == 74);
    CHECK(notes[3].event.note == 72);
    CHECK(notes[4].event.note == 76);
}

TEST_CASE("the arpeggiator preserves rational timing across block splits and tempo changes")
{
    for (const std::size_t split : {511U, 512U, 513U})
    {
        Harness h;
        h.config = chords (true);
        h.begin();
        if (split == 511)
        {
            h.run (511);
            h.begin (511);
            h.input (note (0, 60));
        }
        else
        {
            h.run (511);
            h.input (note (511, 60));
        }
        h.run (split);
        h.begin (split);
        if (split < 512)
        {
            h.run (512);
            h.begin (512);
        }
        h.run (6511);
        h.tempo = 60.0;
        h.begin (6511);
        h.run (43000);
        const auto result = h.notes (0);
        REQUIRE(result.size() >= 5);
        CHECK(result[0].frame == 511);
        CHECK(result[0].event.note == 60);
        CHECK(result[1].frame == 6511);
        CHECK(result[2].frame == 18511);
        CHECK(result[2].event.note == 64);
        CHECK(result[3].frame == 30511);
        CHECK(result[4].frame == 42511);
        CHECK(result[4].event.note == 67);
    }
}

TEST_CASE("fine arpeggiator steps and free timing keep their exact frames")
{
    for (const bool sync : {true, false})
    {
        Harness h;
        h.config = chords (true);
        h.config.sync = sync;
        h.config.layers[0].fineSubdivision = 0;
        h.begin();
        h.input (note (0, 60));
        h.run (375);
        h.tempo = 60.0;
        h.begin (375);
        h.run (1000);
        const auto result = h.notes (0);
        REQUIRE(result.size() >= 7);
        CHECK(result[0].frame == 0);
        CHECK(result[2].frame == 188);
        CHECK(result[4].frame == 375);
        CHECK(result[6].frame == (sync ? 750 : 563));
    }
}

TEST_CASE("Basic Triplets uses three independent clocks and only hits advance a cursor")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].feel = ArpFeel::Triplet;
    h.config.layers[1].hits = 12;
    h.config.layers[1].offset = 1;
    h.begin();
    h.input (note (0, 60));
    h.run (18001);
    const auto first = h.notes (0);
    const auto second = h.notes (1);
    REQUIRE(first.size() >= 5);
    REQUIRE(second.size() >= 3);
    CHECK(first[0].frame == 0);
    CHECK(first[2].frame == 8000);
    CHECK(first[4].frame == 16000);
    CHECK(second[0].frame == 6000);
    CHECK(second[1].frame == 9000);
    CHECK(second[2].frame == 18000);
    CHECK(second[0].event.note == 60);
    CHECK(h.notes (2).empty());
    CHECK(first[0].event.performanceSerial != second[0].event.performanceSerial);
}

TEST_CASE("a silent layer keeps its phase until Hits are enabled")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[1].offset = 1;
    h.begin();
    h.input (note (0, 60));
    h.run (6000);
    h.config.layers[1].hits = 12;
    h.begin (6000);
    h.run (12001);
    const auto layer = h.notes (1);
    REQUIRE(layer.size() >= 2);
    CHECK(layer[0].frame == 6000);
    CHECK(layer[1].frame == 9000);
}

TEST_CASE("Hold, zero Hits and reset cancel their own strikes")
{
    Harness h;
    h.config = chords (true);
    h.config.hold = true;
    h.begin();
    h.input (note (0, 60));
    h.run (12500);
    h.input (off (12500, 60));
    h.run (13000);
    CHECK(h.notes (0).size() == 3);
    h.config.hold = false;
    h.begin (13000);
    h.run (24000);
    CHECK(h.notes (0).size() == 4);
    h.config.hold = true;
    h.begin (24000);
    h.input (note (0, 60));
    h.run (24001);
    h.config.layers[0].hits = 0;
    h.begin (24001);
    h.run (36000);
    CHECK(h.notes (0).size() == 6);
    h.input (gesture (MidiEvent::Type::Reset, 0));
    h.run (48000);
    CHECK(h.notes (0).size() == 6);
}

TEST_CASE("coincident layers own distinct strikes and independent gates")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[1].hits = 24;
    h.config.layers[1].rate = 8;
    h.config.layers[1].gate = 100;
    h.begin();
    h.input (note (0, 60));
    h.run (12001);
    const auto first = h.notes (0);
    const auto second = h.notes (1);
    REQUIRE(first.size() >= 3);
    REQUIRE(second.size() >= 3);
    CHECK(first[0].frame == second[0].frame);
    CHECK(first[0].event.note == second[0].event.note);
    CHECK(first[0].event.performanceSerial != second[0].event.performanceSerial);
    CHECK(first[1].frame == 6000);
    CHECK(second[1].frame == 12000);
    CHECK(second[1].event.performanceSerial == second[0].event.performanceSerial);
    CHECK(second[2].frame == 12000);
    CHECK(second[2].event.performanceSerial != second[0].event.performanceSerial);
}

TEST_CASE("a generated voice has a distinct serial and an exact release")
{
    RuntimePreset runtime;
    runtime.sources[0].enabled = true;
    runtime.sources[0].sends[4] = 1.0F;
    runtime.outputGains[2] = 1.0F;
    runtime.presetGain = 1.0F;
    PresetProcessor processor (runtime, 48000.0);
    PerformanceSnapshot performance;
    performance.config = chords (true);
    performance.config.layers[0].gate = 100;
    performance.config.layers[1].hits = 24;
    performance.config.layers[1].rate = 8;
    performance.config.layers[1].order = ArpOrder::Up;
    StereoBlock block;
    const auto event = note (0, 60);
    processor.processBlock (block, &event, 1, 1, performance);
    allocationCount = 0;
    countAllocations = true;
    for (int i = 0; i < 100; ++i)
        processor.processBlock (block, nullptr, 0, 512, performance);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(std::any_of (block.left.begin(), block.left.end(), [] (float sample) { return sample != 0.0F; }));
    CHECK_FALSE(processor.performanceLimitReached());
}

TEST_CASE("bypass is exact and generated strikes reapply the held finger gesture")
{
    Harness direct;
    direct.begin();
    auto event = note (7, 60);
    direct.input (event);
    REQUIRE(direct.count == 1);
    CHECK(direct.output[0].event.type == event.type);
    CHECK(direct.output[0].event.note == event.note);
    CHECK(direct.output[0].event.velocity == event.velocity);
    CHECK(direct.output[0].event.performanceSerial == 0);

    Harness h;
    h.config = chords (true);
    h.begin();
    h.input (gesture (MidiEvent::Type::ChannelPressure, 90));
    h.input (note (0, 60));
    h.run (6001);
    h.input (gesture (MidiEvent::Type::ChannelPressure, 100, 6001));
    h.run (12001);
    REQUIRE(h.count >= 6);
    CHECK(h.output[0].event.type == MidiEvent::Type::ChannelPressure);
    CHECK(h.output[2].event.type == MidiEvent::Type::ChannelPressure);
    CHECK(h.output[2].event.value == 90);
    CHECK(h.output[2].event.performanceSerial == h.output[1].event.performanceSerial);
    const auto last = h.output[h.count - 1].event;
    CHECK(last.type == MidiEvent::Type::ChannelPressure);
    CHECK(last.value == 100);
    CHECK(last.performanceSerial != 0);
}

TEST_CASE("Swing preserves each pair")
{
    Harness h;
    h.config = chords (true);
    h.config.swing = 50;
    h.begin();
    h.input (note (0, 60));
    h.run (48001);
    const auto result = h.notes (0);
    REQUIRE(result.size() >= 8);
    CHECK(result[0].frame == 0);
    CHECK(result[2].frame == 15000);
    CHECK(result[4].frame == 24000);
    CHECK(result[6].frame == 39000);
}

TEST_CASE("the audio callback allocates nothing and refuses a seventeenth key")
{
    Harness h;
    h.config = chords (true);
    h.begin();
    h.input (note (0, 60));
    h.run (10);
    allocationCount = 0;
    countAllocations = true;
    h.run (1000);
    for (int i = 1; i < 17; ++i)
        h.input (note (1000, 60 + i));
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(h.transformer.limitReached());
}
}
