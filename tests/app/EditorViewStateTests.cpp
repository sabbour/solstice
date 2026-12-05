#include "EditorViewState.h"
#include "OnboardingState.h"

#include <doctest/doctest.h>

namespace
{
namespace app = solstice::app;
namespace setup = solstice::setup;
namespace ui = solstice::ui;

ui::ControlEvent control(const char* id, ui::ControlGesture gesture, double value)
{
    return { id, gesture, value };
}

setup::SetupReport readyReport()
{
    setup::SetupReport report;
    report.ok = true;
    for (auto& target : report.targets)
    {
        target.state = setup::TargetState::Patched;
        target.backup = setup::BackupState::ValidOriginal;
    }
    report.folders[0] = { "C:\\Users\\Solstice\\Documents\\ROLI\\Equator2\\Presets", setup::FolderState::Ready };
    report.folders[1] = { "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks", setup::FolderState::Ready };
    return report;
}
} // namespace

TEST_CASE("A Commit or a Reset marks the editor state unsaved and a Preview does not")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto state = app::makeEditorViewState();
    const auto* level = ui::findControl("Preset Level");
    REQUIRE(level != nullptr);
    CHECK(state.values.at("Preset Level") == level->fixtureValue);
    CHECK_FALSE(state.unsaved);

    CHECK(app::applyControl(state, control("Preset Level", ui::ControlGesture::Preview, 0.2)) == app::EditResult::Ignored);
    CHECK(app::applyControl(state, control("Preset Level", ui::ControlGesture::Cancel, 0.2)) == app::EditResult::Ignored);
    CHECK(state.values.at("Preset Level") == level->fixtureValue);
    CHECK_FALSE(state.unsaved);

    CHECK(app::applyControl(state, control("Preset Level", ui::ControlGesture::Commit, 0.2)) == app::EditResult::Changed);
    CHECK(state.values.at("Preset Level") == 0.2);
    CHECK(state.unsaved);

    auto reset = app::makeEditorViewState();
    CHECK(app::applyControl(reset, control("Voice Count", ui::ControlGesture::Reset, 16.0)) == app::EditResult::Changed);
    CHECK(reset.unsaved);

    auto unknown = app::makeEditorViewState();
    CHECK(app::applyControl(unknown, control("No Such Control", ui::ControlGesture::Commit, 1.0)) == app::EditResult::Ignored);
    CHECK_FALSE(unknown.unsaved);
}

TEST_CASE("SYNTH structure edits change the fixture models and mark the state unsaved")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto state = app::makeEditorViewState();
    REQUIRE_FALSE(state.synth.modulation.connections.empty());
    const auto connection = state.synth.modulation.connections.front().id;

    const ui::ControlEvent weight { connection + ".weight", ui::ControlGesture::Commit, -0.5 };
    CHECK(app::applySynthAction(state, weight) == app::EditResult::Changed);
    CHECK(state.synth.modulation.connections.front().weight == -0.5);
    CHECK(state.synth.modulation.modified);

    auto curves = app::makeEditorViewState();
    const auto curve = curves.synth.keytracking.front().id;
    const ui::NodeEvent preview { curve, 0, ui::ControlGesture::Preview, { 0.0, 0.4 } };
    CHECK(app::applySynthAction(curves, preview) == app::EditResult::Ignored);
    CHECK_FALSE(curves.unsaved);

    const ui::NodeEvent commit { curve, 0, ui::ControlGesture::Commit, { 0.0, 0.4 } };
    CHECK(app::applySynthAction(curves, commit) == app::EditResult::Changed);
    CHECK(curves.synth.keytracking.front().points.front().y == 0.4);
    CHECK(curves.synth.keytrackingModified);
    CHECK(curves.unsaved);

    const ui::XyEvent pad { curves.synth.macroPad.id, ui::ControlGesture::Commit, 0.7, 0.2 };
    CHECK(app::applySynthAction(curves, pad) == app::EditResult::Changed);
    CHECK(curves.synth.macroPad.x == 0.7);
}

TEST_CASE("Soundpack actions change only the in-memory workspace")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto state = app::makeEditorViewState();
    const auto packs = state.workspace.packs.size();
    REQUIRE(state.workspace.activePackId == "starter");

    CHECK(app::applyInstallAction(state, ui::LibraryEvent { ui::LibraryAction::Duplicate, "starter" })
          == app::EditResult::Changed);
    REQUIRE(state.workspace.packs.size() == packs + 1);
    const auto& copy = state.workspace.packs.back();
    CHECK(copy.item.name == "Solstice Starter Copy");
    CHECK(copy.item.id != "starter");
    CHECK(copy.presets.size() == state.workspace.packs[1].presets.size());
    CHECK(state.workspace.activePackId == copy.item.id);

    CHECK(app::applyInstallAction(state, ui::LibraryEvent { ui::LibraryAction::Import, {} }) == app::EditResult::Changed);
    CHECK(state.workspace.packs.back().item.name == "Imported Pack");

    CHECK(app::applyInstallAction(state, ui::LibraryEvent { ui::LibraryAction::Delete, state.workspace.activePackId })
          == app::EditResult::Changed);
    CHECK(state.workspace.packs.size() == packs + 1);
    CHECK(state.workspace.activePackId == state.workspace.packs.back().item.id);

    // Phase 2 installs nothing, so Install Selected leaves the workspace as it is.
    CHECK(app::applyInstallAction(state, ui::InstallTargetEvent {}) == app::EditResult::Ignored);
    CHECK_FALSE(state.unsaved);
}

TEST_CASE("The editor gate opens only when both targets are patched and both folders are ready")
{
    const auto ready = readyReport();
    CHECK(app::canEnterEditor(app::makeOnboardingViewModel(ready)));

    auto unpatched = ready;
    unpatched.targets[1].state = setup::TargetState::Original;
    CHECK_FALSE(app::canEnterEditor(app::makeOnboardingViewModel(unpatched)));

    auto unsupported = ready;
    unsupported.targets[0].state = setup::TargetState::Unsupported;
    CHECK_FALSE(app::canEnterEditor(app::makeOnboardingViewModel(unsupported)));

    auto missingFolder = ready;
    missingFolder.folders[1].state = setup::FolderState::Missing;
    CHECK_FALSE(app::canEnterEditor(app::makeOnboardingViewModel(missingFolder)));
}
