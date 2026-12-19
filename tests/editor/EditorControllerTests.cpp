#include "EditorController.h"
#include "EditorView.h"
#include "PerformanceSettings.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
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
    editor::CommitResult pianoGesture(
        const ui::PianoGestureAction& action) override
    {
        gestures.push_back(action);
        return {};
    }
    bool pianoReady() const override { return ready; }
    void resetNotes() override {}
    editor::EngineFeedback feedback() const override { return feedbackValue; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    editor::MpeLayout mpe() const override { return {}; }
    editor::CommitResult setMpe(
        const editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override { return 7; }

    std::vector<editor::DocumentCommit> commits;
    std::vector<std::vector<std::string>> fields;
    std::vector<bool> preserve;
    std::vector<ui::PianoGestureAction> gestures;
    editor::EngineFeedback feedbackValue;
    solstice::synth::PerformanceConfig performance;
    solstice::synth::PerformanceActivity activity;
    int performanceWrites { 0 };
    bool ready { false };
};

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
} // namespace

TEST_CASE("controller owns shared session history state and wiring")
{
    RecordingEngine engine;
    editor::EditorController controller(engine, {});

    CHECK(controller.history().revision()
          == controller.session().revision());
    REQUIRE(controller.session().document());
    CHECK_FALSE(controller.state().values.empty());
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
    config.chords.subdivision = 0;
    config.arpeggiator = true;
    config.layers[1] = { 12, 1, 16, solstice::synth::ArpFeel::Straight, 3, 2, solstice::synth::ArpOrder::Up, 75 };
    config.swing = 20;
    config.hold = true;
    config.sync = false;
    config.freeBeatMs = 750;
    config.audioEffects = true;
    config.pads[2] = { solstice::synth::PerformanceEffect::None, 0.25F, 0.75F, true, false };

    const auto settings = editor::performanceSettings(config);
    CHECK(settings.scale == 0);
    CHECK(settings.shapes[0] == 2);
    CHECK(settings.layers[1].fineSubdivision == 3);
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
