#include "EditorController.h"
#include "EditorView.h"
#include "EffectChainFile.h"
#include "EffectPreset.h"
#include "LiveCurveMarkers.h"
#include "PerformanceSettings.h"
#include "Preset.h"
#include "PresetFolder.h"
#include "StandaloneClock.h"
#include "Win.h"
#include "components/IconButton.h"
#include "components/ComboBox.h"
#include "components/Knob.h"
#include "components/TextField.h"
#include "components/VerticalSlider.h"
#include "panels/ControlFactory.h"
#include "panels/MidiSettingsPanel.h"
#include "panels/NewPresetPanel.h"
#include "registrations/EditorRegistration.h"

#include <doctest/doctest.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
namespace editor = solstice::editor;
namespace ui = solstice::ui;

class RecordingEngine final : public editor::EditorEngine
{
public:
    editor::EngineStatus status() const override { return {}; }
    void setStatusCallback(
        std::function<void(const editor::EngineStatus&)>) override {}
    editor::CommitResult applyPreset(
        editor::DocumentCommit commit,
        std::vector<std::string> changedFields,
        bool keepLiveValues) override
    {
        commits.push_back(std::move(commit));
        fields.push_back(std::move(changedFields));
        preserve.push_back(keepLiveValues);
        return {};
    }
    void retry() override {}
    ui::LiveMacros liveMacros() const override { return {}; }
    editor::CommitResult setPerformance(
        editor::PerformanceControl, double,
        editor::GestureEdge) override { return {}; }
    editor::CommitResult setPerformanceConfig(const solstice::synth::PerformanceConfig& config) override
    {
        if (!solstice::synth::validPerformanceConfig(config))
            return { false, "The performance setting is not valid." };
        performance = config;
        ++performanceWrites;
        return {};
    }
    solstice::synth::PerformanceConfig performanceConfig() const override { return performance; }
    solstice::synth::PerformanceActivity performanceActivity() const override { return activity; }
    bool standaloneClockAvailable() const override { return clockAvailable; }
    editor::CommitResult setStandaloneTempo(double value) override
    {
        tempos.push_back(value);
        return {};
    }
    editor::CommitResult pianoGesture(
        const ui::PianoGestureAction& action) override
    {
        gestures.push_back(action);
        return {};
    }
    bool pianoReady() const override { return ready; }
    void resetNotes() override {}
    editor::EngineFeedback feedback() const override
    {
        // A playing engine publishes a new destination snapshot for each audio block.
        if (destinationAdvances)
            ++feedbackValue.destination.snapshot.sequence;
        return feedbackValue;
    }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    editor::MpeLayout mpe() const override { return {}; }
    editor::CommitResult setMpe(
        const editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override { return 7; }
    std::optional<std::uint64_t> documentRevision() const noexcept override { return liveRevision; }
    solstice::synth::TuningSettings tuning() const override { return tuningValue; }
    editor::CommitResult setTuning(const solstice::synth::TuningSettings& value) override
    {
        tuningValue = value;
        return {};
    }
    bool nativeAudio() const override { return native; }
    editor::EngineChoice engineChoice() const override
    {
        return native ? editor::EngineChoice::Solstice : editor::EngineChoice::Vst3;
    }

    std::vector<editor::DocumentCommit> commits;
    std::vector<std::vector<std::string>> fields;
    std::vector<bool> preserve;
    std::vector<ui::PianoGestureAction> gestures;
    mutable editor::EngineFeedback feedbackValue;
    bool destinationAdvances { false };
    solstice::synth::PerformanceConfig performance;
    solstice::synth::PerformanceActivity activity;
    int performanceWrites { 0 };
    bool ready { false };
    solstice::synth::TuningSettings tuningValue;
    bool native { false };
    bool clockAvailable { false };
    std::vector<double> tempos;
    std::optional<std::uint64_t> liveRevision { 0 };
};

juce::Button* clockButton(juce::Component& root)
{
    if (root.getComponentID() == "global.tempo.next")
        return dynamic_cast<juce::Button*>(&root);
    for (auto* child : root.getChildren())
        if (auto* button = clockButton(*child))
            return button;
    return nullptr;
}

juce::Component* component(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = component(*child, id))
            return found;
    return nullptr;
}

// Runs the Windows message loop for 100 ms, so the 30 Hz feedback timer ticks.
void pumpMessages()
{
    const auto end = juce::Time::getMillisecondCounter() + 100;
    do
    {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(1);
    } while (juce::Time::getMillisecondCounter() < end);
}

void pumpMessagesUntil(const std::function<bool()>& done)
{
    const auto deadline = juce::Time::getMillisecondCounter() + 5000;
    do
    {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(1);
    } while (!done() && juce::Time::getMillisecondCounter() < deadline);
    REQUIRE(done());
}

void pumpDestinationMessages(
    RecordingEngine& engine, const std::function<bool()>& done)
{
    const auto sequence = engine.feedbackValue.destination.snapshot.sequence;
    pumpMessagesUntil([&] {
        return engine.feedbackValue.destination.snapshot.sequence > sequence && done();
    });
}
} // namespace

TEST_CASE("standalone clock clamps, steps and recursively averages timed taps")
{
    editor::StandaloneClock clock;
    CHECK(clock.tempo() == 120.0);
    clock.setTempo(10.0);
    CHECK(clock.tempo() == 30.0);
    clock.step(-1);
    CHECK(clock.tempo() == 30.0);
    clock.setTempo(300.0);
    CHECK(clock.tempo() == 240.0);
    clock.step(1);
    CHECK(clock.tempo() == 240.0);
    clock.step(-1);
    CHECK(clock.tempo() == 239.0);
    clock.setTempo(std::numeric_limits<double>::quiet_NaN());
    CHECK(clock.tempo() == 239.0);

    clock.setTempo(120.0);
    clock.tap(100.0);
    CHECK(clock.tempo() == 120.0);
    clock.tap(100.0);
    CHECK(clock.tempo() == 120.0);
    editor::StandaloneClock sequence;
    sequence.tap(100.0);
    CHECK(sequence.tempo() == 120.0);
    sequence.tap(600.0);
    CHECK(sequence.tempo() == 120.0);
    sequence.tap(1350.0);
    CHECK(sequence.displayedTempo() == 106);
    CHECK(sequence.tempo() == doctest::Approx(106.6666667F));
    sequence.tap(1750.0);
    CHECK(sequence.displayedTempo() == 117);
    sequence.tap(2750.0);
    CHECK(sequence.displayedTempo() == 103);
    CHECK(sequence.tempo() == doctest::Approx(103.125F));
    sequence.tap(3250.0);
    CHECK(sequence.displayedTempo() == 107);
    CHECK(sequence.tempo() == doctest::Approx(107.34375F));

    sequence.setTempo(90.5);
    sequence.tap(8250.0);
    CHECK(sequence.tempo() == 90.5);
    sequence.tap(13250.0);
    CHECK(sequence.tempo() == 90.5);
    sequence.tap(13750.0);
    CHECK(sequence.tempo() == 120.0);
    sequence.tap(13750.0);
    CHECK(sequence.tempo() == 120.0);

    editor::StandaloneClock boundary;
    boundary.tap(0.0);
    boundary.tap(4999.0);
    CHECK(boundary.tempo() == 30.0);
    boundary.tap(9999.0);
    CHECK(boundary.tempo() == 30.0);
    boundary.tap(10499.0);
    CHECK(boundary.tempo() == 120.0);
}

TEST_CASE("the standalone clock emits no preset edit and is unavailable in the plug-in")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.clockAvailable = true;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    const auto bytes = *controller.session().document()->bytes();
    const auto revision = controller.session().revision();
    CHECK(view.global().model().clockAvailable);
    CHECK(view.global().model().tempoBpm == 120.0);
    auto* button = clockButton(view.global());
    REQUIRE(button != nullptr);
    button->onClick();
    CHECK(view.global().model().tempoBpm == 121.0);
    REQUIRE(engine.tempos.size() == 1);
    CHECK(engine.tempos.back() == 121.0);
    auto& tempo = view.perform().tempo();
    CHECK(tempo.model().value == 121.0);
    CHECK(tempo.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(view.global().model().tempoBpm == 122.0);
    REQUIRE(engine.tempos.size() == 2);
    CHECK(engine.tempos.back() == 122.0);
    CHECK(engine.performanceWrites == 0);
    CHECK(engine.commits.empty());
    CHECK(controller.session().revision() == revision);
    CHECK(*controller.session().document()->bytes() == bytes);
    engine.clockAvailable = false;
    controller.refresh();
    CHECK_FALSE(view.global().model().clockAvailable);
    CHECK(tempo.model().readOnly);
    button->onClick();
    CHECK(engine.tempos.size() == 2);
    controller.detach();

    editor::EditorPlatform platform;
    platform.profile = ui::ShellProfile::Plugin;
    engine.clockAvailable = true;
    editor::EditorController plugin(engine, platform);
    plugin.attach(view);
    CHECK_FALSE(view.global().model().clockAvailable);
    CHECK(tempo.model().readOnly);
    CHECK(tempo.model().valueText == "DAW");
    tempo.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    CHECK(engine.tempos.size() == 2);
    plugin.detach();
}

TEST_CASE("controller owns shared session history state and wiring")
{
    RecordingEngine engine;
    editor::EditorController controller(engine, {});

    CHECK(controller.history().revision()
          == controller.session().revision());
    REQUIRE(controller.session().document());
    CHECK_FALSE(controller.state().values.empty());
}

TEST_CASE("both editor profiles create Dreamy after the player accepts the replacement")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : { editor::ShellProfile::Desktop, editor::ShellProfile::Plugin })
    {
        RecordingEngine engine;
        engine.performance.arpeggiator = true;
        engine.performance.swing = 12;
        const auto before = engine.performance;
        editor::EditorPlatform platform;
        platform.profile = profile;
        platform.paths.factoryPresets = std::filesystem::current_path() / "missing-dreamy-library";
        editor::EditorView view;
        editor::EditorController controller(engine, platform);
        controller.attach(view);
        auto& session = controller.session();
        REQUIRE(session.applyEdit(session.revision(), solstice::preset::planRootTags(*session.document(), "Pad")).ok);
        const auto original = session.document();
        const auto create = [&]
        {
            view.shell().newButton().onClick();
            auto* chooser = dynamic_cast<ui::NewPresetPanel*>(view.shell().modal());
            REQUIRE(chooser != nullptr);
            REQUIRE(chooser->model().templates.size() == 2);
            CHECK(chooser->model().templates[1].name == "Dreamy");
            CHECK(chooser->model().templates[1].type == "MPE");
            chooser->row(1).select();
            chooser->createButton().onClick();
            REQUIRE(view.shell().modal() == &view.unsaved());
        };
        create();
        view.unsaved().choose(ui::UnsavedChoice::Cancel);
        CHECK(session.document() == original);
        CHECK(solstice::synth::samePerformanceConfig(engine.performance, before));

        create();
        view.unsaved().choose(ui::UnsavedChoice::Discard);
        CHECK(session.unsaved());
        CHECK_FALSE(session.path());
        CHECK(view.shell().document().name == "Dreamy");
        CHECK_FALSE(view.shell().undoButton().isEnabled());
        const auto dreamy = session.document();
        REQUIRE(dreamy->samplerInstruments().size() >= 2);
        CHECK(dreamy->samplerInstruments()[0].uuid.value == "20179ba3-e2b8-4fad-805d-878f061dfd82");
        CHECK(dreamy->samplerInstruments()[1].uuid.value == "0e2402ac-56d7-419c-833b-e042208c5858");
        auto expected = before;
        expected.chords = solstice::synth::dreamySmartChords();
        expected.arpeggiator = false;
        CHECK(solstice::synth::samePerformanceConfig(engine.performance, expected));

        create();
        view.unsaved().choose(ui::UnsavedChoice::Discard);
        CHECK(session.document()->uuid().value != dreamy->uuid().value);
        controller.detach();
    }
}

TEST_CASE("both editor profiles replace source shapes at rest and restore them after a note")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : { editor::ShellProfile::Desktop, editor::ShellProfile::Plugin })
    {
        RecordingEngine engine;
        engine.native = true;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::EditorView view;
        editor::EditorController controller(engine, platform);
        controller.attach(view);
        auto& page = view.synth();
        const auto trace = [&]() -> const auto& { return page.source(0).waveform().model().trace; };
        const auto select = [&](const std::string& id) {
            const auto result = controller.wiring().wavetableChoice(1, id, id, controller.session().documentGeneration());
            INFO(result.error);
            REQUIRE(result.ok());
            controller.refresh();
        };
        select("sine");
        pumpMessagesUntil([&] { return !trace().empty(); });
        const auto sine = trace();
        CHECK(sine == page.expanded(0).wavetableDisplay().model().trace);
        select("triangle");
        CHECK(trace().empty());
        pumpMessagesUntil([&] { return !trace().empty(); });
        CHECK(trace() != sine);
        const auto triangle = trace();

        editor::SourceTraces live;
        live[0] = { { 0.0, 0.3 }, { 1.0, 0.7 } };
        page.setLiveSources(live);
        CHECK(trace() == live[0]);
        page.setLiveSources({});
        CHECK(trace() == triangle);
        select("sine");
        select("0123456789abcdef0123456789abcdef");
        CHECK(trace().empty());
        pumpMessages();
        CHECK(trace().empty());
        CHECK(page.expanded(0).wavetableDisplay().model().trace.empty());
    }
}

TEST_CASE("the top-bar waveform analyzer toggle restores the selected source")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);

    auto& shell = view.shell();
    auto& synth = view.synth();
    REQUIRE(synth.selectedSource() == 0);
    CHECK_FALSE(shell.analyzerButton().model().selected);
    const auto help = shell.analyzerButton().helpModel();
    REQUIRE(help.has_value());
    CHECK(help->summary.contains("center panel of SYNTH"));
    CHECK(help->detail.contains("last selected source"));
    shell.analyzerButton().press();
    CHECK(synth.analyzer().isVisible());
    CHECK(shell.analyzerButton().model().selected);
    shell.analyzerButton().press();
    CHECK(synth.selectedSource() == 0);
    CHECK_FALSE(shell.analyzerButton().model().selected);

    synth.source(1).badge().onClick();
    REQUIRE(synth.selectedSource() == 1);
    shell.analyzerButton().press();
    CHECK(synth.analyzer().isVisible());
    shell.analyzerButton().press();
    CHECK(synth.selectedSource() == 1);
    CHECK(synth.expanded(1).isVisible());
    CHECK_FALSE(shell.analyzerButton().model().selected);
    controller.detach();
}

TEST_CASE("the editor feedback timer publishes every MPE gesture to the piano model")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    auto& note = engine.feedbackValue.notes[0];
    note.sourceId[0] = 'm';
    note.sourceId[1] = 'i';
    note.sourceId[2] = 'd';
    note.sourceId[3] = 'i';
    note.voiceId = 2;
    note.channel = 2;
    note.note = 60;
    note.strikeVelocity = 100;
    note.pressure = 90;
    note.pitchBend = 12288;
    note.slide = 110;
    note.active = true;
    engine.feedbackValue.noteCount = 1;

    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);
    const auto pump = []
    {
        const auto end = juce::Time::getMillisecondCounter() + 100;
        do
        {
            MSG message;
            while (PeekMessageW(
                       &message, nullptr, 0, 0, PM_REMOVE) != 0)
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            juce::Thread::sleep(1);
        } while (juce::Time::getMillisecondCounter() < end);
    };
    pump();

    const auto feedback = view.workspace().piano().feedback();
    REQUIRE(feedback.size() == 1);
    CHECK(feedback[0].note == 60);
    CHECK(feedback[0].strike == 100);
    CHECK(feedback[0].press == 90);
    CHECK(feedback[0].glide
          == doctest::Approx(24.0).epsilon(0.001));
    CHECK(feedback[0].slide == 110);
    CHECK_FALSE(feedback[0].released);

    note.active = false;
    note.liftVelocity = 55;
    pump();

    const auto released = view.workspace().piano().feedback();
    REQUIRE(released.size() == 1);
    CHECK(released[0].released);
    CHECK(released[0].lift == 55);
    controller.detach();
}

TEST_CASE("The SEABOARD tab shows the page alone, mirrors MIDI notes, and ends its local note on a page change")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    auto& note = engine.feedbackValue.notes[0];
    note.sourceId[0] = 'm';
    note.voiceId = 3;
    note.channel = 3;
    note.note = 64;
    note.strikeVelocity = 90;
    note.pressure = 40;
    note.pitchBend = 8192;
    note.slide = 70;
    note.active = true;
    engine.feedbackValue.noteCount = 1;

    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Seaboard);
    CHECK(view.shell().selectedTab() == ui::EditorTab::Seaboard);
    CHECK(view.shell().page() == &view.seaboard());
    CHECK(view.shell().workspace() == nullptr);
    CHECK(view.seaboard().model().pianoEnabled);
    pumpMessages();

    // A note from an MPE instrument shows on the page with the same values as on the piano.
    const auto feedback = view.seaboard().surface().feedback();
    REQUIRE(feedback.size() == 1);
    CHECK(feedback[0].note == 64);
    CHECK(feedback[0].press == 40);
    CHECK(feedback[0].slide == 70);

    // Space on the surface plays the selected note through the same engine call as the piano.
    auto& surface = view.seaboard().surface();
    CHECK(surface.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(engine.gestures.size() == 1);
    CHECK(engine.gestures[0].phase == ui::PianoGesturePhase::Start);
    CHECK(engine.gestures[0].id == "seaboard.surface");

    // SYNTH replaces the page, so the held note ends once. The page has no workspace to show.
    controller.showPage(ui::EditorTab::Synth);
    CHECK(view.shell().workspace() == &view.workspace());
    REQUIRE(engine.gestures.size() == 2);
    CHECK(engine.gestures[1].phase == ui::PianoGesturePhase::End);
    CHECK(surface.gestureCount() == 0);
    controller.detach();
}

TEST_CASE("shared wiring commits changed schema fields once per edit")
{
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    auto& wiring = controller.wiring();

    REQUIRE(wiring.effectType(
        1,
        solstice::preset::EffectType::Bitcrusher,
        wiring.documentGeneration()).changed);
    engine.commits.clear();
    engine.fields.clear();
    engine.preserve.clear();

    REQUIRE(wiring.control({
        "Source 1 Level",
        ui::ControlGesture::Commit,
        0.5
    }).changed);
    REQUIRE(wiring.effectMove(
        1, 3, wiring.documentGeneration()).changed);

    REQUIRE(engine.fields.size() == 2);
    CHECK(engine.fields[0] ==
          std::vector<std::string> {
              "PARAM.Source 1 Level.value" });
    CHECK_FALSE(engine.fields[1].empty());
    CHECK(engine.preserve == std::vector<bool> { true, true });
    CHECK(engine.commits[0].document != engine.commits[1].document);
}

namespace
{
std::filesystem::path tempRoot()
{
    const auto root = solstice::win::resolveFinalPath(
        std::filesystem::temp_directory_path());
    REQUIRE(root.status.ok);
    return root.path;
}

std::filesystem::path writePreset(const char* name, const std::string& bytes)
{
    const auto path = tempRoot()
        / ("solstice-controller-" + std::to_string(juce::Time::currentTimeMillis()) + "-" + name);
    std::ofstream stream(path, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
    return path;
}
} // namespace

TEST_CASE("Keytracking mode edit saves and reopens curve 2 in both editors")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : {editor::ShellProfile::Desktop, editor::ShellProfile::Plugin})
    {
        RecordingEngine engine;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::EditorController controller(engine, std::move(platform));
        editor::EditorView view;
        controller.attach(view);
        auto& session = controller.session();
        auto& wiring = controller.wiring();
        REQUIRE(wiring.addConnection("Keytracking 2:0", "Source 1:0", wiring.documentGeneration(), 0.5).changed);
        auto bytes = *session.document()->bytes();
        bytes.insert(bytes.find("</EQUATOR_PRESET>"), "  <Future flag=\"keep &amp; exact\"/>\r\n");
        const auto offset = bytes.find("<KEYTRACKING2 mode=\"2\"");
        REQUIRE(offset != std::string::npos);
        const auto token = offset + std::string("<KEYTRACKING2 mode=\"").size();
        bytes.replace(token, 1, "2.0");
        const auto file = writePreset("curve-mode.equatorpreset", bytes);
        REQUIRE(session.open(file).ok);
        controller.documentReplaced();
        auto* square = dynamic_cast<juce::Button*>(component(view.workspace(), "workspace.keytracking.curve.2"));
        auto* box = dynamic_cast<ui::ComboBox*>(component(view.workspace(), "workspace.keytracking.mode"));
        REQUIRE(square != nullptr);
        REQUIRE(box != nullptr);
        square->onClick();
        REQUIRE(box->shownText() == "Limit MAX");
        const auto generation = wiring.documentGeneration();
        CHECK_FALSE(wiring.synth(ui::SetKeytrackingMode { 2, ui::KeytrackingMode::LimitMax, generation }).changed);
        CHECK(*session.document()->bytes() == bytes);
        engine.commits.clear();
        REQUIRE(box->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        bytes.replace(token, 3, "3");
        REQUIRE(engine.commits.size() == 1);
        CHECK(*engine.commits.back().document->bytes() == bytes);
        REQUIRE(session.save().ok);
        REQUIRE(session.open(file).ok);
        controller.documentReplaced();
        std::filesystem::remove(file);
        square->onClick();
        CHECK(box->shownText() == "Limit MIN");
        CHECK_FALSE(wiring.synth(ui::SetKeytrackingMode { 2, ui::KeytrackingMode::Add, generation }).ok());
        CHECK(*session.document()->bytes() == bytes);

        bytes.replace(token, 1, "7");
        REQUIRE(session.newFromTemplate(solstice::preset::parse(bytes).document).ok);
        controller.documentReplaced();
        square->onClick();
        CHECK(box->shownText() == "Mode 7");
        CHECK(box->model().readOnly);
        CHECK_FALSE(wiring.synth(ui::SetKeytrackingMode { 2, ui::KeytrackingMode::Add, wiring.documentGeneration() }).ok());
        CHECK(*session.document()->bytes() == bytes);
        controller.detach();
    }
}

TEST_CASE("Effect chain file: desktop and plug-in round trip, cancel, invalid and stale chooser")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : {editor::ShellProfile::Desktop, editor::ShellProfile::Plugin})
    {
        RecordingEngine engine;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::FileRequest request {};
        std::function<void(std::optional<std::filesystem::path>)> pending;
        platform.chooseFile = [&](editor::FileRequest value,
            std::function<void(std::optional<std::filesystem::path>)> done) {
            request = value;
            pending = std::move(done);
        };
        editor::EditorController controller(engine, std::move(platform));
        editor::EditorView view;
        controller.attach(view);
        auto* load = dynamic_cast<ui::ComboBox*>(component(view.effects(), "effects.chain.load"));
        auto* save = dynamic_cast<ui::IconButton*>(component(view.effects(), "effects.chain.save"));
        REQUIRE(load != nullptr);
        REQUIRE(save != nullptr);
        CHECK(load->model().enabled);
        CHECK(save->model().enabled);
        auto& wiring = controller.wiring();
        REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Compressor, wiring.documentGeneration()).changed);
        REQUIRE(wiring.effectType(12, solstice::preset::EffectType::Eq, wiring.documentGeneration()).changed);
        REQUIRE(wiring.control({ "Effect 12 Enabled", ui::ControlGesture::Commit, 0.0 }).changed);
        const auto original = *controller.session().document()->bytes();
        const auto path = tempRoot() / ("solstice-chain-" + std::to_string(juce::Time::currentTimeMillis())
            + (profile == editor::ShellProfile::Desktop ? "-desktop.equatoreffectchain" : "-plugin.equatoreffectchain"));
        save->press();
        CHECK(request == editor::FileRequest::SaveEffectChain);
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(path);
        std::string bytes;
        {
            std::ifstream input(path, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        }
        const auto exported = solstice::preset::parseEffectChainFile(bytes);
        REQUIRE(exported.valid());
        CHECK(exported.slots[0].category.value == "Compressor");
        CHECK(exported.slots[11].enabled.value == "0");

        REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Empty, wiring.documentGeneration()).changed);
        REQUIRE(wiring.effectType(12, solstice::preset::EffectType::Empty, wiring.documentGeneration()).changed);
        const auto empty = *controller.session().document()->bytes();
        load->showMenu();
        CHECK(request == editor::FileRequest::OpenEffectChain);
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(std::nullopt);
        CHECK(*controller.session().document()->bytes() == empty);
        load->showMenu();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(path);
        const auto& document = *controller.session().document();
        const auto type = std::find_if(document.parameters().begin(), document.parameters().end(),
            [](const auto& field) { return field.id == "Effect 1 Type"; });
        REQUIRE(type != document.parameters().end());
        CHECK(type->value.value == "11.0");
        const auto restored = solstice::preset::emitEffectChain(document, exported.uuid.value);
        REQUIRE(restored.has_value());
        CHECK(*restored == bytes);

        const auto beforeInvalid = *controller.session().document()->bytes();
        const auto invalid = writePreset("invalid.equatoreffectchain", "<WRONG/>");
        load->showMenu();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(invalid);
        CHECK(*controller.session().document()->bytes() == beforeInvalid);
        const auto mismatchText = solstice::preset::emitEffectChain(document, exported.uuid.value);
        REQUIRE(mismatchText.has_value());
        auto mismatchBytes = *mismatchText;
        const auto routing = mismatchBytes.find("routingKind=\"0\"");
        REQUIRE(routing != std::string::npos);
        mismatchBytes.replace(routing, std::string("routingKind=\"0\"").size(), "routingKind=\"2\"");
        const auto mismatch = writePreset("routing.equatoreffectchain", mismatchBytes);
        load->showMenu();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(mismatch);
        CHECK(*controller.session().document()->bytes() == beforeInvalid);
        const auto beforeStale = *controller.session().document()->bytes();
        load->showMenu();
        REQUIRE(static_cast<bool>(pending));
        REQUIRE(wiring.effectType(2, solstice::preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
        const auto afterEdit = *controller.session().document()->bytes();
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() == afterEdit);
        CHECK(afterEdit != beforeStale);
        save->press();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(path);
        {
            std::ifstream unchanged(path, std::ios::binary);
            CHECK(std::string(std::istreambuf_iterator<char>(unchanged), std::istreambuf_iterator<char>()) == bytes);
        }
        const auto cancelPath = path.parent_path() / (path.stem().string() + "-cancel.equatoreffectchain");
        save->press();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(std::nullopt);
        CHECK_FALSE(std::filesystem::exists(cancelPath));
        CHECK(std::filesystem::exists(path));
        save->press();
        REQUIRE(static_cast<bool>(pending));
        REQUIRE(wiring.effectType(3, solstice::preset::EffectType::Chorus, wiring.documentGeneration()).changed);
        std::exchange(pending, {})(cancelPath);
        CHECK_FALSE(std::filesystem::exists(cancelPath));
        const auto invalidSave = path.parent_path() / (path.stem().string() + "-invalid.equatoreffectchain");
        const auto invalidPlan = controller.session().planParamValue(
            controller.session().revision(), "Effect 1 Compressor Attack", "1.25");
        REQUIRE(controller.session().applyEdit(controller.session().revision(), invalidPlan).ok);
        const auto invalidBytes = *controller.session().document()->bytes();
        save->press();
        REQUIRE(static_cast<bool>(pending));
        std::exchange(pending, {})(invalidSave);
        CHECK_FALSE(std::filesystem::exists(invalidSave));
        CHECK(*controller.session().document()->bytes() == invalidBytes);
        CHECK(original != empty);
        controller.detach();
        std::filesystem::remove(path);
        std::filesystem::remove(invalid);
        std::filesystem::remove(mismatch);
    }
}

TEST_CASE("Poly voice count saves and reopens without other byte changes in both editors")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : {editor::ShellProfile::Desktop, editor::ShellProfile::Plugin})
    {
        RecordingEngine engine;
        engine.native = true;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::EditorView view;
        editor::EditorController controller(engine, std::move(platform));
        controller.attach(view);
        auto& session = controller.session();
        auto* count = dynamic_cast<ui::ComboBox*>(component(view.global(), "Voice Count"));
        REQUIRE(count != nullptr);
        auto expected = *session.document()->bytes();
        expected.insert(expected.find("</EQUATOR_PRESET>"), "  <Future flag=\"keep &amp; exact\"/>\r\n");
        const auto path = std::filesystem::current_path()
            / ("solstice-voices-" + juce::Uuid().toString().toStdString() + ".equatorpreset");
        REQUIRE(session.newFromTemplate(solstice::preset::parse(expected).document).ok);
        REQUIRE(session.save(path).ok);
        controller.documentReplaced();
        const std::string prefix = "<PARAM id=\"Voice Count\" value=\"";
        REQUIRE(expected.find(prefix) != std::string::npos);
        const auto offset = expected.find(prefix) + prefix.size();
        for (const int choice : {2, 8, 16})
        {
            CAPTURE(choice);
            const auto steps = choice - static_cast<int>(count->model().value);
            for (int i = 0; i < std::abs(steps); ++i)
                REQUIRE(count->keyPressed(juce::KeyPress(steps < 0 ? juce::KeyPress::upKey : juce::KeyPress::downKey)));
            expected.replace(offset, expected.find('"', offset) - offset, std::to_string(choice) + ".0");
            REQUIRE((*session.document()->bytes() == expected));
            REQUIRE(session.save().ok);
            REQUIRE(session.open(path).ok);
            controller.documentReplaced();
            CHECK((*session.document()->bytes() == expected));
            CHECK(count->model().valueText == juce::String(choice) + " Voices");
        }
        std::filesystem::remove(path);
    }
}

TEST_CASE("Effects Configuration: both editors save and reopen each choice and respect the preset lock")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : {editor::ShellProfile::Desktop, editor::ShellProfile::Plugin})
    {
        RecordingEngine engine;
        engine.native = true;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::EditorView view;
        editor::EditorController controller(engine, std::move(platform));
        controller.attach(view);
        auto& session = controller.session();
        auto* selector = dynamic_cast<ui::ComboBox*>(component(view.effects(), "effects.configuration"));
        REQUIRE(selector != nullptr);
        auto expected = *session.document()->bytes();
        const auto end = expected.find("</EQUATOR_PRESET>");
        REQUIRE(end != std::string::npos);
        expected.insert(end, "  <Future flag=\"keep &amp; exact\"/>\r\n");
        const auto path = std::filesystem::current_path()
            / ("solstice-routing-" + std::to_string(juce::Time::currentTimeMillis()) + ".equatorpreset");
        REQUIRE(session.newFromTemplate(solstice::preset::parse(expected).document).ok);
        REQUIRE(session.save(path).ok);
        controller.documentReplaced();
        const std::string prefix = "<PARAM id=\"Effect Routing Type\" value=\"";
        const auto field = expected.find(prefix);
        REQUIRE(field != std::string::npos);
        REQUIRE(selector->model().enabled);
        const char* labels[] = {"Mixed", "Parallel", "Mixed with Feedback", "Parallel with Feedback"};
        for (const int choice : {1, 0, 1, 2, 3})
        {
            CAPTURE(choice);
            selector->keyPressed(juce::KeyPress(choice == 0 ? juce::KeyPress::upKey : juce::KeyPress::downKey));
            expected[field + prefix.size()] = static_cast<char>('0' + choice);
            REQUIRE((*session.document()->bytes() == expected));
            REQUIRE(session.save().ok);
            REQUIRE(session.open(path).ok);
            controller.documentReplaced();
            CHECK((*session.document()->bytes() == expected));
            CHECK(selector->model().valueText == labels[choice]);
        }
        std::filesystem::remove(path);

        const auto version = expected.find("version=\"2.0.11\"");
        REQUIRE(version != std::string::npos);
        expected.replace(version, std::string("version=\"2.0.11\"").size(), "version=\"9.9.9\"");
        REQUIRE(session.restoreDocument(solstice::preset::parse(expected).document, {}, editor::PresetSource::Draft, {}).ok);
        controller.documentReplaced();
        CHECK_FALSE(session.editable());
        CHECK_FALSE(selector->model().enabled);
        CHECK(selector->model().valueText == labels[3]);
        selector->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
        CHECK_FALSE(controller.wiring().control({"Effect Routing Type", ui::ControlGesture::Commit, 2.0}).ok());
        CHECK((*session.document()->bytes() == expected));
    }
}

TEST_CASE("Single-effect file: both editors save and load one same-type slot with file and chooser locks")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : {editor::ShellProfile::Desktop, editor::ShellProfile::Plugin})
    {
        RecordingEngine engine;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::FileRequest request {};
        std::function<void(std::optional<std::filesystem::path>)> pending;
        platform.chooseFile = [&](editor::FileRequest value,
            std::function<void(std::optional<std::filesystem::path>)> done) {
            request = value;
            pending = std::move(done);
        };
        editor::EditorController controller(engine, std::move(platform));
        editor::EditorView view;
        controller.attach(view);
        auto* load = dynamic_cast<ui::ComboBox*>(component(view.effects(), "effects.inspector.load"));
        auto* save = dynamic_cast<ui::IconButton*>(component(view.effects(), "effects.inspector.save"));
        REQUIRE(load != nullptr);
        REQUIRE(save != nullptr);
        CHECK_FALSE(load->model().enabled);
        CHECK_FALSE(save->model().enabled);
        auto fixtureBytes = *controller.session().document()->bytes();
        const auto end = fixtureBytes.find("</EQUATOR_PRESET>");
        REQUIRE(end != std::string::npos);
        fixtureBytes.insert(end, "  <Future flag=\"keep &amp; exact\"/>\r\n");
        const auto fixture = solstice::preset::parse(fixtureBytes);
        REQUIRE(fixture.valid());
        REQUIRE(controller.session().newFromTemplate(fixture.document).ok);
        controller.documentReplaced();
        auto& wiring = controller.wiring();
        REQUIRE(wiring.effectType(1, solstice::preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
        REQUIRE(wiring.effectType(2, solstice::preset::EffectType::Bitcrusher, wiring.documentGeneration()).changed);
        REQUIRE(wiring.control({ "Effect 1 Bitcrusher Drive", ui::ControlGesture::Commit, 0.75 }).changed);
        REQUIRE(wiring.control({ "Effect 1 Bitcrusher Dry / Wet", ui::ControlGesture::Commit, 0.25 }).changed);
        REQUIRE(wiring.control({ "Effect 2 Enabled", ui::ControlGesture::Commit, 0.0 }).changed);
        controller.refresh();
        CHECK(load->model().enabled);
        CHECK(save->model().enabled);
        std::vector<std::string> messages;
        controller.parts()->showMessage = [&](const std::string& message) { messages.push_back(message); };
        const auto base = std::filesystem::current_path() / ("solstice-single-effect-" + std::to_string(juce::Time::currentTimeMillis())
            + (profile == editor::ShellProfile::Desktop ? "-desktop" : "-plugin"));
        const auto path = base.parent_path() / (base.filename().string() + ".equatoreffect");
        const auto initial = *controller.session().document()->bytes();
        save->press();
        REQUIRE(pending);
        CHECK(request == editor::FileRequest::SaveEffectPreset);
        std::exchange(pending, {})(base);
        REQUIRE(std::filesystem::exists(path));
        CHECK(*controller.session().document()->bytes() == initial);
        const auto read = [](const std::filesystem::path& file) {
            std::ifstream input(file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        };
        const auto exported = read(path);
        const auto parsed = solstice::preset::parseEffectPreset(exported);
        REQUIRE(parsed.valid());
        CHECK(parsed.effect->category == "Bitcrusher");
        CHECK(parsed.effect->parameters.size() == 6);
        CHECK(exported.find("enabled") == std::string::npos);

        view.effects().card(1).onClick();
        controller.refresh();
        const auto beforeLoad = *controller.session().document()->bytes();
        load->showMenu();
        REQUIRE(pending);
        CHECK(request == editor::FileRequest::LoadEffectPreset);
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() != beforeLoad);
        CHECK(controller.session().document()->bytes()->find("id=\"Effect 2 Bitcrusher Drive\" value=\"0.75\"") != std::string::npos);
        CHECK(controller.session().document()->bytes()->find("id=\"Effect 2 Bitcrusher Dry / Wet\" value=\"0.25\"") != std::string::npos);
        CHECK(controller.session().document()->bytes()->find("id=\"Effect 2 Enabled\" value=\"0.0\"") != std::string::npos);
        CHECK(controller.session().document()->bytes()->find("id=\"Effect 1 Bitcrusher Drive\" value=\"0.75\"") != std::string::npos);
        const auto loaded = *controller.session().document()->bytes();
        auto expected = beforeLoad;
        const auto replaceSetting = [&](const std::string& field, const std::string& value) {
            const auto prefix = "id=\"Effect 2 Bitcrusher " + field + "\" value=\"";
            const auto start = expected.find(prefix);
            REQUIRE(start != std::string::npos);
            const auto offset = start + prefix.size();
            const auto finish = expected.find('"', offset);
            REQUIRE(finish != std::string::npos);
            expected.replace(offset, finish - offset, value);
        };
        replaceSetting("Drive", "0.75");
        replaceSetting("Dry / Wet", "0.25");
        CHECK(loaded == expected);
        const auto destination = base.parent_path() / (base.filename().string() + ".equatorpreset");
        REQUIRE(controller.session().save(destination).ok);
        CHECK(read(destination) == expected);
        REQUIRE(controller.session().open(destination).ok);
        controller.documentReplaced();
        CHECK(*controller.session().document()->bytes() == expected);
        std::filesystem::remove(destination);
        view.effects().card(1).onClick();
        controller.refresh();
        load->showMenu();
        REQUIRE(pending);
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() == loaded);
        load->showMenu();
        REQUIRE(pending);
        std::exchange(pending, {})(std::nullopt);
        CHECK(*controller.session().document()->bytes() == loaded);

        const auto invalid = base.string() + "-invalid.equatoreffect";
        for (const auto& text : { std::string("<WRONG/>"), std::string("<EQUATOR_EFFECT_PRESET version='2.0.11' "
            "uuid='test' category='Bitcrusher' categoryId='1'><PARAM id='Bitcrusher Drive' value='0.5' "
            "pKind='99' pSubIndex='0'/></EQUATOR_EFFECT_PRESET>") })
        {
            std::ofstream output(invalid, std::ios::binary);
            output << text;
            output.close();
            load->showMenu();
            REQUIRE(pending);
            std::exchange(pending, {})(invalid);
            CHECK(*controller.session().document()->bytes() == loaded);
        }
        CHECK_FALSE(messages.empty());

        const auto overwrite = base.string() + "-overwrite.equatoreffect";
        save->press();
        REQUIRE(pending);
        std::ofstream race(overwrite, std::ios::binary);
        race << "race";
        race.close();
        std::exchange(pending, {})(overwrite);
        CHECK(read(overwrite) == "race");
        save->press();
        REQUIRE(pending);
        std::exchange(pending, {})(path);
        CHECK(read(path) == exported);
        const auto canceled = base.string() + "-canceled.equatoreffect";
        save->press();
        REQUIRE(pending);
        std::exchange(pending, {})(std::nullopt);
        CHECK_FALSE(std::filesystem::exists(canceled));

        load->showMenu();
        REQUIRE(pending);
        view.effects().card(0).onClick();
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() == loaded);
        CHECK(messages.back() == "The selected effect changed. Select it again.");
        view.effects().card(1).onClick();
        save->press();
        REQUIRE(pending);
        engine.liveRevision = 1;
        std::exchange(pending, {})(canceled);
        CHECK_FALSE(std::filesystem::exists(canceled));
        CHECK(messages.back() == "The selected effect changed. Select it again.");
        engine.liveRevision = 0;

        load->showMenu();
        REQUIRE(pending);
        REQUIRE(wiring.control({ "Source 1 Level", ui::ControlGesture::Commit, 0.3 }).changed);
        controller.refresh();
        const auto generationLock = *controller.session().document()->bytes();
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() == generationLock);
        CHECK(messages.back() == "The selected effect changed. Select it again.");

        const auto lockedFile = base.parent_path() / (base.filename().string() + "-locked.equatoreffect");
        {
            std::ofstream output(lockedFile, std::ios::binary);
            output << exported;
        }
        const auto handle = CreateFileW(lockedFile.wstring().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        REQUIRE(handle != INVALID_HANDLE_VALUE);
        load->showMenu();
        REQUIRE(pending);
        std::exchange(pending, {})(lockedFile);
        CHECK(*controller.session().document()->bytes() == generationLock);
        CHECK(messages.back() == "The effect preset file could not be read.");
        CHECK(CloseHandle(handle) != 0);

        REQUIRE(wiring.effectType(3, solstice::preset::EffectType::Chorus, wiring.documentGeneration()).changed);
        controller.refresh();
        view.effects().card(2).onClick();
        const auto cross = *controller.session().document()->bytes();
        load->showMenu();
        REQUIRE(pending);
        std::exchange(pending, {})(path);
        CHECK(*controller.session().document()->bytes() == cross);
        CHECK(messages.back() == "The effect preset requires a slot of the same type.");
        CHECK_FALSE(engine.fields.empty());
        const auto lockedBytes = [&] {
            auto bytes = *controller.session().document()->bytes();
            const auto version = bytes.find("version=\"2.0.11\"");
            REQUIRE(version != std::string::npos);
            bytes.replace(version, std::string("version=\"2.0.11\"").size(), "version=\"9.9.9\"");
            return bytes;
        }();
        const auto locked = solstice::preset::parse(lockedBytes);
        REQUIRE(controller.session().restoreDocument(locked.document, {}, editor::PresetSource::Draft, {}).ok);
        CHECK_FALSE(controller.session().editable());
        controller.documentReplaced();
        CHECK_FALSE(load->model().enabled);
        CHECK_FALSE(save->model().enabled);
        const auto lockedGeneration = wiring.documentGeneration();
        const auto lockedLoad = wiring.effectPresetLoad(3, *parsed.effect, lockedGeneration);
        CHECK_FALSE(lockedLoad.ok());
        CHECK(lockedLoad.error == "This preset is read-only.");
        controller.detach();
        std::filesystem::remove(path);
        std::filesystem::remove(invalid);
        std::filesystem::remove(overwrite);
        std::filesystem::remove(lockedFile);
    }
}

TEST_CASE("An Open result after the window closes applies, and after the controller is destroyed does nothing")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    std::function<void(std::optional<std::filesystem::path>)> pending;
    editor::EditorPlatform platform;
    platform.chooseFile = [&pending](
        editor::FileRequest request,
        std::function<void(std::optional<std::filesystem::path>)> done)
    {
        CHECK(request == editor::FileRequest::OpenPreset);
        pending = std::move(done);
    };
    auto controller = std::make_unique<editor::EditorController>(engine, platform);
    const auto first = writePreset("first.equatorpreset", *controller->session().document()->bytes());
    REQUIRE(controller->session().open(first).ok);
    REQUIRE(controller->wiring().effectType(
        1, solstice::preset::EffectType::Bitcrusher,
        controller->wiring().documentGeneration()).changed);
    const auto secondBytes = *controller->session().document()->bytes();
    const auto second = writePreset("second.equatorpreset", secondBytes);
    REQUIRE(controller->session().open(first).ok);

    auto view = std::make_unique<editor::EditorView>();
    controller->attach(*view);
    view->shell().documentCallback()(ui::DocumentCommand::Open);
    REQUIRE(pending);
    controller->detach();
    view.reset();
    engine.commits.clear();

    std::exchange(pending, {})(second);
    CHECK(controller->session().path() == second);
    CHECK(*controller->session().document()->bytes() == secondBytes);
    REQUIRE(engine.commits.size() == 1);
    CHECK(*engine.commits[0].document->bytes() == secondBytes);
    CHECK(engine.commits[0].path == second);

    view = std::make_unique<editor::EditorView>();
    controller->attach(*view);
    view->shell().documentCallback()(ui::DocumentCommand::Open);
    REQUIRE(pending);
    controller->detach();
    view.reset();
    controller.reset();
    engine.commits.clear();

    std::exchange(pending, {})(first);
    CHECK(engine.commits.empty());
    std::filesystem::remove(first);
    std::filesystem::remove(second);
}

TEST_CASE("A preset file from Explorer opens after the unsaved check and stays unchanged on disk")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    const auto firstBytes = *controller.session().document()->bytes();
    const auto first = writePreset("explorer-first.equatorpreset", firstBytes);
    REQUIRE(controller.wiring().effectType(
        1, solstice::preset::EffectType::Bitcrusher,
        controller.wiring().documentGeneration()).changed);
    const auto secondBytes = *controller.session().document()->bytes();
    const auto second = writePreset("explorer-second.equatorpreset", secondBytes);
    REQUIRE(controller.session().open(first).ok);

    // Without a view, the file opens at once.
    controller.openPresetFile(second);
    CHECK(controller.session().path() == second);
    REQUIRE(controller.session().open(first).ok);

    editor::EditorView view;
    controller.attach(view);
    REQUIRE(controller.wiring().effectType(
        1, solstice::preset::EffectType::Bitcrusher,
        controller.wiring().documentGeneration()).changed);
    REQUIRE(controller.session().unsaved());
    engine.commits.clear();

    controller.openPresetFile(second);
    CHECK(controller.session().path() == first);
    REQUIRE(view.shell().modal() == &view.unsaved());
    view.unsaved().choose(ui::UnsavedChoice::Cancel);
    CHECK(controller.session().path() == first);
    CHECK(controller.session().unsaved());

    controller.openPresetFile(second);
    REQUIRE(view.shell().modal() == &view.unsaved());
    view.unsaved().choose(ui::UnsavedChoice::Discard);
    CHECK(controller.session().path() == second);
    CHECK_FALSE(controller.session().unsaved());
    REQUIRE_FALSE(engine.commits.empty());
    CHECK(engine.commits.back().path == second);

    std::ifstream firstFile(first, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(firstFile), {}) == firstBytes);
    std::ifstream secondFile(second, std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(secondFile), {}) == secondBytes);
    firstFile.close();
    secondFile.close();
    controller.detach();
    std::filesystem::remove(first);
    std::filesystem::remove(second);
}

TEST_CASE("A SEABOARD preset choice loads the row of the preset arrows and keeps the page open")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    const auto folder = tempRoot()
        / ("solstice-seaboard-presets-" + std::to_string(juce::Time::currentTimeMillis()));
    editor::EditorPlatform platform;
    // An empty factory folder keeps the installed Factory Library out of the list.
    platform.paths.factoryPresets = folder / "Factory";
    platform.paths.myPresets = folder / "User";
    REQUIRE(std::filesystem::create_directories(platform.paths.factoryPresets / "Presets"));
    REQUIRE(std::filesystem::create_directories(platform.paths.myPresets));
    auto controller = std::make_unique<editor::EditorController>(engine, platform);
    const auto bytes = *controller->session().document()->bytes();
    for (const auto* name : { "Glass Keys", "Warm Pad" })
    {
        std::ofstream stream(platform.paths.myPresets / (std::string(name) + ".equatorpreset"), std::ios::binary);
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(stream.good());
    }
    const auto first = platform.paths.myPresets / "Glass Keys.equatorpreset";
    const auto second = platform.paths.myPresets / "Warm Pad.equatorpreset";
    REQUIRE(controller->session().open(first).ok);

    editor::EditorView view;
    controller->attach(view);
    controller->showPage(ui::EditorTab::Seaboard);
    auto& page = view.seaboard();
    // The page opens the library scan. Its result arrives on the message thread.
    for (auto wait = 0; wait < 50 && page.presets().rows.size() < 2; ++wait)
        pumpMessages();
    REQUIRE(page.presets().rows.size() == 2);
    CHECK(page.presetSelector().selectedIndex() == 0);
    CHECK(page.presetSelector().shownText() == "Glass Keys");

    CHECK(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(page.presetSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(controller->session().path() == second);
    CHECK(view.shell().page() == &page);
    CHECK(view.shell().selectedTab() == ui::EditorTab::Seaboard);
    CHECK(view.shell().document().name == "Warm Pad");
    CHECK(page.presetSelector().selectedIndex() == 1);
    // The held note ends before the load, and the engine gets the new preset.
    REQUIRE(engine.gestures.size() == 2);
    CHECK(engine.gestures[1].phase == ui::PianoGesturePhase::End);
    REQUIRE_FALSE(engine.commits.empty());
    CHECK(engine.commits.back().path == second);

    controller->detach();
    controller.reset();
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

namespace
{
juce::Component* findById(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}
} // namespace

TEST_CASE("PERFORM and the preset browser show the macro names of the preset that their macros play")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    const auto folder = tempRoot() / ("solstice-macro-names-" + std::to_string(juce::Time::currentTimeMillis()));
    editor::EditorPlatform platform;
    platform.paths.factoryPresets = folder / "Factory";
    platform.paths.myPresets = folder / "User";
    REQUIRE(std::filesystem::create_directories(platform.paths.factoryPresets / "Presets"));
    REQUIRE(std::filesystem::create_directories(platform.paths.myPresets));
    auto controller = std::make_unique<editor::EditorController>(engine, platform);
    const auto bytes = *controller->session().document()->bytes();
    const auto start = bytes.find("<MacroDescriptions>");
    const std::string closeTag = "</MacroDescriptions>";
    const auto stop = bytes.find(closeTag, start);
    REQUIRE(start != std::string::npos);
    REQUIRE(stop != std::string::npos);
    const auto write = [&](const std::string& name, const std::string& block)
    {
        const auto path = platform.paths.myPresets / (name + ".equatorpreset");
        const auto text = bytes.substr(0, start) + block + bytes.substr(stop + closeTag.size());
        std::ofstream stream(path, std::ios::binary);
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        REQUIRE(stream.good());
        return path;
    };
    // Macro 2 has an empty name and Macro 3 has no name, so both keep their default labels.
    const auto named = write("A Named", "<MacroDescriptions>\r\n"
                                        "    <MacroDescription:0 Value=\"Rhythm Mod\"/>\r\n"
                                        "    <MacroDescription:1 Value=\"\"/>\r\n"
                                        "    <MacroDescription:3 Value=\"Tilt\"/>\r\n"
                                        "    <MacroDescription:4 Value=\"Cutoff &amp; Down\"/>\r\n"
                                        "  </MacroDescriptions>");
    const auto plain = write("B Plain", "<MacroDescriptions/>");
    std::ifstream namedInput(named, std::ios::binary);
    const std::string namedBytes { std::istreambuf_iterator<char>(namedInput), std::istreambuf_iterator<char>() };
    namedInput.close();
    REQUIRE(controller->session().open(named).ok);

    editor::EditorView view;
    view.shell().setBounds(0, 0, ui::tokens::canvas::width, ui::tokens::canvas::height);
    controller->attach(view);
    // The product opened the file directly, as after a host state restore.
    controller->documentReplaced();
    controller->showPage(ui::EditorTab::Seaboard);
    auto& seaboard = view.seaboard();
    for (auto wait = 0; wait < 50 && (seaboard.presets().rows.size() < 2 || !view.browser().model().details); ++wait)
        pumpMessages();
    REQUIRE(seaboard.presets().rows.size() == 2);

    const auto labels = [&view]
    {
        std::vector<juce::String> perform;
        for (const auto* id : { "Synth Macro 1", "Synth Macro 2", "Synth Macro 3" })
        {
            auto* fader = dynamic_cast<ui::VerticalSlider*>(findById(view.perform(), id));
            REQUIRE(fader != nullptr);
            CHECK(fader->model().id == juce::String(id));
            perform.push_back(fader->model().label);
        }
        perform.push_back(view.perform().macroPad().model().xLabel);
        perform.push_back(view.perform().macroPad().model().yLabel);
        std::vector<juce::String> browser;
        for (const auto* id : { "browser.macro.1", "browser.macro.2", "browser.macro.3", "browser.macro.4",
                                "browser.macro.5" })
        {
            auto* knob = findById(view.browser(), id);
            REQUIRE(knob != nullptr);
            const auto* model = ui::controlModel(*knob);
            REQUIRE(model != nullptr);
            browser.push_back(model->label);
        }
        return std::make_pair(perform, browser);
    };

    const std::vector<juce::String> names { "Rhythm Mod", "Macro 2", "Macro 3", "Tilt", "Cutoff & Down" };
    REQUIRE(view.browser().model().details.has_value());
    auto shown = labels();
    CHECK(shown.first == names);
    CHECK(shown.second == names);
    CHECK(view.perform().macroPad().model().label == "Tilt and Cutoff & Down");

    // The next preset has no names. No label of the first preset stays.
    CHECK(seaboard.presetSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(controller->session().path() == plain);
    for (auto wait = 0; wait < 10 && view.browser().model().details && view.browser().model().details->path != plain.lexically_normal().u8string(); ++wait)
        pumpMessages();
    const std::vector<juce::String> defaults { "Macro 1", "Macro 2", "Macro 3", "Macro X", "Macro Y" };
    shown = labels();
    CHECK(shown.first == defaults);
    CHECK(shown.second == defaults);
    CHECK(view.perform().macroPad().model().label == "Macro X and Macro Y");

    // Reading the names changes no file byte.
    std::ifstream namedAfter(named, std::ios::binary);
    CHECK(std::string { std::istreambuf_iterator<char>(namedAfter), std::istreambuf_iterator<char>() } == namedBytes);
    namedAfter.close();

    REQUIRE(controller->session().open(named).ok);
    controller->documentReplaced();
    controller->showPage(ui::EditorTab::Synth);
    auto* rename = dynamic_cast<juce::Button*>(findById(view.workspace(), "workspace.macros.rename"));
    REQUIRE(rename != nullptr);
    REQUIRE(rename->isEnabled());
    rename->onClick();
    auto* field = dynamic_cast<ui::TextField*>(findById(view.workspace(), "workspace.macros.name.5"));
    REQUIRE(field != nullptr);
    REQUIRE(field->isVisible());
    auto* input = dynamic_cast<juce::TextEditor*>(field->getChildComponent(0));
    REQUIRE(input != nullptr);
    input->setText("Discard", false);
    field->cancelEdit();
    CHECK(*controller->session().document()->bytes() == namedBytes);
    input->setText("Air & Lift", false);
    field->commitEdit();
    auto renamed = names;
    renamed.back() = "Air & Lift";
    CHECK(labels() == std::make_pair(renamed, renamed));
    auto expected = namedBytes;
    const std::string originalName = "Cutoff &amp; Down";
    expected.replace(expected.find(originalName), originalName.size(), "Air &amp; Lift");
    CHECK(*controller->session().document()->bytes() == expected);
    REQUIRE(view.shell().undoButton().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(labels() == std::make_pair(names, names));
    CHECK(*controller->session().document()->bytes() == namedBytes);
    REQUIRE(view.shell().redoButton().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(controller->session().save().ok);
    REQUIRE(controller->session().open(named).ok);
    controller->documentReplaced();
    CHECK(labels() == std::make_pair(renamed, renamed));
    CHECK(*controller->session().document()->bytes() == expected);

    controller->detach();
    controller.reset();
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

TEST_CASE("Open My presets folder makes a missing custom folder after a key press, opens it, and scans it")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    const auto folder = tempRoot()
        / ("solstice-open-presets-" + std::to_string(juce::Time::currentTimeMillis()));
    editor::EditorPlatform platform;
    platform.paths.factoryPresets = folder / "Factory";
    // A custom folder whose parent is also missing, as after a new ROLI Setup choice.
    platform.paths.myPresets = folder / "Custom" / "My presets";
    REQUIRE(std::filesystem::create_directories(platform.paths.factoryPresets / "Presets"));
    std::vector<std::filesystem::path> opened;
    platform.openFolder = [&opened](const std::filesystem::path& path)
    {
        opened.push_back(path);
        return std::string();
    };
    auto controller = std::make_unique<editor::EditorController>(engine, platform);
    const auto before = *controller->session().document()->bytes();
    editor::EditorView view;
    controller->attach(view);

    auto* button = dynamic_cast<ui::IconButton*>(findById(view.browser(), "browser.library"));
    REQUIRE(button != nullptr);
    CHECK(button->getTitle() == "Open My presets folder");
    CHECK(button->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));

    REQUIRE(opened.size() == 1);
    CHECK(opened.front() == platform.paths.myPresets);
    CHECK(std::filesystem::is_directory(platform.paths.myPresets));
    // Solstice makes only the folder. It adds no subfolder or file and keeps the open preset.
    CHECK(std::filesystem::directory_iterator(platform.paths.myPresets) == std::filesystem::directory_iterator());
    CHECK(*controller->session().document()->bytes() == before);

    const auto userReady = [&controller]
    {
        for (const auto& root : controller->library().result().status.roots)
            if (root.location == ui::PresetLocation::User)
                return root.state == ui::LibraryRootState::Ready;
        return false;
    };
    for (auto wait = 0; wait < 50 && !userReady(); ++wait)
        pumpMessages();
    CHECK(userReady());

    // A second press opens the existing folder and makes nothing new.
    CHECK(button->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(opened.size() == 2);

    controller->detach();
    controller.reset();
    std::error_code error;
    std::filesystem::remove_all(folder, error);
}

TEST_CASE("Open My presets folder reports each failure with the folder path")
{
    const auto folder = tempRoot()
        / ("solstice-open-presets-fail-" + std::to_string(juce::Time::currentTimeMillis()));
    const auto missing = folder / "My presets";
    const auto failing = [](const std::filesystem::path&) { return std::string("Access is denied."); };

    const auto noOpen = editor::openPresetFolder(missing, failing);
    CHECK_FALSE(noOpen.ok);
    CHECK(noOpen.created);
    CHECK(noOpen.error.find(missing.u8string()) != std::string::npos);
    CHECK(noOpen.error.find("Access is denied.") != std::string::npos);

    const auto file = folder / "file.txt";
    {
        std::ofstream stream(file, std::ios::binary);
        stream << "keep";
    }
    bool called = false;
    const auto notFolder = editor::openPresetFolder(file, [&called](const std::filesystem::path&)
    {
        called = true;
        return std::string();
    });
    CHECK_FALSE(notFolder.ok);
    CHECK_FALSE(notFolder.created);
    CHECK_FALSE(called);
    CHECK(notFolder.error.find("is not a folder") != std::string::npos);
    CHECK(std::filesystem::file_size(file) == 4);

    // A missing parent that is a file stops the create.
    const auto blocked = editor::openPresetFolder(file / "My presets", failing);
    CHECK_FALSE(blocked.ok);
    CHECK_FALSE(blocked.created);
    CHECK(blocked.error.find("cannot") != std::string::npos);

    const auto empty = editor::openPresetFolder({}, failing);
    CHECK_FALSE(empty.ok);
    CHECK(empty.error.find("ROLI Setup") != std::string::npos);

    std::error_code error;
    std::filesystem::remove_all(folder, error);
}
namespace
{
juce::MouseEvent padEvent(juce::Component& component, juce::Point<float> position, juce::Point<float> down, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &component,
             &component,
             now,
             down,
             now,
             1,
             dragged };
}
} // namespace

TEST_CASE("The SEABOARD switch shows PERFORM, which sends native settings and plays the same engine")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    view.shell().setBounds(0, 0, ui::tokens::canvas::width, ui::tokens::canvas::height);
    controller.attach(view);
    controller.showPage(ui::EditorTab::Seaboard);

    // The switch is the only performance control on the instrument page.
    auto& seaboardSwitch = view.seaboard().viewSwitch();
    REQUIRE(seaboardSwitch.isVisible());
    CHECK(seaboardSwitch.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    CHECK(controller.performShown());
    CHECK(view.shell().page() == &view.perform());
    CHECK(view.shell().selectedTab() == ui::EditorTab::Seaboard);
    CHECK(view.shell().workspace() == nullptr);

    // A module switch sends one complete native setting and leaves the preset alone.
    auto& perform = view.perform();
    CHECK(perform.power(0).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(engine.performance.chords.enabled);
    CHECK(engine.performance.chords.root == 9);
    CHECK(engine.performance.chords.scale == solstice::synth::PerformanceScale::Minor);
    CHECK(perform.power(1).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(engine.performance.arpeggiator);
    CHECK(engine.performance.layers[0].hits == 24);

    // The piano of the view plays the same engine as the SEABOARD surface.
    CHECK(engine.commits.empty());
    controller.showPage(ui::EditorTab::Seaboard);
    CHECK_FALSE(controller.performShown());
    CHECK(view.shell().page() == &view.seaboard());
    CHECK(view.seaboard().surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(engine.gestures.size() == 1);
    // The instrument plays with the settings of the PERFORM view, because both use one engine setting.
    CHECK(controller.performanceConfig().chords.enabled);
    controller.showPerform();
    CHECK(view.perform().model().settings.chords);
    controller.detach();
}

TEST_CASE("Live tuning updates both playing views without a modal and rejects hosted edits")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    engine.native = true;
    engine.tuningValue = solstice::synth::makeTuningSettings(solstice::synth::TuningMode::Maqam,
                                                            solstice::synth::MaqamProfile::RastUpperRast, 0);
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    view.shell().setBounds(0, 0, ui::tokens::canvas::width, ui::tokens::canvas::height);
    controller.attach(view);
    controller.showPage(ui::EditorTab::Seaboard);

    // The button sits right of the switch on both views and shows the mode.
    auto& seaboardTuning = view.seaboard().tuningButton();
    REQUIRE(seaboardTuning.isVisible());
    CHECK(seaboardTuning.button().getButtonText() == "Maqam");
    CHECK(seaboardTuning.getX() == view.seaboard().viewSwitch().getRight() + 12);
    CHECK(seaboardTuning.button().getDescription().contains("Maqam, Rast (Upper Rast), C"));
    auto& performTuning = view.perform().tuningButton();
    REQUIRE(performTuning.isVisible());
    CHECK(performTuning.button().getButtonText() == "Maqam");

    using Kind = ui::AudioMidiAction::Kind;
    CHECK(static_cast<juce::Component&>(seaboardTuning.button()).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(seaboardTuning.panelOpen());
    REQUIRE(view.shell().modal() == nullptr);
    CHECK(&seaboardTuning.panelFocusTarget() == &seaboardTuning.selector(Kind::TuningMode));
    CHECK(seaboardTuning.selector(Kind::TuningMode).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(engine.tuningValue.mode == solstice::synth::TuningMode::QuarterToneKeys);
    CHECK(view.seaboard().model().quarterTones);
    CHECK(view.perform().model().quarterTones);
    CHECK(seaboardTuning.button().getButtonText() == "Quarter tones");
    CHECK(performTuning.button().getButtonText() == "Quarter tones");
    controller.showPerform();
    CHECK_FALSE(seaboardTuning.panelOpen());
    auto& page = view.perform();
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> controls;
    for (auto* child : page.getChildren())
        if (child != &performTuning && child->isVisible())
            controls.emplace_back(child, child->getBounds());
    CHECK(static_cast<juce::Component&>(performTuning.button()).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(performTuning.panelOpen());
    const auto bounds = page.getLocalArea(&performTuning.panel(), performTuning.panel().getLocalBounds());
    CHECK(page.getLocalBounds().contains(bounds));
    for (const auto& [child, before] : controls)
    {
        CHECK(child->getBounds() == before);
        CHECK_FALSE(bounds.intersects(before));
        if (performTuning.getBounds().contains(before.getCentre()))
            CHECK_FALSE(performTuning.hitTest(before.getCentreX() - performTuning.getX(),
                                               before.getCentreY() - performTuning.getY()));
    }
    CHECK(performTuning.selector(Kind::TuningMode).keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(view.seaboard().model().keyCents[4] == -50);
    CHECK(view.perform().model().keyCents == view.seaboard().model().keyCents);

    engine.native = false;
    controller.refresh();
    CHECK(seaboardTuning.button().getButtonText() == "Unavailable");
    CHECK(seaboardTuning.button().isEnabled());
    REQUIRE(performTuning.panelOpen());
    CHECK(&performTuning.panelFocusTarget() == &performTuning.panel());
    CHECK(performTuning.panel().getWantsKeyboardFocus());
    CHECK(performTuning.panel().getDescription().startsWith("Tuning modes require the Solstice engine"));
    CHECK_FALSE(performTuning.selector(Kind::TuningMode).model().enabled);
    CHECK(performTuning.selector(Kind::TuningMode).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(engine.tuningValue.mode == solstice::synth::TuningMode::Maqam);
    controller.showPage(ui::EditorTab::Synth);
    CHECK_FALSE(performTuning.panelOpen());
    controller.detach();
}

TEST_CASE("Audio Effects keeps a held Reverb while a Filter contact ends in Single, as in acceptance 12")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    view.shell().setBounds(0, 0, ui::tokens::canvas::width, ui::tokens::canvas::height);
    controller.attach(view);
    controller.showPerform();
    auto& perform = view.perform();
    CHECK(perform.power(2).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(engine.performance.audioEffects);

    // Hold Reverb in Multi.
    CHECK_FALSE(perform.effectsSingle());
    CHECK(perform.effectHold(1).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(engine.performance.pads[1].hold);
    CHECK(perform.effectHold(1).getTitle() == "Reverb Hold");

    // Select Filter in Single, drag its pad, and release.
    perform.setEffectsSingle(true);
    perform.selectEffect(0);
    auto& pad = perform.singlePad();
    REQUIRE(pad.isVisible());
    const auto centre = pad.padBounds().getCentre();
    const auto corner = pad.padBounds().getTopRight();
    pad.mouseDown(padEvent(pad, centre, centre, false));
    pad.mouseDrag(padEvent(pad, corner, centre, true));
    CHECK(engine.performance.pads[0].contact);
    CHECK(engine.performance.pads[0].x > 0.9f);
    pad.mouseUp(padEvent(pad, corner, centre, true));
    CHECK_FALSE(engine.performance.pads[0].contact);
    CHECK(engine.performance.pads[0].effect == solstice::synth::PerformanceEffect::LowPass);
    CHECK(engine.performance.pads[1].hold);

    // Return to Multi and release Reverb. The preset has no commit.
    perform.setEffectsSingle(false);
    CHECK(perform.effectHold(1).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK_FALSE(engine.performance.pads[1].hold);
    CHECK(engine.commits.empty());
    controller.detach();
}

TEST_CASE("Performance settings convert to the view and back without loss")
{
    solstice::synth::PerformanceConfig config;
    config.chords.enabled = true;
    config.chords.root = 0;
    config.chords.scale = solstice::synth::PerformanceScale::Major;
    config.chords.shapes[0] = solstice::synth::ChordShape::Triad;
    config.chords.strum = -40;
    config.chords.gestures = {true, false, true, false, true};
    config.chords.subdivision = 0;
    config.arpeggiator = true;
    config.layers[1] = { 12, 1, 16, solstice::synth::ArpFeel::Straight, 3, 2, solstice::synth::ArpOrder::Up, 75 };
    config.swing = 20;
    config.hold = true;
    config.sync = false;
    config.freeBeatMs = 750;
    config.arpStart = solstice::synth::ArpStart::DawGrid;
    config.routes[0][0] = { solstice::synth::ArpSource::MultiMod1, 1, false };
    config.routes[1][1] = { solstice::synth::ArpSource::Press4, -99, true };
    config.routes[2][3] = { solstice::synth::ArpSource::Math2, 32, false };
    config.audioEffects = true;
    config.pads[2] = { solstice::synth::PerformanceEffect::None, 0.25F, 0.75F, true, false };

    const auto settings = editor::performanceSettings(config);
    auto changed = settings;
    changed.chordGlide = true;
    CHECK_FALSE(changed == settings);
    CHECK(settings.scale == 0);
    CHECK(settings.shapes[0] == 2);
    CHECK(settings.layers[1].fineSubdivision == 3);
    auto removed = settings;
    removed.routes[1][1] = {};
    CHECK_FALSE(removed == settings);
    CHECK_FALSE(solstice::synth::samePerformanceConfig(editor::performanceConfig(removed), config));
    CHECK(settings.gridStart);
    CHECK_FALSE(settings.pads[2].assigned);
    CHECK(solstice::synth::samePerformanceConfig(editor::performanceConfig(settings), config));
    CHECK(solstice::synth::samePerformanceConfig(editor::performanceConfig(editor::performanceSettings({})), {}));

    // Only the scales with a native interval table are playable. The view keeps the other names visible.
    const auto model = editor::performanceModel(config, {}, true, {});
    CHECK(model.playableScales[0]);
    CHECK(model.playableScales[1]);
    CHECK_FALSE(model.playableScales[2]);
    CHECK(model.patternLayers[0].hits == 24);
}

TEST_CASE("PERFORM edits a route through the same controller on desktop and in VST3")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    for (const auto profile : { editor::ShellProfile::Desktop, editor::ShellProfile::Plugin })
    {
        RecordingEngine engine;
        engine.native = engine.ready = true;
        engine.performance.arpeggiator = true;
        engine.performance.routes[1][1] = { solstice::synth::ArpSource::MultiMod1, 24 };
        std::vector<std::string> messages;
        editor::EditorPlatform platform;
        platform.profile = profile;
        editor::EditorView view;
        editor::EditorController controller(engine, platform);
        controller.attach(view);
        controller.parts()->showMessage = [&](const std::string& text) { messages.push_back(text); };
        controller.showPerform();
        auto& panel = view.perform();
        panel.selectLayer(1);
        REQUIRE(panel.routesView().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
        auto* amount = dynamic_cast<ui::Stepper*>(findById(panel, "perform.route.gate.amount"));
        auto* bypass = dynamic_cast<ui::Toggle*>(findById(panel, "perform.route.gate.bypass"));
        auto* source = dynamic_cast<ui::ComboBox*>(findById(panel, "perform.route.gate.source"));
        REQUIRE(amount != nullptr);
        REQUIRE(bypass != nullptr);
        REQUIRE(source != nullptr);
        CHECK(source->shownText() == "Multi-mod 1");
        REQUIRE(amount->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
        CHECK(engine.performance.routes[1][1].amount == 25);
        engine.activity.steps[1] = 6;
        engine.activity.availableSources = 1U << static_cast<unsigned>(solstice::synth::ArpSource::MultiMod1);
        engine.activity.effective[1].gate = 75;
        pumpMessages();
        CHECK(source->model().note.contains("Active. Base 50%. Now 75%"));
        CHECK(engine.performance.layers[1].gate == 50);
        CHECK(engine.performanceWrites == 1);
        REQUIRE(bypass->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
        CHECK(engine.performance.routes[1][1].bypassed);
        REQUIRE(source->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        CHECK(engine.performance.routes[1][1] == solstice::synth::ArpRoute {});
        REQUIRE(source->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        CHECK(engine.performance.routes[1][1].source == solstice::synth::ArpSource::Math1);
        CHECK(engine.performanceWrites == 4);
        CHECK(engine.performance.layers[1].gate == 50);
        CHECK(messages.empty());
        CHECK(engine.performance.routes[0][1] == solstice::synth::ArpRoute {});
        controller.detach();
    }
}

TEST_CASE("PERFORM draws the engine steps, the generated notes, and the held keys from engine feedback")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    engine.ready = true;
    engine.activity.steps = { 7, -1, -1 };
    engine.activity.notes[1] = 1U; // pitch 64
    auto& held = engine.feedbackValue.notes[0];
    held.sourceId[0] = 'p';
    held.note = 57;
    held.strikeVelocity = 96;
    held.active = true;
    engine.feedbackValue.noteCount = 1;

    editor::EditorController controller(engine, {});
    editor::EditorView view;
    view.shell().setBounds(0, 0, ui::tokens::canvas::width, ui::tokens::canvas::height);
    controller.attach(view);
    controller.showPerform();
    pumpMessages();

    // The view keeps no clock. It shows the last engine report until the next report.
    const auto& playback = view.perform().playback();
    CHECK(playback.steps[0] == 7);
    CHECK(playback.steps[1] == -1);
    CHECK(playback.generated.test(64));
    CHECK(playback.generated.count() == 1);
    REQUIRE(playback.held.size() == 1);
    CHECK(playback.held[0] == 57);

    engine.activity = {};
    pumpMessages();
    CHECK(view.perform().playback().steps[0] == -1);
    CHECK(view.perform().playback().generated.none());
    controller.detach();
}

TEST_CASE("The live destination gate shows only a fresh value of the current engine")
{
    using solstice::synth::LiveDestinationStamp;
    editor::LiveDestinationGate gate;
    editor::LiveDestinationFeedback feedback;
    feedback.current = LiveDestinationStamp { 3, 0 };
    feedback.snapshot.stamp = { 3, 0 };
    feedback.snapshot.value.filter1Cutoff = 0.6F;
    const auto at = [&](std::uint64_t sequence, double ms) -> std::optional<float>
    {
        feedback.snapshot.sequence = sequence;
        const auto value = gate.value(feedback, ms);
        return value ? value->filter1Cutoff : std::nullopt;
    };

    // The snapshot present when the gate starts is old, so only a newer one shows.
    CHECK_FALSE(at(4, 0.0));
    CHECK(at(5, 33.0) == 0.6F);
    feedback.snapshot.value.filter1Cutoff = 0.0F;
    CHECK(at(6, 66.0) == 0.0F);
    feedback.snapshot.value.filter1Cutoff.reset();
    CHECK_FALSE(at(7, 99.0));
    feedback.snapshot.value.filter1Cutoff = 0.4F;
    CHECK(at(8, 132.0) == 0.4F);

    // An older candidate, a new reset epoch, and a missing current engine give no value.
    feedback.snapshot.stamp = { 2, 0 };
    CHECK_FALSE(at(9, 165.0));
    feedback.current = LiveDestinationStamp { 2, 1 };
    CHECK_FALSE(at(10, 198.0));
    feedback.current.reset();
    CHECK_FALSE(at(11, 231.0));
    feedback.current = LiveDestinationStamp { 2, 0 };
    CHECK(at(12, 264.0) == 0.4F);

    // A sequence that stops for more than 150 ms counts as missing.
    CHECK(at(12, 264.0 + editor::LiveDestinationGate::staleMs) == 0.4F);
    CHECK_FALSE(at(12, 265.0 + editor::LiveDestinationGate::staleMs));
    CHECK(at(13, 500.0) == 0.4F);

    gate.restart();
    CHECK_FALSE(at(13, 533.0));
    CHECK_FALSE(at(13, 566.0));
    CHECK(at(14, 599.0) == 0.4F);
}

TEST_CASE("The 30 Hz feedback timer moves only the live destination markers")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    auto bytes = *controller.session().document()->bytes();
    const auto baseline = solstice::preset::parse(bytes);
    REQUIRE(baseline.valid());
    const auto source6 = solstice::preset::planSourceType(
        *baseline.document, 6, solstice::preset::SourceType::Wavetable);
    REQUIRE(source6.valid());
    const auto source6Changed = solstice::preset::apply(*baseline.document, source6.plan);
    REQUIRE(source6Changed.valid());
    const auto source6Enabled = solstice::preset::planParamValue(
        *source6Changed.document, "Source 6 Enabled", "1");
    REQUIRE(source6Enabled.valid());
    const auto enabled = solstice::preset::apply(
        *source6Changed.document, source6Enabled.plan);
    REQUIRE(enabled.valid());
    bytes = *enabled.document->bytes();
    const auto matrix = bytes.find("</MODMATRIX>");
    REQUIRE(matrix != std::string::npos);
    const std::array<const char*, 48> destinationIds {
        "Filter 1:0", "Filter 2:0", "Filter 1:1", "Filter 2:1",
        "Filter 1:2", "Filter 2:2",
        "Source 1 Filter:0", "Source 2 Filter:0", "Source 3 Filter:0",
        "Source 4 Filter:0", "Source 5 Filter:0", "Source 6 Filter:0",
        "Source 1 Filter:1", "Source 2 Filter:1", "Source 3 Filter:1",
        "Source 4 Filter:1", "Source 5 Filter:1", "Source 6 Filter:1",
        "Source 1 Filter:2", "Source 2 Filter:2", "Source 3 Filter:2",
        "Source 4 Filter:2", "Source 5 Filter:2", "Source 6 Filter:2",
        "Source 1:0", "Source 2:0", "Source 3:0", "Source 4:0", "Source 5:0", "Source 6:0",
        "Source 1:3", "Source 2:3", "Source 3:3", "Source 4:3", "Source 5:3", "Source 6:3",
        "Source 1:4", "Source 2:4", "Source 3:4", "Source 4:4", "Source 5:4", "Source 6:4",
        "Source 1:6", "Source 2:6", "Source 3:6", "Source 4:6", "Source 5:6", "Source 6:6"};
    std::string routes;
    for (const auto* destination : destinationIds)
        routes += "    <CONNECTION source=\"Envelope 2:0\" dest=\"" + std::string(destination)
            + "\" weight=\"0.5\">\r\n"
              "      <CURVE_STATE>\r\n"
              "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
              "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
              "      </CURVE_STATE>\r\n"
              "    </CONNECTION>\r\n";
    bytes.insert(matrix, routes);
    const auto path = writePreset("cutoff-route.equatorpreset", bytes);
    REQUIRE(controller.session().open(path).ok);
    controller.documentReplaced();
    engine.commits.clear();

    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);
    for (const auto* id : {
             "Source 6 Wavetable Position", "Source 6 Wavetable Symmetry"})
    {
        const auto* knob = dynamic_cast<ui::Knob*>(
            view.synth().expanded(5).control(id));
        REQUIRE(knob != nullptr);
        CHECK(knob->model().readOnly);
    }
    for (const auto* id : {
             "Source 6 Wavetable Detune", "Source 6 Wavetable Unison",
             "Source 6 Wavetable Morph", "Source 6 Wavetable Stereo Spread"})
        CHECK(view.synth().expanded(5).control(id) == nullptr);
    const std::array<const char*, 6> sourceIds {
        "Source 1 Filter Cutoff", "Source 2 Filter Cutoff", "Source 3 Filter Cutoff",
        "Source 4 Filter Cutoff", "Source 5 Filter Cutoff", "Source 6 Filter Cutoff"};
    std::array<ui::Knob*, 48> knobs {
        dynamic_cast<ui::Knob*>(view.synth().filter(0).control("Filter 1 Cutoff")),
        dynamic_cast<ui::Knob*>(view.synth().filter(1).control("Filter 2 Cutoff")),
        dynamic_cast<ui::Knob*>(view.synth().filter(0).control("Filter 1 Resonance")),
        dynamic_cast<ui::Knob*>(view.synth().filter(1).control("Filter 2 Resonance")),
        dynamic_cast<ui::Knob*>(view.synth().filter(0).control("Filter 1 Drive")),
        dynamic_cast<ui::Knob*>(view.synth().filter(1).control("Filter 2 Drive"))};
    for (std::size_t source = 0; source < sourceIds.size(); ++source)
    {
        knobs[source + 6] = dynamic_cast<ui::Knob*>(
            view.synth().expanded(static_cast<int>(source)).filter().control(sourceIds[source]));
        knobs[source + 12] = dynamic_cast<ui::Knob*>(
            view.synth().expanded(static_cast<int>(source)).filter().control(
                "Source " + juce::String(source + 1) + " Filter Resonance"));
        knobs[source + 18] = dynamic_cast<ui::Knob*>(
            view.synth().expanded(static_cast<int>(source)).filter().control(
                "Source " + juce::String(source + 1) + " Filter Drive"));
        knobs[source + 24] = dynamic_cast<ui::Knob*>(
            view.synth().source(static_cast<int>(source)).control(
                "Source " + juce::String(source + 1) + " Level"));
        knobs[source + 30] = dynamic_cast<ui::Knob*>(
            view.synth().source(static_cast<int>(source)).control(
                "Source " + juce::String(source + 1) + " Pan"));
    }
    for (std::size_t source = 0; source < sourceIds.size(); ++source)
    {
        knobs[source + 36] = dynamic_cast<ui::Knob*>(
            view.synth().expanded(static_cast<int>(source)).control(
                "Source " + juce::String(source + 1) + " Wavetable Position"));
        knobs[source + 42] = dynamic_cast<ui::Knob*>(
            view.synth().expanded(static_cast<int>(source)).control(
                "Source " + juce::String(source + 1) + " Wavetable Symmetry"));
    }
    std::array<double, 48> bases {}, values {}, minimums {}, maximums {};
    std::array<double, 48> modulationMinimums {}, modulationMaximums {};
    std::array<bool, 48> modulationPresent {};
    for (std::size_t index = 0; index < knobs.size(); ++index)
    {
        CAPTURE(index);
        REQUIRE(knobs[index] != nullptr);
        const auto& model = knobs[index]->model();
        values[index] = model.value;
        minimums[index] = model.minimum;
        maximums[index] = model.maximum;
        modulationPresent[index] = model.modulation.has_value();
        if (model.modulation)
        {
            modulationMinimums[index] = model.modulation->minimum;
            modulationMaximums[index] = model.modulation->maximum;
        }
        bases[index] = (model.value - model.minimum) / (model.maximum - model.minimum);
    }
    const auto unchanged = [&]
    {
        for (std::size_t index = 0; index < knobs.size(); ++index)
        {
            const auto& model = knobs[index]->model();
            CHECK(model.value == values[index]);
            CHECK(model.minimum == minimums[index]);
            CHECK(model.maximum == maximums[index]);
            CHECK(model.modulation.has_value() == modulationPresent[index]);
            if (model.modulation)
            {
                CHECK(model.modulation->minimum == modulationMinimums[index]);
                CHECK(model.modulation->maximum == modulationMaximums[index]);
            }
        }
        CHECK(engine.commits.empty());
    };
    const auto clearValues = [](solstice::synth::LiveDestinationValue& value)
    {
        value.filter1Cutoff.reset();
        value.filter2Cutoff.reset();
        value.filter1Resonance.reset();
        value.filter2Resonance.reset();
        value.filter1Drive.reset();
        value.filter2Drive.reset();
        for (auto& source : value.sourceFilterCutoffs)
            source.reset();
        for (auto& source : value.sourceFilterResonances)
            source.reset();
        for (auto& source : value.sourceFilterDrives)
            source.reset();
        for (auto& source : value.sourceLevels)
            source.reset();
        for (auto& source : value.sourcePans)
            source.reset();
        for (auto& source : value.sourceWavetablePositions)
            source.reset();
        for (auto& source : value.sourceWavetableSymmetries)
            source.reset();
    };

    auto& destination = engine.feedbackValue.destination;
    destination.current = solstice::synth::LiveDestinationStamp { 4, 0 };
    destination.snapshot.stamp = { 4, 0 };
    destination.snapshot.value.filter1Cutoff = 0.9F;
    destination.snapshot.value.filter2Cutoff = 0.85F;
    destination.snapshot.value.filter1Resonance = 0.8F;
    destination.snapshot.value.filter2Resonance = 0.75F;
    destination.snapshot.value.filter1Drive = 0.7F;
    destination.snapshot.value.filter2Drive = 0.65F;
    for (std::size_t source = 0; source < sourceIds.size(); ++source)
    {
        destination.snapshot.value.sourceFilterCutoffs[source] = 0.8F - 0.05F * source;
        destination.snapshot.value.sourceFilterResonances[source] = 0.75F - 0.04F * source;
        destination.snapshot.value.sourceFilterDrives[source] = 0.7F - 0.03F * source;
        destination.snapshot.value.sourceLevels[source] = 0.65F - 0.02F * source;
        destination.snapshot.value.sourcePans[source] = 0.6F + 0.02F * source;
    }
    for (const std::size_t source : {0U, 1U, 5U})
    {
        destination.snapshot.value.sourceWavetablePositions[source] = 0.55F + 0.03F * source;
        destination.snapshot.value.sourceWavetableSymmetries[source] = 0.5F - 0.025F * source;
    }
    engine.destinationAdvances = true;
    pumpMessages();
    for (std::size_t index = 0; index < knobs.size(); ++index)
    {
        CAPTURE(index);
        const auto unavailableWavetable = (index >= 38 && index <= 40)
            || (index >= 44 && index <= 46);
        if (unavailableWavetable)
        {
            CHECK_FALSE(knobs[index]->modulationCurrent().has_value());
            continue;
        }
        REQUIRE(knobs[index]->modulationCurrent().has_value());
        const auto current = index == 0 ? 0.9
            : index == 1 ? 0.85
            : index == 2 ? 0.8
            : index == 3 ? 0.75
            : index == 4 ? 0.7
            : index == 5 ? 0.65
            : index < 12 ? 0.8 - 0.05 * (index - 6)
            : index < 18 ? 0.75 - 0.04 * (index - 12)
            : index < 24 ? 0.7 - 0.03 * (index - 18)
            : index < 30 ? 0.65 - 0.02 * (index - 24)
            : index < 36 ? 0.6 + 0.02 * (index - 30)
            : index < 42 ? 0.55 + 0.03 * (index - 36)
            : 0.5 - 0.025 * (index - 42);
        CHECK(*knobs[index]->modulationCurrent() == doctest::Approx(current - bases[index]).epsilon(0.0001));
    }
    unchanged();
    view.synth().source(5).badge().onClick();
    CHECK(view.synth().selectedSource() == 5);
    CHECK(view.synth().expanded(5).isVisible());
    pumpMessages();
    REQUIRE(knobs[41]->modulationCurrent().has_value());
    REQUIRE(knobs[47]->modulationCurrent().has_value());

    // A value on the base gives a zero offset, and the marker stays.
    destination.snapshot.value.filter1Cutoff = static_cast<float>(bases[0]);
    pumpMessages();
    REQUIRE(knobs[0]->modulationCurrent().has_value());
    CHECK(*knobs[0]->modulationCurrent() == doctest::Approx(0.0).epsilon(0.0001));
    destination.snapshot.value.sourceWavetablePositions[5] =
        static_cast<float>(bases[41]);
    pumpMessages();
    REQUIRE(knobs[41]->modulationCurrent().has_value());
    CHECK(*knobs[41]->modulationCurrent() == doctest::Approx(0.0).epsilon(0.0001));
    pumpMessages();
    REQUIRE(knobs[0]->modulationCurrent().has_value());
    unchanged();

    // No playing voice, an older candidate, and a reset each clear the marker. The span stays.
    clearValues(destination.snapshot.value);
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    destination.snapshot.value.filter1Cutoff = 0.9F;
    destination.snapshot.stamp = { 3, 0 };
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    destination.snapshot.stamp = { 4, 0 };
    destination.current = solstice::synth::LiveDestinationStamp { 4, 1 };
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    destination.current = solstice::synth::LiveDestinationStamp { 4, 0 };
    pumpMessages();
    CHECK(knobs[0]->modulationCurrent().has_value());

    // A sequence that stops clears the marker.
    engine.destinationAdvances = false;
    pumpMessages();
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    engine.destinationAdvances = true;
    pumpMessages();
    CHECK(knobs[0]->modulationCurrent().has_value());

    // Another page clears it. On return it waits for a new snapshot.
    controller.showPage(ui::EditorTab::Routing);
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    engine.destinationAdvances = false;
    controller.showPage(ui::EditorTab::Synth);
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    engine.destinationAdvances = true;
    pumpMessages();
    CHECK(knobs[0]->modulationCurrent().has_value());

    // Hidden navigation and INSTALL clear the marker. SYNTH then waits for a newer snapshot.
    for (const auto install : { false, true })
    {
        CAPTURE(install);
        engine.destinationAdvances = true;
        pumpMessages();
        REQUIRE(knobs[0]->modulationCurrent().has_value());
        if (install)
            view.shell().setSelectedTab(ui::EditorTab::Install);
        else
            view.shell().setNavigationVisible(false);
        pumpMessages();
        for (auto* knob : knobs)
            CHECK_FALSE(knob->modulationCurrent().has_value());
        engine.destinationAdvances = false;
        if (install)
            view.shell().setSelectedTab(ui::EditorTab::Synth);
        else
            view.shell().setNavigationVisible(true);
        engine.feedbackValue.destination.snapshot.sequence += 1;
        pumpMessages();
        for (auto* knob : knobs)
            CHECK_FALSE(knob->modulationCurrent().has_value());
        engine.destinationAdvances = true;
        pumpMessages();
        CHECK(knobs[0]->modulationCurrent().has_value());
    }

    // A hosted engine plays notes but gives no destination value, so the knob stays static.
    auto& note = engine.feedbackValue.notes[0];
    note.note = 60;
    note.strikeVelocity = 100;
    note.active = true;
    engine.feedbackValue.noteCount = 1;
    destination.current.reset();
    clearValues(destination.snapshot.value);
    pumpMessages();
    for (auto* knob : knobs)
        CHECK_FALSE(knob->modulationCurrent().has_value());
    unchanged();
    controller.detach();
    std::filesystem::remove(path);
}

TEST_CASE("Every other routed knob shows the route sum of its live source lanes")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    auto bytes = *controller.session().document()->bytes();
    const auto matrix = bytes.find("</MODMATRIX>");
    REQUIRE(matrix != std::string::npos);
    std::string routes;
    for (const auto* destination : { "Source 1:1", "LFO 1:0", "Source 1 Mixer Gain:4" })
        routes += "    <CONNECTION source=\"Envelope 2:0\" dest=\"" + std::string(destination)
            + "\" weight=\"0.5\">\r\n"
              "      <CURVE_STATE>\r\n"
              "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
              "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
              "      </CURVE_STATE>\r\n"
              "    </CONNECTION>\r\n";
    bytes.insert(matrix, routes);
    const auto path = writePreset("coarse-route.equatorpreset", bytes);
    REQUIRE(controller.session().open(path).ok);
    controller.documentReplaced();
    engine.commits.clear();

    const auto coarse = solstice::preset::routeDestinationField("Source 1:1");
    const auto rate = solstice::preset::routeDestinationField("LFO 1:0");
    REQUIRE(coarse);
    REQUIRE(rate);
    const auto& live = controller.wiring().structureChoices().liveRoutes;
    REQUIRE(std::count_if(live.begin(), live.end(), [&](const editor::LiveRoute& route)
                          { return route.field == coarse->field && route.input == 1; }) == 1);
    REQUIRE(std::count_if(live.begin(), live.end(), [&](const editor::LiveRoute& route)
                          { return route.field == rate->field && route.input == 1; }) == 1);

    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);
    std::function<ui::Knob*(juce::Component&, const juce::String&)> find =
        [&](juce::Component& root, const juce::String& id) -> ui::Knob*
    {
        for (auto* child : root.getChildren())
        {
            if (!child->isVisible())
                continue;
            if (auto* knob = dynamic_cast<ui::Knob*>(child); knob != nullptr && knob->model().id == id)
                return knob;
            if (auto* found = find(*child, id))
                return found;
        }
        return nullptr;
    };
    auto* knob = find(view.synth(), "Source 1 Coarse");
    auto* frequency = find(view.workspace(), "LFO 1 Frequency");
    REQUIRE(frequency != nullptr);
    REQUIRE(knob != nullptr);
    REQUIRE(knob->model().modulation.has_value());
    const auto base = knob->model().value;
    const auto span = *knob->model().modulation;

    auto& destination = engine.feedbackValue.destination;
    destination.current = solstice::synth::LiveDestinationStamp { 4, 0 };
    destination.snapshot.stamp = { 4, 0 };
    const auto amount = std::find_if(live.begin(), live.end(), [&](const editor::LiveRoute& route)
                                     { return route.field == coarse->field && route.input == 1; })->amount;
    CHECK(amount != 0.0);
    // Each lane of a playing voice has a value. The template may route other sources to Coarse too.
    for (auto& input : destination.snapshot.value.routeInputs)
        input = 0.0F;
    destination.snapshot.value.routeInputs[1] = 1.0F;
    engine.destinationAdvances = true;
    pumpMessages();
    REQUIRE(knob->modulationCurrent().has_value());
    const auto peak = *knob->modulationCurrent();
    REQUIRE(frequency->modulationCurrent().has_value());
    const auto peakRate = *frequency->modulationCurrent();

    destination.snapshot.value.routeInputs[1] = 0.5F;
    pumpMessages();
    REQUIRE(knob->modulationCurrent().has_value());
    CHECK(peak - *knob->modulationCurrent() == doctest::Approx(amount * 0.5));
    REQUIRE(frequency->modulationCurrent().has_value());
    CHECK(*frequency->modulationCurrent() == doctest::Approx(peakRate * 0.5));
    CHECK(peakRate != 0.0);
    CHECK(knob->model().value == base);
    CHECK(knob->model().modulation == span);
    CHECK(engine.commits.empty());

    // The voice ends, so the lane is empty and the marker clears.
    destination.snapshot.value.routeInputs[1].reset();
    pumpMessages();
    CHECK_FALSE(knob->modulationCurrent().has_value());
    CHECK_FALSE(frequency->modulationCurrent().has_value());

    // A hidden page clears the marker.
    destination.snapshot.value.routeInputs[1] = 0.5F;
    pumpMessages();
    REQUIRE(knob->modulationCurrent().has_value());
    controller.showPage(ui::EditorTab::Routing);
    pumpMessages();
    CHECK_FALSE(knob->modulationCurrent().has_value());
    auto* send = find(view.routing(), "Source 1 to Dry Mixer Gain");
    REQUIRE(send != nullptr);
    REQUIRE(send->modulationCurrent().has_value());
    const auto sendOffset = *send->modulationCurrent();
    CHECK(sendOffset != 0.0);
    REQUIRE(frequency->modulationCurrent().has_value());
    destination.snapshot.value.routeInputs[1] = 0.25F;
    pumpMessages();
    REQUIRE(send->modulationCurrent().has_value());
    CHECK(*send->modulationCurrent() == doctest::Approx(sendOffset * 0.5));
    REQUIRE(frequency->modulationCurrent().has_value());
    CHECK(*frequency->modulationCurrent() == doctest::Approx(peakRate * 0.25));
    destination.snapshot.value.routeInputs[1].reset();
    pumpMessages();
    CHECK_FALSE(send->modulationCurrent().has_value());
    CHECK_FALSE(frequency->modulationCurrent().has_value());

    // A bipolar lane uses the bipolar route rule of the engine.
    solstice::synth::LiveDestinationValue bipolar;
    bipolar.routeInputs[1] = 0.0F;
    bipolar.routeInputBipolar[1] = true;
    const auto offset = editor::liveRouteOffset(live, rate->field, bipolar);
    REQUIRE(offset.has_value());
    CHECK(*offset == doctest::Approx(0.0).epsilon(1.0e-6));
    bipolar.routeInputs[1].reset();
    CHECK_FALSE(editor::liveRouteOffset(live, rate->field, bipolar).has_value());
    CHECK_FALSE(editor::liveRouteOffset(live, "Unrouted", bipolar).has_value());
    controller.detach();
    std::filesystem::remove(path);
}

TEST_CASE("The effects page uses the existing dial marker for a current shared mix")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    const auto effect = solstice::preset::planEffectType(
        *controller.session().document(), 1, solstice::preset::EffectType::BigReverb);
    REQUIRE(effect.valid());
    const auto changed = solstice::preset::apply(
        *controller.session().document(), effect.plan);
    REQUIRE(changed.valid());
    auto bytes = *changed.document->bytes();
    const auto matrix = bytes.find("</MODMATRIX>");
    REQUIRE(matrix != std::string::npos);
    for (const auto* destination : { "Effect 1:48", "Effect 1:57" })
        bytes.insert(matrix,
        "    <CONNECTION source=\"Macro:0\" dest=\"" + std::string(destination) + "\" weight=\"0.5\">\r\n"
        "      <CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>\r\n"
        "    </CONNECTION>\r\n");
    const auto path = writePreset("effect-mix-route.equatorpreset", bytes);
    REQUIRE(controller.session().open(path).ok);
    controller.documentReplaced();
    engine.commits.clear();

    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Effects);
    ui::Knob* mix = nullptr;
    ui::Knob* size = nullptr;
    for (int index = 0; index < ui::tokens::canvas::effects::settingCount; ++index)
    {
        auto& knob = view.effects().settingKnob(index);
        if (knob.model().id == "Effect 1 Big Reverb Dry / Wet")
            mix = &knob;
        if (knob.model().id == "Effect 1 Big Reverb Room Size")
            size = &knob;
    }
    REQUIRE(size != nullptr);
    REQUIRE(mix != nullptr);
    REQUIRE(mix->isVisible());
    REQUIRE(mix->model().modulation.has_value());
    const auto base = (mix->model().value - mix->model().minimum)
        / (mix->model().maximum - mix->model().minimum);
    const auto staticMinimum = mix->model().modulation->minimum;
    const auto staticMaximum = mix->model().modulation->maximum;

    auto& destination = engine.feedbackValue.destination;
    destination.current = solstice::synth::LiveDestinationStamp { 4, 0 };
    destination.snapshot.stamp = { 4, 0 };
    destination.snapshot.value.effectMixes[0].type =
        static_cast<std::uint8_t>(solstice::preset::EffectType::BigReverb);
    destination.snapshot.value.effectMixes[0].mix = 0.8F;
    destination.snapshot.value.routeInputs[37] = 0.5F;
    engine.destinationAdvances = true;
    pumpDestinationMessages(engine, [mix] { return mix->modulationCurrent().has_value(); });
    REQUIRE(mix->modulationCurrent().has_value());
    CHECK(*mix->modulationCurrent() == doctest::Approx(0.8 - base).epsilon(0.0001));
    REQUIRE(size->modulationCurrent().has_value());
    CHECK(*size->modulationCurrent() == doctest::Approx(0.25));
    CHECK(mix->model().value == doctest::Approx(base));
    CHECK(mix->model().modulation->minimum == staticMinimum);
    CHECK(mix->model().modulation->maximum == staticMaximum);
    CHECK(engine.commits.empty());

    destination.snapshot.value.effectMixes[0].type =
        static_cast<std::uint8_t>(solstice::preset::EffectType::RoomReverb);
    pumpDestinationMessages(engine, [mix] { return !mix->modulationCurrent().has_value(); });
    CHECK_FALSE(mix->modulationCurrent().has_value());

    destination.snapshot.value.effectMixes[0].type =
        static_cast<std::uint8_t>(solstice::preset::EffectType::BigReverb);
    pumpDestinationMessages(engine, [mix] { return mix->modulationCurrent().has_value(); });
    REQUIRE(mix->modulationCurrent().has_value());
    destination.current = solstice::synth::LiveDestinationStamp { 4, 1 };
    pumpDestinationMessages(engine, [mix] { return !mix->modulationCurrent().has_value(); });
    CHECK_FALSE(mix->modulationCurrent().has_value());
    CHECK_FALSE(size->modulationCurrent().has_value());

    destination.current = solstice::synth::LiveDestinationStamp { 4, 0 };
    pumpDestinationMessages(engine, [mix] { return mix->modulationCurrent().has_value(); });
    REQUIRE(mix->modulationCurrent().has_value());
    destination.snapshot.value.effectMixes[0].mix.reset();
    pumpDestinationMessages(engine, [mix] { return !mix->modulationCurrent().has_value(); });
    CHECK_FALSE(mix->modulationCurrent().has_value());

    destination.current.reset();
    destination.snapshot.value.effectMixes[0].mix = 0.8F;
    pumpDestinationMessages(engine, [mix] { return !mix->modulationCurrent().has_value(); });
    CHECK_FALSE(mix->modulationCurrent().has_value());
    CHECK(engine.commits.empty());

    controller.detach();
    std::filesystem::remove(path);
}

TEST_CASE("An open PRISM candidate marks its changes, pins a user edit, and a Changes line focuses the control")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Effects);

    const auto start = controller.session().document();
    auto planned = solstice::preset::planParamValue(*start, "Source 1 Level", "0.5");
    REQUIRE(planned.valid());
    const auto applied = solstice::preset::apply(*start, planned.plan);
    REQUIRE(applied.valid());
    const auto attachment = controller.openCandidate(applied.document);
    REQUIRE(attachment != 0);
    const std::string reason = "PRISM changed this from 50% to 70%. A higher level matches the loudness of the reference.";
    controller.markCandidate(attachment, { { "Source 1 Level", reason } });
    controller.markCandidate(attachment + 1, {});

    const auto notice = [](const ui::ControlModel& model) -> const ui::HelpNotice* {
        if (!model.help)
            return nullptr;
        for (const auto& entry : model.help->notices)
            if (entry.kind == ui::HelpNoticeKind::Prism)
                return &entry;
        return nullptr;
    };

    // The Changes line shows the page of the control and gives the control the focus target. The marker, the
    // tooltip, and the help give the same reason.
    auto* level = controller.focusControl("Source 1 Level");
    REQUIRE(level != nullptr);
    CHECK(view.shell().selectedTab() == ui::EditorTab::Synth);
    CHECK(level->getComponentID() == "Source 1 Level");
    const auto* levelModel = ui::controlModel(*level);
    REQUIRE(levelModel != nullptr);
    CHECK(levelModel->prism == ui::PrismMark::Changed);
    REQUIRE(notice(*levelModel) != nullptr);
    CHECK(notice(*levelModel)->reason == juce::String(reason));
    CHECK(ui::tooltipText(*levelModel->help).contains(juce::String("PRISM. ") + juce::String(reason)));

    // A field on another source selects that source first.
    REQUIRE(controller.focusControl("Source 2 Level") != nullptr);
    CHECK(view.synth().selectedSource() == std::optional<int>(1));

    // A user edit pins the control. Its help says that PRISM keeps it.
    CHECK(controller.pinnedFields().empty());
    static_cast<void>(controller.wiring().control({ "Amp Envelope Release", ui::ControlGesture::Commit, 0.2 }));
    controller.refresh();
    const auto pins = controller.pinnedFields();
    CHECK(std::find(pins.begin(), pins.end(), "Amp Envelope Release") != pins.end());
    auto* release = controller.focusControl("Amp Envelope Release");
    REQUIRE(release != nullptr);
    const auto* releaseModel = ui::controlModel(*release);
    REQUIRE(releaseModel != nullptr);
    CHECK(releaseModel->prism == ui::PrismMark::Pinned);
    REQUIRE(notice(*releaseModel) != nullptr);
    CHECK(notice(*releaseModel)->reason == "You set this. PRISM keeps it.");

    // An unknown field focuses nothing.
    CHECK(controller.focusControl("No Such Field") == nullptr);
    controller.detach();
}