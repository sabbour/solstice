#include <doctest/doctest.h>

#include "PerformanceFixture.h"
#include "LiveAudioEngine.h"
#include "SolsticeAudioProcessor.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <thread>

namespace
{
using namespace performance;
using solstice::plugin::SolsticeAudioProcessor;

std::shared_ptr<const solstice::preset::PresetDocument> document (const bool broken = false)
{
    const auto parsed = solstice::preset::parse (fixture (broken));
    if (! parsed.valid())
        throw std::runtime_error ("The performance fixture is invalid.");
    return parsed.document;
}

std::unique_ptr<solstice::host::LiveAudioEngine> standalone (const bool broken = false)
{
    auto compiled = solstice::host::compilePresetEngine (*document (broken), 48000.0, {}, {});
    if (! broken && ! compiled.ok())
        throw std::runtime_error (compiled.error);
    if (compiled.engine)
        compiled.engine->setMidiLayout ({synth::MidiChannelMode::Lower, 15});
    return std::move (compiled.engine);
}

void waitForFixture (SolsticeAudioProcessor& processor)
{
    for (int i = 0; i < 1000; ++i)
    {
        juce::AudioBuffer<float> output (2, 512);
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
        if (processor.editorState().acceptedPresetUuid == uuid)
        {
            processor.reset();
            return;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    throw std::runtime_error ("The plugin did not accept the performance fixture.");
}

void preparePlugin (SolsticeAudioProcessor& processor, const std::string& bytes = fixture())
{
    processor.prepareToPlay (48000.0, 512);
    if (! processor.loadPresetBytes (bytes))
        throw std::runtime_error ("The plugin did not request the performance fixture.");
    waitForFixture (processor);
}

void setPlugin (SolsticeAudioProcessor& processor, const float macro1, const float y)
{
    processor.performanceParameter (0).setValueNotifyingHost (macro1);
    processor.performanceParameter (4).setValueNotifyingHost (y);
    processor.performanceParameter (5).setValueNotifyingHost (0.5F);
}

void setStandalone (solstice::host::LiveAudioEngine& engine, const float macro1, const float y)
{
    engine.setPerformance ({macro1, 0.0F, 0.0F, 0.0F, y}, 0.5F);
}

std::vector<float> native (SolsticeAudioProcessor& processor, const std::vector<Note>& notes)
{
    return render (notes, [&] (auto& buffer, auto& midi, const std::size_t frame)
    {
        if (frame == 0) setPlugin (processor, 0.5F, 0.5F);
        processor.processBlock (buffer, midi);
    });
}

std::vector<float> desktop (solstice::host::LiveAudioEngine& engine, const std::vector<Note>& notes)
{
    return render (notes, [&] (auto& buffer, auto& midi, const std::size_t frame)
    {
        if (frame == 0) setStandalone (engine, 0.5F, 0.5F);
        engine.processBlock (buffer, midi);
    });
}
}

TEST_CASE("combined performance separates MIDI, parameter and stereo audio failures")
{
    const auto notes = fixedNotes();
    CHECK(noteDifference (notes, scheduledNotes()).empty());
    auto wrong = notes;
    wrong[3].frame += 1;
    CHECK(noteDifference (notes, wrong) == "MIDI event 3 frame 24000 != 24001");
    wrong = notes; wrong.erase (wrong.begin() + 3);
    CHECK(noteDifference (notes, wrong) == "MIDI event 3 pitch");
    wrong = notes; wrong.pop_back();
    CHECK(noteDifference (notes, wrong) == "MIDI missing event 5");

    const std::vector<Parameter> expected {{"659925057", 0, 0.5F, 0.5F}, {"659925061", 0, 0.5F, 0.5F}};
    CHECK(parameterDifference (expected, expected).empty());
    auto parameters = expected;
    parameters[1].found = false;
    CHECK(parameterDifference (expected, parameters) == "Parameter missing 659925061");
    parameters = expected; parameters[1].observed = 0.4F;
    CHECK(parameterDifference (expected, parameters) == "Parameter readback 659925061");

    const std::vector<float> a {0.1F, -0.2F, 0.3F, 0.4F};
    CHECK(audioDifference (a, a).empty());
    auto b = a; b[2] = 0.5F;
    CHECK(audioDifference (a, b) == "Audio sample 2");
    b = a; b[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(audioDifference (a, b) == "Audio nonfinite sample 3");
    CHECK(scalarDifference ({0.5, 0.2, 0.1, 0.01}, {0.5, 0.2, 0.1, 0.01}).empty());
    CHECK(scalarDifference ({0.5, 0.2, 0.1, 0.01}, {0.5, 0.1, 0.1, 0.01}) == "Audio RMS");
}

TEST_CASE("combined held triad and fixed replay agree in the standalone and VST3 with no editor")
{
    auto desktopEngine = standalone();
    REQUIRE(desktopEngine);
    desktopEngine->prepare (48000.0, 512);
    SolsticeAudioProcessor plugin;
    preparePlugin (plugin);
    CHECK(plugin.getActiveEditor() == nullptr);
    REQUIRE(plugin.setPerformanceConfig (configuration()));
    desktopEngine->setPerformanceConfig (configuration());
    const std::vector<Note> held {{0, true, 60, 96, midiChannel}, {releaseFrame, false, 60, 80, midiChannel}};
    const auto a = desktop (*desktopEngine, held);
    const auto b = native (plugin, held);
    INFO(audioDifference (a, b));
    INFO("desktop=" << scalars (a).peak << "," << scalars (a).rms << " plugin=" << scalars (b).peak << "," << scalars (b).rms);
    CHECK(audioDifference (a, b).empty());
    CHECK(scalars (a).peak > 0);
    CHECK(scalars (a).tail > 0);

    auto replay = standalone();
    replay->prepare (48000.0, 512);
    SolsticeAudioProcessor pluginReplay;
    preparePlugin (pluginReplay);
    const auto c = desktop (*replay, fixedNotes());
    const auto d = native (pluginReplay, fixedNotes());
    INFO(audioDifference (c, d));
    INFO("desktop=" << scalars (c).peak << "," << scalars (c).rms << " plugin=" << scalars (d).peak << "," << scalars (d).rms);
    CHECK(audioDifference (c, d).empty());
    CHECK(audioDifference (a, c).empty());

    auto silent = standalone();
    silent->prepare (48000.0, 512);
    silent->setPerformance ({0.0F, 0.0F, 0.0F, 0.0F, 0.0F}, 0.5F);
    const auto control = render (fixedNotes(), [&] (auto& buffer, auto& midi, auto) { silent->processBlock (buffer, midi); });
    CHECK(scalars (control).peak == 0);
    CHECK_FALSE(audioDifference (c, control).empty());

    const auto actual = std::vector<Parameter> {
        {"solstice.performance.macro1", 0, 0.5F, plugin.performanceParameter (0).get()},
        {"solstice.performance.y", 0, 0.5F, plugin.performanceParameter (4).get()}};
    CHECK(parameterDifference (actual, actual).empty());
    CHECK(plugin.performanceParameter (0).get() == doctest::Approx (0.5F));
    CHECK(plugin.performanceParameter (4).get() == doctest::Approx (0.5F));
}

TEST_CASE("full Strum delays each chord tone before the Arpeggiator can choose it")
{
    const auto onsets = [] (const bool arpeggiator, const int strum = 100)
    {
        auto config = configuration();
        config.chords.strum = strum;
        config.chords.subdivision = 16;
        config.arpeggiator = arpeggiator;
        config.layers[0].hits = 24;
        config.layers[0].rate = 8;
        config.layers[0].feel = synth::ArpFeel::Straight;
        config.layers[0].order = synth::ArpOrder::Up;
        config.layers[0].gate = 99;

        synth::MidiTransformer transformer;
        std::vector<std::pair<std::uint64_t, int>> result;
        const auto emit = [&] (const synth::MidiEvent& event)
        {
            if (event.type == synth::MidiEvent::Type::NoteOn)
                result.emplace_back (0, event.note);
        };
        transformer.beginBlock (48000.0, 120.0, config, 0, emit);
        transformer.input (key (0, 60, 96, true), emit);
        for (std::uint64_t frame = 0; frame < 120000; ++frame)
        {
            transformer.frame (frame, [&] (const synth::MidiEvent& event)
            {
                if (event.type == synth::MidiEvent::Type::NoteOn)
                    result.emplace_back (frame, event.note);
            });
        }
        transformer.input (key (120000, 60, 80, false), emit);
        return result;
    };

    CHECK(onsets (false) == std::vector<std::pair<std::uint64_t, int>> {
        {0, 60}, {48000, 64}, {96000, 67}});
    // Studio Player repeats C until the strummed E arrives, then adds G after it. See performance-interaction-matrix.json.
    const auto combined = onsets (true);
    CHECK(combined == std::vector<std::pair<std::uint64_t, int>> {
        {0, 60}, {12000, 60}, {24000, 60}, {36000, 60}, {48000, 60},
        {60000, 64}, {72000, 60}, {84000, 64}, {96000, 67}, {108000, 60}});
    const auto reverse = onsets (true, -100);
    REQUIRE(reverse.size() >= 2);
    CHECK(reverse[0] == std::pair<std::uint64_t, int> {0, 67});
    CHECK(reverse[1] == std::pair<std::uint64_t, int> {12000, 67});
    const auto unstrummed = onsets (true, 0);
    REQUIRE(unstrummed.size() >= 3);
    CHECK(unstrummed[0] == std::pair<std::uint64_t, int> {0, 60});
    CHECK(unstrummed[1] == std::pair<std::uint64_t, int> {12000, 64});
    CHECK(unstrummed[2] == std::pair<std::uint64_t, int> {24000, 67});
}

TEST_CASE("combined 9th and 11th shapes sound their measured notes in the standalone and VST3")
{
    // Studio Player plays C, E, G, D for the C Major tonic 9th and C, E, G, F for the 11th, with no seventh.
    for (const auto& [shape, added] : {std::pair {synth::ChordShape::Ninth, 74},
                                       std::pair {synth::ChordShape::Eleventh, 77}})
    {
        auto config = configuration();
        config.chords.shapes.fill (shape);
        auto desktopEngine = standalone();
        REQUIRE(desktopEngine);
        desktopEngine->prepare (48000.0, 512);
        desktopEngine->setPerformanceConfig (config);
        SolsticeAudioProcessor plugin;
        preparePlugin (plugin);
        REQUIRE(plugin.setPerformanceConfig (config));
        const std::vector<Note> held {{0, true, 60, 96, midiChannel}, {releaseFrame, false, 60, 80, midiChannel}};
        const auto a = desktop (*desktopEngine, held);
        const auto b = native (plugin, held);
        INFO("added " << added);
        CHECK(audioDifference (a, b).empty());

        std::vector<Note> replayed;
        for (const auto on : {true, false})
            for (const auto pitch : {60, 64, 67, added})
                replayed.push_back ({on ? 0 : releaseFrame, on, pitch, on ? 96 : 80, midiChannel});
        auto replay = standalone();
        replay->prepare (48000.0, 512);
        const auto c = desktop (*replay, replayed);
        CHECK(audioDifference (a, c).empty());
        CHECK(scalars (a).peak > 0);
    }
}

TEST_CASE("SixPlusOne changes the seventh chord interval and gate in both players without a sound route")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    using namespace solstice::preset;
    const auto root = std::filesystem::path (__FILE__).parent_path().parent_path().parent_path();
    std::ifstream file (root / "examples" / "SixPlusOne.equatormultimod", std::ios::binary);
    REQUIRE(file);
    const auto shape = parseMultiModPreset (std::string (std::istreambuf_iterator<char> (file), {}));
    const auto original = document();
    const auto load = planMultiModLoad (*original, 1, shape);
    REQUIRE(load.valid());
    const auto edited = solstice::preset::apply (*original, load.plan);
    REQUIRE(edited.valid());
    auto compiled = solstice::host::compilePresetEngine (*edited.document, 48000.0, {}, {});
    REQUIRE_MESSAGE(compiled.ok(), compiled.error);
    auto& engine = *compiled.engine;
    engine.setMidiLayout ({synth::MidiChannelMode::Lower, 15});
    engine.prepare (48000.0, 1024);
    SolsticeAudioProcessor plugin;
    preparePlugin (plugin, *edited.document->bytes());
    setStandalone (engine, 0.5F, 0.5F);
    setPlugin (plugin, 0.5F, 0.5F);
    auto config = configuration();
    config.arpeggiator = true;
    config.layers[0] = {16, 0, 16, synth::ArpFeel::Straight, -1, 1, synth::ArpOrder::ChordRepeat, 50};
    config.routes[0][0] = {synth::ArpSource::MultiMod1, 1, false};
    config.routes[0][1] = {synth::ArpSource::MultiMod1, 25, false};
    engine.setPerformanceConfig (config);
    REQUIRE(plugin.setPerformanceConfig (config));
    std::unique_ptr<juce::AudioProcessorEditor> editor (plugin.createEditor());
    REQUIRE(editor != nullptr);
    juce::MemoryBlock state;
    plugin.getStateInformation (state);
    SolsticeAudioProcessor restored;
    restored.prepareToPlay (48000.0, 512);
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    waitForFixture (restored);
    REQUIRE(restored.performanceConfig().routes == config.routes);
    REQUIRE(restored.getActiveEditor() == nullptr);

    int position = 0;
    const auto run = [&] (int end, int blockSize, bool sounding, int step)
    {
        while (position < end)
        {
            const auto frames = std::min (end - position, blockSize);
            juce::AudioBuffer<float> a (2, frames), b (2, frames), c (2, frames);
            juce::MidiBuffer midi;
            if (position == 0)
                midi.addEvent (juce::MidiMessage::noteOn (midiChannel, 60, 0.8F), 0);
            auto copy = midi;
            auto replay = midi;
            engine.processBlock (a, midi);
            plugin.processBlock (b, copy);
            restored.processBlock (c, replay);
            CAPTURE(position);
            for (int channel = 0; channel < 2; ++channel)
            {
                const auto* first = a.getReadPointer (channel);
                REQUIRE(std::equal (first, first + frames, b.getReadPointer (channel)));
                REQUIRE(std::equal (first, first + frames, c.getReadPointer (channel)));
            }
            if (sounding && frames > 1)
                CHECK(a.getMagnitude (0, frames) > 0.0F);
            position += frames;
        }
        CAPTURE(position);
        synth::PerformanceActivity desktopActivity;
        engine.performanceActivity (desktopActivity);
        for (const auto& activity : {desktopActivity, plugin.performanceActivity(), restored.performanceActivity()})
        {
            CHECK(activity.steps[0] == step);
            CHECK(activity.effective[0].rate == (step % 7 == 6 ? 8 : 16));
            CHECK(activity.effective[0].gate == (step % 7 == 6 ? 75 : 50));
            for (const int pitch : {60, 64, 67})
                CHECK(((activity.notes[pitch / 64] >> (pitch % 64)) & 1U) == static_cast<unsigned> (sounding));
        }
    };
    for (int step = 0; step < 14; ++step)
    {
        const auto start = (step / 7) * 48000 + (step % 7) * 6000;
        const auto accent = step % 7 == 6;
        const auto release = start + (accent ? 9000 : 3000);
        const auto blockSize = step < 7 ? 127 : 1024;
        run (start + 1, blockSize, true, step);
        run (release, blockSize, true, step);
        run (release + 1, blockSize, false, step);
        run (start + (accent ? 12000 : 6000), blockSize, false, step);
    }
}

TEST_CASE("Chord Repeat reports the same notes and ring in the standalone and VST3")
{
    auto engine = standalone();
    REQUIRE(engine);
    engine->prepare (48000.0, 512);
    SolsticeAudioProcessor plugin;
    preparePlugin (plugin);
    setStandalone (*engine, 0.5F, 0.5F);
    setPlugin (plugin, 0.5F, 0.5F);
    auto config = configuration();
    config.arpeggiator = true;
    config.layers[0].feel = synth::ArpFeel::Straight;
    config.layers[0].order = synth::ArpOrder::ChordRepeat;
    config.chords.root = 4;
    config.chords.scale = synth::PerformanceScale::Minor;
    config.chords.shapes[0] = synth::ChordShape::DoubleFifth;

    for (const bool smart : {true, false})
    {
        CAPTURE(smart);
        config.chords.enabled = smart;
        engine->setPerformanceConfig (config);
        REQUIRE(plugin.setPerformanceConfig (config));
        const std::vector<int> keys = smart ? std::vector<int> {52} : std::vector<int> {54, 61, 69};
        const std::vector<int> pitches = smart ? std::vector<int> {52, 59, 71} : keys;
        juce::AudioBuffer<float> a (2, 500), b (2, 500);
        for (int frame = 0; frame <= 13500; frame += 500)
        {
            CAPTURE(frame);
            juce::MidiBuffer midi;
            if (frame == 0 || frame == 13500)
                for (const auto pitch : keys)
                    midi.addEvent (frame == 0 ? juce::MidiMessage::noteOn (midiChannel, pitch, 0.8F)
                                              : juce::MidiMessage::noteOff (midiChannel, pitch), 0);
            auto copy = midi;
            engine->processBlock (a, midi);
            plugin.processBlock (b, copy);
            synth::PerformanceActivity actual, expected;
            engine->performanceActivity (actual);
            const auto hosted = plugin.performanceActivity();
            if (frame < 13500)
                expected.steps[0] = frame / 12000;
            if (frame < 6000 || (frame >= 12000 && frame < 13500))
                for (const auto pitch : pitches)
                    expected.notes[pitch / 64] |= std::uint64_t {1} << (pitch % 64);
            CHECK(actual.notes == expected.notes);
            CHECK(actual.steps == expected.steps);
            CHECK(hosted.notes == expected.notes);
            CHECK(hosted.steps == expected.steps);
            if (frame == 500 || frame == 12500)
            {
                CHECK(a.getMagnitude (0, 500) > 0.0F);
                CHECK(b.getMagnitude (0, 500) > 0.0F);
            }
        }
    }
}

TEST_CASE("combined performance keeps accepted sound when the standalone and VST3 reject candidates")
{
    auto accepted = standalone();
    REQUIRE(accepted);
    accepted->prepare (48000.0, 512);
    accepted->setPerformanceConfig (configuration());
    setStandalone (*accepted, 0.5F, 0.5F);
    solstice::host::LiveAudioEngineHandoff handoff;
    handoff.start (std::move (accepted), 1);
    const std::vector<Note> held {{0, true, 60, 96, midiChannel}};
    const auto process = [&] (auto& buffer, auto& midi, auto) { handoff.blockEntry()->processBlock (buffer, midi); };
    const auto before = render (held, process);
    CHECK(scalars (before).peak > 0);
    auto broken = solstice::host::compilePresetEngine (*document (true), 48000.0, {}, {});
    CHECK_FALSE(broken.ok());
    CHECK_FALSE(broken.error.empty());
    CHECK(handoff.generation() == 1);
    auto rejected = standalone();
    rejected->prepare (48000.0, 512);
    REQUIRE(handoff.publish (std::move (rejected), 2).empty());
    REQUIRE(handoff.reject (2));
    const auto after = render ({}, process);
    CHECK(scalars (after).peak > 0);
    CHECK(handoff.generation() == 1);

    SolsticeAudioProcessor plugin;
    preparePlugin (plugin);
    setPlugin (plugin, 0.5F, 0.5F);
    const auto good = render (held, [&] (auto& buffer, auto& midi, auto) { plugin.processBlock (buffer, midi); });
    CHECK(scalars (good).peak > 0);
    REQUIRE(plugin.loadPresetBytes (fixture (true), true));
    for (int i = 0; i < 1000; ++i)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        plugin.processBlock (buffer, midi);
        if (! plugin.editorState().candidatePending && ! plugin.editorState().error.empty())
            break;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    CHECK(plugin.editorState().acceptedPresetUuid == uuid);
    CHECK_FALSE(plugin.editorState().error.empty());
    const auto current = render ({}, [&] (auto& buffer, auto& midi, auto) { plugin.processBlock (buffer, midi); });
    CHECK(scalars (current).peak > 0);
}

TEST_CASE("the standalone native engine passes local MIDI separately and applies its MPE layout")
{
    auto external = standalone();
    auto local = standalone();
    REQUIRE(external->nativeMidi());
    REQUIRE(local->nativeMidi());
    setStandalone (*external, 1.0F, 0.5F);
    setStandalone (*local, 1.0F, 0.5F);
    juce::AudioBuffer<float> a (2, 512), b (2, 512);
    auto externalMidi = midi ({{0, true, 60, 96, midiChannel}}, 0, 512);
    juce::MidiBuffer empty;
    synth::AdditionalMidiEvent localNote;
    localNote.bytes = {0x91, 60, 96};
    localNote.size = 3;
    external->processBlock (a, externalMidi);
    local->processBlockWithLocal (b, empty, &localNote, 1);
    for (int frame = 0; frame < 512; ++frame)
    {
        CHECK(a.getSample (0, frame) == b.getSample (0, frame));
        CHECK(a.getSample (1, frame) == b.getSample (1, frame));
    }
    CHECK(a.getMagnitude (0, 512) > 0);
}

TEST_CASE("standalone MPE accepts both endpoints and only the selected members")
{
    for (const auto mode : {synth::MidiChannelMode::Lower, synth::MidiChannelMode::Upper})
    {
        const auto magnitude = [mode] (const int channel)
        {
            auto engine = standalone();
            engine->setMidiLayout ({mode, 1});
            setStandalone (*engine, 1.0F, 0.5F);
            juce::AudioBuffer<float> audio (2, 512);
            auto note = midi ({{0, true, 60, 96, channel}}, 0, 512);
            engine->processBlock (audio, note);
            return audio.getMagnitude (0, 512);
        };
        const bool lower = mode == synth::MidiChannelMode::Lower;
        CAPTURE(lower);
        CHECK(magnitude (1) > 0);
        CHECK(magnitude (16) > 0);
        CHECK(magnitude (lower ? 2 : 15) > 0);
        CHECK(magnitude (lower ? 3 : 14) == 0);
    }
}
