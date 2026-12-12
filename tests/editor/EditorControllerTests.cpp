#include "EditorController.h"
#include "EditorView.h"

#include <doctest/doctest.h>

#include <juce_gui_basics/juce_gui_basics.h>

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
        const ui::PianoGestureAction&) override { return {}; }
    void resetNotes() override {}
    editor::EngineFeedback feedback() const override { return {}; }
    solstice::synth::LiveOutputSnapshot output() const override { return {}; }
    editor::MpeLayout mpe() const override { return {}; }
    editor::CommitResult setMpe(
        const editor::MpeLayout&) override { return {}; }
    std::uint64_t generation() const noexcept override { return 7; }

    std::vector<editor::DocumentCommit> commits;
    std::vector<std::vector<std::string>> fields;
    std::vector<bool> preserve;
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