#include <doctest/doctest.h>

#include "MidiTransformer.h"
#include "Preset.h"
#include "PresetProcessorAdapter.h"
#include "RuntimePreset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <memory>
#include <new>
#include <string>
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
    // The DAW beat at frame 0. A playing transport reports ppqOrigin + frame * tempo / (60 * 48000).
    bool playing = false;
    double ppqOrigin = 0.0;
    std::uint64_t entered = ~std::uint64_t {0};

    void begin (std::uint64_t at = 0)
    {
        block = at;
        entered = at;
        const PerformanceTransport transport {playing, ppqOrigin + static_cast<double> (at) * tempo / 2880000.0};
        transformer.beginBlock (48000.0, tempo, config, transport, at, [this] (const MidiEvent& event) { save (event); });
    }
    // Runs whole host blocks of blockSize frames from frame 0, with a new block entry at each boundary.
    void play (std::uint64_t until, std::uint64_t blockSize = 512)
    {
        while (frame < until)
        {
            if (frame % blockSize == 0 && entered != frame)
                begin (frame);
            transformer.frame (frame, [this] (const MidiEvent& event) { save (event); });
            ++frame;
        }
    }
    // Enters the block that holds at, if needed, and plays the key at its exact frame.
    void key (const MidiEvent& event, std::uint64_t at, std::uint64_t blockSize = 512)
    {
        if (at % blockSize == 0 && entered != at)
            begin (at);
        auto value = event;
        value.sampleOffset = static_cast<std::size_t> (at - block);
        input (value);
    }
    std::vector<std::uint64_t> strikes() const
    {
        std::vector<std::uint64_t> result;
        for (std::size_t i = 0; i < count; ++i)
            if (output[i].event.type == MidiEvent::Type::NoteOn && output[i].event.velocity > 0)
                result.push_back (output[i].frame);
        return result;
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

MidiEvent raised (std::size_t at, int pitch, int velocity = 96, int channel = 2)
{
    auto event = note (at, pitch, velocity, channel);
    event.tuningCents = 50;
    return event;
}

MidiEvent maqam (std::size_t at, int pitch, const TuningSettings& tuning,
                 int velocity = 96, int channel = 2)
{
    auto event = note (at, pitch, velocity, channel);
    event.hasTuningTable = true;
    event.tuningCentsTable = tuning.cents;
    event.tuningCents = tuning.cents[static_cast<std::size_t> (pitch % 12)];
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

std::string connection (const std::string& source, const std::string& destination,
                        const std::string& weight = "1", const std::string& coefficient = "0")
{
    return "    <CONNECTION source=\"" + source + "\" dest=\"" + destination
        + "\" weight=\"" + weight + "\">\r\n      <CURVE_STATE>\r\n"
        + "        <NODE x=\"0\" y=\"0\" coef=\"" + coefficient + "\"/>\r\n"
        + "        <NODE x=\"1\" y=\"1\" coef=\"0\"/>\r\n"
        + "      </CURVE_STATE>\r\n    </CONNECTION>\r\n";
}

std::string performancePreset (const std::string& routes)
{
    auto baseline = solstice::preset::baseline();
    const auto set = [&] (const std::string& id, const char* value)
    {
        const auto entry = std::find_if (baseline.parameters.begin(), baseline.parameters.end(),
            [&] (const auto& parameter) { return parameter.id == id; });
        REQUIRE(entry != baseline.parameters.end());
        entry->defaultToken = value;
    };
    set ("Source 1 Type", "2");
    set ("Source 1 Level", "0");
    set ("Source 1 to Dry Mixer Gain", "1");
    set ("Output to Dry Mixer Gain", "1");
    set ("Effect 7 Type", "4");
    set ("Effect 7 Enabled", "1");
    auto bytes = solstice::preset::emitCanonical (baseline, "00000000000000000000000000000001");
    const auto first = bytes.find ("<MODMATRIX>");
    const auto last = bytes.find ("</MODMATRIX>", first);
    REQUIRE(first != std::string::npos);
    REQUIRE(last != std::string::npos);
    bytes.replace (first + std::string_view {"<MODMATRIX>"}.size(),
        last - first - std::string_view {"<MODMATRIX>"}.size(), "\r\n" + routes);
    return bytes;
}

struct EmptyAssets final : AssetResolver
{
    const DecodedWavetable* resolveWavetable (std::string_view) const override { return nullptr; }
    ResolvedSample resolveSample (std::string_view) const override { return {}; }
};

std::unique_ptr<RuntimePreset> runtimeFixture (const float base = 0.0F, const bool chorus = false)
{
    auto runtime = std::make_unique<RuntimePreset>();
    auto& source = runtime->sources[0];
    source.enabled = true;
    source.sends[chorus ? 3 : 4] = 1.0F;
    source.sendValues = source.sends;
    source.config.level = 1.0F;
    source.config.performance.normalizedLevel = 1.0F;
    runtime->outputGains[chorus ? 1 : 2] = 1.0F;
    runtime->outputValues[chorus ? 1 : 2] = 1.0F;
    if (chorus)
    {
        auto& effect = runtime->effects.slots[6];
        effect.type = EffectType::Chorus;
        effect.enabled = true;
        effect.chorus.dryWet = base;
    }
    return runtime;
}

void addMacro (RuntimePreset& runtime, const RuntimeModulationSource source,
               const RuntimeModulationDestination destination, const float weight,
               const std::size_t target = 0, const float coefficient = 0.0F)
{
    const std::array<ModulationCurveInput, 2> points {{{0.0F, 0.0F, coefficient}, {1.0F, 1.0F, 0.0F}}};
    const auto curve = compileModulationCurve (points.data(), points.size());
    REQUIRE(curve.valid());
    runtime.modulationRoutes[runtime.modulationRouteCount++] = {
        source, destination, target, weight, curve.curve, 0, 0, false,
        compileMacroRoute (source, destination)};
}

std::vector<StereoBlock> play (const RuntimePreset& runtime,
    const PerformanceSnapshot& performance, const int voices)
{
    auto processor = std::make_unique<PresetProcessor> (runtime, 48000.0);
    std::vector<StereoBlock> output (8);
    std::array<MidiEvent, 3> events {note (0, 60, 96, 2), note (0, 64, 96, 3), note (0, 67, 96, 4)};
    for (std::size_t block = 0; block < output.size(); ++block)
        processor->processBlock (output[block], block == 0 ? events.data() : nullptr,
            block == 0 ? static_cast<std::size_t> (voices) : 0, StereoBlock::frames, performance);
    return output;
}

void sameAudio (const std::vector<StereoBlock>& a, const std::vector<StereoBlock>& b)
{
    for (std::size_t block = 0; block < a.size(); ++block)
    {
        CHECK(a[block].left == b[block].left);
        CHECK(a[block].right == b[block].right);
    }
}

void impulse (StereoBlock& input, std::size_t frame = 0)
{
    input = {};
    input.left[frame] = 0.75F;
    input.right[frame] = -0.25F;
}

void rackBlock (EffectRack& rack, StereoBlock& input, double tempo = 120.0)
{
    StereoBlock fx2;
    rack.processBlock (input.left.data(), input.right.data(), fx2.left.data(), fx2.right.data(),
        StereoBlock::frames, tempo);
    rack.processPerformance (input.left.data(), input.right.data(), StereoBlock::frames, tempo);
}

double peak (const StereoBlock& output)
{
    double value = 0.0;
    for (std::size_t frame = 0; frame < StereoBlock::frames; ++frame)
        value = std::max (value, std::max (static_cast<double> (std::abs (output.left[frame])),
            static_cast<double> (std::abs (output.right[frame]))));
    return value;
}

TEST_CASE("performance pads bypass exactly and process the stereo sum in row order")
{
    RuntimeEffectChain chain;
    chain.routing = EffectRouting::Parallel;
    chain.slots[6].type = EffectType::UtilityGain;
    chain.slots[6].enabled = true;
    chain.slots[6].utilityGain = 0.0F;
    const auto saved = chain.slots;
    EffectRack rack (chain);
    auto config = chords();
    CHECK_FALSE(config.audioEffects);
    config.pads[0].contact = true;
    config.pads[0].x = 0.3F;
    rack.setPerformance (config);
    StereoBlock input;
    impulse (input);
    const auto direct = input;
    rackBlock (rack, input);
    CHECK(input.left == direct.left);
    CHECK(input.right == direct.right);

    config.audioEffects = true;
    rack.setPerformance (config);
    impulse (input);
    rackBlock (rack, input);
    CHECK(input.left != direct.left);
    CHECK(input.right != direct.right);
    CHECK(std::memcmp (chain.slots.data(), saved.data(), sizeof saved) == 0);

    EffectRack held (chain);
    config.pads[0].contact = false;
    config.pads[1].hold = true;
    config.pads[1].x = 0.8F;
    config.pads[1].y = 0.5F;
    held.setPerformance (config);
    impulse (input);
    rackBlock (held, input);
    const auto withReverb = input;
    CHECK(withReverb.left != direct.left);
    CHECK(withReverb.right != direct.right);
    config.pads[1].hold = false;
    held.setPerformance (config);
    impulse (input);
    rackBlock (held, input);
    CHECK(input.left == direct.left);
    CHECK(input.right == direct.right);
    config.pads[1].hold = true;
    held.setPerformance (config);
    impulse (input);
    rackBlock (held, input);
    CHECK(peak (input) > 0.0);
}

TEST_CASE("performance pads retain held coordinates and reject invalid assignments without changing sound")
{
    RuntimeEffectChain chain;
    chain.routing = EffectRouting::Parallel;
    EffectRack a (chain), b (chain);
    PerformanceConfig config;
    config.audioEffects = true;
    config.pads[0].contact = true;
    config.pads[0].x = 0.25F;
    config.pads[0].y = 0.35F;
    a.setPerformance (config);
    b.setPerformance (config);
    config.pads[0].contact = false;
    config.pads[0].hold = true;
    a.setPerformance (config);
    b.setPerformance (config);
    auto invalid = config;
    invalid.pads[0].x = 0.9F;
    invalid.pads[1].effect = PerformanceEffect::LowPass;
    CHECK_FALSE(validPerformanceConfig (invalid));
    a.setPerformance (invalid);
    invalid = config;
    invalid.pads[2].y = std::numeric_limits<float>::infinity();
    CHECK_FALSE(validPerformanceConfig (invalid));
    a.setPerformance (invalid);
    config.pads[0].x = 0.9F;
    config.pads[0].y = 0.1F;
    a.setPerformance (config);
    for (std::size_t block = 0; block < 3; ++block)
    {
        StereoBlock x, y;
        impulse (x, 13);
        y = x;
        rackBlock (a, x);
        rackBlock (b, y);
        CHECK(x.left == y.left);
        CHECK(x.right == y.right);
    }
    config.pads[0].contact = true;
    a.setPerformance (config);
    StereoBlock x, y;
    impulse (x, 13);
    y = x;
    rackBlock (a, x);
    rackBlock (b, y);
    CHECK(x.left != y.left);
}

TEST_CASE("performance snapshots retain the latest valid value across repeated audio reads")
{
    PerformanceConfigBuffer buffer;
    PerformanceConfig config, read;
    CHECK_FALSE(buffer.read (read));
    CHECK(buffer.publish (config));
    CHECK(buffer.read (read));
    CHECK(samePerformanceConfig (config, read));
    CHECK(buffer.read (read));
    CHECK(samePerformanceConfig (config, read));
    config.audioEffects = true;
    config.pads[0].contact = true;
    CHECK(buffer.publish (config));
    CHECK(buffer.read (read));
    CHECK(read.audioEffects);
    CHECK(read.pads[0].contact);
    auto invalid = config;
    invalid.pads[1].y = -1.0F;
    CHECK_FALSE(buffer.publish (invalid));
    CHECK(buffer.read (read));
    CHECK(samePerformanceConfig (config, read));
}

TEST_CASE("continuous rack edits retain state and reject stale previews and failed storage")
{
    RuntimeEffectChain chain;
    chain.routing = EffectRouting::Parallel;
    chain.slots[0].type = EffectType::Chorus;
    chain.slots[0].enabled = true;
    chain.slots[0].chorus.dryWet = 0.5F;
    chain.slots[6].type = EffectType::BigReverb;
    chain.slots[6].enabled = true;
    chain.slots[6].bigReverb.dryWet = 0.4F;
    EffectRack previous (chain), reference (chain);
    for (std::size_t block = 0; block < 4; ++block)
    {
        StereoBlock a, b;
        impulse (a);
        b = a;
        rackBlock (previous, a);
        rackBlock (reference, b);
    }
    auto changed = chain;
    changed.slots[0].chorus.dryWet = 0.8F;
    changed.slots[6].bigReverb.dryWet = 0.7F;
    EffectRack next (changed);
    next.adoptStateFrom (previous);
    reference.setChorus (0, chain.slots[0].chorus.speed, 0.8F);
    reference.setBigReverbMix (6, 0.7F);
    for (std::size_t block = 0; block < 4; ++block)
    {
        StereoBlock a, b;
        impulse (a);
        b = a;
        rackBlock (next, a);
        rackBlock (reference, b);
        CHECK(a.left == b.left);
        CHECK(a.right == b.right);
    }
    EffectSlotPreview preview {3, 0, EffectType::Chorus, EffectSlotParameter::ChorusMix, 0.2F, true};
    CHECK(next.setSlotPreview (preview));
    CHECK(next.slotPreviewBase (0, EffectSlotParameter::ChorusMix, 0.8F) == 0.2F);
    preview.generation = 2;
    CHECK_FALSE(next.setSlotPreview (preview));
    preview.generation = 4;
    preview.type = EffectType::BigReverb;
    CHECK_FALSE(next.setSlotPreview (preview));
    preview.type = EffectType::Chorus;
    preview.value = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(next.setSlotPreview (preview));
    CHECK(next.slotPreviewBase (0, EffectSlotParameter::ChorusMix, 0.8F) == 0.2F);
    preview.active = false;
    CHECK(next.setSlotPreview (preview));
    CHECK(next.slotPreviewBase (0, EffectSlotParameter::ChorusMix, 0.8F) == 0.8F);
    auto bad = chain;
    for (auto& slot : bad.slots)
    {
        slot.type = EffectType::SimpleDelay;
        slot.enabled = true;
        slot.delay.sync = true;
        slot.delay.length = {1.0, 1.0};
    }
    CHECK_THROWS_AS (EffectRack (bad, 384000.0), EffectRackStorageError);
}

TEST_CASE("all performance pads and live preset previews process without audio allocations")
{
    RuntimeEffectChain chain;
    chain.routing = EffectRouting::Parallel;
    chain.slots[6].type = EffectType::Chorus;
    chain.slots[6].enabled = true;
    EffectRack rack (chain);
    PerformanceConfig config;
    config.audioEffects = true;
    for (auto& pad : config.pads)
    {
        pad.contact = true;
        pad.x = 0.6F;
        pad.y = 0.4F;
    }
    StereoBlock input;
    impulse (input);
    allocationCount = 0;
    countAllocations = true;
    rack.setPerformance (config);
    rackBlock (rack, input);
    config.pads[2].x = 0.9F;
    config.pads[2].y = 0.8F;
    rack.setPerformance (config);
    rackBlock (rack, input);
    (void) rack.setSlotPreview ({1, 6, EffectType::Chorus, EffectSlotParameter::ChorusMix, 0.7F, true});
    rackBlock (rack, input);
    rack.reset();
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(std::isfinite (input.left[0]));
    CHECK(std::isfinite (input.right[0]));
}

TEST_CASE("the processor applies pads and previews live and finishes the span before a MIDI reset")
{
    const auto runtime = runtimeFixture (0.25F, true);
    PresetProcessor direct (*runtime, 48000.0), changed (*runtime, 48000.0);
    PerformanceSnapshot performance;
    const auto strike = note (0, 60);
    StereoBlock a, b;
    direct.processBlock (a, &strike, 1, StereoBlock::frames, performance);
    performance.previews[0] = {1, 6, EffectType::Chorus, EffectSlotParameter::ChorusMix, 0.8F, true};
    changed.processBlock (b, &strike, 1, StereoBlock::frames, performance);
    CHECK(a.left != b.left);
    performance.previews[0].active = false;
    direct.processBlock (a, nullptr, 0, StereoBlock::frames, performance);
    changed.processBlock (b, nullptr, 0, StereoBlock::frames, performance);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);

    auto dry = runtimeFixture();
    PresetProcessor without (*dry, 48000.0), with (*dry, 48000.0);
    performance = {};
    without.processBlock (a, &strike, 1, StereoBlock::frames, performance);
    performance.config.audioEffects = true;
    performance.config.pads[0].contact = true;
    performance.config.pads[0].x = 0.3F;
    with.processBlock (b, &strike, 1, StereoBlock::frames, performance);
    CHECK(a.left != b.left);

    PresetProcessor full (*dry, 48000.0), split (*dry, 48000.0);
    performance.config.pads[0].contact = false;
    performance.config.pads[1].hold = true;
    performance.config.pads[1].x = 0.8F;
    full.processBlock (a, &strike, 1, StereoBlock::frames, performance);
    MidiEvent reset;
    reset.type = MidiEvent::Type::Reset;
    reset.sampleOffset = 128;
    split.processBlock (b, &strike, 1, 128, performance);
    for (std::size_t frame = 0; frame < 128; ++frame)
    {
        CHECK(a.left[frame] == b.left[frame]);
        CHECK(a.right[frame] == b.right[frame]);
    }
    split.processBlock (b, &reset, 1, StereoBlock::frames, performance);
    for (std::size_t frame = 128; frame < StereoBlock::frames; ++frame)
    {
        CHECK(b.left[frame] == 0.0F);
        CHECK(b.right[frame] == 0.0F);
    }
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

TEST_CASE ("pattern routes use the latest key pressure and keep the current chord gate through a route edit")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.routes[0][1] = {ArpSource::Press1, -40, false};
    h.config.hold = true;
    h.begin ();
    h.input (note (0, 60));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 127));
    h.input (note (0, 65, 96, 3));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 0, 0, 3));
    const auto pressure = [&] {
        h.transformer.patternSources ([] (std::size_t, float value, bool, auto& values) {
            values[static_cast<std::size_t> (ArpSource::Press1)] = value;
        });
    };
    pressure ();
    h.run (100);
    REQUIRE (h.notes ().size () == 6);
    h.input (off (100, 65, 50, 3));
    pressure ();
    h.run (12001);
    auto notes = h.notes ();
    REQUIRE (notes.size () == 18);
    for (std::size_t i = 6; i < 12; ++i)
        CHECK (notes[i].frame == 6000);
    h.config.routes[0][1].bypassed = true;
    h.begin (12001);
    h.run (13201);
    notes = h.notes ();
    REQUIRE (notes.size () == 24);
    for (std::size_t i = 18; i < 24; ++i)
        CHECK (notes[i].frame == 13200);
    h.run (30001);
    CHECK (h.notes ().back ().frame == 30000);
}

TEST_CASE ("alternating pattern divisions keep fractional samples and the first step uses the new interval")
{
    for (const bool fine : {false, true})
    {
        Harness h;
        h.tempo = 137.0;
        h.config = chords (true);
        h.config.chords.enabled = false;
        h.config.layers[0].fineSubdivision = fine ? 10 : -1;
        h.config.layers[0].rate = 16;
        h.config.routes[0][0] = {ArpSource::MultiMod1, fine ? 2 : 1, false};
        h.config.routes[0][1] = {ArpSource::MultiMod1, 25, false};
        h.config.layers[1] = {16, 0, 16, ArpFeel::Straight, -1, 1, ArpOrder::Up, 50};
        h.begin ();
        h.input (note (0, 60));
        auto beats = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const auto start = static_cast<std::uint64_t> (std::ceil (beats * 2880000.0 / h.tempo));
            const auto longStep = i % 2 == 0;
            h.transformer.patternSources ([&] (std::size_t, float, bool, auto& values) {
                values[static_cast<std::size_t> (ArpSource::MultiMod1)] = longStep ? 1.0F : 0.0F;
            });
            h.run (start + 1);
            const auto events = h.notes (0);
            REQUIRE (events.size () == 2 * i + 1);
            CHECK (events.back ().frame == start);
            beats += longStep ? 0.5 : 0.25;
        }
        const auto fixed = h.notes (1);
        REQUIRE (fixed.size () > 2);
        CHECK (fixed[2].frame == 5256);
    }
}

TEST_CASE ("a free LFO wakes a zero-base pattern and a triggered LFO advances through rests")
{
    for (const auto trigger : {false, true})
    {
        auto runtime = runtimeFixture ();
        runtime->noteSources = std::make_shared<RuntimeModulationSources> ();
        auto& lanes = *runtime->noteSources;
        lanes.lfoCompiled[4] = true;
        lanes.lfos[4].trigger = trigger;
        lanes.lfos[4].frequency = 0.125F; // The square wave goes high after 4,800 samples.
        auto processor = std::make_unique<PresetProcessor> (*runtime, 48000.0);
        PerformanceSnapshot performance;
        auto& config = performance.config;
        config.arpeggiator = true;
        config.layers[0] = {0, 0, 16, ArpFeel::Straight, -1, 1, ArpOrder::Up, 100};
        config.routes[0][2] = {ArpSource::Lfo5, 32, false};
        StereoBlock output;
        const auto play = [&] (int frames, bool start = false) {
            const auto key = note (0, 60);
            while (frames > 0)
            {
                const auto length = std::min (frames, static_cast<int> (StereoBlock::frames));
                processor->processBlock (output, start ? &key : nullptr, start ? 1 : 0, length, performance);
                start = false;
                frames -= length;
            }
            PerformanceActivity activity;
            processor->performanceActivity (activity);
            return activity;
        };
        play (5000);
        const auto first = play (1, true);
        CHECK (first.steps[0] == 0);
        CHECK (first.effective[0].hits == (trigger ? 0 : 32));
        CHECK ((first.notes[0] != 0) == !trigger);
        const auto second = play (6000);
        CHECK (second.steps[0] == 1);
        CHECK (second.effective[0].hits == (trigger ? 32 : 0));
        CHECK ((second.notes[0] != 0) == trigger);
        config.routes[0][2].bypassed = true;
        CHECK ((play (5999).notes[0] != 0) == trigger);
        CHECK (play (1).notes[0] == 0);
    }
}

TEST_CASE ("Press feeds MATH before the first step and voice-only sources leave the base intact")
{
    for (const bool supported : {true, false})
    {
        auto runtime = runtimeFixture ();
        runtime->noteSources = std::make_shared<RuntimeModulationSources> ();
        runtime->noteSources->mathCompiled[0] = true;
        const std::array<ModulationCurveInput, 2> points{{{0, 0, 0}, {1, 1, 0}}};
        const auto curve = compileModulationCurve (points.data (), points.size ());
        REQUIRE (curve.valid ());
        runtime->mpeCurves.press[0] = curve.curve;
        runtime->modulationRoutes[0] = {supported ? RuntimeModulationSource::Press : RuntimeModulationSource::Strike,
                                        RuntimeModulationDestination::MathSource1, 0, 1.0F, curve.curve};
        runtime->modulationRouteCount = 1;
        runtime->modulationOrder[0] = {RuntimeModulationModuleKind::Math, 0};
        runtime->modulationOrderCount = 1;
        auto processor = std::make_unique<PresetProcessor> (*runtime, 48000.0);
        PerformanceSnapshot performance;
        auto& config = performance.config;
        config.arpeggiator = true;
        config.layers[0] = {1, 1, 16, ArpFeel::Straight, -1, 1, ArpOrder::Up, 50};
        config.routes[0][3] = {ArpSource::Math1, -32, false};
        config.routes[0][1] = {ArpSource::Press1, -99, false};
        const std::array<MidiEvent, 2> events{note (0, 60), gesture (MidiEvent::Type::ChannelPressure, 127)};
        StereoBlock block;
        allocationCount = 0;
        countAllocations = true;
        processor->processBlock (block, events.data (), events.size (), 1, performance);
        countAllocations = false;
        CHECK (allocationCount == 0);
        PerformanceActivity activity;
        processor->performanceActivity (activity);
        PerformanceActivityBuffer buffer;
        buffer.publish (activity);
        const auto result = buffer.read ();
        CHECK (result.effective[0].gate == 1);
        CHECK (result.effective[0].offset == (supported ? 0 : 1));
        CHECK ((result.notes[0] != 0) == supported);
        CHECK (((result.availableSources & (1U << static_cast<int> (ArpSource::Math1))) != 0) == supported);
    }
}

TEST_CASE("separate streams use their own pressure at the DAW line and a reset clears both chords")
{
    Harness h;
    h.config = chords (true);
    h.config.arpStart = ArpStart::DawGrid;
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.routes[0][0] = {ArpSource::Press1, -1, false};
    h.config.routes[0][1] = {ArpSource::Press1, 50, false};
    h.playing = true;
    h.begin();
    h.run (1);
    h.input (note (1, 60));
    auto second = note (1, 65, 96, 3);
    second.stream = 31;
    second.local = true;
    h.input (second);
    h.run (12000);
    REQUIRE(h.notes().empty());
    auto change = gesture (MidiEvent::Type::ChannelPressure, 127, 12000, 3);
    change.local = true;
    change.stream = 31;
    h.input (change);
    h.transformer.patternSources ([] (std::size_t, float value, bool, auto& values)
    {
        values[static_cast<std::size_t> (ArpSource::Press1)] = value;
    });
    h.run (18001);
    const auto events = h.notes();
    REQUIRE(events.size() == 15);
    for (std::size_t i = 12; i < 15; ++i)
    {
        CHECK(events[i].frame == 18000);
        CHECK(events[i].event.local);
        CHECK(events[i].event.type == MidiEvent::Type::NoteOn);
    }
    h.input (gesture (MidiEvent::Type::Reset, 0, 18001));
    h.run (30001);
    PerformanceActivity idle;
    h.transformer.activity (idle);
    CHECK(idle.steps[0] == -1);
    CHECK(idle.notes[0] == 0);
    CHECK(idle.notes[1] == 0);
    CHECK(h.notes().size() == events.size());
}

TEST_CASE("the compiler resolves macro routes and their global or voice ranges")
{
    auto bytes = performancePreset (
        connection ("Macro:0", "Source 1:0", "1", "0.5")
        + connection ("Macro:4", "Effect 7:16", "-0.3"));
    const auto document = solstice::preset::parse (std::move (bytes));
    REQUIRE(document.valid());
    const EmptyAssets assets;
    const auto compiled = compileRuntimePreset (*document.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*document.document));
    REQUIRE(compiled.preset->modulationRouteCount == 2);
    const auto& level = compiled.preset->modulationRoutes[0];
    CHECK(level.macro.active);
    CHECK(level.macro.index == 0);
    CHECK(level.macro.scope == MacroRouteScope::Voice);
    CHECK(level.macro.offset (level.curve, level.weight, 0.5F) == doctest::Approx (0.25F));
    const auto& mix = compiled.preset->modulationRoutes[1];
    CHECK(mix.macro.active);
    CHECK(mix.macro.index == 4);
    CHECK(mix.macro.scope == MacroRouteScope::Global);
    CHECK(mix.macro.offset (mix.curve, mix.weight, 0.5F) == doctest::Approx (-0.15F));
    const auto signedRoute = compileMacroRoute (
        RuntimeModulationSource::Macro1, RuntimeModulationDestination::SourcePan);
    CHECK(signedRoute.minimum == -1.0F);
    CHECK(signedRoute.limit (-2.0F) == -1.0F);
    CHECK(signedRoute.scale == 1.0F);
    CHECK_FALSE(compileMacroRoute (
        RuntimeModulationSource::Strike, RuntimeModulationDestination::ChorusMix).active);
}

TEST_CASE("live macros change held source level and the shared Chorus once per instrument")
{
    auto level = runtimeFixture();
    level->sources[0].config.level = 0.0F;
    level->sources[0].config.performance.normalizedLevel = 0.0F;
    addMacro (*level, RuntimeModulationSource::Macro1, RuntimeModulationDestination::SourceLevel, 1.0F);
    PerformanceSnapshot performance;
    performance.macro1 = 0.5F;
    auto control = runtimeFixture();
    const auto silent = play (*level, {}, 1);
    const auto half = play (*level, performance, 1);
    const auto full = play (*control, {}, 1);
    CHECK(std::all_of (silent[0].left.begin(), silent[0].left.end(),
        [] (float sample) { return sample == 0.0F; }));
    REQUIRE(std::any_of (half[0].left.begin(), half[0].left.end(),
        [] (float sample) { return sample != 0.0F; }));
    CHECK(std::abs (half[0].left[50]) < std::abs (full[0].left[50]));
    auto reference = runtimeFixture();
    reference->sources[0].config.level = mixerGain (0.5F);
    reference->sources[0].config.performance.normalizedLevel = 0.5F;
    sameAudio (half, play (*reference, {}, 1));
    level->modulationRoutes[0].curve.points[0].coefficient = 0.5F;
    const auto bent = compileModulationCurve (
        level->modulationRoutes[0].curve.points.data(), 2);
    REQUIRE(bent.valid());
    level->modulationRoutes[0].curve = bent.curve;
    reference->sources[0].config.level = mixerGain (0.25F);
    reference->sources[0].config.performance.normalizedLevel = 0.25F;
    sameAudio (play (*level, performance, 1), play (*reference, {}, 1));

    for (const int voices : {1, 3})
    {
        auto mixed = runtimeFixture (0.8F, true);
        addMacro (*mixed, RuntimeModulationSource::Macro1,
            RuntimeModulationDestination::ChorusMix, 0.4F, 6);
        addMacro (*mixed, RuntimeModulationSource::Macro2,
            RuntimeModulationDestination::ChorusMix, -0.3F, 6);
        performance.macro1 = 1.0F;
        performance.macro2 = 1.0F;
        const auto expected = play (*runtimeFixture (0.9F, true), {}, voices);
        const auto actual = play (*mixed, performance, voices);
        sameAudio (actual, expected);

        auto y = runtimeFixture (0.0F, true);
        addMacro (*y, RuntimeModulationSource::Macro5,
            RuntimeModulationDestination::ChorusMix, 1.0F, 6, 0.5F);
        performance = {};
        performance.y = 0.5F;
        const auto yExpected = play (*runtimeFixture (0.25F, true), {}, voices);
        sameAudio (play (*y, performance, voices), yExpected);
    }
}

TEST_CASE("a live macro update keeps a held note and the rack tail without allocations")
{
    auto runtime = runtimeFixture (0.0F, true);
    addMacro (*runtime, RuntimeModulationSource::Macro5,
        RuntimeModulationDestination::ChorusMix, 1.0F, 6);
    auto processor = std::make_unique<PresetProcessor> (*runtime, 48000.0);
    StereoBlock output;
    const auto event = note (0, 60);
    PerformanceSnapshot performance;
    processor->processBlock (output, &event, 1, StereoBlock::frames, performance);
    allocationCount = 0;
    countAllocations = true;
    for (float y : {0.0F, 0.5F, 1.0F})
    {
        performance.y = y;
        processor->processBlock (output, nullptr, 0, StereoBlock::frames, performance);
    }
    const auto release = off (0, 60);
    processor->processBlock (output, &release, 1, StereoBlock::frames, performance);
    for (int block = 0; block < 6; ++block)
        processor->processBlock (output, nullptr, 0, StereoBlock::frames, performance);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(std::any_of (output.left.begin(), output.left.end(), [] (float sample) { return sample != 0.0F; }));
}

TEST_CASE("Smart Chord gestures keep the original melody and leave other fingers sounding")
{
    Harness h;
    h.config.chords = dreamySmartChords();
    h.begin();
    h.transformer.setBendRange (2);
    allocationCount = 0;
    countAllocations = true;
    h.input (note (0, 60, 127));
    h.input (note (0, 60, 127, 3));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 96, 1));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 95, 2));
    h.input (gesture (MidiEvent::Type::ControlChange, 100, 3));
    h.input (gesture (MidiEvent::Type::ControlChange, 90, 4));
    h.input (gesture (MidiEvent::Type::PitchBend, 8500, 5));
    const auto vibrato = h.output[h.count - 1].event;
    h.input (gesture (MidiEvent::Type::PitchBend, 12288, 6));
    h.input (gesture (MidiEvent::Type::PitchBend, 12287, 7));
    h.input (gesture (MidiEvent::Type::PitchBend, 4096, 8));
    h.input (gesture (MidiEvent::Type::PitchBend, 8192, 9));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 80, 10));
    h.input (gesture (MidiEvent::Type::ControlChange, 80, 11));
    h.input (off (12, 60, 0));
    h.input (off (13, 60, 0, 3));
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK(vibrato.value == 8500);
    for (std::size_t i = 0; i < h.count; ++i)
        if (h.output[i].frame >= 6 && h.output[i].frame <= 8
            && h.output[i].event.type == MidiEvent::Type::PitchBend)
            CHECK(h.output[i].event.value == 8192);
    const auto notes = h.notes();
    std::vector<int> changes;
    for (const auto& result : notes)
        if (result.frame > 0 && result.frame < 12)
        {
            CHECK(result.event.channel == 2);
            changes.push_back (result.event.type == MidiEvent::Type::NoteOn ? result.event.note : -result.event.note);
        }
    CHECK(changes == std::vector<int> {71, -64, 76, -67, 69, -69, 65, -65, 67, -71, -76, 64});
    REQUIRE(notes.size() == 24);
    for (std::size_t i = 0; i < 3; ++i)
    {
        CHECK(notes[3 + i].event.performanceSerial == notes[21 + i].event.performanceSerial);
        CHECK(notes[21 + i].frame == 13);
    }
}

TEST_CASE("Smart Chord Strike and Lift keep sample deadlines and cancel pending notes")
{
    Harness h;
    h.config.chords = dreamySmartChords();
    h.begin();
    h.input (note (0, 60, 1));
    h.play (3000, 127);
    CHECK(h.strikes() == std::vector<std::uint64_t> {0, 1440, 2880});
    h.key (gesture (MidiEvent::Type::PitchBend, 8400), 3000, 127);
    h.key (off (0, 60, 127), 3001, 127);
    h.play (12601, 127);
    REQUIRE(h.notes().size() == 7);
    h.play (12602, 127);
    REQUIRE(h.notes().size() == 8);
    CHECK(h.notes().back().event.note == 69);
    CHECK(h.notes().back().frame == 12601);
    h.key (note (0, 60, 1), 12602, 127);
    h.key (off (0, 60, 127), 12603, 127);
    h.play (16000, 127);
    CHECK(h.notes().size() == 10);
    h.key (note (0, 60, 127), 16000, 127);
    h.key (off (0, 60, 127), 16001, 127);
    h.key (gesture (MidiEvent::Type::AllSoundOff, 0), 16002, 127);
    REQUIRE(h.output[h.count - 1].event.type == MidiEvent::Type::AllSoundOff);
    const auto stopped = h.count;
    h.play (27000, 127);
    CHECK(h.count == stopped);
    PerformanceActivity activity;
    h.transformer.activity (activity);
    CHECK(activity.notes == std::array<std::uint64_t, 2> {});
}

TEST_CASE("Smart Chord Press adds one scale seventh and respects shared pitches")
{
    Harness h;
    h.config = chords();
    h.config.chords.gestures.press = true;
    h.begin();
    h.input (note (0, 62));
    h.input (note (0, 72));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 110, 1));
    h.input (off (2, 72));
    h.input (gesture (MidiEvent::Type::ChannelPressure, 0, 3));
    const auto notes = h.notes();
    REQUIRE(notes.size() == 11);
    CHECK(notes[6].event.note == 83);
    CHECK(notes.back().event.note == 72);
    CHECK(notes.back().frame == 3);
    CHECK(notes.back().event.performanceSerial == notes[3].event.performanceSerial);
}

TEST_CASE("Native chord Glide reads the player bend range and transport stop clears Lift and Strike")
{
    auto runtime = runtimeFixture();
    auto processor = std::make_unique<PresetProcessor> (*runtime, 48000.0);
    PerformanceSnapshot performance;
    performance.config.chords = dreamySmartChords();
    performance.bendRange = 2;
    performance.transport.playing = true;
    StereoBlock output;
    PerformanceActivity activity;
    const MidiEvent start[] {note (0, 60, 127), gesture (MidiEvent::Type::PitchBend, 8400, 1)};
    processor->processBlock (output, start, 2, 64, performance);
    processor->performanceActivity (activity);
    CHECK(activity.notes[1] == 0b1001);
    const MidiEvent move[] {gesture (MidiEvent::Type::PitchBend, 12500), off (1, 60, 127), note (2, 62, 1, 3)};
    processor->processBlock (output, move, 3, 64, performance);
    processor->performanceActivity (activity);
    CHECK(activity.notes[1] == 0b100000);
    CHECK(activity.notes[0] == (std::uint64_t {1} << 62));
    performance.transport.playing = false;
    processor->processBlock (output, nullptr, 0, 64, performance);
    processor->performanceActivity (activity);
    CHECK(activity.notes == std::array<std::uint64_t, 2> {});
    for (int block = 0; block < 20; ++block)
        processor->processBlock (output, nullptr, 0, 512, performance);
    processor->performanceActivity (activity);
    CHECK(activity.notes == std::array<std::uint64_t, 2> {});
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

TEST_CASE("Smart Chords keep equal base tones separate by quarter-tone offset")
{
    Harness h;
    h.config = chords();
    h.begin();
    h.input (note (0, 60));
    h.input (raised (0, 64));
    auto result = h.notes();
    REQUIRE(result.size() == 6);
    for (const auto pitch : {64, 67})
    {
        CHECK(std::count_if (result.begin(), result.end(), [pitch] (const Result& item) {
            return item.event.type == MidiEvent::Type::NoteOn && item.event.note == pitch
                && ! item.event.tuningCents;
        }) == 1);
        CHECK(std::count_if (result.begin(), result.end(), [pitch] (const Result& item) {
            return item.event.type == MidiEvent::Type::NoteOn && item.event.note == pitch
                && item.event.tuningCents;
        }) == 1);
    }

    h.input (off (0, 60));
    result = h.notes();
    REQUIRE(result.size() == 9);
    for (std::size_t i = 6; i < result.size(); ++i)
    {
        CHECK(result[i].event.type == MidiEvent::Type::NoteOff);
        CHECK_FALSE(result[i].event.tuningCents);
    }
    h.config = {};
    h.begin (1);
    result = h.notes();
    const auto raisedReleases = std::count_if (result.begin() + 9, result.end(), [] (const Result& item) {
        return item.event.type == MidiEvent::Type::NoteOff && item.event.tuningCents;
    });
    CHECK(raisedReleases == 3);
    CHECK(std::any_of (result.begin() + 9, result.end(), [] (const Result& item) {
        return item.event.type == MidiEvent::Type::NoteOn && item.event.note == 64
            && item.event.tuningCents;
    }));
}

TEST_CASE("Smart Chords resolve every output pitch from the held Maqam strike")
{
    Harness h;
    h.config = chords();
    h.begin();
    const auto cRast = makeTuningSettings (TuningMode::Maqam, 0, 1);
    h.input (maqam (0, 60, cRast));
    const auto notes = h.notes();
    REQUIRE(notes.size() == 3);
    const std::array<int, 3> pitches {{60, 64, 67}};
    const std::array<int, 3> cents {{0, -50, 0}};
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        CHECK(notes[i].event.type == MidiEvent::Type::NoteOn);
        CHECK(notes[i].event.note == pitches[i]);
        CHECK(notes[i].event.tuningCents == cents[i]);
    }
    h.input (off (0, 60));
    for (const auto& release : h.notes())
        if (release.event.type == MidiEvent::Type::NoteOff)
        {
            const auto index = static_cast<std::size_t> (release.event.note - 60);
            CHECK(release.event.tuningCents == (index == 4 ? -50 : 0));
        }
}

TEST_CASE("new Maqam profiles resolve all tonic-relative pitch classes")
{
    const std::array<std::pair<MaqamProfile, std::array<int, 12>>, 4> profiles {{
        {MaqamProfile::HijazRast, {{0, 0, 0, 0, 0, 0, 0, 0, 0, -50, 0, 0}}},
        {MaqamProfile::Suznak, {{0, 0, 0, 0, -50, 0, 0, 0, 0, 0, 0, 0}}},
        {MaqamProfile::BayatiRast, {{0, 0, -50, 0, 0, 0, 0, 0, 0, -50, 0, 0}}},
        {MaqamProfile::Nairuz, {{0, 0, 0, 0, -50, 0, 0, 0, 0, -50, 0, 0}}},
    }};
    for (const auto& [profile, expected] : profiles)
        for (const int tonic : {0, 11})
        {
            const auto settings = makeTuningSettings (
                TuningMode::Maqam, profile, tonic, 1);
            REQUIRE(validTuningSettings (settings));
            for (std::size_t pitchClass = 0; pitchClass < expected.size(); ++pitchClass)
                CHECK(settings.cents[(static_cast<std::size_t> (tonic) + pitchClass) % 12]
                      == expected[pitchClass]);
        }

    const auto invalid = makeTuningSettings (
        TuningMode::Maqam, static_cast<MaqamProfile> (6), 0);
    CHECK_FALSE(validTuningSettings (invalid));
}

TEST_CASE("Bayati Strum keeps the held profile for a pending tone")
{
    Harness h;
    h.config = chords();
    h.config.chords.strum = 100;
    h.config.chords.subdivision = 0;
    h.begin();
    const auto bayati = makeTuningSettings (
        TuningMode::Maqam, MaqamProfile::BayatiNahawand, 0, 1);
    h.input (maqam (0, 62, bayati));
    h.run (96001);
    const auto notes = h.notes();
    REQUIRE(notes.size() == 3);
    CHECK(notes[0].event.note == 62);
    CHECK(notes[0].event.tuningCents == -50);
    CHECK(notes[1].event.note == 65);
    CHECK_FALSE(notes[1].event.tuningCents);
    CHECK(notes[2].event.note == 69);
    CHECK_FALSE(notes[2].event.tuningCents);
}

TEST_CASE("Maqam Arpeggiator Hold keeps independent cents owners on one pitch")
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.config.hold = true;
    h.begin();
    const auto ordinary = makeTuningSettings (TuningMode::Maqam, 0, 1);
    const auto altered = makeTuningSettings (TuningMode::Maqam, 8, 2);
    h.input (maqam (0, 60, ordinary, 96, 2));
    h.input (maqam (0, 60, altered, 96, 3));
    h.input (off (0, 60, 80, 2));
    h.input (off (0, 60, 80, 3));
    h.run (12001);
    const auto strikes = h.notes (0);
    CHECK(std::any_of (strikes.begin(), strikes.end(), [] (const Result& item) {
        return item.event.type == MidiEvent::Type::NoteOn
            && item.event.note == 60 && item.event.tuningCents == 0;
    }));
    CHECK(std::any_of (strikes.begin(), strikes.end(), [] (const Result& item) {
        return item.event.type == MidiEvent::Type::NoteOn
            && item.event.note == 60 && item.event.tuningCents == -50;
    }));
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
        h.run (144001);
        const auto result = h.notes();
        REQUIRE(result.size() == 4);
        const std::array<int, 4> forward {{45, 57, 60, 64}};
        const std::array<int, 4> reverse {{64, 60, 57, 45}};
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            CHECK(result[i].event.note == (strum < 0 ? reverse[i] : forward[i]));
            CHECK(result[i].frame == (strum == 0 ? 0 : i * 48000));
        }
    }
    Harness h;
    h.config = chords();
    h.config.chords.strum = 100;
    h.config.chords.subdivision = 0;
    h.begin();
    h.input (note (0, 60));
    h.run (47999);
    h.input (off (47999, 60));
    h.run (100001);
    CHECK(h.notes().size() == 2);
}

TEST_CASE("Smart Chords Strum follows the measured Studio Player curve")
{
    struct Point
    {
        int strum;
        std::uint64_t measuredGap;
    };
    constexpr std::array<Point, 5> points {{
        {0, 0}, {25, 464}, {50, 4752}, {75, 18384}, {100, 48000}
    }};
    for (const auto& point : points)
    {
        Harness h;
        h.config = chords();
        h.config.chords.strum = point.strum;
        h.begin();
        h.input (note (0, 60));
        h.run (100001);
        const auto result = h.notes();
        REQUIRE(result.size() == 3);
        REQUIRE(result[0].frame == 0);
        for (std::size_t i = 1; i < result.size(); ++i)
        {
            const auto gap = result[i].frame - result[i - 1].frame;
            const auto curve = 48000.0L * std::pow (
                static_cast<long double> (point.strum) / 100.0L, 10.0L / 3.0L);
            CHECK(result[i].frame == static_cast<std::uint64_t> (
                std::ceil (static_cast<long double> (i) * curve - 1.0e-9L)));
            if (point.measuredGap == 0 || point.measuredGap == 48000)
                CHECK(gap == point.measuredGap);
            else
                CHECK(std::abs (static_cast<std::int64_t> (gap)
                    - static_cast<std::int64_t> (point.measuredGap)) <= 16);
        }
    }
}

TEST_CASE("Smart Chords Strum timing ignores tempo and subdivision")
{
    for (const int strum : {25, 75})
    {
        std::vector<std::uint64_t> expected;
        for (const double tempo : {60.0, 120.0})
        {
            Harness h;
            h.config = chords();
            h.config.chords.strum = strum;
            h.config.chords.subdivision = tempo == 60.0 ? 0 : 16;
            h.tempo = tempo;
            h.begin();
            h.input (note (0, 60));
            h.run (20000);
            auto strikes = h.strikes();
            REQUIRE(strikes.size() >= 2);
            if (expected.empty())
                expected = std::move (strikes);
            else
                CHECK(strikes == expected);
        }
    }
}

TEST_CASE("Strum keeps a raised note after block entry and a mode change")
{
    Harness h;
    h.config = chords();
    h.config.chords.strum = 100;
    h.config.chords.subdivision = 0;
    h.begin();
    h.input (raised (0, 60));
    h.run (100);
    h.begin (100);
    h.run (96001);
    const auto result = h.notes();
    REQUIRE(result.size() == 3);
    for (std::size_t i = 0; i < result.size(); ++i)
    {
        CHECK(result[i].event.type == MidiEvent::Type::NoteOn);
        CHECK(result[i].event.tuningCents);
        CHECK(result[i].event.note == (i == 0 ? 60 : i == 1 ? 64 : 67));
        CHECK(result[i].frame == i * 48000);
    }
}

TEST_CASE("Strum mode changes preserve pending pitches and exact mode-off output")
{
    const auto runtime = runtimeFixture();
    PresetProcessor baseline (*runtime, 48000.0), ignored (*runtime, 48000.0);
    PresetProcessor steady (*runtime, 48000.0), toggled (*runtime, 48000.0);
    PerformanceSnapshot performance;
    performance.config = chords();
    performance.config.chords.strum = 100;
    performance.config.chords.subdivision = 4;
    MidiEvent controller;
    controller.type = MidiEvent::Type::ControlChange;
    controller.controller = 119;
    controller.value = 127;
    controller.channel = 2;
    const std::array<MidiEvent, 2> selected {controller, note (0, 60)};
    const std::array<MidiEvent, 1> ordinary {note (0, 60)};
    std::array<StereoBlock, 4> expected, ignoredOutput, steadyOutput, toggledOutput;
    allocationCount = 0;
    countAllocations = true;
    for (std::size_t block = 0; block < expected.size(); ++block)
    {
        const auto count = block == 0 ? selected.size() : 0;
        auto selectedPerformance = performance;
        selectedPerformance.tuning =
            makeTuningSettings (TuningMode::QuarterToneKeys, 0, 1);
        selectedPerformance.hasTuning = true;
        baseline.processBlock (expected[block], block == 0 ? ordinary.data() : nullptr,
            block == 0 ? ordinary.size() : 0, StereoBlock::frames, performance);
        ignored.processBlock (ignoredOutput[block], block == 0 ? selected.data() : nullptr,
            count, StereoBlock::frames, performance);
        steady.processBlock (steadyOutput[block], block == 0 ? selected.data() : nullptr,
            count, StereoBlock::frames, selectedPerformance);
        toggled.processBlock (toggledOutput[block], block == 0 ? selected.data() : nullptr,
            count, StereoBlock::frames,
            block == 0 ? selectedPerformance : performance);
    }
    countAllocations = false;
    CHECK(allocationCount == 0);
    bool pitchChanged = false;
    for (std::size_t block = 0; block < expected.size(); ++block)
    {
        CHECK(expected[block].left == ignoredOutput[block].left);
        CHECK(expected[block].right == ignoredOutput[block].right);
        CHECK(steadyOutput[block].left == toggledOutput[block].left);
        CHECK(steadyOutput[block].right == toggledOutput[block].right);
        pitchChanged = pitchChanged || expected[block].left != steadyOutput[block].left
            || expected[block].right != steadyOutput[block].right;
    }
    CHECK(pitchChanged);
}

TEST_CASE("Arpeggiator Hold orders tuned pitches and carries offsets through octave shifts")
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.config.hold = true;
    h.config.layers[0].octaves = 2;
    h.begin();
    h.input (note (0, 60, 96, 2));
    h.input (raised (0, 60, 96, 3));
    h.input (off (0, 60, 80, 2));
    h.input (off (0, 60, 80, 3));
    h.run (36001);
    const auto result = h.notes (0);
    std::vector<Result> strikes;
    for (const auto& item : result)
        if (item.event.type == MidiEvent::Type::NoteOn)
            strikes.push_back (item);
    REQUIRE(strikes.size() == 4);
    CHECK(strikes[0].event.note == 60);
    CHECK_FALSE(strikes[0].event.tuningCents);
    CHECK(strikes[1].event.note == 60);
    CHECK(strikes[1].event.tuningCents);
    CHECK(strikes[2].event.note == 72);
    CHECK_FALSE(strikes[2].event.tuningCents);
    CHECK(strikes[3].event.note == 72);
    CHECK(strikes[3].event.tuningCents);
    for (const auto& item : result)
        if (item.event.type == MidiEvent::Type::NoteOff)
        {
            const auto strike = std::find_if (strikes.begin(), strikes.end(), [&] (const Result& candidate) {
                return candidate.event.performanceSerial == item.event.performanceSerial;
            });
            REQUIRE(strike != strikes.end());
            CHECK(item.event.tuningCents == strike->event.tuningCents);
        }
    h.input (gesture (MidiEvent::Type::Reset, 0));
    h.run (48001);
    CHECK(h.notes (0).size() == result.size());
}

TEST_CASE("Smart Chords play the 98 measured reference shapes in C Major and A Minor")
{
    // Studio Player notes for the 5th, Triad, Sus4, 6th, 7th, 9th and 11th of each degree. Zero ends a chord.
    constexpr std::array<std::array<std::array<int, 4>, 7>, 14> measured {{
        {{{60, 67, 0, 0}, {62, 69, 0, 0}, {64, 71, 0, 0}, {65, 72, 0, 0}, {67, 74, 0, 0}, {69, 76, 0, 0}, {71, 77, 0, 0}}},
        {{{60, 64, 67, 0}, {62, 65, 69, 0}, {64, 67, 71, 0}, {65, 69, 72, 0}, {67, 71, 74, 0}, {69, 72, 76, 0}, {71, 74, 77, 0}}},
        {{{60, 65, 67, 0}, {62, 67, 69, 0}, {64, 69, 71, 0}, {65, 71, 72, 0}, {67, 72, 74, 0}, {69, 74, 76, 0}, {71, 76, 77, 0}}},
        {{{60, 64, 67, 69}, {62, 65, 69, 71}, {64, 67, 71, 72}, {65, 69, 72, 74}, {67, 71, 74, 76}, {69, 72, 76, 77}, {71, 74, 77, 79}}},
        {{{60, 64, 67, 71}, {62, 65, 69, 72}, {64, 67, 71, 74}, {65, 69, 72, 76}, {67, 71, 74, 77}, {69, 72, 76, 79}, {71, 74, 77, 81}}},
        {{{60, 64, 67, 74}, {62, 65, 69, 76}, {64, 67, 71, 77}, {65, 69, 72, 79}, {67, 71, 74, 81}, {69, 72, 76, 83}, {71, 74, 77, 84}}},
        {{{60, 64, 67, 77}, {62, 65, 69, 79}, {64, 67, 71, 81}, {65, 69, 72, 83}, {67, 71, 74, 84}, {69, 72, 76, 86}, {71, 74, 77, 88}}},
        {{{57, 64, 0, 0}, {59, 65, 0, 0}, {60, 67, 0, 0}, {62, 69, 0, 0}, {64, 71, 0, 0}, {65, 72, 0, 0}, {67, 74, 0, 0}}},
        {{{57, 60, 64, 0}, {59, 62, 65, 0}, {60, 64, 67, 0}, {62, 65, 69, 0}, {64, 67, 71, 0}, {65, 69, 72, 0}, {67, 71, 74, 0}}},
        {{{57, 62, 64, 0}, {59, 64, 65, 0}, {60, 65, 67, 0}, {62, 67, 69, 0}, {64, 69, 71, 0}, {65, 71, 72, 0}, {67, 72, 74, 0}}},
        {{{57, 60, 64, 65}, {59, 62, 65, 67}, {60, 64, 67, 69}, {62, 65, 69, 71}, {64, 67, 71, 72}, {65, 69, 72, 74}, {67, 71, 74, 76}}},
        {{{57, 60, 64, 67}, {59, 62, 65, 69}, {60, 64, 67, 71}, {62, 65, 69, 72}, {64, 67, 71, 74}, {65, 69, 72, 76}, {67, 71, 74, 77}}},
        {{{57, 60, 64, 71}, {59, 62, 65, 72}, {60, 64, 67, 74}, {62, 65, 69, 76}, {64, 67, 71, 77}, {65, 69, 72, 79}, {67, 71, 74, 81}}},
        {{{57, 60, 64, 74}, {59, 62, 65, 76}, {60, 64, 67, 77}, {62, 65, 69, 79}, {64, 67, 71, 81}, {65, 69, 72, 83}, {67, 71, 74, 84}}},
    }};
    constexpr std::array<ChordShape, 7> order {{ChordShape::Fifth, ChordShape::Triad, ChordShape::Sus4,
        ChordShape::Sixth, ChordShape::Seventh, ChordShape::Ninth, ChordShape::Eleventh}};
    for (std::size_t row = 0; row < measured.size(); ++row)
        for (std::size_t degree = 0; degree < 7; ++degree)
        {
            const bool minorScale = row >= order.size();
            Harness h;
            h.config = chords();
            h.config.chords.root = minorScale ? 9 : 0;
            h.config.chords.scale = minorScale ? PerformanceScale::Minor : PerformanceScale::Major;
            h.config.chords.shapes.fill (order[row % order.size()]);
            h.begin();
            const auto& expected = measured[row][degree];
            h.input (note (0, expected[0]));
            std::vector<int> actual;
            for (const auto& entry : h.notes())
                if (entry.event.type == MidiEvent::Type::NoteOn)
                    actual.push_back (entry.event.note);
            std::vector<int> wanted;
            for (const auto pitch : expected)
                if (pitch != 0)
                    wanted.push_back (pitch);
            INFO("row " << row << " degree " << degree + 1);
            CHECK(actual == wanted);
        }

    Harness off;
    off.config = chords();
    off.config.chords.shapes[0] = ChordShape::Off;
    off.begin();
    off.input (note (0, 60));
    const auto passed = off.notes();
    REQUIRE(passed.size() == 1);
    CHECK(passed[0].event.note == 60);
}

TEST_CASE("Smart Chords keep measured four-tone voicings with bass when Auto Invert is on")
{
    Harness h;
    h.config = chords();
    h.config.chords.shapes.fill (ChordShape::Seventh);
    h.config.chords.bass = true;
    h.config.chords.invert = true;
    h.begin();
    h.input (note (0, 67));
    h.input (note (0, 60));
    std::vector<int> actual;
    for (const auto& entry : h.notes())
        actual.push_back (entry.event.note);
    // G7 and C7 both sound in root position over their bass. C7 shares G and B with G7.
    CHECK(actual == std::vector<int> {55, 67, 71, 74, 77, 48, 60, 64});
    CHECK_FALSE(h.transformer.limitReached());
}

TEST_CASE("Auto Invert keeps the earlier Triad choice after a 5th with bass")
{
    Harness h;
    h.config = chords();
    h.config.chords.shapes[4] = ChordShape::Fifth;
    h.config.chords.bass = true;
    h.config.chords.invert = true;
    h.begin();
    h.input (note (0, 67));
    h.input (note (0, 60));
    std::vector<int> actual;
    for (const auto& entry : h.notes())
        actual.push_back (entry.event.note);
    // The 5th has three pitches, so the comparison includes its bass and selects the first inversion.
    CHECK(actual == std::vector<int> {55, 67, 74, 48, 64, 72});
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

TEST_CASE("all three held layers keep the step and chord position after a tempo edit")
{
    for (const bool sync : {true, false})
    {
        Harness h;
        h.config = chords (true);
        h.config.layers.fill (h.config.layers[0]);
        h.config.sync = sync;
        h.config.hold = true;
        h.begin();
        h.input (note (0, 60));
        h.run (1000);
        h.input (off (1000, 60));
        h.run (3000);
        // One quarter of the first eighth note has elapsed. Free ignores the new Sync tempo.
        h.tempo = 112.5;
        if (! sync)
            h.config.freeBeatMs = 750;
        h.begin (3000);
        h.play (35000);
        for (int layer = 0; layer < 3; ++layer)
        {
            CAPTURE(sync);
            CAPTURE(layer);
            const auto result = h.notes (layer);
            REQUIRE(result.size() >= 5);
            CHECK(result[0].frame == 0);
            CHECK(result[2].frame == (sync ? 12600 : 16500));
            CHECK(result[4].frame == (sync ? 25400 : 34500));
            CHECK(result[2].event.note == result[0].event.note + 4);
            CHECK(result[4].event.note == result[0].event.note + 7);
        }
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
    // Layer 2 plays straight sixteenths on a 16-position ring, one octave down. 12 Hits with Offset 1 rest on
    // positions 2, 6, 10 and 14.
    std::vector<std::uint64_t> strikes;
    for (const auto& event : second)
        if (event.event.type == MidiEvent::Type::NoteOn)
            strikes.push_back (event.frame);
    CHECK(strikes == std::vector<std::uint64_t> {0, 6000, 18000});
    CHECK(second[0].event.note == 48);
    CHECK(h.notes (2).empty());
    CHECK(first[0].event.performanceSerial != second[0].event.performanceSerial);
}

// Returns the ring positions that strike in one cycle of a held key on Layer 1.
std::vector<int> ringHits (int rate, ArpFeel feel, int hits, int offset)
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.config.layers[0].rate = rate;
    h.config.layers[0].feel = feel;
    h.config.layers[0].hits = hits;
    h.config.layers[0].offset = offset;
    const auto division = performanceDivision (h.config.layers[0]);
    const auto interval = 24000U * static_cast<unsigned> (division.numerator) / static_cast<unsigned> (division.denominator);
    const auto ring = static_cast<unsigned> (performanceRingLength (h.config.layers[0]));
    h.begin();
    h.input (note (0, 60));
    h.run (interval * ring);
    std::vector<int> result;
    for (const auto strike : h.strikes())
        result.push_back (static_cast<int> (strike / interval));
    return result;
}

// Studio Player 1.4.1 at 120 BPM, counted from a ring start of its clock (#676 Hits probe).
TEST_CASE("Hits and Offset use the Studio Player ring of 16 or 24 positions")
{
    using V = std::vector<int>;
    CHECK(ringHits (8, ArpFeel::Straight, 1, 0) == V {0});
    CHECK(ringHits (8, ArpFeel::Straight, 3, 0) == V {0, 6, 11});
    CHECK(ringHits (8, ArpFeel::Straight, 5, 0) == V {0, 4, 7, 10, 13});
    CHECK(ringHits (8, ArpFeel::Straight, 7, 0) == V {0, 3, 5, 7, 10, 12, 14});
    CHECK(ringHits (8, ArpFeel::Straight, 12, 0) == V {0, 2, 3, 4, 6, 7, 8, 10, 11, 12, 14, 15});
    CHECK(ringHits (8, ArpFeel::Straight, 15, 0) == V {0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
    CHECK(ringHits (8, ArpFeel::Straight, 20, 0) == V {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
    CHECK(ringHits (8, ArpFeel::Straight, 5, 1) == V {1, 5, 8, 11, 14});
    CHECK(ringHits (8, ArpFeel::Straight, 5, 3) == V {0, 3, 7, 10, 13});
    CHECK(ringHits (8, ArpFeel::Straight, 5, 20) == V {1, 4, 8, 11, 14});
    CHECK(ringHits (4, ArpFeel::Straight, 3, 0) == V {0, 6, 11});
    CHECK(ringHits (16, ArpFeel::Straight, 5, 0) == V {0, 4, 7, 10, 13});
    CHECK(ringHits (32, ArpFeel::Straight, 5, 0) == V {0, 4, 7, 10, 13});
    CHECK(ringHits (8, ArpFeel::Dotted, 5, 0) == V {0, 4, 7, 10, 13});
    CHECK(ringHits (8, ArpFeel::Triplet, 1, 0) == V {0});
    CHECK(ringHits (8, ArpFeel::Triplet, 5, 0) == V {0, 5, 10, 15, 20});
    CHECK(ringHits (8, ArpFeel::Triplet, 20, 0)
          == V {0, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 20, 21, 22, 23});
}

// Studio Player 1.4.1 stores a transpose of -12 for Layer 2 and +12 for Layer 3 (#675 octave probe).
TEST_CASE("Layer 2 plays one octave down and Layer 3 one octave up")
{
    const auto pitches = [] (std::size_t layer, bool chord)
    {
        Harness h;
        h.config = chords (true);
        h.config.chords.enabled = chord;
        h.config.layers[0].hits = 0;
        h.config.layers[layer].hits = 16;
        h.config.layers[layer].rate = 8;
        h.config.layers[layer].octaves = 2;
        h.config.layers[layer].order = ArpOrder::Up;
        h.begin();
        h.input (note (0, 60));
        h.run (chord ? 72000 : 24000);
        std::vector<int> result;
        for (const auto& event : h.notes (static_cast<int> (layer)))
            if (event.event.type == MidiEvent::Type::NoteOn)
                result.push_back (event.event.note);
        return result;
    };
    CHECK(pitches (1, false) == std::vector<int> {48, 60});
    CHECK(pitches (2, false) == std::vector<int> {72, 84});
    CHECK(pitches (1, true) == std::vector<int> {48, 52, 55, 60, 64, 67});
    CHECK(pitches (2, true) == std::vector<int> {72, 76, 79, 84, 88, 91});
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

TEST_CASE("Chord Repeat takes the new gesture voicing on the next hit without changing the gate or beat")
{
    for (const auto block : {127U, 512U})
    {
        Harness h;
        h.config = chords (true);
        h.config.chords = dreamySmartChords();
        h.config.layers[0].order = ArpOrder::ChordRepeat;
        h.config.layers[0].gate = 75;
        h.begin();
        h.input (note (0, 60, 127));
        h.play (6000, block);
        h.key (gesture (MidiEvent::Type::PitchBend, 8500), 6000, block);
        h.key (gesture (MidiEvent::Type::ChannelPressure, 108), 6001, block);
        h.play (12001, block);
        const auto events = h.notes (0);
        REQUIRE(events.size() == 10);
        for (std::size_t i = 0; i < 3; ++i)
        {
            CHECK(events[i].frame == 0);
            CHECK(events[i + 3].frame == 9000);
            CHECK(events[i + 3].event.performanceSerial == events[i].event.performanceSerial);
        }
        std::vector<int> next;
        for (std::size_t i = 6; i < events.size(); ++i)
        {
            CHECK(events[i].frame == 12000);
            next.push_back (events[i].event.note);
        }
        CHECK(next == std::vector<int> {60, 64, 69, 71});
        h.key (off (0, 60, 127), 12001, block);
        h.play (24001, block);
        CHECK(h.notes (0).size() == 14);
    }
}

TEST_CASE("Chord Repeat uses the same Press for the seventh and the next gate")
{
    Harness h;
    h.config = chords (true);
    h.config.chords = dreamySmartChords();
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.layers[0].gate = 50;
    h.config.routes[0][1] = {ArpSource::Press1, -25, false};
    h.begin();
    h.input (note (0, 60, 127));
    h.play (3000, 127);
    h.key (gesture (MidiEvent::Type::ChannelPressure, 127), 3000, 127);
    h.transformer.patternSources ([] (std::size_t, float value, bool, auto& values)
    {
        values[static_cast<std::size_t> (ArpSource::Press1)] = value;
    });
    h.play (15001, 127);
    const auto events = h.notes (0);
    REQUIRE(events.size() == 14);
    for (std::size_t i = 0; i < 3; ++i)
        CHECK(events[i + 3].frame == 6000);
    for (std::size_t i = 6; i < 10; ++i)
    {
        CHECK(events[i].frame == 12000);
        CHECK(events[i + 4].frame == 15000);
        CHECK(events[i + 4].event.performanceSerial == events[i].event.performanceSerial);
    }
}

TEST_CASE("Chord Repeat gates all held keys together and advances octaves on hits")
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    auto& layer = h.config.layers[0];
    layer.order = ArpOrder::ChordRepeat;
    layer.hits = 8;
    layer.octaves = 2;
    h.config.layers[1].hits = 16;
    h.begin();
    h.input (note (0, 55, 95));
    h.input (note (0, 62, 83));
    h.run (12001);
    PerformanceActivity rest;
    h.transformer.activity (rest);
    CHECK(rest.steps[0] == 1);
    const auto second = h.notes (1);
    REQUIRE_FALSE(second.empty());
    CHECK(second.front().event.note == 43);
    h.input (note (13000, 65, 75));
    h.run (24001);
    const auto events = h.notes (0);
    REQUIRE(events.size() == 7);
    for (std::size_t i = 0; i < 2; ++i)
    {
        CHECK(events[i].frame == 0);
        CHECK(events[i + 2].frame == 6000);
        CHECK(events[i + 2].event.type == MidiEvent::Type::NoteOff);
        CHECK(events[i + 2].event.performanceSerial == events[i].event.performanceSerial);
    }
    CHECK(events[4].frame == 24000);
    CHECK(events[4].event.note == 67);
    CHECK(events[5].event.note == 74);
    CHECK(events[6].event.note == 77);
    CHECK(events[6].event.velocity == 75);
}

TEST_CASE("Chord Repeat keeps shared tones through Hold and an order change at full gate")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.layers[0].gate = 100;
    h.config.hold = true;
    h.begin();
    h.input (note (0, 60));
    h.input (note (0, 64));
    h.run (1);
    h.input (off (1, 60));
    h.run (12001);
    auto events = h.notes (0);
    REQUIRE(events.size() == 12);
    for (std::size_t i = 0; i < 4; ++i)
    {
        CHECK(events[i + 4].frame == 12000);
        CHECK(events[i + 4].event.type == MidiEvent::Type::NoteOff);
        CHECK(events[i + 4].event.performanceSerial == events[i].event.performanceSerial);
        CHECK(events[i + 8].frame == 12000);
        CHECK(events[i + 8].event.type == MidiEvent::Type::NoteOn);
    }
    h.config.hold = false;
    h.config.layers[0].order = ArpOrder::Up;
    h.begin (12001);
    events = h.notes (0);
    REQUIRE(events.size() == 13);
    CHECK(events.back().event.note == 60);
    h.run (24001);
    h.input (off (12001, 64));
    h.run (50000);
    events = h.notes (0);
    REQUIRE(events.size() == 18);
    for (std::size_t i = 0; i < events.size(); ++i)
        if (events[i].event.type == MidiEvent::Type::NoteOn)
            CHECK(std::count_if (events.begin(), events.end(), [&] (const Result& result)
            {
                return result.event.type == MidiEvent::Type::NoteOff
                    && result.event.performanceSerial == events[i].event.performanceSerial;
            }) == 1);
}

TEST_CASE("Chord Repeat admits each fifth at its Strum deadline and clears the pattern on reset")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.chords.shapes.fill (ChordShape::DoubleFifth);
    h.config.chords.strum = 100;
    h.begin();
    h.input (note (0, 59));
    h.run (96001);
    const auto strikes = h.strikes();
    CHECK(strikes == std::vector<std::uint64_t> {0, 12000, 24000, 36000, 48000, 48000, 60000, 60000,
                                                  72000, 72000, 84000, 84000, 96000, 96000, 96000});
    const auto events = h.notes (0);
    REQUIRE(events.size() >= 3);
    // B in C Major has a diminished fifth.
    CHECK(events[events.size() - 3].event.note == 59);
    CHECK(events[events.size() - 2].event.note == 65);
    CHECK(events.back().event.note == 77);
    h.input (gesture (MidiEvent::Type::Reset, 0, 96001));
    h.run (120001);
    CHECK(h.strikes() == strikes);
    PerformanceActivity idle;
    h.transformer.activity (idle);
    CHECK(idle.steps[0] == -1);
    CHECK(idle.notes == std::array<std::uint64_t, 2> {});
}

TEST_CASE("Chord Repeat stops one channel without clearing another channel or stream")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.begin();
    h.input (note (0, 60));
    h.input (note (0, 64, 72, 3));
    auto local = note (0, 67);
    local.local = true;
    local.stream = 16;
    h.input (local);
    h.run (1);
    REQUIRE(h.count == 9);
    h.input (gesture (MidiEvent::Type::AllSoundOff, 0, 1));
    REQUIRE(h.count == 12);
    for (std::size_t i = 0; i < 3; ++i)
    {
        CHECK(h.output[i + 9].event.type == MidiEvent::Type::AllSoundOff);
        CHECK(h.output[i + 9].event.performanceSerial == h.output[i].event.performanceSerial);
    }
    h.input (gesture (MidiEvent::Type::AllNotesOff, 0, 2, 3));
    h.run (12001);
    const auto events = h.notes (0);
    REQUIRE(events.size() == 18);
    CHECK(events.back().event.local);
    CHECK(events.back().event.note == 74);
}

TEST_CASE("Chord Repeat fits sixteen five-tone chords with Add Bass and Strum")
{
    Harness h;
    h.config = chords (true);
    h.config.layers[0].order = ArpOrder::ChordRepeat;
    h.config.chords.shapes.fill (ChordShape::Eleventh);
    h.config.chords.bass = true;
    h.config.chords.strum = 1;
    h.begin();
    allocationCount = 0;
    countAllocations = true;
    for (int channel = 1; channel <= 16; ++channel)
        h.input (note (0, 60, 92, channel));
    h.run (18001);
    countAllocations = false;
    CHECK(allocationCount == 0);
    CHECK_FALSE(h.transformer.limitReached());
    const auto events = h.notes (0);
    REQUIRE(events.size() == 192);
    for (std::size_t i = 32; i < 112; ++i)
    {
        CHECK(events[i].frame == 12000);
        CHECK(events[i].event.type == MidiEvent::Type::NoteOn);
        CHECK(events[i + 80].frame == 18000);
        CHECK(events[i + 80].event.performanceSerial == events[i].event.performanceSerial);
    }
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
    CHECK(second[0].event.note == first[0].event.note - 12);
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

std::vector<std::uint64_t> swungStrikes (int rate, ArpFeel feel, int swing, std::uint64_t until)
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.config.layers[0].rate = rate;
    h.config.layers[0].feel = feel;
    h.config.swing = swing;
    h.begin();
    h.input (note (0, 60));
    h.run (until);
    return h.strikes();
}

// Studio Player 1.4.1 at 48 kHz and 120 BPM, from an even sixteenth line of its clock (#379 Swing probe).
TEST_CASE("Swing delays only the steps on odd sixteenth lines, as in Studio Player")
{
    CHECK(swungStrikes (8, ArpFeel::Straight, 50, 36001) == std::vector<std::uint64_t> {0, 12000, 24000, 36000});
    CHECK(swungStrikes (8, ArpFeel::Straight, 100, 36001) == std::vector<std::uint64_t> {0, 12000, 24000, 36000});
    CHECK(swungStrikes (8, ArpFeel::Triplet, 100, 24001) == std::vector<std::uint64_t> {0, 8000, 16000, 24000});
    CHECK(swungStrikes (4, ArpFeel::Straight, 100, 48001) == std::vector<std::uint64_t> {0, 24000, 48000});
    CHECK(swungStrikes (16, ArpFeel::Straight, 50, 24001) == std::vector<std::uint64_t> {0, 7000, 12000, 19000, 24000});
    CHECK(swungStrikes (16, ArpFeel::Straight, 100, 24001) == std::vector<std::uint64_t> {0, 8000, 12000, 20000, 24000});
    CHECK(swungStrikes (32, ArpFeel::Straight, 50, 12001) == std::vector<std::uint64_t> {0, 3000, 7000, 9000, 12000});
    CHECK(swungStrikes (32, ArpFeel::Straight, 100, 12001) == std::vector<std::uint64_t> {0, 3000, 8000, 9000, 12000});
    CHECK(swungStrikes (8, ArpFeel::Dotted, 100, 54001) == std::vector<std::uint64_t> {0, 20000, 36000});
}

// Studio Player 1.4.1 with legato off: each note lasts its stored note length times the step (#379 Gate probe).
TEST_CASE("Gate ends each step at the Studio Player note length")
{
    for (const auto& [gate, length] : {std::pair {25, 3000}, std::pair {50, 6000}, std::pair {99, 11880}})
    {
        Harness h;
        h.config = chords (true);
        h.config.chords.enabled = false;
        h.config.layers[0].gate = gate;
        h.begin();
        h.input (note (0, 60));
        h.run (24001);
        const auto result = h.notes (0);
        REQUIRE(result.size() >= 3);
        CHECK(result[0].frame == 0);
        CHECK(result[1].event.type == MidiEvent::Type::NoteOff);
        CHECK(result[1].frame == static_cast<std::uint64_t> (length));
        CHECK(result[2].frame == 12000);
    }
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

TEST_CASE("performance activity reports the step of each running layer and the generated pitches")
{
    Harness h;
    h.config = chords (true);
    h.begin();
    PerformanceActivity idle;
    h.transformer.activity (idle);
    CHECK (idle.steps == std::array<int, 3> {{-1, -1, -1}});

    // Key 60 plays C Major Up in eighth notes: 60 at frame 0, then 64 at frame 12,000.
    h.input (note (0, 60));
    h.run (1);
    PerformanceActivity first;
    h.transformer.activity (first);
    CHECK (first.steps[0] >= 0);
    CHECK (first.steps[1] == -1);
    CHECK (first.steps[2] == -1);
    CHECK ((first.notes[0] >> 60 & 1U) == 1U);

    h.run (12001);
    PerformanceActivity second;
    h.transformer.activity (second);
    CHECK (second.steps[0] == (first.steps[0] + 1) % 24);
    // The 50% gate ended 60 at frame 6,000, and 64 sounds from frame 12,000.
    CHECK ((second.notes[1] & 1U) == 1U);
    CHECK ((second.notes[0] >> 60 & 1U) == 0U);

    // The buffer returns the same values to a reader on another thread.
    PerformanceActivityBuffer buffer;
    buffer.publish (second);
    const auto read = buffer.read();
    CHECK (read.steps == second.steps);
    CHECK (read.notes == second.notes);
}

namespace
{
// An editor note as the adapter gives it: the local origin and stream, and the typed offset.
MidiEvent localNote (std::size_t at, int pitch, int channel, bool raisedOffset, MidiEvent::Type type = MidiEvent::Type::NoteOn)
{
    auto event = note (at, pitch, 96, channel);
    event.type = type;
    event.local = true;
    event.stream = 16;
    event.localQuarterToneRequest = raisedOffset && type == MidiEvent::Type::NoteOn;
    event.tuningCents = event.localQuarterToneRequest ? 50 : 0;
    return event;
}

MidiEvent selectOffset (int channel, int value)
{
    MidiEvent event;
    event.type = MidiEvent::Type::ControlChange;
    event.controller = 119;
    event.value = value;
    event.channel = channel;
    return event;
}
} // namespace

TEST_CASE("Local Smart Chords use the typed offset, ignore CC 119, and release each owner alone")
{
    const auto runtime = runtimeFixture();
    PresetProcessor local (*runtime, 48000.0), external (*runtime, 48000.0), localOff (*runtime, 48000.0),
        ordinary (*runtime, 48000.0);
    PerformanceSnapshot performance;
    performance.config = chords();
    performance.tuning = makeTuningSettings (TuningMode::QuarterToneKeys, 0, 1);
    performance.hasTuning = true;
    auto modeOff = performance;
    modeOff.tuning = makeTuningSettings (TuningMode::Standard, 0, 2);

    // The local side asks the opposite of each CC 119. The external side gets the same offsets from CC 119 alone.
    const std::array<MidiEvent, 4> localStrikes {
        selectOffset (2, 127), selectOffset (3, 0), localNote (0, 60, 2, false), localNote (0, 60, 3, true)};
    const std::array<MidiEvent, 4> externalStrikes {
        selectOffset (2, 0), selectOffset (3, 127), note (0, 60, 96, 2), note (0, 60, 96, 3)};
    const std::array<MidiEvent, 2> ordinaryStrikes {note (0, 60, 96, 2), note (0, 60, 96, 3)};
    // Only the ordinary C releases. Its chord ends, and the raised chord keeps sounding.
    const std::array<MidiEvent, 1> localRelease {localNote (0, 60, 2, false, MidiEvent::Type::NoteOff)};
    const std::array<MidiEvent, 1> externalRelease {off (0, 60, 80, 2)};

    std::array<StereoBlock, 6> localOutput, externalOutput, localOffOutput, ordinaryOutput;
    bool raisedDiffers = false;
    for (std::size_t block = 0; block < localOutput.size(); ++block)
    {
        const auto* localEvents = block == 0 ? localStrikes.data() : block == 2 ? localRelease.data() : nullptr;
        const auto localCount = block == 0 ? localStrikes.size() : block == 2 ? localRelease.size() : 0;
        const auto* externalEvents = block == 0 ? externalStrikes.data() : block == 2 ? externalRelease.data() : nullptr;
        const auto externalCount = block == 0 ? externalStrikes.size() : block == 2 ? externalRelease.size() : 0;
        const auto* ordinaryEvents = block == 0 ? ordinaryStrikes.data() : block == 2 ? externalRelease.data() : nullptr;
        const auto ordinaryCount = block == 0 ? ordinaryStrikes.size() : block == 2 ? externalRelease.size() : 0;
        local.processBlock (localOutput[block], localEvents, localCount, StereoBlock::frames, performance);
        external.processBlock (externalOutput[block], externalEvents, externalCount, StereoBlock::frames, performance);
        localOff.processBlock (localOffOutput[block], localEvents, localCount, StereoBlock::frames, modeOff);
        ordinary.processBlock (ordinaryOutput[block], ordinaryEvents, ordinaryCount, StereoBlock::frames, modeOff);
        CHECK(localOutput[block].left == externalOutput[block].left);
        CHECK(localOutput[block].right == externalOutput[block].right);
        // With the switch off, the typed offset plays the ordinary pitch.
        CHECK(localOffOutput[block].left == ordinaryOutput[block].left);
        raisedDiffers = raisedDiffers || localOutput[block].left != ordinaryOutput[block].left;
    }
    CHECK(raisedDiffers);
}

TEST_CASE("A local Arpeggiator keeps an ordinary key and its raised neighbor as separate owners")
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.begin();
    h.input (localNote (0, 60, 2, false));
    h.input (localNote (0, 60, 3, true));
    h.run (12001);
    auto strikes = [&] (std::size_t from)
    {
        std::vector<Result> result;
        const auto notes = h.notes (0);
        for (std::size_t i = from; i < notes.size(); ++i)
            if (notes[i].event.type == MidiEvent::Type::NoteOn)
                result.push_back (notes[i]);
        return result;
    };
    const auto both = strikes (0);
    REQUIRE(both.size() >= 2);
    CHECK(std::any_of (both.begin(), both.end(), [] (const Result& item) { return item.event.tuningCents; }));
    CHECK(std::any_of (both.begin(), both.end(), [] (const Result& item) { return ! item.event.tuningCents; }));
    for (const auto& item : both)
        CHECK(item.event.local);

    // The raised key releases alone. The pattern then plays only the ordinary key.
    h.input (localNote (12001, 60, 3, false, MidiEvent::Type::NoteOff));
    const auto releasedAt = h.notes (0).size();
    h.run (60001);
    const auto after = strikes (releasedAt);
    REQUIRE_FALSE(after.empty());
    for (const auto& item : after)
        CHECK_FALSE(item.event.tuningCents);
    // Each release that the pattern sends keeps the offset of its own strike.
    const auto notes = h.notes (0);
    for (const auto& item : notes)
        if (item.event.type == MidiEvent::Type::NoteOff)
        {
            const auto strike = std::find_if (notes.begin(), notes.end(), [&] (const Result& candidate) {
                return candidate.event.type == MidiEvent::Type::NoteOn
                    && candidate.event.performanceSerial == item.event.performanceSerial;
            });
            REQUIRE(strike != notes.end());
            CHECK(item.event.tuningCents == strike->event.tuningCents);
        }
}

namespace
{
// Layer 1 plays Rate 8 Straight on key 60 with DAW grid and a running transport at 120 BPM from beat 0.
Harness gridHarness()
{
    Harness h;
    h.config = chords (true);
    h.config.chords.enabled = false;
    h.config.arpStart = ArpStart::DawGrid;
    h.playing = true;
    return h;
}
} // namespace

TEST_CASE("DAW grid starts on the current line or the next line and never before the key")
{
    for (const std::uint64_t blockSize : {512U, 700U, 1024U})
    {
        auto onLine = gridHarness();
        onLine.play (12000, blockSize);
        onLine.key (note (0, 60), 12000, blockSize);
        onLine.play (40000, blockSize);
        CHECK(onLine.strikes() == std::vector<std::uint64_t> {12000, 24000, 36000});

        auto after = gridHarness();
        after.play (12001, blockSize);
        after.key (note (0, 60), 12001, blockSize);
        after.play (40000, blockSize);
        CHECK(after.strikes() == std::vector<std::uint64_t> {24000, 36000});
        const auto notes = after.notes (0);
        REQUIRE(notes.size() >= 2);
        CHECK(notes[1].event.type == MidiEvent::Type::NoteOff);
        CHECK(notes[1].frame == 30000);
    }

    // Each layer waits for a line of its own interval.
    auto layers = gridHarness();
    layers.config.layers[1] = layers.config.layers[0];
    layers.config.layers[1].feel = ArpFeel::Triplet;
    layers.play (12001);
    layers.key (note (0, 60), 12001);
    layers.play (25000);
    const auto first = layers.notes (0);
    const auto second = layers.notes (1);
    REQUIRE_FALSE(first.empty());
    REQUIRE_FALSE(second.empty());
    CHECK(first[0].frame == 24000);
    CHECK(second[0].frame == 16000);
}

TEST_CASE("DAW grid cancels a pending start on release and keeps it with Hold")
{
    auto released = gridHarness();
    released.play (12001);
    released.key (note (0, 60), 12001);
    released.play (20000);
    PerformanceActivity pending;
    released.transformer.activity (pending);
    CHECK(pending.steps[0] == -1);
    released.key (off (0, 60), 20000);
    released.play (60000);
    CHECK(released.notes().empty());

    auto held = gridHarness();
    held.config.hold = true;
    held.play (12001);
    held.key (note (0, 60), 12001);
    held.play (20000);
    held.key (off (0, 60), 20000);
    held.play (40000);
    CHECK(held.strikes() == std::vector<std::uint64_t> {24000, 36000});
}

TEST_CASE("DAW grid plays as Key press with Free, a stopped transport or Key press")
{
    for (int variant = 0; variant < 3; ++variant)
    {
        auto h = gridHarness();
        if (variant == 0)
            h.config.arpStart = ArpStart::KeyPress;
        else if (variant == 1)
            h.config.sync = false;
        else
            h.playing = false;
        h.play (12001);
        h.key (note (0, 60), 12001);
        h.play (40000);
        const auto strikes = h.strikes();
        REQUIRE_FALSE(strikes.empty());
        CHECK(strikes[0] == 12001);
        CHECK(strikes.size() == 3);
    }
}

TEST_CASE("DAW grid moves a Smart Chords pattern to the next line and keeps Strum on the key")
{
    // A key at beat 0.25 plays at once with Key press and on beat 0.5 with DAW grid.
    for (const std::uint64_t blockSize : {512U, 700U})
    {
        CAPTURE(blockSize);
        auto keyPress = gridHarness();
        keyPress.config.chords.enabled = true;
        keyPress.config.arpStart = ArpStart::KeyPress;
        keyPress.play (6000, blockSize);
        keyPress.key (note (0, 60), 6000, blockSize);
        keyPress.play (50000, blockSize);

        auto grid = gridHarness();
        grid.config.chords.enabled = true;
        grid.play (6000, blockSize);
        grid.key (note (0, 60), 6000, blockSize);
        grid.play (56000, blockSize);

        CHECK(keyPress.strikes() == std::vector<std::uint64_t> {6000, 18000, 30000, 42000});
        CHECK(grid.strikes() == std::vector<std::uint64_t> {12000, 24000, 36000, 48000});
        const auto early = keyPress.notes (0);
        const auto late = grid.notes (0);
        REQUIRE(early.size() == late.size());
        for (std::size_t i = 0; i < early.size(); ++i)
        {
            CHECK(late[i].event.type == early[i].event.type);
            CHECK(late[i].event.note == early[i].event.note);
            CHECK(late[i].frame == early[i].frame + 6000);
        }
    }

    // Strum counts from the key. Full Strum gives E at frame 54,000, so the grid steps before it play C.
    auto strum = gridHarness();
    strum.config.chords.enabled = true;
    strum.config.chords.strum = 100;
    strum.play (6000);
    strum.key (note (0, 60), 6000);
    strum.play (50000);
    CHECK(strum.strikes() == std::vector<std::uint64_t> {12000, 24000, 36000, 48000});
    for (const auto& item : strum.notes (0))
        CHECK(item.event.note == 60);
}

TEST_CASE("a pending DAW grid start follows tempo, transport stop and position jumps")
{
    auto stopped = gridHarness();
    stopped.play (12001);
    stopped.key (note (0, 60), 12001);
    stopped.play (12288);
    stopped.playing = false;
    stopped.play (13000);
    CHECK(stopped.strikes() == std::vector<std::uint64_t> {12288});

    // The jump puts beat 10.1 at frame 12288. The next line is beat 10.5, 9,600 frames later.
    auto jumped = gridHarness();
    jumped.play (12001);
    jumped.key (note (0, 60), 12001);
    jumped.play (12288);
    jumped.ppqOrigin = 10.1 - 12288.0 / 24000.0;
    jumped.play (22000);
    CHECK(jumped.strikes() == std::vector<std::uint64_t> {21888});

    // At 60 BPM from frame 12288, beat 0.512 continues, and beat 1.0 falls 23,424 frames later.
    auto slower = gridHarness();
    slower.play (12001);
    slower.key (note (0, 60), 12001);
    slower.play (12288);
    slower.tempo = 60.0;
    slower.ppqOrigin = 0.512 - 12288.0 / 48000.0;
    slower.play (36000);
    CHECK(slower.strikes() == std::vector<std::uint64_t> {35712});
}

TEST_CASE("a pending DAW grid start is placed again at a block that begins on its old strike")
{
    // With 480-frame blocks, frame 24000 starts a block and is the planned strike for a key at 12001.
    auto steady = gridHarness();
    steady.play (12001, 480);
    steady.key (note (0, 60), 12001, 480);
    steady.play (30000, 480);
    CHECK(steady.strikes() == std::vector<std::uint64_t> {24000});

    // The host reports beat 0.95 at frame 24000. Beat 1.0 is 1,200 frames later.
    auto seek = gridHarness();
    seek.play (12001, 480);
    seek.key (note (0, 60), 12001, 480);
    seek.play (24000, 480);
    seek.ppqOrigin = -0.05;
    seek.play (30000, 480);
    CHECK(seek.strikes() == std::vector<std::uint64_t> {25200});

    // At 60 BPM, the same beat gives 2,400 frames to beat 1.0.
    auto slower = gridHarness();
    slower.play (12001, 480);
    slower.key (note (0, 60), 12001, 480);
    slower.play (24000, 480);
    slower.tempo = 60.0;
    slower.ppqOrigin = 0.95 - 24000.0 / 48000.0;
    slower.play (30000, 480);
    CHECK(slower.strikes() == std::vector<std::uint64_t> {26400});
}

TEST_CASE("DAW grid delays a first step on an odd sixteenth line by Swing")
{
    auto h = gridHarness();
    h.config.layers[0].rate = 16;
    h.config.swing = 50;
    h.play (1);
    h.key (note (0, 60), 1);
    h.play (24001);
    CHECK(h.strikes() == std::vector<std::uint64_t> {7000, 12000, 19000, 24000});
}
