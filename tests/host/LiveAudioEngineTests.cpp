#include <doctest/doctest.h>

#include "LiveAudioEngine.h"
#include "Preset.h"
#include "Win.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
class CountingEngine final : public solstice::host::LiveAudioEngine
{
public:
    explicit CountingEngine(
        int* destructionCountIn, int* releaseCountIn = nullptr)
        : destructionCount(destructionCountIn),
          releaseCount(releaseCountIn)
    {
    }

    ~CountingEngine() override
    {
        ++*destructionCount;
    }

    void prepare(double, int) override {}
    void processBlock(juce::AudioBuffer<float>&,
                      juce::MidiBuffer&) noexcept override {}
    void reset() noexcept override {}
    void release() override
    {
        if (releaseCount != nullptr)
            ++*releaseCount;
    }

private:
    int* destructionCount;
    int* releaseCount;
};

thread_local bool countAllocations = false;
thread_local std::size_t allocationCount = 0;
}

void* operator new (std::size_t size)
{
    if (countAllocations)
        ++allocationCount;
    if (auto* memory = std::malloc (std::max (size, std::size_t {1})))
        return memory;
    throw std::bad_alloc {};
}

void* operator new[] (std::size_t size)
{
    return ::operator new (size);
}

void operator delete (void* memory) noexcept
{
    std::free (memory);
}

void operator delete[] (void* memory) noexcept
{
    ::operator delete (memory);
}

void operator delete (void* memory, std::size_t) noexcept
{
    ::operator delete (memory);
}

void operator delete[] (void* memory, std::size_t) noexcept
{
    ::operator delete (memory);
}

void* operator new (std::size_t size, std::align_val_t alignment)
{
    if (countAllocations)
        ++allocationCount;
#ifdef _WIN32
    if (auto* memory = _aligned_malloc (
            std::max (size, std::size_t {1}),
            static_cast<std::size_t> (alignment)))
        return memory;
#else
    void* memory = nullptr;
    if (::posix_memalign (
            &memory,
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

void operator delete (void* memory, std::align_val_t) noexcept
{
#ifdef _WIN32
    _aligned_free (memory);
#else
    std::free (memory);
#endif
}

void operator delete[] (void* memory, std::align_val_t) noexcept
{
#ifdef _WIN32
    _aligned_free (memory);
#else
    std::free (memory);
#endif
}

void operator delete (void* memory, std::size_t, std::align_val_t) noexcept
{
#ifdef _WIN32
    _aligned_free (memory);
#else
    std::free (memory);
#endif
}

void operator delete[] (void* memory, std::size_t, std::align_val_t) noexcept
{
#ifdef _WIN32
    _aligned_free (memory);
#else
    std::free (memory);
#endif
}

namespace
{
std::shared_ptr<const solstice::preset::PresetDocument> noiseDocument ()
{
    auto baseline = solstice::preset::baseline();
    const auto set = [&] (const std::string& id, const std::string& value)
    {
        const auto parameter = std::find_if (
            baseline.parameters.begin(), baseline.parameters.end(),
            [&] (const solstice::preset::BaselineParameter& item)
            { return item.id == id; });
        REQUIRE(parameter != baseline.parameters.end());
        parameter->defaultToken = value;
    };
    for (std::size_t slot = 1; slot <= 6; ++slot)
    {
        const auto source = "Source " + std::to_string (slot) + " ";
        set (source + "Enabled", slot == 1 ? "1" : "0");
        set (source + "Type", "2");
        set (source + "Level", "1");
        for (const auto* bus : {
                 "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" })
            set (source + "to " + std::string (bus) + " Mixer Gain",
                 slot == 1 && std::string_view (bus) == "Dry"
                     ? "1" : "0");
    }
    set ("Filter Routing Type", "1");
    set ("Amp Envelope Release", "0.2");
    // The Equator2 init routes stay: the Amp Envelope output routes release each note.
    const auto parsed = solstice::preset::parse (solstice::preset::emitCanonical (
        baseline, "00000000000000000000000000000002"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

solstice::host::LiveAudioEngineResult compileNoise ()
{
    return solstice::host::compilePresetEngine (
        *noiseDocument(), 48000.0, {}, {});
}

void appendNoteEvents (juce::MidiBuffer& midi, int start, int end)
{
    if (start <= 0 && end > 0)
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0 - start);
    if (start <= 100 && end > 100)
        midi.addEvent (juce::MidiMessage::pitchWheel (1, 10000), 100 - start);
    if (start <= 300 && end > 300)
        midi.addEvent (
            juce::MidiMessage::channelPressureChange (1, 72), 300 - start);
    if (start <= 500 && end > 500)
        midi.addEvent (
            juce::MidiMessage::controllerEvent (1, 74, 30), 500 - start);
    if (start <= 700 && end > 700)
        midi.addEvent (
            juce::MidiMessage::noteOff (1, 60, 90.0F), 700 - start);
}

void appendU32 (std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    for (std::uint32_t shift = 0; shift < 32; shift += 8)
        bytes.push_back (static_cast<std::uint8_t> (value >> shift));
}

void appendText (
    std::vector<std::uint8_t>& bytes, const std::string_view text)
{
    bytes.insert (bytes.end(), text.begin(), text.end());
}

void writeRetryWavetable (
    const std::filesystem::path& file, const std::string_view id)
{
    std::vector<std::uint8_t> bytes;
    appendText (bytes, "ROLI");
    appendU32 (bytes, 1);
    appendText (bytes, id);
    bytes.push_back (0);
    appendU32 (bytes, 1);
    appendText (bytes, "Synthetic");
    bytes.push_back (0);
    appendU32 (bytes, 4);
    appendText (bytes, "ROLI");
    appendU32 (bytes, 1);
    appendU32 (bytes, 1);
    appendU32 (bytes, 16);
    appendU32 (bytes, 44'100);
    appendU32 (bytes, 4);
    appendU32 (bytes, 0);
    appendU32 (bytes, 0);
    appendU32 (bytes, 0);
    constexpr std::array<std::uint32_t, 8> masks {
        0x04AC3C12U, 0x171EEA3AU, 0x3C4A7AC0U, 0xA0DE8F11U,
        0x5B7B4F2DU, 0xE13E0C37U, 0x8D5E6A19U, 0x2C91B5F4U};
    for (std::uint32_t frame = 0; frame < 4; ++frame)
    {
        const auto scaled = frame * 0x727AC02DU;
        const auto encoded = static_cast<std::uint16_t> (
            frame * 4000
            ^ static_cast<std::uint16_t> (
                (scaled ^ masks[scaled & 7U]) >> 16U));
        bytes.push_back (static_cast<std::uint8_t> (encoded));
        bytes.push_back (static_cast<std::uint8_t> (encoded >> 8));
    }
    std::filesystem::create_directories (file.parent_path());
    std::ofstream output (file, std::ios::binary);
    output.write (
        reinterpret_cast<const char*> (bytes.data()),
        static_cast<std::streamsize> (bytes.size()));
    REQUIRE(output.good());
}

class InstalledRetryWavetable
{
public:
    InstalledRetryWavetable ()
    {
        const auto documents =
            solstice::win::knownFolder (
                solstice::win::KnownFolder::PublicDocuments);
        REQUIRE(documents.status.ok);
        path = documents.path / "ROLI" / "Soundpacks"
            / "SolsticeHostRetryRegression"
            / "Equator2" / "Samples"
            / "Synthetic.equatorwavetable";
        std::error_code error;
        std::filesystem::remove_all(path.parent_path(), error);
    }

    ~InstalledRetryWavetable ()
    {
        std::error_code error;
        std::filesystem::remove_all(path.parent_path(), error);
    }

    std::filesystem::path path;
};
} // namespace

TEST_CASE("desktop engine names the rejected modulation route")
{
    const auto document = noiseDocument();
    const auto glide = solstice::preset::planModMatrixAdd (
        *document, "Glidetracking:0", "Source 1:1");
    REQUIRE(glide.valid());
    const auto supported = solstice::preset::apply (*document, glide.plan);
    REQUIRE(supported.valid());
    REQUIRE(solstice::host::compilePresetEngine (
        *supported.document, 48000.0, {}, {}).engine);
    const auto feedback = solstice::preset::planModMatrixAdd (
        *supported.document, "Multi-mod 1:0", "Multi-mod 1:0");
    REQUIRE(feedback.valid());
    const auto rejected = solstice::preset::apply (
        *supported.document, feedback.plan);
    REQUIRE(rejected.valid());

    const auto compiled = solstice::host::compilePresetEngine (
        *rejected.document, 48000.0, {}, {});

    CHECK_FALSE(compiled.engine);
    CHECK(compiled.error
        == "Modulation route 2 (Multi-mod 1:0 to Multi-mod 1:0) is unsupported.");
}

TEST_CASE("built-in init MPE plays with empty asset roots")
{
    const auto canonical = solstice::preset::parse (solstice::preset::emitCanonical (
        solstice::preset::baseline(), "00000000000000000000000000000003"));
    REQUIRE(canonical.valid());
    // The export uses the factory Digital wavetable, so a computer without ROLI files cannot play it.
    CHECK_FALSE(solstice::host::compilePresetEngine (
        *canonical.document, 48000.0, {}, {}).ok());

    const auto parsed = solstice::preset::parse (
        solstice::preset::emitInitMpe ("00000000000000000000000000000003"));
    REQUIRE(parsed.valid());
    REQUIRE(parsed.document->wavetableSlots().size() == 6);
    for (const auto& slot : parsed.document->wavetableSlots())
        CHECK(slot.id.value == "sine");
    auto compiled = solstice::host::compilePresetEngine (
        *parsed.document, 48000.0, {}, {});
    INFO(compiled.error);
    REQUIRE(compiled.ok());
    compiled.engine->prepare (48000.0, 512);
    float peak = 0.0F;
    for (int block = 0; block < 20; ++block)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        if (block == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
        compiled.engine->processBlock (buffer, midi);
        peak = std::max (peak, buffer.getMagnitude (0, 512));
    }
    CHECK(std::isfinite (peak));
    CHECK(peak > 0.01F);
}

TEST_CASE("engine handoff adopts one candidate at block entry")
{
    int destructions = 0;
    solstice::host::LiveAudioEngineHandoff handoff;
    auto first = std::make_unique<CountingEngine>(&destructions);
    auto* firstPointer = first.get();
    handoff.start(std::move(first), 1);
    CHECK(handoff.active() == firstPointer);
    CHECK(handoff.generation() == 1);

    auto second = std::make_unique<CountingEngine>(&destructions);
    auto* secondPointer = second.get();
    CHECK(handoff.publish(std::move(second), 2).empty());
    CHECK_FALSE(handoff.accept(2));
    CHECK(handoff.active() == firstPointer);

    auto extra = std::make_unique<CountingEngine>(&destructions);
    CHECK(handoff.publish(std::move(extra), 3)
          == "A live audio candidate is already waiting.");
    CHECK(handoff.blockEntry() == secondPointer);
    CHECK(handoff.generation() == 2);
    CHECK(handoff.accept(2));
    CHECK(handoff.active() == secondPointer);
    CHECK(destructions == 2);

    handoff.clear();
    CHECK(destructions == 3);
}

TEST_CASE("engine handoff releases a rejected candidate")
{
    int destructions = 0;
    int releases = 0;
    solstice::host::LiveAudioEngineHandoff handoff;
    auto first = std::make_unique<CountingEngine>(
        &destructions, &releases);
    handoff.start(std::move(first), 1);
    auto second = std::make_unique<CountingEngine>(
        &destructions, &releases);
    REQUIRE(handoff.publish(std::move(second), 2).empty());

    CHECK(handoff.reject(2));
    CHECK(handoff.generation() == 1);
    CHECK(releases == 1);
    CHECK(destructions == 1);

    handoff.clear();
    CHECK(releases == 2);
    CHECK(destructions == 2);
}

TEST_CASE("engine handoff ignores a stale reset generation")
{
    int destructions = 0;
    solstice::host::LiveAudioEngineHandoff handoff;
    handoff.start (std::make_unique<CountingEngine>(&destructions), 2);

    CHECK_FALSE(handoff.recordReset (1));
    CHECK(handoff.generation() == 2);
    CHECK(handoff.recordReset (3));
    CHECK(handoff.generation() == 3);
}

TEST_CASE("native live engine chunks a variable host block with rebased MIDI")
{
    auto single = compileNoise();
    auto chunked = compileNoise();
    REQUIRE(single.ok());
    REQUIRE(chunked.ok());
    single.engine->prepare (48000.0, 2048);
    chunked.engine->prepare (48000.0, 2048);

    juce::AudioBuffer<float> expected (2, 2048);
    juce::MidiBuffer expectedMidi;
    appendNoteEvents (expectedMidi, 0, 2048);
    single.engine->processBlock (expected, expectedMidi);

    juce::AudioBuffer<float> actual (2, 2048);
    const std::array<int, 5> sizes {64, 448, 512, 512, 512};
    int position = 0;
    for (const auto size : sizes)
    {
        juce::AudioBuffer<float> part (2, size);
        juce::MidiBuffer midi;
        appendNoteEvents (midi, position, position + size);
        chunked.engine->processBlock (part, midi);
        for (int channel = 0; channel < 2; ++channel)
            actual.copyFrom (
                channel, position, part, channel, 0, size);
        position += size;
    }

    REQUIRE(position == actual.getNumSamples());
    CHECK(expected.getRMSLevel (0, 0, actual.getNumSamples()) > 0.001);
    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < actual.getNumSamples(); ++sample)
            CHECK(expected.getSample (channel, sample)
                  == actual.getSample (channel, sample));
}

TEST_CASE("native live engine uses the device sample rate after compile")
{
    const auto document = noiseDocument();
    const auto type = solstice::preset::planParamValue (
        *document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto typed = solstice::preset::apply (*document, type.plan);
    REQUIRE(typed.valid());
    const auto choice = solstice::preset::planWavetableChoice (
        *typed.document, 1, "sine", "");
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (*typed.document, choice.plan);
    REQUIRE(edited.valid());
    const auto envelope = solstice::preset::planParamValue (
        *edited.document, "Amp Envelope Release", "0.08");
    REQUIRE(envelope.valid());
    const auto final = solstice::preset::apply (*edited.document, envelope.plan);
    REQUIRE(final.valid());
    auto compiled = solstice::host::compilePresetEngine (
        *final.document, 48000.0, {}, {});
    REQUIRE(compiled.ok());

    for (const int rate : {44100, 48000, 96000})
    {
        CAPTURE(rate);
        compiled.engine->prepare (static_cast<double> (rate), 512);
        const auto onset = rate / 10;
        const auto release = rate * 3 / 4;
        juce::AudioBuffer<float> buffer (2, 512);
        std::vector<float> samples (static_cast<std::size_t> (rate), 0.0F);
        allocationCount = 0;
        for (int position = 0; position < rate; position += 512)
        {
            juce::MidiBuffer midi;
            if (onset >= position && onset < position + 512)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), onset - position);
            if (release >= position && release < position + 512)
                midi.addEvent (juce::MidiMessage::noteOff (1, 60, 0.0F), release - position);
            countAllocations = true;
            compiled.engine->processBlock (buffer, midi);
            countAllocations = false;
            const auto count = std::min (512, rate - position);
            std::copy_n (buffer.getReadPointer (0), count, samples.begin() + position);
        }
        CHECK(allocationCount == 0);
        CHECK(std::all_of (samples.begin(), samples.begin() + onset,
                           [] (const float value) { return value == 0.0F; }));
        CHECK(std::abs (samples[static_cast<std::size_t> (onset + rate / 100)]) > 0.001F);

        int first = -1;
        int last = -1;
        int crossings = 0;
        for (int frame = onset + rate / 20; frame < release - rate / 20; ++frame)
        {
            if (samples[static_cast<std::size_t> (frame - 1)] > 0.0F
                || samples[static_cast<std::size_t> (frame)] <= 0.0F)
                continue;
            if (first < 0)
                first = frame;
            last = frame;
            ++crossings;
        }
        REQUIRE(crossings > 2);
        const auto pitch = static_cast<double> (crossings - 1) * rate / (last - first);
        CHECK(std::abs (pitch - 261.6255653005986) < 0.5);
        const auto audible = [] (const float* data, const int count)
        {
            return std::any_of (data, data + count,
                [] (const float value) { return std::abs (value) > 0.001F; });
        };
        CHECK(audible (samples.data() + release + rate / 20, 512));
        CHECK_FALSE(audible (samples.data() + rate - 512, 512));
    }
}

TEST_CASE("native live engine allocates no memory in the audio callback")
{
    auto compiled = compileNoise();
    REQUIRE(compiled.ok());
    compiled.engine->prepare (48000.0, 2048);
    juce::AudioBuffer<float> buffer (2, 2048);
    juce::MidiBuffer midi;
    appendNoteEvents (midi, 0, 2048);

    allocationCount = 0;
    countAllocations = true;
    compiled.engine->processBlock (buffer, midi);
    countAllocations = false;
    CHECK(allocationCount == 0);
}

TEST_CASE("native live engine handles a 48 kHz to 384 kHz Grain Delay storage transition")
{
    const auto document = noiseDocument();
    const auto effect = solstice::preset::planEffectType (*document, 9, solstice::preset::EffectType::GrainDelay);
    REQUIRE(effect.valid());
    auto changed = solstice::preset::apply (*document, effect.plan);
    REQUIRE(changed.valid());
    for (const auto& field : std::array<std::pair<const char*, const char*>, 2> {{
             {"Effect 9 Delay BPM Sync Enabled", "1"}, {"Effect 9 Grain Delay Time", "1"}}})
    {
        const auto plan = solstice::preset::planParamValue (*changed.document, field.first, field.second);
        REQUIRE(plan.valid());
        changed = solstice::preset::apply (*changed.document, plan.plan);
        REQUIRE(changed.valid());
    }
    auto compiled = solstice::host::compilePresetEngine (*changed.document, 48000.0, {}, {});
    REQUIRE_MESSAGE(compiled.ok(), compiled.error);
    CHECK(compiled.engine->delayStorageLimitedSlot() == 0);
    const auto blocked = solstice::host::compilePresetEngine (*changed.document, 384000.0, {}, {});
    CHECK_FALSE(blocked.ok());
    CHECK(blocked.error.find ("Effect 9 (Grain Delay)") != std::string::npos);
    for (const auto rate : {384000.0, 48000.0})
    {
        CAPTURE(rate);
        CHECK_NOTHROW(compiled.engine->prepare (rate, 512));
        CHECK(compiled.engine->delayStorageLimitedSlot() == (rate == 384000.0 ? 9U : 0U));
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
        allocationCount = 0;
        countAllocations = true;
        compiled.engine->processBlock (buffer, midi);
        countAllocations = false;
        CHECK(allocationCount == 0);
        CHECK(buffer.getMagnitude (0, 0, 512) > 0.001F);
    }
}

TEST_CASE("native live engine releases CC123 and clears CC120 by channel")
{
    auto released = compileNoise();
    auto reset = compileNoise();
    REQUIRE(released.ok());
    REQUIRE(reset.ok());
    released.engine->prepare (48000.0, 512);
    reset.engine->prepare (48000.0, 512);

    juce::AudioBuffer<float> releasedBuffer (2, 512);
    juce::MidiBuffer releasedMidi;
    releasedMidi.addEvent (
        juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
    releasedMidi.addEvent (
        juce::MidiMessage::allNotesOff (1), 128);
    released.engine->processBlock (releasedBuffer, releasedMidi);

    juce::AudioBuffer<float> resetBuffer (2, 512);
    juce::MidiBuffer resetMidi;
    resetMidi.addEvent (
        juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
    resetMidi.addEvent (
        juce::MidiMessage::noteOn (2, 62, 100.0F), 0);
    resetMidi.addEvent (
        juce::MidiMessage::allSoundOff (1), 128);
    reset.engine->processBlock (resetBuffer, resetMidi);

    CHECK(releasedBuffer.getRMSLevel (0, 0, 128) > 0.001);
    CHECK(releasedBuffer.getRMSLevel (0, 129, 382) > 0.001);
    CHECK(resetBuffer.getRMSLevel (0, 129, 382) > 0.001);
    CHECK(resetBuffer.getRMSLevel (1, 129, 382) > 0.001);
}

TEST_CASE("native live engine starts at unity and keeps the master boost")
{
    auto initial = compileNoise();
    auto maximum = compileNoise();
    REQUIRE(initial.ok());
    REQUIRE(maximum.ok());
    initial.engine->prepare (48000.0, 512);
    maximum.engine->prepare (48000.0, 512);
    maximum.engine->setPerformance ({}, 1.0F);

    juce::AudioBuffer<float> first (2, 512);
    juce::AudioBuffer<float> boosted (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0F), 0);
    auto copy = midi;
    initial.engine->processBlock (first, midi);
    maximum.engine->processBlock (boosted, copy);

    const auto rms = first.getRMSLevel (0, 0, 512);
    REQUIRE(rms > 0.001F);
    CHECK(boosted.getRMSLevel (0, 0, 512) == 2.0F * rms);
}

TEST_CASE("native live engine follows standalone tempo and hands it to a replacement")
{
    auto document = noiseDocument();
    for (const auto& field : { std::pair { "Amp Envelope BPM Sync Enabled", "1" },
                               std::pair { "Amp Envelope Attack", "0.5" },
                               std::pair { "Amp Envelope Decay", "0" },
                               std::pair { "Amp Envelope Sustain", "1" } })
    {
        const auto plan = solstice::preset::planParamValue(*document, field.first, field.second);
        REQUIRE(plan.valid());
        const auto edited = solstice::preset::apply(*document, plan.plan);
        REQUIRE(edited.valid());
        document = edited.document;
    }
    const auto compile = [&]
    {
        auto result = solstice::host::compilePresetEngine(*document, 48000.0, {}, {});
        REQUIRE(result.ok());
        result.engine->prepare(48000.0, 512);
        return result;
    };
    const auto render = [](solstice::host::LiveAudioEngine& engine)
    {
        juce::AudioBuffer<float> buffer(2, 512);
        float rms = 0.0F;
        for (int block = 0; block < 30; ++block)
        {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, 100.0F), 0);
            engine.processBlock(buffer, midi);
            if (block == 20)
                rms = buffer.getRMSLevel(0, 0, 512);
        }
        return rms;
    };
    auto fast = compile();
    auto slow = compile();
    auto replacement = compile();
    fast.engine->setStandaloneTempo(120.0);
    slow.engine->setStandaloneTempo(60.0);
    const auto fastRms = render(*fast.engine);
    const auto slowRms = render(*slow.engine);
    REQUIRE(slowRms > 0.001F);
    CHECK(fastRms > 1.5F * slowRms);
    slow.engine->reset();

    solstice::host::LiveAudioEngineHandoff handoff;
    handoff.start(std::move(slow.engine), 1);
    auto* next = replacement.engine.get();
    REQUIRE(handoff.publish(std::move(replacement.engine), 2).empty());
    REQUIRE(handoff.blockEntry() == next);
    REQUIRE(handoff.accept(2));
    const auto inherited = render(*next);
    CHECK(inherited < 0.8F * fastRms);
    next->setStandaloneTempo(120.0);
    next->reset();
    CHECK(render(*next) > 1.5F * inherited);
}

TEST_CASE("native live engine scales JUCE float velocity")
{
    auto soft = compileNoise();
    auto loud = compileNoise();
    REQUIRE(soft.ok());
    REQUIRE(loud.ok());
    soft.engine->prepare (48000.0, 512);
    loud.engine->prepare (48000.0, 512);

    juce::AudioBuffer<float> softBuffer (2, 512);
    juce::AudioBuffer<float> loudBuffer (2, 512);
    juce::MidiBuffer softMidi;
    juce::MidiBuffer loudMidi;
    softMidi.addEvent (
        juce::MidiMessage::noteOn (1, 60, 0.25F), 0);
    loudMidi.addEvent (
        juce::MidiMessage::noteOn (1, 60, 1.0F), 0);
    soft.engine->processBlock (softBuffer, softMidi);
    loud.engine->processBlock (loudBuffer, loudMidi);

    const auto softRms = softBuffer.getRMSLevel (0, 0, 512);
    const auto loudRms = loudBuffer.getRMSLevel (0, 0, 512);
    CHECK(softRms > 0.001);
    // Noise ignores velocity. The init Strike route sets Amp Envelope Level to 0.5517 + 0.7909 × Strike,
    // and the loud note reaches the limit of 1. Studio Player gives the same ratio.
    CHECK(softRms / loudRms == doctest::Approx (0.5517045F + 0.7909091F * 0.25F).epsilon (0.001));
}

TEST_CASE("native live engine applies Quarter tones at block entry and keeps held offsets")
{
    const auto document = noiseDocument();
    const auto type = solstice::preset::planParamValue (*document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto typed = solstice::preset::apply (*document, type.plan);
    REQUIRE(typed.valid());
    const auto choice = solstice::preset::planWavetableChoice (*typed.document, 1, "sine", "");
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (*typed.document, choice.plan);
    REQUIRE(edited.valid());
    auto compiled = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    REQUIRE(compiled.ok());
    auto& engine = *compiled.engine;
    engine.prepare (48000.0, 8192);

    const auto block = [&engine] (const int controller)
    {
        juce::AudioBuffer<float> buffer (2, 8192);
        juce::MidiBuffer midi;
        if (controller > 0)
        {
            midi.addEvent (juce::MidiMessage::controllerEvent (1, 119, controller), 0);
            midi.addEvent (juce::MidiMessage::noteOn (1, 69, 1.0F), 0);
        }
        engine.processBlock (buffer, midi);
        const auto* samples = buffer.getReadPointer (0);
        double first = 0.0;
        double last = 0.0;
        int crossings = 0;
        for (int index = 1; index < buffer.getNumSamples(); ++index)
        {
            if (samples[index - 1] > 0.0F || samples[index] <= 0.0F)
                continue;
            const auto crossing = index - 1 + samples[index - 1] / (samples[index - 1] - samples[index]);
            if (crossings++ == 0)
                first = crossing;
            last = crossing;
        }
        return crossings < 2 ? 0.0 : (crossings - 1) * 48000.0 / (last - first);
    };

    // A foreign or older caller that never sets the switch keeps the ordinary pitch.
    CHECK(block (127) == doctest::Approx (440.0).epsilon (0.0003));
    engine.reset();

    engine.setQuarterTones (true, 1);
    CHECK(block (127) == doctest::Approx (452.893).epsilon (0.0003));
    // The switch turns off at the next block entry. The held note keeps its offset.
    engine.setQuarterTones (false, 2);
    CHECK(block (0) == doctest::Approx (452.893).epsilon (0.0003));
    engine.reset();
    CHECK(block (127) == doctest::Approx (440.0).epsilon (0.0003));
}

TEST_CASE("queued native engine adopts the latest Quarter tones block setting")
{
    const auto document = noiseDocument();
    const auto type = solstice::preset::planParamValue (*document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto typed = solstice::preset::apply (*document, type.plan);
    REQUIRE(typed.valid());
    const auto choice = solstice::preset::planWavetableChoice (*typed.document, 1, "sine", "");
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (*typed.document, choice.plan);
    REQUIRE(edited.valid());
    auto active = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    auto candidate = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    REQUIRE(active.ok());
    REQUIRE(candidate.ok());
    active.engine->prepare (48000.0, 8192);
    candidate.engine->prepare (48000.0, 8192);
    active.engine->setQuarterTones (false, 0);
    candidate.engine->setQuarterTones (false, 0);

    solstice::host::LiveAudioEngineHandoff handoff;
    handoff.start (std::move (active.engine), 1);
    REQUIRE(handoff.publish (std::move (candidate.engine), 2).empty());
    const auto latest = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::QuarterToneKeys, 0, 1);

    auto* adopted = handoff.blockEntry();
    REQUIRE(adopted != nullptr);
    juce::AudioBuffer<float> output (2, 8192);
    juce::MidiBuffer midi;
    midi.addEvent (
        juce::MidiMessage::controllerEvent (1, 119, 127), 0);
    midi.addEvent (
        juce::MidiMessage::noteOn (1, 69, 1.0F), 0);
    adopted->processBlockWithLocal (
        output, midi, nullptr, 0, &latest);
    REQUIRE(handoff.accept (2));

    const auto* samples = output.getReadPointer (0);
    double first = 0.0, last = 0.0;
    int crossings = 0;
    for (int index = 1; index < output.getNumSamples(); ++index)
    {
        if (samples[index - 1] > 0.0F || samples[index] <= 0.0F)
            continue;
        const auto crossing = index - 1
            + samples[index - 1] / (samples[index - 1] - samples[index]);
        if (crossings++ == 0)
            first = crossing;
        last = crossing;
    }
    const auto measured = crossings < 2 ? 0.0
        : (crossings - 1) * 48000.0 / (last - first);
    CHECK(measured == doctest::Approx (452.893).epsilon (0.0003));
}

TEST_CASE("native live engine resolves C and transposed Rast at block entry")
{
    const auto document = noiseDocument();
    const auto type = solstice::preset::planParamValue (*document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto typed = solstice::preset::apply (*document, type.plan);
    REQUIRE(typed.valid());
    const auto choice = solstice::preset::planWavetableChoice (*typed.document, 1, "sine", "");
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (*typed.document, choice.plan);
    REQUIRE(edited.valid());
    auto compiled = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    REQUIRE(compiled.ok());
    auto& engine = *compiled.engine;
    engine.prepare (48000.0, 8192);

    const auto frequency = [] (const juce::AudioBuffer<float>& buffer)
    {
        const auto* samples = buffer.getReadPointer (0);
        double first = 0.0, last = 0.0;
        int crossings = 0;
        for (int index = 1; index < buffer.getNumSamples(); ++index)
        {
            if (samples[index - 1] > 0.0F || samples[index] <= 0.0F)
                continue;
            const auto crossing = index - 1
                + samples[index - 1] / (samples[index - 1] - samples[index]);
            if (crossings++ == 0)
                first = crossing;
            last = crossing;
        }
        return crossings < 2 ? 0.0
            : (crossings - 1) * 48000.0 / (last - first);
    };
    const auto block = [&] (
        juce::MidiBuffer midi,
        const solstice::synth::AdditionalMidiEvent* local = nullptr,
        std::size_t localCount = 0)
    {
        juce::AudioBuffer<float> output (2, 8192);
        engine.processBlockWithLocal (output, midi, local, localCount);
        return frequency (output);
    };
    const auto strike = [] (int note)
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (2, note, 1.0F), 0);
        return midi;
    };
    const auto cRast = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam, 0, 1);
    const auto dRast = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam, 2, 1);

    REQUIRE(engine.setTuning (cRast));
    juce::MidiBuffer external;
    external.addEvent (
        juce::MidiMessage::controllerEvent (2, 119, 127), 0);
    external.addEvent (juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    CHECK(block (std::move (external))
          == doctest::Approx (320.2437).epsilon (0.0003));
    engine.reset();

    solstice::synth::AdditionalMidiEvent local;
    const auto message = juce::MidiMessage::noteOn (2, 64, 1.0F);
    local.size = static_cast<std::uint8_t> (message.getRawDataSize());
    std::copy_n (message.getRawData(), local.size, local.bytes.begin());
    local.quarterToneOffset = true;
    CHECK(block ({}, &local, 1)
          == doctest::Approx (320.2437).epsilon (0.0003));
    engine.reset();

    CHECK(block (strike (60))
          == doctest::Approx (261.6256).epsilon (0.0003));
    engine.reset();
    CHECK(block (strike (61))
          == doctest::Approx (277.1826).epsilon (0.0003));
    engine.reset();

    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));
    REQUIRE(engine.setTuning (dRast));
    CHECK(block ({}) == doctest::Approx (320.2437).epsilon (0.0003));
    CHECK(block (strike (64))
          == doctest::Approx (329.6276).epsilon (0.0003));
    engine.reset();

    const auto bayati = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::BayatiNahawand, 0, 2);
    REQUIRE(engine.setTuning (bayati));
    CHECK(block (strike (62))
          == doctest::Approx (285.3047).epsilon (0.0003));
    engine.reset();

    const auto cSuznak = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Suznak, 0, 3);
    REQUIRE(engine.setTuning (cSuznak));
    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));
    const auto cHijaz = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::HijazRast, 0, 4);
    REQUIRE(engine.setTuning (cHijaz));
    CHECK(block ({})
          == doctest::Approx (320.2437).epsilon (0.0003));
    CHECK(block (strike (64))
          == doctest::Approx (329.6276).epsilon (0.0003));
    engine.reset();
    REQUIRE(engine.setTuning (cSuznak));
    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));
    const auto bSuznak = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Suznak, 11, 4);
    REQUIRE(engine.setTuning (bSuznak));
    CHECK(block ({})
          == doctest::Approx (320.2437).epsilon (0.0003));
    CHECK(block (strike (64))
          == doctest::Approx (329.6276).epsilon (0.0003));
    engine.reset();
    CHECK(block (strike (63))
          == doctest::Approx (302.2688).epsilon (0.0003));
    engine.reset();

    auto adopted = solstice::host::compilePresetEngine (
        *edited.document, 48000.0, {}, {});
    REQUIRE(adopted.ok());
    adopted.engine->prepare (48000.0, 8192);
    REQUIRE(engine.setTuning (cRast));
    CHECK(block (strike (64))
          == doctest::Approx (320.2437).epsilon (0.0003));
    adopted.engine->inheritFrom (engine);
    juce::AudioBuffer<float> held (2, 8192), fresh (2, 8192);
    juce::MidiBuffer none, adoptedStrike;
    adopted.engine->processBlock (held, none);
    CHECK(frequency (held)
          == doctest::Approx (320.2437).epsilon (0.0003));
    adopted.engine->reset();
    adoptedStrike.addEvent (
        juce::MidiMessage::noteOn (2, 64, 1.0F), 0);
    adopted.engine->processBlock (fresh, adoptedStrike);
    CHECK(frequency (fresh)
          == doctest::Approx (320.2437).epsilon (0.0003));
    engine.reset();

    juce::MidiBuffer zeroVelocity;
    zeroVelocity.addEvent (juce::MidiMessage::noteOn (2, 64, 0.0F), 0);
    juce::AudioBuffer<float> silent (2, 512);
    engine.processBlock (silent, zeroVelocity);
    CHECK(silent.getMagnitude (0, 512) == 0.0F);
}

TEST_CASE("native live engine plays a local +50 cent note beside its ordinary neighbour without CC 119")
{
    const auto document = noiseDocument();
    const auto type = solstice::preset::planParamValue (*document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto typed = solstice::preset::apply (*document, type.plan);
    REQUIRE(typed.valid());
    const auto choice = solstice::preset::planWavetableChoice (*typed.document, 1, "sine", "");
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (*typed.document, choice.plan);
    REQUIRE(edited.valid());
    auto compiled = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    REQUIRE(compiled.ok());
    auto& engine = *compiled.engine;
    engine.prepare (48000.0, 8192);
    REQUIRE(engine.nativeMidi());

    const auto local = [] (const juce::MidiMessage& message, const bool raised)
    {
        solstice::synth::AdditionalMidiEvent event;
        event.size = static_cast<std::uint8_t> (message.getRawDataSize());
        std::copy_n (message.getRawData(), event.size, event.bytes.begin());
        event.quarterToneOffset = raised;
        return event;
    };
    // Returns the signal power at each frequency over one Hann-windowed block.
    const auto render = [&engine] (juce::MidiBuffer midi, std::vector<solstice::synth::AdditionalMidiEvent> events,
                                   std::initializer_list<double> frequencies)
    {
        juce::AudioBuffer<float> buffer (2, 8192);
        engine.processBlockWithLocal (buffer, midi, events.data(), events.size());
        std::vector<double> powers;
        for (const auto frequency : frequencies)
        {
            const auto coefficient = 2.0 * std::cos (2.0 * juce::MathConstants<double>::pi * frequency / 48000.0);
            double previous = 0.0;
            double older = 0.0;
            for (int index = 0; index < buffer.getNumSamples(); ++index)
            {
                const auto window = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * index / 8191.0);
                const auto next = window * buffer.getSample (0, index) + coefficient * previous - older;
                older = previous;
                previous = next;
            }
            powers.push_back (previous * previous + older * older - coefficient * previous * older);
        }
        return powers;
    };
    constexpr double ordinary = 440.0;
    constexpr double raised = 452.893;
    constexpr double away = 480.0;

    // The switch is off, so the typed offset plays the ordinary pitch.
    auto power = render ({}, {local (juce::MidiMessage::noteOn (2, 69, 1.0F), true)}, {ordinary, raised});
    CHECK(power[0] > power[1] * 4.0);
    engine.reset();

    engine.setQuarterTones (true, 1);
    // A controller CC 119 of 0 on the same channel cannot lower the editor note. A CC 119 of 127 cannot raise the
    // ordinary editor note on its channel.
    juce::MidiBuffer controllers;
    controllers.addEvent (juce::MidiMessage::controllerEvent (2, 119, 0), 0);
    controllers.addEvent (juce::MidiMessage::controllerEvent (3, 119, 127), 0);
    power = render (controllers,
                    {local (juce::MidiMessage::noteOn (2, 69, 1.0F), true),
                     local (juce::MidiMessage::noteOn (3, 69, 1.0F), false)},
                    {ordinary, raised, away});
    CHECK(power[0] > power[2] * 20.0);
    CHECK(power[1] > power[2] * 20.0);

    // Each strike owns its release. The ordinary note stops and the raised note continues.
    (void) render ({}, {local (juce::MidiMessage::noteOff (3, 69, 0.5F), false)}, {});
    for (int index = 0; index < 12; ++index)
        (void) render ({}, {}, {});
    power = render ({}, {}, {ordinary, raised});
    CHECK(power[1] > power[0] * 4.0);
    (void) render ({}, {local (juce::MidiMessage::noteOff (2, 69, 0.5F), false)}, {});
}

TEST_CASE("native compile reports a missing active asset")
{
    const auto plan = solstice::preset::planParamValue (
        *noiseDocument(), "Source 1 Type", "0");
    REQUIRE(plan.valid());
    const auto edited = solstice::preset::apply (
        *noiseDocument(), plan.plan);
    REQUIRE(edited.valid());

    const auto result = solstice::host::compilePresetEngine (
        *edited.document, 48000.0, {}, {});
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("Source 1") != std::string::npos);
    CHECK(result.error.find ("asset ") != std::string::npos);
    CHECK(result.error.find ("unavailable") != std::string::npos);
}

TEST_CASE("native compile retry refreshes an asset installed later")
{
    constexpr std::string_view id =
        "deadc0de000000000000000000000001";
    InstalledRetryWavetable installed;
    auto wavetable = solstice::preset::planParamValue (
        *noiseDocument(), "Source 1 Type", "0");
    REQUIRE(wavetable.valid());
    auto typeChanged = solstice::preset::apply (
        *noiseDocument(), wavetable.plan);
    REQUIRE(typeChanged.valid());
    const auto choice = solstice::preset::planWavetableChoice (
        *typeChanged.document, 1, std::string(id), std::string("Synthetic"));
    REQUIRE(choice.valid());
    const auto edited = solstice::preset::apply (
        *typeChanged.document, choice.plan);
    REQUIRE(edited.valid());

    const auto missing = solstice::host::compilePresetEngine (
        *edited.document, 48000.0);
    CHECK_FALSE(missing.ok());
    CHECK(missing.error.find (std::string(id)) != std::string::npos);

    writeRetryWavetable (installed.path, id);
    const auto retried = solstice::host::compilePresetEngine (
        *edited.document, 48000.0);
    CHECK(retried.ok());
}

TEST_CASE("native compile plays two different older-format presets")
{
    // Equator2 factory presets use older formats. The native engine must hear each one, not keep the last valid one.
    const auto older = [] (const std::string& level)
    {
        const auto plan = solstice::preset::planParamValue (
            *noiseDocument(), "Source 1 Level", level);
        REQUIRE(plan.valid());
        const auto edited = solstice::preset::apply (*noiseDocument(), plan.plan);
        REQUIRE(edited.valid());
        auto bytes = *edited.document->bytes();
        const auto version = bytes.find ("version=\"2.0.11\"");
        REQUIRE(version != std::string::npos);
        bytes.replace (version, std::string_view {"version=\"2.0.11\""}.size(), "version=\"2.0.9\"");
        const auto parsed = solstice::preset::parse (std::move (bytes));
        REQUIRE_FALSE(parsed.document->valid());
        REQUIRE(solstice::preset::playable (*parsed.document));
        return parsed.document;
    };
    const auto render = [] (const solstice::preset::PresetDocument& document)
    {
        auto compiled = solstice::host::compilePresetEngine (document, 48000.0, {}, {});
        REQUIRE(compiled.ok());
        compiled.engine->prepare (48000.0, 512);
        juce::AudioBuffer<float> buffer (2, 512);
        for (int block = 0; block < 8; ++block)
        {
            juce::MidiBuffer midi;
            if (block == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
            compiled.engine->processBlock (buffer, midi);
        }
        return buffer.getRMSLevel (0, 0, 512);
    };

    const auto loud = render (*older ("1"));
    const auto quiet = render (*older ("0.3"));
    CHECK(loud > 0.01F);
    CHECK(quiet > 0.001F);
    CHECK(quiet < loud * 0.7F);

    auto unsupported = *noiseDocument()->bytes();
    unsupported.replace (unsupported.find ("version=\"2.0.11\""),
        std::string_view {"version=\"2.0.11\""}.size(), "version=\"1.9.0\"");
    const auto old = solstice::preset::parse (std::move (unsupported));
    const auto rejected = solstice::host::compilePresetEngine (*old.document, 48000.0, {}, {});
    CHECK_FALSE(rejected.ok());
    CHECK(rejected.error == "The Solstice engine cannot import preset format 1.9.0: Equator 1 CONNECTION requires mapping.");

    auto brokenImport = *older ("0.5")->bytes();
    const auto level = brokenImport.find (
        "<PARAM id=\"Source 1 Level\" value=\"0.5\"/>");
    REQUIRE(level != std::string::npos);
    brokenImport.insert (
        brokenImport.find ('\n', level) + 1,
        "  <PARAM id=\"Source 1 Level\" value=\"0.5\"/>\r\n");
    const auto repeated = solstice::preset::parse (std::move (brokenImport));
    const auto importFailure = solstice::host::compilePresetEngine (
        *repeated.document, 48000.0, {}, {});
    CHECK_FALSE(importFailure.ok());
    CHECK(importFailure.error.find ("preset format 2.0.9")
        != std::string::npos);
    CHECK(importFailure.error.find ("repeated PARAM id")
        != std::string::npos);
}

TEST_CASE("native settings edit changes a held note without a new note")
{
    auto running = compileNoise();
    REQUIRE(running.ok());
    running.engine->prepare (48000.0, 512);
    solstice::host::LiveAudioEngineHandoff handoff;
    handoff.start (std::move (running.engine), 1);

    juce::AudioBuffer<float> buffer (2, 512);
    for (int block = 0; block < 8; ++block)
    {
        juce::MidiBuffer midi;
        if (block == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 100.0F), 0);
        handoff.blockEntry()->processBlock (buffer, midi);
    }
    const auto before = buffer.getRMSLevel (0, 0, 512);
    REQUIRE(before > 0.01F);

    const auto plan = solstice::preset::planParamValue (
        *noiseDocument(), "Source 1 Level", "0.3");
    REQUIRE(plan.valid());
    const auto edited = solstice::preset::apply (*noiseDocument(), plan.plan);
    REQUIRE(edited.valid());
    auto candidate = solstice::host::compilePresetEngine (
        *edited.document, 48000.0, {}, {});
    REQUIRE(candidate.ok());
    candidate.engine->prepare (48000.0, 512);
    auto* candidatePointer = candidate.engine.get();
    REQUIRE(handoff.publish (std::move (candidate.engine), 2).empty());

    juce::MidiBuffer noMidi;
    REQUIRE(handoff.blockEntry() == candidatePointer);
    handoff.blockEntry()->processBlock (buffer, noMidi);
    REQUIRE(handoff.accept (2));
    const auto after = buffer.getRMSLevel (0, 0, 512);

    // The held note continues with no new note on, and the lower level is audible at once.
    CHECK(after > 0.001F);
    CHECK(after < before * 0.7F);

    juce::MidiBuffer release;
    release.addEvent (juce::MidiMessage::noteOff (1, 60, 0.0F), 0);
    for (int block = 0; block < 200; ++block)
    {
        handoff.blockEntry()->processBlock (buffer, release);
        release.clear();
    }
    // The note off from before the edit still releases the adopted voice.
    CHECK(buffer.getRMSLevel (0, 0, 512) < after * 0.1F);
}

TEST_CASE("native live engine reports the routed destination values of the newest voice")
{
    const auto document = noiseDocument();
    std::shared_ptr<const solstice::preset::PresetDocument> current = document;
    const auto edit = [&current] (const solstice::preset::PlanResult& plan)
    {
        REQUIRE(plan.valid());
        const auto edited = solstice::preset::apply (*current, plan.plan);
        REQUIRE(edited.valid());
        current = edited.document;
    };
    constexpr std::string_view wavetableId =
        "deadc0de000000000000000000000001";
    InstalledRetryWavetable installed;
    writeRetryWavetable (installed.path, wavetableId);
    edit (solstice::preset::planParamValue (*current, "Source 1 Type", "0"));
    edit (solstice::preset::planWavetableChoice (
        *current, 1, std::string (wavetableId), "Synthetic"));
    edit (solstice::preset::planParamValue (*current, "Filter 1 Enabled", "1"));
    edit (solstice::preset::planParamValue (*current, "Filter 2 Enabled", "1"));
    edit (solstice::preset::planParamValue (*current, "Source 1 Filter Enabled", "1"));
    edit (solstice::preset::planEffectType (
        *current, 1, solstice::preset::EffectType::BigReverb));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Filter 1:0"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Filter 2:0"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Source 1 Filter:0"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Source 1:0"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Source 1:3"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Source 1:4"));
    edit (solstice::preset::planModMatrixAdd (*current, "Strike 1:0", "Source 1:6"));
    edit (solstice::preset::planModMatrixAdd (
        *current, "Strike 1:0", "Effect 1:57"));
    auto bytes = std::string (*current->bytes());
    std::string routes;
    for (const auto* destination : {
             "Filter 1:1", "Filter 1:2", "Filter 2:1", "Filter 2:2",
             "Source 1 Filter:1", "Source 1 Filter:2"})
        routes += "    <CONNECTION source=\"Strike 1:0\" dest=\"" + std::string(destination)
            + "\" weight=\"0.5\">\r\n"
              "      <CURVE_STATE>\r\n"
              "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
              "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
              "      </CURVE_STATE>\r\n"
              "    </CONNECTION>\r\n";
    bytes.insert(bytes.find("</MODMATRIX>"), routes);
    const auto parsed = solstice::preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    current = parsed.document;
    auto compiled = solstice::host::compilePresetEngine (*current, 48000.0);
    REQUIRE(compiled.ok());
    auto& engine = *compiled.engine;
    engine.prepare (48000.0, 512);

    solstice::synth::LiveDestinationValue value;
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    engine.processBlock (buffer, midi);
    engine.liveDestination (value);
    CHECK_FALSE(value.filter1Cutoff.has_value());
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0F), 0);
    engine.processBlock (buffer, midi);
    engine.liveDestination (value);
    CHECK(value.filter1Cutoff.has_value());
    CHECK(value.filter2Cutoff.has_value());
    CHECK(value.filter1Resonance.has_value());
    CHECK(value.filter2Resonance.has_value());
    CHECK(value.filter1Drive.has_value());
    CHECK(value.filter2Drive.has_value());
    CHECK(value.sourceFilterCutoffs[0].has_value());
    CHECK(value.sourceFilterResonances[0].has_value());
    CHECK(value.sourceFilterDrives[0].has_value());
    CHECK(value.sourceLevels[0].has_value());
    CHECK(value.sourcePans[0].has_value());
    CHECK(value.sourceWavetablePositions[0].has_value());
    CHECK(value.sourceWavetableSymmetries[0].has_value());
    CHECK(value.effectMixes[0].type
          == static_cast<std::uint8_t>(solstice::preset::EffectType::BigReverb));
    CHECK(value.effectMixes[0].mix.has_value());
    CHECK(value.voiceSerial != 0);
    engine.reset();
    engine.liveDestination (value);
    CHECK_FALSE(value.filter1Cutoff.has_value());
    CHECK_FALSE(value.filter2Cutoff.has_value());
    CHECK_FALSE(value.filter1Resonance.has_value());
    CHECK_FALSE(value.filter2Resonance.has_value());
    CHECK_FALSE(value.filter1Drive.has_value());
    CHECK_FALSE(value.filter2Drive.has_value());
    CHECK_FALSE(value.sourceFilterCutoffs[0].has_value());
    CHECK_FALSE(value.sourceFilterResonances[0].has_value());
    CHECK_FALSE(value.sourceFilterDrives[0].has_value());
    CHECK_FALSE(value.sourceLevels[0].has_value());
    CHECK_FALSE(value.sourcePans[0].has_value());
    CHECK_FALSE(value.sourceWavetablePositions[0].has_value());
    CHECK_FALSE(value.sourceWavetableSymmetries[0].has_value());
    CHECK(value.effectMixes[0].type == 0);
    CHECK_FALSE(value.effectMixes[0].mix.has_value());
}
