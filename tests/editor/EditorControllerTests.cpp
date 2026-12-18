#include "EditorController.h"
#include "EditorView.h"
#include "components/ComboBox.h"
#include "components/IconButton.h"
#include "components/SeaboardSurface.h"
#include "panels/LowerWorkspace.h"
#include "panels/PresetBrowserPage.h"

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
    editor::CommitResult pianoGesture(
        const ui::PianoGestureAction& action) override
    {
        gestures.push_back(action);
        return {};
    }
    bool pianoReady() const override { return true; }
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
    editor::EngineFeedback feedbackValue;
    std::vector<ui::PianoGestureAction> gestures;
};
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
std::filesystem::path writePreset(const char* name, const std::string& bytes)
{
    const auto path = std::filesystem::temp_directory_path()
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
TEST_CASE("the workspace and the browser share the piano view and range and end local notes before a change")
{
    const juce::ScopedJuceInitialiser_GUI juce;
    RecordingEngine engine;
    editor::EditorController controller(engine, {});
    editor::EditorView view;
    controller.attach(view);
    controller.showPage(ui::EditorTab::Synth);
    auto& workspace = view.workspace();
    auto& browser = view.browser();
    const auto ends = [&engine]
    {
        return std::count_if(engine.gestures.begin(), engine.gestures.end(), [](const ui::PianoGestureAction& action)
                             { return action.phase == ui::PianoGesturePhase::End; });
    };

    // The selector in the workspace selects the Seaboard Block in both locations.
    auto* selector = dynamic_cast<ui::ComboBox*>(workspace.findControl("workspace.piano.view"));
    REQUIRE(selector != nullptr);
    selector->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    CHECK(workspace.pianoView().view == ui::PianoView::SeaboardBlock);
    CHECK(browser.pianoView().view == ui::PianoView::SeaboardBlock);
    CHECK(workspace.seaboard().isVisible());
    CHECK_FALSE(workspace.piano().isVisible());

    // A held note ends once before the octave changes in both locations.
    workspace.seaboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    REQUIRE(engine.gestures.size() == 1);
    CHECK(engine.gestures[0].note == 60);
    auto* up = dynamic_cast<ui::IconButton*>(workspace.findControl("workspace.piano.octave-up"));
    REQUIRE(up != nullptr);
    up->press();
    CHECK(ends() == 1);
    CHECK(workspace.pianoView().firstNote == 60);
    CHECK(browser.pianoView().firstNote == 60);
    CHECK(workspace.seaboard().firstNote() == 60);
    CHECK(browser.seaboard().firstNote() == 60);

    // The browser returns both locations to the piano. Its held note ends once.
    browser.seaboard().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    REQUIRE(engine.gestures.size() == 3);
    browser.setPianoView({ ui::PianoView::SeaboardBlock, 60 });
    browser.releaseNotes();
    CHECK(ends() == 2);
    workspace.setPianoView({ ui::PianoView::Keytracking, 60 });
    browser.setPianoView({ ui::PianoView::Keytracking, 60 });
    CHECK(workspace.piano().isVisible());
    CHECK(ends() == 2);
    // The curve selection stays while the Seaboard Block shows.
    CHECK(workspace.view().keytrackingCurve == 0);
    controller.detach();
}
