#include "EditorViewState.h"
#include "OnboardingState.h"
#include "components/TextField.h"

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

TEST_CASE("Pack metadata edits add a draft revision and Save Pack marks the current revision as saved")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto state = app::makeEditorViewState();
    auto& starter = state.workspace.packs[1];
    REQUIRE(starter.item.id == "starter");
    const auto revision = starter.revision;
    REQUIRE(ui::makeInstallPageModel(state.workspace).details.canSave);

    const auto edit = [&state](ui::PackDetailsAction action, const juce::String& text)
    { return app::applyInstallAction(state, ui::PackDetailsEvent { action, "starter", text, 0 }); };

    CHECK(edit(ui::PackDetailsAction::SetManifestId, "com.solstice.starter2") == app::EditResult::Changed);
    CHECK(edit(ui::PackDetailsAction::SetVersion, "1.2.0") == app::EditResult::Changed);
    CHECK(edit(ui::PackDetailsAction::SetAuthor, "Solstice Lab") == app::EditResult::Changed);
    CHECK(edit(ui::PackDetailsAction::SetDescription, "Line one\nLine two") == app::EditResult::Changed);
    CHECK(edit(ui::PackDetailsAction::Rename, "  ") == app::EditResult::Ignored);
    CHECK(starter.revision == revision + 4);
    CHECK(starter.item.id == "starter");

    const auto model = ui::makeInstallPageModel(state.workspace);
    CHECK(model.details.packId == "starter");
    CHECK(model.details.manifestId == "com.solstice.starter2");
    CHECK(model.details.version == "1.2.0");
    CHECK(model.details.author == "Solstice Lab");
    CHECK(model.details.description == "Line one\nLine two");
    CHECK(model.details.draftRevision == starter.revision);

    // A Save Pack for an old revision changes nothing.
    CHECK(app::applyInstallAction(state, ui::PackDetailsEvent { ui::PackDetailsAction::SavePack, "starter", {}, revision })
          == app::EditResult::Ignored);
    CHECK(ui::makeInstallPageModel(state.workspace).details.canSave);
    CHECK(app::applyInstallAction(state,
                                  ui::PackDetailsEvent { ui::PackDetailsAction::SavePack, "starter", {}, starter.revision })
          == app::EditResult::Changed);
    CHECK_FALSE(ui::makeInstallPageModel(state.workspace).details.canSave);
}
TEST_CASE("A field edit that stores the same trimmed value leaves the saved draft saved")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto state = app::makeEditorViewState();
    ui::InstallPage page;
    // The page is wired as in the app: each action changes the workspace, then the page gets a new model.
    page.setActionCallback([&state, &page](const ui::InstallPageAction& action)
    {
        app::applyInstallAction(state, action);
        page.setModel(ui::makeInstallPageModel(state.workspace));
    });
    page.setModel(ui::makeInstallPageModel(state.workspace));
    page.details().savePack();
    REQUIRE_FALSE(page.details().model().canSave);
    const auto revision = page.details().model().draftRevision;

    ui::TextField* author = nullptr;
    for (auto* child : page.details().getChildren())
        if (child->getComponentID() == "install.details.author")
            author = dynamic_cast<ui::TextField*>(child);
    REQUIRE(author != nullptr);

    ui::FieldEditor* editor = nullptr;
    for (auto* child : author->getChildren())
        if (auto* match = dynamic_cast<ui::FieldEditor*>(child))
            editor = match;
    REQUIRE(editor != nullptr);

    editor->focusGained(juce::Component::focusChangedByTabKey);
    editor->keyPressed(juce::KeyPress(' ', {}, ' '));
    editor->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));

    CHECK(app::applyInstallAction(state, ui::PackDetailsEvent { ui::PackDetailsAction::SetAuthor, "starter", "Solstice ", revision })
          == app::EditResult::Ignored);
    CHECK(page.details().model().draftRevision == revision);
    CHECK_FALSE(page.details().model().canSave);
    CHECK(author->text() == "Solstice");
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
