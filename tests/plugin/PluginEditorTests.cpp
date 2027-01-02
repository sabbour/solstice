#include <doctest/doctest.h>

#include "AssetFreeSine.h"
#include "EditorController.h"
#include "EditorScale.h"
#include "EditorView.h"
#include "EffectChainFile.h"
#include "EffectPreset.h"
#include "registrations/EditorRegistration.h"
#include "PluginEditorEngine.h"
#include "PluginPaths.h"
#include "PluginState.h"
#include "Preset.h"
#include "SolsticeAudioProcessor.h"
#include "SolsticeAudioProcessorEditor.h"
#include "Win.h"
#include "components/CurveGraph.h"
#include "components/ComboBox.h"
#include "panels/AppMenu.h"
#include "panels/MidiSettingsPanel.h"
#include "theme/Tokens.h"
#include "../ui/DesktopTest.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#ifdef _WIN32
#include <Windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#else
namespace juce::detail
{
bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages);
} // namespace juce::detail
#endif

#include <array>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace
{
using Processor = solstice::plugin::SolsticeAudioProcessor;
using Window = solstice::plugin::SolsticeAudioProcessorEditor;
thread_local bool countAllocations = false;
thread_local std::size_t allocationCount = 0;

std::unique_ptr<Window> openWindow (Processor& processor)
{
    std::unique_ptr<Window> window (
        dynamic_cast<Window*> (processor.createEditor()));
    REQUIRE (window != nullptr);
    return window;
}

void editPresetType (solstice::editor::EditorController& controller)
{
    auto& session = controller.session();
    const auto plan = solstice::preset::planRootPresetType (
        *session.document(), solstice::preset::PresetType::Standard);
    REQUIRE (session.applyEdit (session.revision(), plan).ok);
    controller.documentReplaced();
}

void editEffect (solstice::editor::EditorController& controller)
{
    auto& wiring = controller.wiring();
    REQUIRE (wiring.effectType (
        1, solstice::preset::EffectType::Bitcrusher,
        wiring.documentGeneration()).changed);
}

void pumpMessages()
{
    // The test runs no message loop, so it dispatches the posted timer and async messages here.
    const auto end = juce::Time::getMillisecondCounter() + 20;
    do
    {
#ifdef _WIN32
        MSG message;
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage (&message);
            DispatchMessageW (&message);
        }
#elif defined(__APPLE__)
        while (CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.0, true) == kCFRunLoopRunHandledSource) {}
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001, false);
#else
        while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
#endif
        juce::Thread::sleep (1);
    } while (juce::Time::getMillisecondCounter() < end);
}

std::filesystem::path tempFolder (const char* name)
{
    const auto root = solstice::win::resolveFinalPath (
        std::filesystem::temp_directory_path());
    REQUIRE (root.status.ok);
    const auto path = root.path
        / (std::string ("solstice-plugin-") + name + "-"
           + std::to_string (juce::Time::currentTimeMillis()));
    std::filesystem::remove_all (path);
    REQUIRE (std::filesystem::create_directories (path));
    return path;
}

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return { std::istreambuf_iterator<char> (stream), std::istreambuf_iterator<char>() };
}

juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Solstice";
    options.filenameSuffix = ".settings";
    options.folderName = "Solstice";
    options.commonToAllUsers = false;
    return options;
}
} // namespace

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

TEST_CASE ("The plug-in window shows the shared editor and keeps its document after the window closes")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    CHECK (processor.hasEditor());
    auto& controller = processor.editorController();
    CHECK (controller.platform().profile == solstice::editor::ShellProfile::Plugin);

    auto window = openWindow (processor);
    CHECK (controller.attached());
    CHECK (window->view().shell().profile() == solstice::ui::ShellProfile::Plugin);

    editPresetType (controller);
    const auto revision = controller.session().revision();
    const auto bytes = *controller.session().document()->bytes();
    CHECK (processor.requestedPresetBytes() == bytes);

    window.reset();
    CHECK_FALSE (controller.attached());

    window = openWindow (processor);
    CHECK (controller.attached());
    CHECK (controller.session().revision() == revision);
    CHECK (*controller.session().document()->bytes() == bytes);
}

TEST_CASE ("plugin clock actions preserve the document and the fractional internal tempo")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    REQUIRE (processor.setClockSettings ({true, 100.75F}));
    auto& controller = processor.editorController();
    auto window = openWindow (processor);
    auto& global = window->view().global();
    auto& tempo = window->view().perform().tempo();
    const auto find = [] (auto& self, juce::Component& root, const juce::String& id) -> juce::Component*
    {
        if (root.getComponentID() == id)
            return &root;
        for (auto* child : root.getChildren())
            if (auto* match = self (self, *child, id))
                return match;
        return nullptr;
    };
    const auto click = [&] (const char* id)
    {
        auto* button = dynamic_cast<juce::Button*> (find (find, global, id));
        REQUIRE (button != nullptr);
        REQUIRE (button->onClick != nullptr);
        button->onClick();
    };
    const auto revision = controller.session().revision();
    const auto bytes = processor.requestedPresetBytes();
    auto* field = find (find, global, "global.tempo");
    REQUIRE (field != nullptr);
    CHECK (field->getDescription().startsWith ("DAW\n"));
    CHECK (tempo.model().readOnly);
    click ("global.clock.internal");
    click ("global.tempo.next");
    CHECK_FALSE (processor.clockSettings().external);
    CHECK (processor.clockSettings().userBpm == 101.75F);
    CHECK (field->getDescription().startsWith ("101 BPM\n"));
    CHECK_FALSE (tempo.model().readOnly);
    CHECK (tempo.model().value == 101.75);
    CHECK (tempo.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (global.model().tempoBpm == 102.75);
    click ("global.tempo.previous");
    click ("global.clock.external");
    click ("global.tempo.previous");
    click ("global.tap");
    CHECK (processor.clockSettings().external);
    CHECK (processor.clockSettings().userBpm == 101.75F);
    CHECK (field->getDescription().startsWith ("DAW\n"));
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    click ("global.clock.internal");
    CHECK (processor.clockSettings().userBpm == 101.75F);
    CHECK (processor.requestedPresetBytes() == bytes);
    CHECK (controller.session().revision() == revision);
    window.reset();
    window = openWindow (processor);
    CHECK (window->view().global().model().clockAvailable);
    CHECK (window->view().global().model().tempoBpm == 101.75);
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto reopened = openWindow (restored);
    CHECK (reopened->view().global().model().external);
    CHECK_FALSE (reopened->view().global().model().clockAvailable);
    CHECK (reopened->view().global().model().tempoBpm == 101.75);
}

TEST_CASE ("A restored plug-in state opens in the editor of a new instance")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::MemoryBlock state;
    std::string bytes;
    {
        Processor source;
        editPresetType (source.editorController());
        bytes = source.requestedPresetBytes();
        source.getStateInformation (state);
    }

    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restored.requestedPresetBytes() == bytes);
    auto& controller = restored.editorController();
    CHECK (*controller.session().document()->bytes() == bytes);
    CHECK (controller.session().path() == std::nullopt);
}

TEST_CASE ("Multi-mod file: a fresh plug-in restores the imported lane without the file")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::MemoryBlock state;
    std::string bytes;
    {
        Processor source;
        auto& controller = source.editorController();
        auto& wiring = controller.wiring();
        REQUIRE(wiring.control({ "Multi-mod 1 Sustain Position", solstice::ui::ControlGesture::Commit, 0.75 }).changed);
        const auto file = solstice::preset::exportMultiModPreset(*controller.session().document(), 1);
        REQUIRE(file);
        REQUIRE(wiring.loadMultiMod(2, wiring.documentGeneration(), *file).changed);
        bytes = *controller.session().document()->bytes();
        CHECK(bytes.find("Multi-mod 2 Sustain Position\" value=\"0.75\"") != std::string::npos);
        CHECK(source.requestedPresetBytes() == bytes);
        source.getStateInformation(state);
    }
    Processor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(*restored.editorController().session().document()->bytes() == bytes);
}

TEST_CASE ("Poly voice count restores in a fresh plug-in instance")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor source;
    auto& controller = source.editorController();
    for (const int count : {2, 8, 16})
    {
        REQUIRE (controller.wiring().control ({"Voice Count", solstice::ui::ControlGesture::Commit,
                                               static_cast<double> (count)}).changed);
        const auto bytes = *controller.session().document()->bytes();
        CHECK ((source.requestedPresetBytes() == bytes));
        juce::MemoryBlock state;
        source.getStateInformation (state);
        Processor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK ((*restored.editorController().session().document()->bytes() == bytes));
    }
}

TEST_CASE ("Effects Configuration: a fresh plug-in instance restores each editor choice")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor source;
    auto& controller = source.editorController();
    for (const int choice : {1, 2, 3, 0})
    {
        CAPTURE (choice);
        REQUIRE (controller.wiring().control ({"Effect Routing Type", solstice::ui::ControlGesture::Commit,
                                               static_cast<double> (choice)}).changed);
        const auto bytes = *controller.session().document()->bytes();
        CHECK ((source.requestedPresetBytes() == bytes));
        juce::MemoryBlock state;
        source.getStateInformation (state);
        Processor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK ((*restored.editorController().session().document()->bytes() == bytes));
    }
}

TEST_CASE ("Multi-mod moves restore both stored shapes in a fresh plug-in instance")
{
    namespace ui = solstice::ui;
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::MemoryBlock state;
    std::string bytes;
    {
        Processor source;
        auto window = openWindow (source);
        auto& controller = source.editorController();
        auto* parts = controller.parts();
        REQUIRE (parts != nullptr);
        for (const int lane : { 0, 1 })
        {
            parts->panelAction (ui::SelectModulator { { ui::ModulatorKind::Lfo, lane + 5 } });
            if (lane == 1)
                parts->panelAction (ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos });
            auto* graph = dynamic_cast<ui::CurveGraph*> (
                parts->workspace.findControl ("workspace.multimod.graph." + juce::String (lane)));
            REQUIRE (graph != nullptr);
            REQUIRE (graph->model().nodes.size() == 6);
            const ui::GraphPoint target { 0.5, 0.25 * (lane + 1) };
            graph->beginDrag (4);
            graph->dragTo (target);
            graph->endDrag();
            CHECK (graph->model().trace.at (1) == target);
        }
        bytes = *controller.session().document()->bytes();
        CHECK (source.requestedPresetBytes() == bytes);
        source.getStateInformation (state);
    }
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto window = openWindow (restored);
    const auto& document = *restored.editorController().session().document();
    CHECK (*document.bytes() == bytes);
    CHECK (document.multiModCurves().at (0).points.at (1).y.value == "0.25");
    CHECK (document.multiModCurves().at (1).points.at (1).y.value == "0.5");
    const auto& structure = restored.editorController().parts()->workspace.model().structure;
    CHECK (structure.multiModShapes[0].at (1).y == 0.25);
    CHECK (structure.multiModShapes[1].at (1).y == 0.5);
}

TEST_CASE ("Keytracking mode edit restores curve 2 in a fresh plug-in instance")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::MemoryBlock state;
    std::string bytes;
    {
        Processor source;
        auto& controller = source.editorController();
        auto& wiring = controller.wiring();
        REQUIRE (wiring.synth (solstice::ui::SetKeytrackingMode {
            2, solstice::ui::KeytrackingMode::Scale, wiring.documentGeneration() }).changed);
        bytes = *controller.session().document()->bytes();
        REQUIRE (bytes.find ("<KEYTRACKING2 mode=\"1\"") != std::string::npos);
        CHECK (source.requestedPresetBytes() == bytes);
        source.getStateInformation (state);
    }
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (*restored.editorController().session().document()->bytes() == bytes);
}

TEST_CASE ("Note Configuration in the shared editor restores Standard input without editing the preset")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.setMpeLayout ({solstice::plugin::PluginMpeMode::Standard, 8, {3, 12, 96, 24}, true});
    const auto before = processor.requestedPresetBytes();
    juce::MemoryBlock saved;
    {
        auto window = openWindow (processor);
        auto& workspace = window->view().workspace();
        auto view = workspace.view();
        view.noteConfiguration = true;
        workspace.setView (view);
        auto* selector = dynamic_cast<solstice::ui::ComboBox*> (workspace.findControl ("workspace.notes.1"));
        REQUIRE (selector != nullptr);
        REQUIRE (selector->shownText() == "12");
        selector->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
        REQUIRE (processor.mpeLayout().notes.standardBend == 24);
        processor.getStateInformation (saved);
    }
    Processor restored;
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    auto window = openWindow (restored);
    const auto input = window->view().workspace().model().input;
    CHECK_FALSE (input.enabled);
    CHECK (input.upperZone);
    CHECK (input.notes.standardChannel == 3);
    CHECK (input.notes.standardBend == 24);
    CHECK (input.notes.memberBend == 96);
    CHECK (restored.requestedPresetBytes() == before);
}

TEST_CASE ("The plug-in editor sets performance parameters and plays the piano through the processor")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    auto& engine = parts->engine;
    auto config = processor.editorController().performanceConfig();
    config.chords.enabled = true;
    config.layers[1].hits = 12;
    REQUIRE(processor.editorController().setPerformanceConfig(config).ok());
    CHECK(solstice::synth::samePerformanceConfig(processor.editorController().performanceConfig(), config));
    auto invalid = config;
    invalid.layers[0].hits = 33;
    CHECK_FALSE(processor.editorController().setPerformanceConfig(invalid).ok());
    CHECK(solstice::synth::samePerformanceConfig(processor.editorController().performanceConfig(), config));
    config.pads[0].hold = true;
    config.pads[0].contact = true;
    REQUIRE(processor.editorController().setPerformanceConfig(config).ok());
    processor.editorController().releaseInput();
    CHECK_FALSE(processor.editorController().performanceConfig().pads[0].contact);
    CHECK(processor.editorController().performanceConfig().pads[0].hold);
    config.chords.enabled = false;
    config.pads[0].contact = false;
    REQUIRE(processor.editorController().setPerformanceConfig(config).ok());

    using solstice::editor::GestureEdge;
    using solstice::editor::PerformanceControl;
    CHECK (engine.setPerformance (PerformanceControl::Master, 0.25, GestureEdge::Begin).ok());
    CHECK (engine.setPerformance (PerformanceControl::Master, 0.5, GestureEdge::End).ok());
    REQUIRE (engine.masterLevel().has_value());
    CHECK (*engine.masterLevel() == doctest::Approx (0.5));

    REQUIRE (engine.pianoReady());
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 60;
    action.strike = 90;
    CHECK (engine.pianoGesture (action).ok());

    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    processor.processBlock (output, midi);
    const auto played = engine.feedback();
    REQUIRE (played.noteCount == 1);
    CHECK (played.notes[0].active);
    CHECK (played.notes[0].local);
    CHECK (played.notes[0].note == 60);
    CHECK (played.notes[0].strikeVelocity == 90);

    action.phase = solstice::ui::PianoGesturePhase::End;
    CHECK (engine.pianoGesture (action).ok());
    processor.processBlock (output, midi);
    const auto released = engine.feedback();
    REQUIRE (released.noteCount == 1);
    CHECK_FALSE (released.notes[0].active);
    window.reset();
    processor.releaseResources();
}

TEST_CASE ("Each piano contact gets a free member channel and a full zone or a DAW-held channel leaves the contact silent")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::AudioBuffer<float> output (2, 256);
    // Returns the channels of the local notes that sound after one block.
    const auto localChannels = [&output] (Processor& processor, solstice::editor::EditorEngine& engine,
                                          juce::MidiBuffer daw = {})
    {
        processor.processBlock (output, daw);
        std::vector<int> channels;
        const auto feedback = engine.feedback();
        for (std::size_t index = 0; index < feedback.noteCount; ++index)
            if (feedback.notes[index].active && feedback.notes[index].local)
                channels.push_back (feedback.notes[index].channel);
        std::sort (channels.begin(), channels.end());
        return channels;
    };
    const auto gesture = [] (int pointer, int note, solstice::ui::PianoGesturePhase phase)
    {
        solstice::ui::PianoGestureAction action;
        action.phase = phase;
        action.pointer = pointer;
        action.note = note;
        action.strike = 90;
        return action;
    };
    using Phase = solstice::ui::PianoGesturePhase;

    for (const auto mode : { solstice::plugin::PluginMpeMode::Lower, solstice::plugin::PluginMpeMode::Upper })
    {
        CAPTURE (static_cast<int> (mode));
        const auto member = mode == solstice::plugin::PluginMpeMode::Lower ? 2 : 15;
        Processor processor;
        processor.prepareToPlay (48000.0, 256);
        processor.setMpeLayout ({mode, 1});
        auto window = openWindow (processor);
        auto* parts = processor.editorController().parts();
        REQUIRE (parts != nullptr);
        auto& engine = parts->engine;
        REQUIRE (engine.pianoReady());

        // One member: the second contact stays silent through the first release.
        CHECK (engine.pianoGesture (gesture (1, 60, Phase::Start)).ok());
        CHECK (localChannels (processor, engine) == std::vector<int> {member});
        CHECK (engine.pianoGesture (gesture (2, 64, Phase::Start)).ok());
        CHECK (engine.pianoGesture (gesture (2, 64, Phase::Update)).ok());
        CHECK (localChannels (processor, engine) == std::vector<int> {member});
        CHECK (engine.pianoGesture (gesture (1, 60, Phase::End)).ok());
        CHECK (engine.pianoGesture (gesture (2, 64, Phase::End)).ok());
        CHECK (localChannels (processor, engine).empty());

        // A fresh touch reuses the free member.
        CHECK (engine.pianoGesture (gesture (3, 67, Phase::Start)).ok());
        CHECK (localChannels (processor, engine) == std::vector<int> {member});
        CHECK (engine.pianoGesture (gesture (3, 67, Phase::End)).ok());
        CHECK (localChannels (processor, engine).empty());

        // A DAW note holds the only member, so a local contact must not bend it.
        juce::MidiBuffer daw;
        daw.addEvent (juce::MidiMessage::noteOn (member, 48, static_cast<juce::uint8> (100)), 0);
        CHECK (localChannels (processor, engine, daw).empty());
        CHECK (engine.pianoGesture (gesture (4, 60, Phase::Start)).ok());
        CHECK (localChannels (processor, engine).empty());
        CHECK (engine.pianoGesture (gesture (4, 60, Phase::End)).ok());

        window.reset();
        processor.releaseResources();
    }
}

TEST_CASE ("Closing the plug-in window during a drag and a held key ends the gesture and releases the note once")
{
    struct GestureCounter final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (
            juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (
            juce::AudioProcessor*, int) override { ++begins; }
        void audioProcessorParameterChangeGestureEnd (
            juce::AudioProcessor*, int) override { ++ends; }
        int begins = 0;
        int ends = 0;
    };
    struct Played
    {
        int ons = 0;
        int offs = 0;
    };
    juce::AudioBuffer<float> output (2, 256);
    // The test reads the played MIDI itself, so the editor engine never sees these events.
    const auto playBlock = [&output] (Processor& processor, const int key)
    {
        juce::MidiBuffer midi;
        processor.processBlock (output, midi);
        std::array<solstice::plugin::PluginMidiEvent, 256> events;
        bool overflow = false;
        const auto count = processor.readPlayedMidi (events.data(), events.size(), overflow);
        CHECK_FALSE (overflow);
        Played played;
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto& event = events[index];
            const auto kind = event.bytes[0] & 0xF0;
            if (! event.local || event.size != 3 || event.bytes[1] != key)
                continue;
            if (kind == 0x90 && event.bytes[2] > 0)
                ++played.ons;
            else if (kind == 0x80 || kind == 0x90)
                ++played.offs;
        }
        return played;
    };

    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    GestureCounter gestures;
    processor.addListener (&gestures);
    auto& controller = processor.editorController();
    auto window = openWindow (processor);
    const auto revision = controller.session().revision();
    const auto bytes = *controller.session().document()->bytes();

    using solstice::editor::GestureEdge;
    using solstice::editor::PerformanceControl;
    auto* parts = controller.parts();
    REQUIRE (parts != nullptr);
    CHECK (parts->engine.setPerformance (PerformanceControl::Master, 0.3, GestureEdge::Begin).ok());
    REQUIRE (parts->engine.pianoReady());
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 60;
    action.strike = 90;
    CHECK (parts->engine.pianoGesture (action).ok());

    const auto held = playBlock (processor, 60);
    CHECK (held.ons == 1);
    CHECK (held.offs == 0);
    CHECK (gestures.begins == 1);
    CHECK (gestures.ends == 0);

    window.reset();
    CHECK (gestures.ends == 1);
    CHECK_FALSE (controller.attached());
    CHECK (controller.parts() == nullptr);
    const auto closed = playBlock (processor, 60);
    CHECK (closed.ons == 0);
    CHECK (closed.offs == 1);
    const auto after = playBlock (processor, 60);
    CHECK (after.ons == 0);
    CHECK (after.offs == 0);
    CHECK (gestures.ends == 1);
    // Timers and engine callbacks after close must not reach the destroyed view.
    CHECK (processor.retryPreset());
    pumpMessages();

    window = openWindow (processor);
    parts = controller.parts();
    REQUIRE (parts != nullptr);
    CHECK (controller.session().revision() == revision);
    CHECK (*controller.session().document()->bytes() == bytes);
    CHECK (parts->engine.setPerformance (PerformanceControl::Master, 0.4, GestureEdge::Begin).ok());
    CHECK (parts->engine.setPerformance (PerformanceControl::Master, 0.5, GestureEdge::End).ok());
    CHECK (gestures.begins == 2);
    CHECK (gestures.ends == 2);
    // The closed window left no held voice for pointer 7, so the same key starts a new note.
    CHECK (parts->engine.pianoGesture (action).ok());
    const auto replayed = playBlock (processor, 60);
    CHECK (replayed.ons == 1);
    CHECK (replayed.offs == 0);

    window.reset();
    processor.removeListener (&gestures);
    processor.releaseResources();
}

TEST_CASE ("Closing the plug-in window with a full local MIDI queue stops the editor note and keeps the DAW voice and the effect tail")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    REQUIRE (parts->engine.pianoReady());
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 60;
    action.strike = 90;
    CHECK (parts->engine.pianoGesture (action).ok());

    juce::AudioBuffer<float> output (2, 256);
    const auto level = [&output]
    {
        return output.getRMSLevel (0, 0, output.getNumSamples())
            + output.getRMSLevel (1, 0, output.getNumSamples());
    };
    std::array<solstice::plugin::PluginMidiEvent, 2048> events;
    bool overflow = false;
    juce::MidiBuffer daw;
    daw.addEvent (juce::MidiMessage::noteOn (16, 48, 100.0F), 0);
    processor.processBlock (output, daw);
    REQUIRE (level() > 0.000001F);
    processor.readPlayedMidi (events.data(), events.size(), overflow);

    // Controller 3 has no assignment, so the filler events change no sound.
    solstice::plugin::PluginMidiEvent filler;
    filler.bytes = {0xB0, 3, 0};
    filler.size = 3;
    filler.local = true;
    int filled = 0;
    while (processor.queueLocalMidi (filler))
        ++filled;
    REQUIRE (filled > 0);

    window.reset();

    int fillersBeforeOff = 0;
    int noteOffs = 0;
    for (int block = 0; block < 16; ++block)
    {
        juce::MidiBuffer none;
        processor.processBlock (output, none);
        // A voice reset would make the held DAW note silent.
        CHECK (level() > 0.000001F);
        const auto count = processor.readPlayedMidi (events.data(), events.size(), overflow);
        CHECK_FALSE (overflow);
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto& event = events[index];
            if (! event.local)
                continue;
            if (event.bytes[0] == 0xB0 && event.bytes[1] == 3 && noteOffs == 0)
                ++fillersBeforeOff;
            if ((event.bytes[0] & 0xF0) == 0x80 && event.bytes[1] == 60)
                ++noteOffs;
        }
    }
    CHECK (noteOffs == 1);
    CHECK (fillersBeforeOff == filled);

    juce::MidiBuffer release;
    release.addEvent (juce::MidiMessage::noteOff (16, 48), 0);
    processor.processBlock (output, release);
    CHECK (level() > 0.000001F);
    processor.releaseResources();
}

TEST_CASE ("Editor close releases its note when DAW MPE expansion saturates MIDI storage")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Lower, 15});
    const auto parsed = solstice::preset::parse (
        processor.requestedPresetBytes());
    REQUIRE (parsed.valid());
    const auto plan = solstice::preset::planParamValue (
        *parsed.document, "Amp Envelope Release", "0");
    REQUIRE (plan.valid());
    const auto zeroRelease =
        solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE (zeroRelease.valid());
    REQUIRE (processor.loadPresetBytes (*zeroRelease.document->bytes()));
    processor.prepareToPlay (48000.0, 256);

    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 60;
    action.strike = 100;
    REQUIRE (parts->engine.pianoGesture (action).ok());

    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer none;
    processor.processBlock (output, none);
    REQUIRE (output.getMagnitude (0, 0, 256) > 0.000001F);

    window.reset();
    juce::MidiBuffer saturated;
    for (int index = 0; index < 69; ++index)
        saturated.addEvent (
            juce::MidiMessage::pitchWheel (1, 8192 + index), index);
    processor.processBlock (output, saturated);
    processor.processBlock (output, none);
    // The init Amp Envelope output routes release on the 109-frame voice grid.
    processor.processBlock (output, none);
    CHECK (output.getMagnitude (0, 0, 256) == 0.0F);
    CHECK (output.getMagnitude (1, 0, 256) == 0.0F);
    processor.releaseResources();
}

TEST_CASE ("All 1024 raw DAW events expand with a local close release")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Lower, 15});
    const auto parsed = solstice::preset::parse (
        processor.requestedPresetBytes());
    REQUIRE (parsed.valid());
    const auto plan = solstice::preset::planParamValue (
        *parsed.document, "Amp Envelope Release", "0");
    REQUIRE (plan.valid());
    const auto zeroRelease =
        solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE (zeroRelease.valid());
    REQUIRE (processor.loadPresetBytes (*zeroRelease.document->bytes()));
    processor.prepareToPlay (48000.0, 256);

    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 62;
    action.strike = 100;
    REQUIRE (parts->engine.pianoGesture (action).ok());

    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer dawOn;
    dawOn.addEvent (
        juce::MidiMessage::noteOn (2, 61, 100.0F), 0);
    processor.processBlock (output, dawOn);
    REQUIRE (output.getMagnitude (0, 0, 256) > 0.000001F);

    window.reset();
    juce::MidiBuffer saturated;
    for (int index = 0; index < 69; ++index)
        saturated.addEvent (
            juce::MidiMessage::pitchWheel (1, 8192 + index % 128), 0);
    std::array<std::uint8_t, 64> sysex {};
    sysex.front() = 0xF0;
    sysex.back() = 0xF7;
    for (int index = 0; index < 954; ++index)
        saturated.addEvent (
            sysex.data(), static_cast<int> (sysex.size()), 0);
    saturated.addEvent (
        juce::MidiMessage::noteOff (2, 61, 0.0F), 0);
    allocationCount = 0;
    countAllocations = true;
    processor.processBlock (output, saturated);
    countAllocations = false;
    CHECK (allocationCount == 0);
    CHECK (
        processor.processedDawMidiEventCountForTesting()
        == 69 * 16 + 1);
    CHECK (
        processor.processedLocalMidiEventCountForTesting()
        == 1);
    CHECK (
        processor.mergedDawBeforeLocalAtEqualOffsetForTesting());

    juce::MidiBuffer none;
    processor.processBlock (output, none);
    processor.processBlock (output, none);
    CHECK (output.getMagnitude (0, 0, 256) == 0.0F);
    CHECK (output.getMagnitude (1, 0, 256) == 0.0F);
    processor.releaseResources();
}

TEST_CASE ("Local fallback releases stay after their queued notes and drain at 64 events per block")
{
    Processor processor;
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Standard, 15});
    processor.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> output (2, 256);

    solstice::plugin::PluginMidiEvent noteOn;
    noteOn.bytes = {0x90, 60, 100};
    noteOn.size = 3;
    noteOn.local = true;
    REQUIRE (processor.queueLocalMidi (noteOn));

    solstice::plugin::PluginMidiEvent filler;
    filler.bytes = {0xB0, 3, 0};
    filler.size = 3;
    filler.local = true;
    int filled = 1;
    while (processor.queueLocalMidi (filler))
        ++filled;
    REQUIRE (filled == 511);
    processor.stopLocalNote (1, 60, 0);

    juce::MidiBuffer none;
    processor.processBlock (output, none);
    std::array<solstice::plugin::PluginMidiEvent, 256> played;
    bool overflow = false;
    const auto firstCount = processor.readPlayedMidi (
        played.data(), played.size(), overflow);
    CHECK (firstCount == 64);
    CHECK_FALSE (overflow);
    std::vector<solstice::plugin::PluginMidiEvent> all;
    for (std::size_t index = 0; index < firstCount; ++index)
        all.push_back (played[index]);

    solstice::plugin::PluginMidiEvent secondOn = noteOn;
    secondOn.bytes[2] = 101;
    REQUIRE (processor.queueLocalMidi (secondOn));
    processor.stopLocalNote (1, 60, 37);

    std::size_t noteOffs = 0;
    for (int block = 0; block < 16 && noteOffs < 2; ++block)
    {
        processor.processBlock (output, none);
        const auto count = processor.readPlayedMidi (
            played.data(), played.size(), overflow);
        CHECK (count <= 64);
        CHECK_FALSE (overflow);
        for (std::size_t index = 0; index < count; ++index)
        {
            all.push_back (played[index]);
            if ((played[index].bytes[0] & 0xF0) == 0x80)
                ++noteOffs;
        }
    }
    REQUIRE (noteOffs == 2);

    std::vector<std::size_t> ons;
    std::vector<std::size_t> offs;
    for (std::size_t index = 0; index < all.size(); ++index)
    {
        if (all[index].bytes[1] != 60)
            continue;
        if ((all[index].bytes[0] & 0xF0) == 0x90)
            ons.push_back (index);
        else if ((all[index].bytes[0] & 0xF0) == 0x80)
            offs.push_back (index);
    }
    REQUIRE (ons.size() == 2);
    REQUIRE (offs.size() == 2);
    CHECK (all[offs[0]].bytes[2] == 0);
    CHECK (all[offs[1]].bytes[2] == 37);
    CHECK (offs[0] > ons[0]);
    CHECK (ons[1] > offs[0]);
    CHECK (offs[1] > ons[1]);
    processor.releaseResources();
}

TEST_CASE ("Closing the editor releases only its voice when the DAW holds the same key")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.setMpeLayout (
        {solstice::plugin::PluginMpeMode::Standard, 15});
    const auto parsed = solstice::preset::parse (
        processor.requestedPresetBytes());
    REQUIRE (parsed.valid());
    const auto plan = solstice::preset::planParamValue (
        *parsed.document, "Amp Envelope Release", "0");
    REQUIRE (plan.valid());
    const auto zeroRelease =
        solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE (zeroRelease.valid());
    REQUIRE (processor.loadPresetBytes (*zeroRelease.document->bytes()));
    processor.prepareToPlay (48000.0, 256);

    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    solstice::ui::PianoGestureAction action;
    action.pointer = 7;
    action.note = 60;
    action.strike = 90;
    REQUIRE (parts->engine.pianoGesture (action).ok());

    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer dawOn;
    dawOn.addEvent (
        juce::MidiMessage::noteOn (1, 60, 80.0F), 0);
    processor.processBlock (output, dawOn);
    CHECK (output.getMagnitude (0, 0, 256) > 0.000001F);
    const auto active = parts->engine.feedback();
    REQUIRE (active.noteCount == 2);
    CHECK (std::count_if (
               active.notes.begin(), active.notes.begin() + active.noteCount,
               [] (const auto& note) { return note.local; }) == 1);

    window.reset();
    juce::MidiBuffer none;
    processor.processBlock (output, none);
    CHECK (output.getMagnitude (0, 0, 256) > 0.000001F);

    juce::MidiBuffer dawOff;
    dawOff.addEvent (juce::MidiMessage::noteOff (1, 60, 0.0F), 0);
    processor.processBlock (output, dawOff);
    processor.processBlock (output, none);
    // The init Amp Envelope output routes release on the 109-frame voice grid.
    processor.processBlock (output, none);
    CHECK (output.getMagnitude (0, 0, 256) == 0.0F);
    CHECK (output.getMagnitude (1, 0, 256) == 0.0F);
    processor.releaseResources();
}

TEST_CASE ("A version 2 state set before the first window opens shows its document, the unsaved marker, and the Save target")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    const auto folder = tempFolder ("restore-v2");
    const auto target = folder / "Restored Pad.equatorpreset";
    solstice::plugin::PluginState state;
    {
        Processor source;
        const auto saved = source.requestedPresetBytes();
        editPresetType (source.editorController());
        state.requestedPreset = source.requestedPresetBytes();
        state.document.savedDigest = solstice::win::sha256Bytes (saved).sha256;
    }
    REQUIRE_FALSE (state.document.savedDigest.empty());
    state.acceptedPreset = state.requestedPreset;
    state.document.path = target.u8string();
    state.document.source = solstice::plugin::PluginDocumentSource::UserFile;
    state.document.editorScale = 0.9F;
    auto bytes = solstice::plugin::encodePluginState (state);
    bytes.resize (bytes.size() - 107 - 36 - 1);
    bytes[4] = 2;

    Processor restored;
    restored.setStateInformation (bytes.data(), static_cast<int> (bytes.size()));
    juce::MemoryBlock again;
    restored.getStateInformation (again);
    CHECK (std::vector<std::uint8_t> (
               static_cast<const std::uint8_t*> (again.getData()),
               static_cast<const std::uint8_t*> (again.getData()) + again.getSize())
           == solstice::plugin::encodePluginState (state));

    auto window = openWindow (restored);
    pumpMessages();
    auto& controller = restored.editorController();
    CHECK (*controller.session().document()->bytes() == state.requestedPreset);
    CHECK (controller.session().path() == target);
    CHECK (controller.session().source() == solstice::editor::PresetSource::UserFile);
    CHECK (controller.session().unsaved());
    CHECK (window->view().shell().presetNameText().endsWith (" *"));

    window->view().shell().documentCallback() (solstice::ui::DocumentCommand::Save);
    CHECK (readFile (target) == state.requestedPreset);
    CHECK_FALSE (controller.session().unsaved());
    const auto snapshot = restored.documentSnapshot();
    CHECK (snapshot.document.path == target.u8string());
    CHECK (snapshot.document.savedDigest
           == solstice::win::sha256Bytes (state.requestedPreset).sha256);
    window.reset();
    std::filesystem::remove_all (folder);
}

TEST_CASE ("A state with a path that is not valid UTF-8 keeps the previous document and opens the editor")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    solstice::plugin::PluginState state;
    {
        Processor source;
        editPresetType (source.editorController());
        state.requestedPreset = source.requestedPresetBytes();
    }
    state.acceptedPreset = state.requestedPreset;
    state.document.path = "C:\\Presets\\Kept Pad.equatorpreset";
    state.document.source = solstice::plugin::PluginDocumentSource::UserFile;
    const auto valid = solstice::plugin::encodePluginState (state);

    Processor processor;
    processor.setStateInformation (valid.data(), static_cast<int> (valid.size()));
    const auto before = processor.documentSnapshot();
    REQUIRE (before.document.path == state.document.path);

    state.requestedPreset = processor.requestedPresetBytes() + "<!-- changed -->";
    state.document.path = std::string ("C:\\Presets\\\xED\xA0\x80.equatorpreset");
    const auto malformed = solstice::plugin::encodePluginState (state);
    processor.setStateInformation (malformed.data(), static_cast<int> (malformed.size()));
    const auto after = processor.documentSnapshot();
    CHECK (after.revision == before.revision);
    CHECK (after.bytes == before.bytes);
    CHECK (after.document.path == before.document.path);
    CHECK (
        processor.editorState().acceptedPresetUuid
        == "00000000000000000000000000000042");

    processor.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (2, 60, 100.0F), 0);
    processor.processBlock (output, midi);
    CHECK (output.getMagnitude (0, 0, 256) > 0.000001F);

    std::unique_ptr<Window> window;
    CHECK_NOTHROW (window = openWindow (processor));
    pumpMessages();
    auto& controller = processor.editorController();
    CHECK (controller.session().path() == std::filesystem::u8path (before.document.path));
    CHECK (*controller.session().document()->bytes() == before.bytes);
    window.reset();
}

TEST_CASE ("Effect chain file: plug-in wiring round trip and stale rejection")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    auto window = openWindow(processor);
    auto& controller = processor.editorController();
    REQUIRE(controller.parts() != nullptr);
    REQUIRE(static_cast<bool>(controller.parts()->effectChainFile));
    auto& wiring = controller.wiring();
    REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Compressor, wiring.documentGeneration()).changed);
    const auto document = controller.session().document();
    const auto text = solstice::preset::emitEffectChain(*document, "abcdef0123456789abcdef0123456789");
    REQUIRE(text.has_value());
    const auto chain = solstice::preset::parseEffectChainFile(*text);
    REQUIRE(chain.valid());
    const auto generation = wiring.documentGeneration();
    REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Empty, generation).changed);
    const auto restored = wiring.effectChainLoad(chain, wiring.documentGeneration());
    REQUIRE(restored.changed);
    const auto restoredText = solstice::preset::emitEffectChain(*controller.session().document(), chain.uuid.value);
    REQUIRE(restoredText.has_value());
    CHECK(*restoredText == *text);
    const auto before = *controller.session().document()->bytes();
    const auto invalid = wiring.effectChainLoad(solstice::preset::parseEffectChainFile("<WRONG/>"), wiring.documentGeneration());
    CHECK_FALSE(invalid.ok());
    CHECK(*controller.session().document()->bytes() == before);
    auto different = *text;
    const auto routing = different.find("routingKind=\"0\"");
    REQUIRE(routing != std::string::npos);
    different.replace(routing, std::string("routingKind=\"0\"").size(), "routingKind=\"2\"");
    const auto mismatch = wiring.effectChainLoad(solstice::preset::parseEffectChainFile(different), wiring.documentGeneration());
    CHECK_FALSE(mismatch.ok());
    CHECK(mismatch.error == "Loading a different routing configuration is not supported.");
    CHECK(*controller.session().document()->bytes() == before);
    const auto stale = wiring.effectChainLoad(chain, generation);
    CHECK_FALSE(stale.ok());
    CHECK(stale.error == "The preset changed. Try the chain action again.");
    CHECK(*controller.session().document()->bytes() == before);
}

TEST_CASE ("Single-effect file: plug-in wiring preserves target power and rejects stale and cross-type loads")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    auto window = openWindow(processor);
    auto& controller = processor.editorController();
    REQUIRE(controller.parts() != nullptr);
    REQUIRE(static_cast<bool>(controller.parts()->effectPresetFile));
    auto& wiring = controller.wiring();
    REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
    REQUIRE(wiring.effectType(2, solstice::preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
    REQUIRE(wiring.effectType(3, solstice::preset::EffectType::Chorus, wiring.documentGeneration()).changed);
    REQUIRE(wiring.control({ "Effect 1 Bitcrusher Drive", solstice::ui::ControlGesture::Commit, 0.75 }).changed);
    REQUIRE(wiring.control({ "Effect 2 Enabled", solstice::ui::ControlGesture::Commit, 0.0 }).changed);
    const auto document = controller.session().document();
    const auto text = solstice::preset::emitEffectPreset(*document, 1, "abcdef0123456789abcdef0123456789");
    REQUIRE(text.has_value());
    const auto file = solstice::preset::parseEffectPreset(*text);
    REQUIRE(file.valid());
    const auto generation = wiring.documentGeneration();
    const auto loaded = wiring.effectPresetLoad(2, *file.effect, generation);
    REQUIRE(loaded.changed);
    const auto before = *controller.session().document()->bytes();
    CHECK(before.find("id=\"Effect 2 Enabled\" value=\"0.0\"") != std::string::npos);
    CHECK(before.find("id=\"Effect 2 Bitcrusher Drive\" value=\"0.75\"") != std::string::npos);
    CHECK_FALSE(wiring.effectPresetLoad(3, *file.effect, wiring.documentGeneration()).ok());
    CHECK_FALSE(wiring.effectPresetLoad(2, *file.effect, generation).ok());
    CHECK(*controller.session().document()->bytes() == before);
}

static void checkSaveAcrossHostRestore(bool singleEffect);

TEST_CASE ("Single-effect file: host restore blocks pending saves and saves before editor refresh")
{
    checkSaveAcrossHostRestore(true);
}

TEST_CASE ("Expression curve file: host restore before the chooser result cannot publish the old slot")
{
    checkSaveAcrossHostRestore(false);
}

static void checkSaveAcrossHostRestore(bool singleEffect)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    auto engine = std::make_unique<solstice::plugin::PluginEditorEngine>(processor);
    solstice::editor::EditorPlatform platform;
    platform.profile = solstice::editor::ShellProfile::Plugin;
    std::function<void(std::optional<std::filesystem::path>)> chooser;
    platform.chooseFile = [&](solstice::editor::FileRequest, std::function<void(std::optional<std::filesystem::path>)> done)
    { chooser = std::move(done); };
    auto controller = std::make_unique<solstice::editor::EditorController>(*engine, std::move(platform));
    engine->showProcessorPreset(*controller);
    auto view = std::make_unique<solstice::editor::EditorView>();
    std::vector<std::string> messages;
    struct DetachOnExit
    {
        solstice::editor::EditorController& controller;
        ~DetachOnExit() { controller.detach(); }
    } detach { *controller };
    controller->attach(*view);
    controller->parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };
    if (singleEffect)
        editEffect(*controller);
    const auto before = *controller->session().document()->bytes();
    const auto revision = processor.documentRevision();
    const auto save = [&] {
        if (singleEffect)
            controller->parts()->effectPresetFile({ solstice::ui::EffectPresetFileAction::Operation::Save, 0 });
        else
            controller->parts()->panelAction(solstice::ui::ExpressionCurveFileAction {
                solstice::ui::ExpressionCurveFileOperation::Save, "STRIKE0",
                controller->session().revision(), controller->session().documentGeneration() });
    };
    save();
    REQUIRE(static_cast<bool>(chooser));
    REQUIRE(engine->documentRevision().has_value());
    CHECK(*engine->documentRevision() == revision);

    const auto next = solstice::preset::emitInitMpe("00000000000000000000000000000043");
    REQUIRE(next != before);
    solstice::plugin::PluginState state;
    state.requestedPreset = next;
    state.acceptedPreset = next;
    const auto encoded = solstice::plugin::encodePluginState(state);
    processor.setStateInformation(encoded.data(), static_cast<int>(encoded.size()));
    CHECK(processor.documentRevision() != revision);
    CHECK_FALSE(engine->documentRevision().has_value());
    CHECK(*controller->session().document()->bytes() == before);

    const auto path = std::filesystem::current_path()
        / ("slot-host-restore-" + std::to_string(juce::Time::currentTimeMillis())
            + (singleEffect ? ".equatoreffect" : ".equatorcurve"));
    REQUIRE_FALSE(std::filesystem::exists(path));
    std::exchange(chooser, {})(path);
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(*controller->session().document()->bytes() == before);
    REQUIRE_FALSE(messages.empty());
    CHECK(messages.back() == (singleEffect ? "The selected effect changed. Select it again."
                                         : "The selected curve changed. Select it again."));

    save();
    CHECK_FALSE(chooser);
    if (chooser)
        std::exchange(chooser, {})(path);
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(processor.requestedPresetBytes() == next);
    CHECK(*controller->session().document()->bytes() == before);
    std::filesystem::remove(path);
}

TEST_CASE ("Curve, Multi-mod and chain saves: host restore before the chooser result cannot publish the old preset")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    auto engine = std::make_unique<solstice::plugin::PluginEditorEngine>(processor);
    solstice::editor::EditorPlatform platform;
    platform.profile = solstice::editor::ShellProfile::Plugin;
    std::function<void(std::optional<std::filesystem::path>)> chooser;
    platform.chooseFile = [&](solstice::editor::FileRequest, std::function<void(std::optional<std::filesystem::path>)> done)
    { chooser = std::move(done); };
    auto controller = std::make_unique<solstice::editor::EditorController>(*engine, std::move(platform));
    engine->showProcessorPreset(*controller);
    auto view = std::make_unique<solstice::editor::EditorView>();
    std::vector<std::string> messages;
    struct DetachOnExit
    {
        solstice::editor::EditorController& controller;
        ~DetachOnExit() { controller.detach(); }
    } detach { *controller };
    controller->attach(*view);
    controller->parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };
    const auto before = *controller->session().document()->bytes();
    const auto revision = processor.documentRevision();
    REQUIRE(engine->documentRevision().has_value());
    CHECK(*engine->documentRevision() == revision);

    std::string extension;
    std::function<void()> start;
    SUBCASE("transfer curve export")
    {
        extension = ".equatorcurve";
        const auto& routes = controller->session().document()->connections();
        const auto route = std::find_if(routes.begin(), routes.end(), [](const auto& item) {
            return item.source == "Strike 1:0" && item.destination == "Amp Envelope:4";
        });
        REQUIRE(route != routes.end());
        REQUIRE_FALSE(route->nodes.empty());
        const auto action = solstice::ui::RouteCurveFileAction { solstice::ui::RouteCurveFileOperation::Export,
            static_cast<std::size_t>(std::distance(routes.begin(), route)),
            controller->session().revision(), controller->session().documentGeneration(), route->source, route->destination };
        start = [&controller, action] { controller->parts()->panelAction(action); };
    }
    SUBCASE("effect chain save")
    {
        extension = ".equatoreffectchain";
        start = [&controller] { controller->parts()->effectChainFile(solstice::ui::EffectChainFileAction::Save); };
    }
    SUBCASE("Multi-mod save")
    {
        extension = ".equatormultimod";
        controller->parts()->panelAction(solstice::ui::SelectModulator { { solstice::ui::ModulatorKind::Lfo, 5 } });
        start = [&controller] {
            controller->parts()->panelAction(solstice::ui::MultiModFileAction {
                solstice::ui::MultiModFileAction::Operation::Save, 0 });
        };
    }
    REQUIRE(static_cast<bool>(start));
    start();
    REQUIRE(static_cast<bool>(chooser));
    const auto pending = std::exchange(chooser, {});

    const auto next = solstice::preset::emitInitMpe("00000000000000000000000000000043");
    REQUIRE(next != before);
    solstice::plugin::PluginState state;
    state.requestedPreset = next;
    state.acceptedPreset = next;
    const auto encoded = solstice::plugin::encodePluginState(state);
    processor.setStateInformation(encoded.data(), static_cast<int>(encoded.size()));
    CHECK(processor.documentRevision() != revision);
    CHECK(processor.requestedPresetBytes() == next);
    CHECK_FALSE(engine->documentRevision().has_value());
    CHECK(*controller->session().document()->bytes() == before);

    const auto id = std::to_string(juce::Time::currentTimeMillis());
    const auto path = std::filesystem::current_path() / ("file-host-restore-" + id + extension);
    CHECK_FALSE(std::filesystem::exists(path));
    pending(path);
    CHECK_FALSE(std::filesystem::exists(path));
    CHECK(*controller->session().document()->bytes() == before);
    if (extension == ".equatorcurve")
    {
        CHECK_FALSE(messages.empty());
        if (!messages.empty())
            CHECK(messages.back() == "The selected route changed. Select it again.");
    }

    start();
    CHECK_FALSE(chooser);
    std::filesystem::remove(path);
}

TEST_CASE ("The plug-in window opens and closes 50 times and keeps the document and the history")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    auto& controller = processor.editorController();
    auto window = openWindow (processor);
    editEffect (controller);
    REQUIRE (controller.history().canUndo());
    const auto revision = controller.session().revision();
    const auto bytes = *controller.session().document()->bytes();
    window.reset();

    for (int cycle = 0; cycle < 50; ++cycle)
    {
        window = openWindow (processor);
        pumpMessages();
        CHECK (controller.attached());
        CHECK (controller.session().revision() == revision);
        CHECK (*controller.session().document()->bytes() == bytes);
        CHECK (controller.history().canUndo());
        window.reset();
        CHECK_FALSE (controller.attached());
        // Timers and engine callbacks after close must not reach the destroyed view.
        CHECK (processor.retryPreset());
        pumpMessages();
    }
    CHECK (processor.requestedPresetBytes() == bytes);

    juce::MemoryBlock state;
    std::string restoredBytes;
    {
        Processor other;
        editPresetType (other.editorController());
        restoredBytes = other.requestedPresetBytes();
        other.getStateInformation (state);
    }
    processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    pumpMessages();
    window = openWindow (processor);
    pumpMessages();
    CHECK (*controller.session().document()->bytes() == restoredBytes);
}

TEST_CASE ("The plug-in window keeps the canvas ratio and the 68% floor, and stores its scale")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    namespace canvas = solstice::ui::tokens::canvas;
    Processor processor;
    auto window = openWindow (processor);
    auto* limits = window->getConstrainer();
    REQUIRE (limits != nullptr);
    CHECK (limits->getFixedAspectRatio()
           == doctest::Approx (static_cast<double> (canvas::width) / canvas::height));
    const auto minimum = solstice::editor::canvasSize (canvas::minimumScale);
    CHECK (limits->getMinimumWidth() == minimum.x);
    CHECK (limits->getMinimumHeight() == minimum.y);

    window->setBoundsConstrained ({ 0, 0, 200, 100 });
    CHECK (window->getWidth() >= minimum.x);
    CHECK (window->getHeight() >= minimum.y);
    CHECK (window->getWidth() < minimum.x + 3);

    window->setBoundsConstrained ({ 0, 0, 1169, 778 });
    const auto width = window->getWidth();
    CHECK (static_cast<double> (width) / window->getHeight()
           == doctest::Approx (static_cast<double> (canvas::width) / canvas::height).epsilon (0.01));
    const auto stored = processor.editorScale();
    CHECK (stored == doctest::Approx (static_cast<double> (width) / canvas::width));

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    const auto decoded = solstice::plugin::decodePluginState (state.getData(), state.getSize());
    REQUIRE (decoded.valid());
    CHECK (decoded.state.document.editorScale == stored);

    window.reset();
    window = openWindow (processor);
    juce::Rectangle<int> freeArea;
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        freeArea = display->userArea;
    const auto expected = solstice::editor::restoredCanvasScale (stored, freeArea);
    CHECK (window->getWidth() == juce::roundToInt (canvas::width * expected));
}

TEST_CASE ("The plug-in reads My presets from setup.userPresets in the Solstice settings file")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    const auto folder = tempFolder ("settings");
    const auto documents = folder / "Documents";
    const auto fallback = documents / L"ROLI" / L"Equator2" / L"Presets";
    const juce::File settingsFile (juce::String ((folder / "Solstice.settings").wstring().c_str()));
    const std::filesystem::path custom (L"D:\\Music\\My Equator presets");

    CHECK (solstice::plugin::pluginUserPresets (settingsFile, documents) == fallback);
    {
        juce::PropertiesFile writer (settingsFile, settingsOptions());
        writer.setValue ("setup.userPresets", "");
        REQUIRE (writer.save());
    }
    CHECK (solstice::plugin::pluginUserPresets (settingsFile, documents) == fallback);
    {
        juce::PropertiesFile writer (settingsFile, settingsOptions());
        writer.setValue ("setup.userPresets", juce::String (custom.wstring().c_str()));
        REQUIRE (writer.save());
    }
    const auto before = settingsFile.loadFileAsString();
    CHECK (solstice::plugin::pluginUserPresets (settingsFile, documents) == custom);
    CHECK (settingsFile.loadFileAsString() == before);

    const auto knownDocuments = solstice::win::knownFolder (solstice::win::KnownFolder::Documents);
    REQUIRE (knownDocuments.status.ok);
    Processor processor;
    CHECK (processor.editorController().platform().paths.myPresets
           == solstice::plugin::pluginUserPresets (
               solstice::plugin::solsticeSettingsFile(), knownDocuments.path));
    std::filesystem::remove_all (folder);
}
namespace
{
// Plays one SEABOARD note for 8 blocks of 256 frames and returns the RMS of the left channel.
double seaboardNoteRms (Processor& processor, solstice::editor::EditorParts& parts)
{
    auto& surface = parts.seaboard->surface();
    REQUIRE (surface.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    double sum = 0.0;
    for (int block = 0; block < 8; ++block)
    {
        output.clear();
        processor.processBlock (output, midi);
        for (int frame = 0; frame < output.getNumSamples(); ++frame)
            sum += static_cast<double> (output.getSample (0, frame)) * output.getSample (0, frame);
    }
    parts.seaboard->releaseNotes();
    for (int block = 0; block < 64; ++block)
        processor.processBlock (output, midi);
    return std::sqrt (sum / (8.0 * 256.0));
}
} // namespace

TEST_CASE ("VST3 live tuning works by keyboard on both views at minimum size and shares MIDI Settings")
{
    if (! solstice::test::desktopTestsEnabled())
        return;
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    auto window = openWindow (processor);
    // The focused test peer lets JUCE give the focus without a native window. It goes before the window.
    auto host = std::make_unique<solstice::test::PointerHost> (*window, true);
    auto& controller = processor.editorController();
    auto* parts = controller.parts();
    REQUIRE (parts != nullptr);
    REQUIRE (parts->seaboard != nullptr);
    REQUIRE (parts->perform != nullptr);
    auto& shell = window->view().shell();

    window->setBoundsConstrained ({ 0, 0, 200, 100 });
    using Kind = solstice::ui::AudioMidiAction::Kind;
    const auto press = [&] (int code) { REQUIRE (host->pressKey (juce::KeyPress (code))); };
    const auto openFrom = [&] (auto& page)
    {
        auto& tuning = page.tuningButton();
        solstice::test::focus (page.viewSwitch());
        press (juce::KeyPress::tabKey);
        REQUIRE (tuning.button().hasKeyboardFocus (false));
        press (juce::KeyPress::returnKey);
        REQUIRE (shell.modal() == nullptr);
        REQUIRE (tuning.selector (Kind::TuningMode).hasKeyboardFocus (true));
        CHECK (window->getLocalBounds().contains (
            window->getLocalArea (&tuning.panel(), tuning.panel().getLocalBounds())));
    };

    controller.showPage (solstice::ui::EditorTab::Seaboard);
    openFrom (*parts->seaboard);
    press (juce::KeyPress::downKey);
    press (juce::KeyPress::downKey);
    press (juce::KeyPress::tabKey);
    auto& seaboard = parts->seaboard->tuningButton();
    REQUIRE (seaboard.selector (Kind::MaqamProfile).hasKeyboardFocus (true));
    press (juce::KeyPress::downKey);
    CHECK (seaboardNoteRms (processor, *parts) > 0.0);
    CHECK (seaboard.panelOpen());
    press (juce::KeyPress::escapeKey);
    CHECK_FALSE (seaboard.panelOpen());
    CHECK (seaboard.button().hasKeyboardFocus (false));
    controller.showPerform();
    openFrom (*parts->perform);
    press (juce::KeyPress::tabKey);
    press (juce::KeyPress::tabKey);
    auto& perform = parts->perform->tuningButton();
    REQUIRE (perform.selector (Kind::MaqamTonic).hasKeyboardFocus (true));
    press (juce::KeyPress::downKey);
    press (juce::KeyPress::downKey);
    CHECK (seaboard.model().setting == "Maqam, Bayati (Nahawand), D");
    CHECK (perform.model().setting == seaboard.model().setting);
    press (juce::KeyPress::escapeKey);
    CHECK_FALSE (perform.panelOpen());
    CHECK (perform.button().hasKeyboardFocus (false));

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    Processor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restored.tuning().mode == solstice::synth::TuningMode::Maqam);
    CHECK (restored.tuning().profile == solstice::synth::MaqamProfile::BayatiNahawand);
    CHECK (restored.tuning().tonic == 2);

    // The app menu keeps its focus on the first control, the MPE switch.
    shell.menuButton().press();
    auto* menu = dynamic_cast<solstice::ui::AppMenu*> (shell.modal());
    REQUIRE (menu != nullptr);
    menu->row (solstice::ui::AppMenuCommand::AudioMidiSettings).onClick();
    auto* settings = dynamic_cast<solstice::ui::MidiSettingsPanel*> (shell.modal());
    REQUIRE (settings != nullptr);
    CHECK (settings->mpeToggle().hasKeyboardFocus (true));
    CHECK_FALSE (settings->tuningModeSelector().hasKeyboardFocus (true));
    CHECK (settings->model().tuning.mode == solstice::ui::TuningModeChoice::Maqam);
    CHECK (settings->model().tuning.profile == 1);
    CHECK (settings->model().tuning.tonic == 2);
    REQUIRE (settings->maqamTonicSelector().keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    shell.closeModal();
    controller.refresh();
    CHECK (perform.model().setting == "Maqam, Bayati (Nahawand), C#");
    CHECK (seaboard.model().setting == perform.model().setting);
    host.reset();
    window.reset();
    processor.releaseResources();
}

TEST_CASE ("The VST3 PERFORM view turns Smart Chords on, and the SEABOARD surface then plays the chord")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    auto window = openWindow (processor);
    auto& controller = processor.editorController();
    auto* parts = controller.parts();
    REQUIRE (parts != nullptr);
    REQUIRE (parts->perform != nullptr);
    REQUIRE (parts->engine.pianoReady());

    controller.showPage (solstice::ui::EditorTab::Seaboard);
    const auto single = seaboardNoteRms (processor, *parts);
    REQUIRE (single > 0.0);

    // The switch on the instrument opens PERFORM. Its power switch writes the processor setting.
    REQUIRE (parts->seaboard->viewSwitch().keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    REQUIRE (controller.performShown());
    REQUIRE (parts->perform->power (0).keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (processor.performanceConfig().chords.enabled);
    REQUIRE (parts->perform->viewSwitch().keyPressed (juce::KeyPress (juce::KeyPress::leftKey)));
    CHECK_FALSE (controller.performShown());

    // A Minor with Add Bass plays more tones from the same key, so the same note gets louder.
    const auto chord = seaboardNoteRms (processor, *parts);
    MESSAGE ("Seaboard note RMS: single " << single << ", Smart Chords " << chord);
    CHECK (chord > single * 1.3);
    window.reset();
    processor.releaseResources();
}

TEST_CASE ("The VST3 piano and Seaboard play a +50 cent note beside its ordinary neighbour and hide it safely")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    REQUIRE (processor.loadPresetBytes (
        solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes())));
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    for (int attempt = 0; attempt < 5000 && ! processor.candidateReadyForTesting(); ++attempt)
        juce::Thread::sleep (2);
    INFO ("Candidate error: " << processor.editorState().error);
    REQUIRE (processor.candidateReadyForTesting());
    processor.processBlock (output, midi);

    auto window = openWindow (processor);
    auto& controller = processor.editorController();
    auto* parts = controller.parts();
    REQUIRE (parts != nullptr);
    REQUIRE (parts->seaboard != nullptr);
    REQUIRE (parts->perform != nullptr);
    auto& engine = parts->engine;
    // The SEABOARD page gets its size when it shows, so the strip has cells.
    controller.showPage (solstice::ui::EditorTab::Seaboard);
    auto& strip = parts->seaboard->quarterToneStrip();
    auto& piano = parts->perform->piano();
    const auto baseKey = piano.keyBounds (69);
    const auto baseHeight = piano.preferredHeight();
    CHECK_FALSE (strip.isVisible());
    CHECK_FALSE (piano.raisedRow().isVisible());

    REQUIRE (engine.setTuning (solstice::synth::makeTuningSettings (solstice::synth::TuningMode::QuarterToneKeys)).ok());
    controller.refresh();
    CHECK (strip.isVisible());
    CHECK (piano.raisedRow().isVisible());
    CHECK (piano.preferredHeight() > baseHeight);
    CHECK (piano.keyBounds (69).getWidth() == baseKey.getWidth());
    CHECK (piano.keyBounds (69).getHeight() == baseKey.getHeight());

    // Returns the power of each frequency over the next 8192 samples of the left channel.
    const auto listen = [&] (std::initializer_list<double> frequencies)
    {
        std::vector<float> samples;
        while (samples.size() < 8192)
        {
            output.clear();
            processor.processBlock (output, midi);
            samples.insert (samples.end(), output.getReadPointer (0), output.getReadPointer (0) + output.getNumSamples());
        }
        std::vector<double> powers;
        for (const auto frequency : frequencies)
        {
            const auto coefficient = 2.0 * std::cos (2.0 * juce::MathConstants<double>::pi * frequency / 48000.0);
            double previous = 0.0;
            double older = 0.0;
            for (std::size_t index = 0; index < samples.size(); ++index)
            {
                const auto window = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * index / 8191.0);
                const auto next = window * samples[index] + coefficient * previous - older;
                older = previous;
                previous = next;
            }
            powers.push_back (previous * previous + older * older - coefficient * previous * older);
        }
        return powers;
    };
    const auto touch = [] (int pointer, solstice::ui::PianoGesturePhase phase, bool raised)
    {
        solstice::ui::PianoGestureAction action;
        action.phase = phase;
        action.pointer = pointer;
        action.note = 69;
        action.strike = 100;
        action.quarterTone = raised;
        return action;
    };
    using Phase = solstice::ui::PianoGesturePhase;

    // Two touches on the same base key: the raised strip cell and the ordinary keywave.
    REQUIRE (engine.pianoGesture (touch (201, Phase::Start, true)).ok());
    REQUIRE (engine.pianoGesture (touch (200, Phase::Start, false)).ok());
    auto power = listen ({440.0, 452.893, 480.0});
    CHECK (power[0] > power[2] * 20.0);
    CHECK (power[1] > power[2] * 20.0);
    auto feedback = engine.feedback();
    REQUIRE (feedback.noteCount == 2);
    CHECK (feedback.notes[0].channel != feedback.notes[1].channel);
    CHECK (feedback.notes[0].quarterTone != feedback.notes[1].quarterTone);

    // The ordinary touch ends alone. The raised note keeps sounding.
    REQUIRE (engine.pianoGesture (touch (200, Phase::End, false)).ok());
    for (int block = 0; block < 4; ++block)
        (void) listen ({});
    power = listen ({440.0, 452.893});
    CHECK (power[1] > power[0] * 4.0);
    feedback = engine.feedback();
    REQUIRE (feedback.noteCount >= 1);
    CHECK (feedback.notes[0].active);
    CHECK (feedback.notes[0].quarterTone);
    REQUIRE (engine.pianoGesture (touch (201, Phase::End, true)).ok());
    processor.processBlock (output, midi);
    (void) engine.feedback();

    // The strip plays from the keyboard. Quarter tones off hides it and releases its held note.
    REQUIRE (strip.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (strip.gestureCount() == 1);
    processor.processBlock (output, midi);
    feedback = engine.feedback();
    REQUIRE (feedback.noteCount == 1);
    CHECK (feedback.notes[0].quarterTone);
    REQUIRE (engine.setTuning (solstice::synth::makeTuningSettings (solstice::synth::TuningMode::Standard)).ok());
    controller.refresh();
    CHECK_FALSE (strip.isVisible());
    CHECK (strip.gestureCount() == 0);
    processor.processBlock (output, midi);
    feedback = engine.feedback();
    for (std::size_t index = 0; index < feedback.noteCount; ++index)
        CHECK_FALSE (feedback.notes[index].active);
    CHECK (piano.preferredHeight() == baseHeight);
    CHECK (piano.keyBounds (69) == baseKey);
    window.reset();
    processor.releaseResources();
}

TEST_CASE ("VST3 MIDI Settings selects Maqam, labels the existing keys, and keeps held notes and preset bytes")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    REQUIRE (processor.loadPresetBytes (
        solstice::plugin::test::assetFreeSinePreset (processor.requestedPresetBytes())));
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    for (int attempt = 0; attempt < 5000 && ! processor.candidateReadyForTesting(); ++attempt)
        juce::Thread::sleep (2);
    INFO ("Candidate error: " << processor.editorState().error);
    REQUIRE (processor.candidateReadyForTesting());
    processor.processBlock (output, midi);
    const auto requested = processor.requestedPresetBytes();

    auto window = openWindow (processor);
    auto& controller = processor.editorController();
    auto* parts = controller.parts();
    REQUIRE (parts != nullptr);
    REQUIRE (parts->seaboard != nullptr);
    REQUIRE (parts->perform != nullptr);
    auto& engine = parts->engine;
    controller.showPage (solstice::ui::EditorTab::Seaboard);
    auto& piano = parts->perform->piano();
    auto& surface = parts->seaboard->surface();
    const auto baseHeight = piano.preferredHeight();
    const auto baseKey = piano.keyBounds (64);

    auto& shell = window->view().shell();
    const auto presetName = shell.presetNameText();
    shell.menuButton().press();
    auto* menu = dynamic_cast<solstice::ui::AppMenu*> (shell.modal());
    REQUIRE (menu != nullptr);
    menu->row (solstice::ui::AppMenuCommand::AudioMidiSettings).onClick();
    auto* settings = dynamic_cast<solstice::ui::MidiSettingsPanel*> (shell.modal());
    REQUIRE (settings != nullptr);
    CHECK (settings->model().tuning.mode == solstice::ui::TuningModeChoice::Standard);
    // The panel gets each new model after the control callback returns. The test shows it at once.
    const auto showTuning = [settings] (
        solstice::ui::TuningModeChoice mode, int profile, int tonic)
    {
        solstice::ui::MidiSettingsModel model = settings->model();
        model.tuning = { mode, profile, tonic };
        settings->setModel (model);
    };
    REQUIRE (settings->tuningModeSelector().keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    showTuning (solstice::ui::TuningModeChoice::QuarterToneKeys, 0, 0);
    REQUIRE (settings->tuningModeSelector().keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    auto tuning = processor.tuning();
    CHECK (tuning.mode == solstice::synth::TuningMode::Maqam);
    CHECK (tuning.profile == solstice::synth::MaqamProfile::RastUpperRast);
    CHECK (tuning.tonic == 0);

    for (int profile = 1; profile <= 5; ++profile)
    {
        showTuning (
            solstice::ui::TuningModeChoice::Maqam, profile - 1, 0);
        REQUIRE (settings->maqamProfileSelector().keyPressed (
            juce::KeyPress (juce::KeyPress::downKey)));
        CHECK (static_cast<int> (processor.tuning().profile) == profile);
    }
    for (int profile = 4; profile >= 0; --profile)
    {
        showTuning (
            solstice::ui::TuningModeChoice::Maqam, profile + 1, 0);
        REQUIRE (settings->maqamProfileSelector().keyPressed (
            juce::KeyPress (juce::KeyPress::upKey)));
        CHECK (static_cast<int> (processor.tuning().profile) == profile);
    }

    // C Rast labels E and B on the same keys. Maqam shows no +50 cent row or strip.
    controller.refresh();
    CHECK (piano.model().keyCents[4] == -50);
    CHECK (piano.model().keyCents[11] == -50);
    CHECK (piano.model().keyCents[1] == 0);
    CHECK (surface.model().keyboard.keyCents == piano.model().keyCents);
    CHECK_FALSE (piano.raisedRow().isVisible());
    CHECK_FALSE (parts->seaboard->quarterToneStrip().isVisible());
    CHECK (piano.preferredHeight() > baseHeight);
    CHECK (piano.keyBounds (64).getWidth() == baseKey.getWidth());
    CHECK (piano.keyBounds (64).getHeight() == baseKey.getHeight());
    piano.setSelectedNote (64);
    CHECK (piano.announcement().startsWith ("E3, minus 50 cents"));
    piano.setSelectedNote (61);
    CHECK (piano.announcement().startsWith ("C#3, note 61"));
    surface.setSelectedNote (64);
    CHECK (surface.announcement().contains ("E3, minus 50 cents, note 64"));

    // Returns the power of each frequency over the next 8192 samples of the left channel.
    const auto listen = [&] (std::initializer_list<double> frequencies)
    {
        std::vector<float> samples;
        while (samples.size() < 8192)
        {
            output.clear();
            processor.processBlock (output, midi);
            samples.insert (samples.end(), output.getReadPointer (0), output.getReadPointer (0) + output.getNumSamples());
        }
        std::vector<double> powers;
        for (const auto frequency : frequencies)
        {
            const auto coefficient = 2.0 * std::cos (2.0 * juce::MathConstants<double>::pi * frequency / 48000.0);
            double previous = 0.0;
            double older = 0.0;
            for (std::size_t index = 0; index < samples.size(); ++index)
            {
                const auto window = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * index / 8191.0);
                const auto next = window * samples[index] + coefficient * previous - older;
                older = previous;
                previous = next;
            }
            powers.push_back (previous * previous + older * older - coefficient * previous * older);
        }
        return powers;
    };
    const auto touch = [] (int pointer, solstice::ui::PianoGesturePhase phase)
    {
        solstice::ui::PianoGestureAction action;
        action.phase = phase;
        action.pointer = pointer;
        action.note = 64;
        action.strike = 100;
        return action;
    };
    using Phase = solstice::ui::PianoGesturePhase;
    constexpr auto lowered = 320.244;
    constexpr auto natural = 329.628;

    REQUIRE (engine.pianoGesture (touch (1, Phase::Start)).ok());
    auto power = listen ({lowered, natural});
    CHECK (power[0] > power[1] * 20.0);

    // D Rast leaves E at its usual pitch. The held E keeps its strike pitch, and a new E strike uses D Rast.
    showTuning (solstice::ui::TuningModeChoice::Maqam, 0, 1);
    REQUIRE (settings->maqamTonicSelector().keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (processor.tuning().tonic == 2);
    controller.refresh();
    CHECK (piano.model().keyCents[4] == 0);
    CHECK (piano.model().keyCents[6] == -50);
    power = listen ({lowered, natural});
    CHECK (power[0] > power[1] * 20.0);
    REQUIRE (engine.pianoGesture (touch (2, Phase::Start)).ok());
    power = listen ({lowered, natural});
    CHECK (power[0] > power[1] * 0.05);
    CHECK (power[1] > power[0] * 0.05);
    REQUIRE (engine.pianoGesture (touch (1, Phase::End)).ok());
    REQUIRE (engine.pianoGesture (touch (2, Phase::End)).ok());

    const auto bSuznak = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::Suznak, 11);
    REQUIRE (processor.setStoredTuning (bSuznak));
    controller.refresh();
    CHECK (piano.model().keyCents[3] == -50);
    CHECK (surface.model().keyboard.keyCents[3] == -50);
    piano.setSelectedNote (63);
    CHECK (piano.announcement().startsWith ("D#3, minus 50 cents"));
    surface.setSelectedNote (63);
    CHECK (surface.announcement().contains (
        "D#3, minus 50 cents, note 63"));

    // Reset to Defaults restores Standard and the keys. The preset bytes never change.
    settings->resetButton().onClick();
    tuning = processor.tuning();
    CHECK (tuning.mode == solstice::synth::TuningMode::Standard);
    CHECK (tuning.profile == solstice::synth::MaqamProfile::RastUpperRast);
    CHECK (tuning.tonic == 0);
    controller.refresh();
    CHECK_FALSE (solstice::ui::PianoKeyboard::hasKeyCents (piano.model().keyCents));
    CHECK (piano.preferredHeight() == baseHeight);
    CHECK (processor.requestedPresetBytes() == requested);
    CHECK (shell.presetNameText() == presetName);
    window.reset();
    processor.releaseResources();
}

TEST_CASE ("A raised release keeps its offset when an ordinary note reuses its channel before the next block")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    Processor processor;
    processor.prepareToPlay (48000.0, 256);
    // One member channel, so the second touch must reuse the channel of the first.
    processor.setMpeLayout ({solstice::plugin::PluginMpeMode::Lower, 1});
    processor.setQuarterTones (true);
    auto window = openWindow (processor);
    auto* parts = processor.editorController().parts();
    REQUIRE (parts != nullptr);
    auto& engine = parts->engine;
    REQUIRE (engine.pianoReady());
    juce::AudioBuffer<float> output (2, 256);
    juce::MidiBuffer midi;
    const auto touch = [] (int pointer, solstice::ui::PianoGesturePhase phase, bool raised)
    {
        solstice::ui::PianoGestureAction action;
        action.phase = phase;
        action.pointer = pointer;
        action.note = 69;
        action.strike = 100;
        action.quarterTone = raised;
        return action;
    };
    using Phase = solstice::ui::PianoGesturePhase;

    REQUIRE (engine.pianoGesture (touch (1, Phase::Start, true)).ok());
    processor.processBlock (output, midi);
    auto feedback = engine.feedback();
    REQUIRE (feedback.noteCount == 1);
    CHECK (feedback.notes[0].quarterTone);

    // The release and the new strike reach the audio thread in the same block.
    REQUIRE (engine.pianoGesture (touch (1, Phase::End, true)).ok());
    REQUIRE (engine.pianoGesture (touch (2, Phase::Start, false)).ok());
    processor.processBlock (output, midi);
    feedback = engine.feedback();
    REQUIRE (feedback.noteCount == 2);
    const auto* held = feedback.notes[0].active ? &feedback.notes[0] : &feedback.notes[1];
    const auto* lifted = feedback.notes[0].active ? &feedback.notes[1] : &feedback.notes[0];
    REQUIRE (held->active);
    REQUIRE_FALSE (lifted->active);
    CHECK (held->channel == lifted->channel);
    CHECK_FALSE (held->quarterTone);
    CHECK (lifted->quarterTone);
    REQUIRE (engine.pianoGesture (touch (2, Phase::End, false)).ok());
    window.reset();
    processor.releaseResources();
}
