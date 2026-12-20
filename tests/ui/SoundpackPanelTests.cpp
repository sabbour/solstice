#include <doctest/doctest.h>

#include "components/Checkbox.h"
#include "components/ComboBox.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/PathField.h"
#include "components/SegmentedSelector.h"
#include "components/TextField.h"
#include "panels/InstallConfirmation.h"
#include "panels/InstallTarget.h"
#include "panels/PackDetails.h"
#include "panels/PresetList.h"
#include "panels/SoundpackLibrary.h"
#include "shell/AppShell.h"

#include <stdexcept>
#include <vector>

namespace
{
using namespace solstice::ui;

juce::MouseEvent click(juce::Component& component, juce::Component& eventComponent)
{
    const auto centre = component.getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             centre,
             juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &eventComponent,
             &eventComponent,
             now,
             centre,
             now,
             1,
             false };
}

template <typename Type>
Type* find(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        if (auto* match = dynamic_cast<Type*>(&root))
            return match;

    for (auto* child : root.getChildren())
        if (auto* match = find<Type>(*child, id))
            return match;

    return nullptr;
}

template <typename Type>
Type& require(juce::Component& root, const juce::String& id)
{
    auto* match = find<Type>(root, id);
    REQUIRE_MESSAGE(match != nullptr, "No component with ID " << id);
    return *match;
}

int visibleRows(juce::Component& root)
{
    auto count = 0;

    for (auto* child : root.getChildren())
        if (dynamic_cast<ListRow*>(child) != nullptr && child->isVisible())
            ++count;

    return count;
}

std::vector<PresetItem> presets()
{
    return { { "a", "Airglass Pluck", "a3f6c9e4b2d7816f9c3e4d7a1e5c2b6f", PresetType::Mpe, true },
             { "b", "Lumen Pad", "c1e8f7a4d2b6c9f0e3a5d8c2b7e9f1a4", PresetType::Mpe, false },
             { "c", "Lumen Pad", "4f2a9c7d8e5b1c6f3a09d7e4c2b6f8a1", PresetType::Standard, false },
             { "d", "Tidal Bass", "6e4d2b9c7f3a1e8d5c0b7a9f2c6d4e8b", PresetType::Standard, true } };
}

PresetListModel presetModel(juce::String search = {})
{
    PresetListModel model;
    model.id = "presets";
    model.packId = "starter";
    model.presets = presets();
    model.searchText = std::move(search);
    return model;
}

SoundpackLibraryModel libraryModel()
{
    SoundpackLibraryModel model;
    model.id = "library";
    model.packs = { { "glass", "Glass Motion", 3, 2, PackStatus::Installed, false },
                    { "starter", "Solstice Starter", 3, 2, PackStatus::Valid, true },
                    { "night", "Night Keys", 1, 0, PackStatus::Installing, true } };
    model.activePackId = "starter";
    return model;
}

InstallTargetModel readyTarget()
{
    InstallTargetModel model;
    model.id = "target";
    model.destination = "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks";
    model.selectedPackIds = { "starter", "night" };
    model.validation = { { "uuids", StatusTone::Success, "Unique UUIDs", {}, "OK", false } };
    return model;
}

template <typename Event>
struct Recorder
{
    std::vector<Event> events;

    std::function<void(const Event&)> callback()
    {
        return [this](const Event& event) { events.push_back(event); };
    }
};

template <typename Type>
int count(juce::Component& root)
{
    auto total = dynamic_cast<Type*>(&root) != nullptr ? 1 : 0;

    for (auto* child : root.getChildren())
        total += count<Type>(*child);

    return total;
}

FieldEditor& editorOf(TextField& field)
{
    for (auto* child : field.getChildren())
        if (auto* editor = dynamic_cast<FieldEditor*>(child))
            return *editor;

    FAIL("The text field has no editor.");
    throw std::logic_error("unreachable");
}

// The editor is not on the desktop in a test, so the test calls the focus handlers directly.
void type(FieldEditor& editor, const juce::String& text)
{
    if (!editor.isReadOnly())
        editor.focusGained(juce::Component::focusChangedByTabKey);

    for (const auto character : text)
        editor.keyPressed(juce::KeyPress(static_cast<int>(character), {}, character));
}

// Returns the Tab position of a component or of its first focusable child. -1 means no Tab stop.
int focusPosition(const std::vector<juce::Component*>& order, juce::Component& component)
{
    for (std::size_t index = 0; index < order.size(); ++index)
        if (order[index] == &component || component.isParentOf(order[index]))
            return static_cast<int>(index);

    return -1;
}

PackDetailsModel detailsModel()
{
    PackDetailsModel model;
    model.id = "details";
    model.packId = "starter";
    model.draftRevision = 7;
    model.name = "Solstice Starter";
    model.manifestId = "com.solstice.starter";
    model.version = "1.0.0";
    model.author = "Solstice";
    model.description = "Ambient sounds";
    model.canSave = true;
    return model;
}

PlannedPack plannedPack(const char* id, const char* name, PlannedAction action)
{
    PlannedPack pack;
    pack.packId = id;
    pack.revision = 3;
    pack.name = name;
    pack.mpeCount = 3;
    pack.standardCount = 2;
    pack.manifestId = juce::String("com.solstice.") + id;
    pack.version = "1.1.0";
    pack.action = action;
    pack.installPath = juce::String("Soundpacks\\") + name;
    pack.installedVersion = "1.0.0";
    pack.backupPath = juce::String("C:\\Users\\Public\\Documents\\ROLI\\.solstice-soundpacks\\backups\\") + name;
    return pack;
}

InstallConfirmationModel confirmationModel()
{
    InstallConfirmationModel model;
    model.id = "confirm";
    model.previewId = "preview-1";
    model.target = "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks";
    model.packs = { plannedPack("starter", "Solstice Starter", PlannedAction::New),
                    plannedPack("night", "Night Keys", PlannedAction::Replace) };
    model.validation = { "batch", StatusTone::Success, "2 packs valid", {}, "OK", false };
    return model;
}
} // namespace

TEST_CASE("Preset search matches each word in the name or the type")
{
    const auto items = presets();
    CHECK(filterPresets(items, {}) == std::vector<std::size_t> { 0, 1, 2, 3 });
    CHECK(filterPresets(items, "  PAD ") == std::vector<std::size_t> { 1, 2 });
    CHECK(filterPresets(items, "pad standard") == std::vector<std::size_t> { 2 });
    CHECK(filterPresets(items, "mpe") == std::vector<std::size_t> { 0, 1 });
    CHECK(filterPresets(items, "choir").empty());
}

TEST_CASE("A preset list shows the matching rows and an empty text for each empty state")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    list.setModel(presetModel("pad"));
    list.setSize(480, list.preferredHeight());

    CHECK(visibleRows(list) == 2);
    CHECK(list.emptyText().isEmpty());
    CHECK(require<ListRow>(list, "presets.preset.b").isVisible());
    CHECK(require<ListRow>(list, "presets.preset.c").model().detail == "4f2a9c7d8e5b1c6f3a09d7e4c2b6f8a1");

    // Rows that the search hides stay alive and hidden, so they take no focus.
    list.setModel(presetModel("choir"));
    CHECK(visibleRows(list) == 0);
    CHECK(list.emptyText() == "No preset matches the search.");

    auto empty = presetModel();
    empty.presets.clear();
    list.setModel(empty);
    CHECK(list.emptyText() == "This pack has no presets. Select Add From File.");

    empty.packId.clear();
    list.setModel(empty);
    CHECK(list.emptyText() == "Select a pack to show its presets.");
}

TEST_CASE("Preset checks and batch buttons send the pack ID and the visible preset IDs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    Recorder<PresetListEvent> recorder;
    list.setEventCallback(recorder.callback());
    list.setModel(presetModel("pad"));
    list.setSize(480, list.preferredHeight());

    require<ListRow>(list, "presets.preset.b").toggleCheck();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PresetAction::Check);
    CHECK(recorder.events[0].packId == "starter");
    CHECK(recorder.events[0].presetIds == juce::StringArray { "b" });
    CHECK(recorder.events[0].checked);

    // A click on the row toggles the check, because a preset has no active state.
    require<ListRow>(list, "presets.preset.b").select();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].checked);

    // Select All changes only the visible unchecked rows. "a" and "d" are hidden by the search.
    list.selectAllVisible();
    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[2].presetIds == juce::StringArray { "b", "c" });
    CHECK(recorder.events[2].checked);

    // No visible row is checked, so Clear is disabled and sends nothing.
    CHECK_FALSE(require<juce::Button>(list, "presets.clear").isEnabled());
    list.clearVisible();
    CHECK(recorder.events.size() == 3);

    list.setModel(presetModel());
    list.clearVisible();
    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[3].presetIds == juce::StringArray { "a", "d" });
    CHECK_FALSE(recorder.events[3].checked);

    list.requestAddFromFile();
    REQUIRE(recorder.events.size() == 5);
    CHECK(recorder.events[4].action == PresetAction::AddFromFile);
    CHECK(recorder.events[4].packId == "starter");
}

TEST_CASE("One checkbox click on a preset row sends one check action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    Recorder<PresetListEvent> recorder;
    list.setEventCallback(recorder.callback());
    list.setModel(presetModel());
    list.setSize(480, list.preferredHeight());

    auto& row = require<ListRow>(list, "presets.preset.b");
    auto* checkbox = dynamic_cast<juce::Button*>(row.getChildComponent(0));
    REQUIRE(checkbox != nullptr);
    checkbox->onClick();
    row.mouseUp(click(row, *checkbox));

    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PresetAction::Check);
    CHECK(recorder.events[0].presetIds == juce::StringArray { "b" });
    CHECK(recorder.events[0].checked);
}

TEST_CASE("The type selector of a row sends SetType with MPE or Standard")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    Recorder<PresetListEvent> recorder;
    list.setEventCallback(recorder.callback());
    list.setModel(presetModel());
    list.setSize(480, list.preferredHeight());

    auto& mpe = require<SegmentedSelector>(list, "presets.type.b");
    CHECK(mpe.model().value == 0.0);
    CHECK(mpe.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PresetAction::SetType);
    CHECK(recorder.events[0].packId == "starter");
    CHECK(recorder.events[0].presetIds == juce::StringArray { "b" });
    CHECK(recorder.events[0].type == PresetType::Standard);

    auto& standard = require<SegmentedSelector>(list, "presets.type.c");
    CHECK(standard.model().value == 1.0);
    CHECK(standard.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].presetIds == juce::StringArray { "c" });
    CHECK(recorder.events[1].type == PresetType::Mpe);
}

TEST_CASE("Tab moves through the preset list from the search to each row and then its type")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    list.setModel(presetModel());
    list.setSize(480, list.preferredHeight());

    const auto order = juce::KeyboardFocusTraverser().getAllComponents(&list);
    const auto position = [&order](juce::Component& component)
    {
        for (std::size_t index = 0; index < order.size(); ++index)
            if (order[index] == &component || component.isParentOf(order[index]))
                return static_cast<int>(index);

        return -1;
    };

    const auto search = position(require<juce::Component>(list, "presets.search"));
    const auto addFromFile = position(require<juce::Component>(list, "presets.addFromFile"));
    const auto rowA = position(require<ListRow>(list, "presets.preset.a"));
    const auto typeA = position(require<SegmentedSelector>(list, "presets.type.a"));
    const auto rowB = position(require<ListRow>(list, "presets.preset.b"));
    CHECK(search == 0);
    CHECK(search < addFromFile);
    CHECK(addFromFile < rowA);
    CHECK(rowA + 1 == typeA);
    CHECK(typeA + 1 == rowB);
}

TEST_CASE("A disabled preset list sends no event")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PresetList list;
    Recorder<PresetListEvent> recorder;
    list.setEventCallback(recorder.callback());
    auto model = presetModel();
    model.enabled = false;
    list.setModel(model);

    require<ListRow>(list, "presets.preset.b").toggleCheck();
    require<SegmentedSelector>(list, "presets.type.b").keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    list.selectAllVisible();
    list.requestAddFromFile();
    CHECK(recorder.events.empty());
    CHECK_FALSE(require<juce::Button>(list, "presets.addFromFile").isEnabled());
}

TEST_CASE("Pack status gives one text and tone for each state")
{
    CHECK(packStatusText(PackStatus::Draft) == "Draft");
    CHECK(packStatusText(PackStatus::Valid) == "Valid");
    CHECK(packStatusText(PackStatus::Invalid) == "Invalid");
    CHECK(packStatusText(PackStatus::Installing) == "Installing");
    CHECK(packStatusText(PackStatus::Installed) == "Installed");
    CHECK(packStatusText(PackStatus::Failed) == "Failed");
    CHECK(packStatusTone(PackStatus::Invalid) == StatusTone::Error);
    CHECK(packStatusTone(PackStatus::Failed) == StatusTone::Error);
    CHECK(packStatusTone(PackStatus::Installing) == StatusTone::Information);
    CHECK(packStatusTone(PackStatus::Installed) == StatusTone::Success);
}

TEST_CASE("Library rows and buttons send the right pack IDs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SoundpackLibrary library;
    Recorder<LibraryEvent> recorder;
    library.setEventCallback(recorder.callback());
    library.setModel(libraryModel());
    library.setSize(360, library.preferredHeight());

    CHECK(checkedPackIds(library.model()) == juce::StringArray { "starter", "night" });
    CHECK(require<ListRow>(library, "library.pack.starter").model().selected);
    CHECK_FALSE(require<ListRow>(library, "library.pack.glass").model().selected);
    CHECK(require<ListRow>(library, "library.pack.night").model().busy);

    require<ListRow>(library, "library.pack.glass").toggleCheck();
    require<ListRow>(library, "library.pack.glass").select();
    require<IconButton>(library, "library.duplicate").press();
    require<IconButton>(library, "library.delete").press();
    require<IconButton>(library, "library.new").press();
    require<IconButton>(library, "library.import").press();

    REQUIRE(recorder.events.size() == 6);
    CHECK(recorder.events[0].action == LibraryAction::Check);
    CHECK(recorder.events[0].packId == "glass");
    CHECK(recorder.events[0].checked);
    CHECK(recorder.events[1].action == LibraryAction::Select);
    CHECK(recorder.events[1].packId == "glass");
    CHECK(recorder.events[2].action == LibraryAction::Duplicate);
    CHECK(recorder.events[2].packId == "starter");
    CHECK(recorder.events[3].action == LibraryAction::Delete);
    CHECK(recorder.events[3].packId == "starter");
    CHECK(recorder.events[4].action == LibraryAction::New);
    CHECK(recorder.events[4].packId.isEmpty());
    CHECK(recorder.events[5].action == LibraryAction::Import);
}

TEST_CASE("Duplicate and Delete refuse a missing or installing active pack")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SoundpackLibrary library;
    Recorder<LibraryEvent> recorder;
    library.setEventCallback(recorder.callback());

    auto model = libraryModel();
    model.activePackId = "night";
    CHECK_FALSE(canChangeActivePack(model));
    library.setModel(model);
    require<IconButton>(library, "library.duplicate").press();

    model.activePackId.clear();
    CHECK_FALSE(canChangeActivePack(model));
    library.setModel(model);
    require<IconButton>(library, "library.delete").press();
    CHECK(recorder.events.empty());

    model.packs.clear();
    library.setModel(model);
    CHECK(library.emptyText() == "The library has no packs. Select New or Import.");
}

TEST_CASE("Install Selected is enabled only for a ready target and gives the next step")
{
    auto model = readyTarget();
    CHECK(installReadiness(model).enabled);
    CHECK(installReadiness(model).text == "Solstice backs up each existing pack first.");

    model.policy = CollisionPolicy::Skip;
    CHECK(installReadiness(model).text == "Solstice skips each existing pack.");

    auto failed = readyTarget();
    failed.validation.push_back({ "ids", StatusTone::Error, "Pack ID collision", {}, "Error", false });
    CHECK_FALSE(installReadiness(failed).enabled);
    CHECK(installReadiness(failed).text == "Correct the validation errors.");

    auto warning = readyTarget();
    warning.validation.push_back({ "cover", StatusTone::Warning, "Cover art is small", {}, "Warning", false });
    CHECK(installReadiness(warning).enabled);

    auto badPath = readyTarget();
    badPath.destinationError = "Recovery required for Night Keys.";
    CHECK(installReadiness(badPath).text == "Solve the problem with the target folder.");

    auto noPath = readyTarget();
    noPath.destination = "  ";
    CHECK(installReadiness(noPath).text == "Solstice cannot find the Soundpacks folder.");

    auto none = readyTarget();
    none.selectedPackIds.clear();
    CHECK(installReadiness(none).text == "Select one or more packs.");

    // An install in progress wins over each other rule.
    none.installing = true;
    CHECK_FALSE(installReadiness(none).enabled);
    CHECK(installReadiness(none).text == "Solstice is installing the selected packs.");
}

TEST_CASE("Install Selected sends the selected pack IDs and the target only while enabled")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    Recorder<InstallTargetEvent> recorder;
    target.setEventCallback(recorder.callback());
    target.setModel(readyTarget());
    target.setSize(360, target.preferredHeight());

    auto& button = require<juce::Button>(target, "target.install");
    CHECK(button.isEnabled());
    CHECK(button.getButtonText() == "Install Selected (2)");

    target.installSelected();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == InstallAction::InstallSelected);
    CHECK(recorder.events[0].packIds == juce::StringArray { "starter", "night" });
    CHECK(recorder.events[0].policy == CollisionPolicy::BackUpAndReplace);

    auto blocked = readyTarget();
    blocked.destinationError = "Recovery required for Night Keys.";
    target.setModel(blocked);
    CHECK_FALSE(button.isEnabled());
    CHECK(target.readiness().text == "Solve the problem with the target folder.");
    target.installSelected();
    CHECK(recorder.events.size() == 1);

    auto installing = readyTarget();
    installing.installing = true;
    target.setModel(installing);
    target.installSelected();
    CHECK(recorder.events.size() == 1);
}

TEST_CASE("INSTALL opens ROLI Setup while the install job is running")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    Recorder<InstallTargetEvent> recorder;
    target.setEventCallback(recorder.callback());
    auto model = readyTarget();
    model.installing = true;
    target.setModel(std::move(model));
    target.setSize(360, target.preferredHeight());

    auto& button = require<juce::Button>(target, "target.roli-setup");
    CHECK(button.isEnabled());
    button.onClick();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == InstallAction::OpenRoliSetup);
}

TEST_CASE("INSTALL shows the ROLI folder with the restore steps and opens it while installing")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    Recorder<InstallTargetEvent> recorder;
    target.setEventCallback(recorder.callback());
    auto model = readyTarget();
    model.installing = true;
    model.roliFolder = "D:\\Shared\\Documents\\ROLI";
    target.setModel(model);
    target.setSize(360, target.preferredHeight());

    CHECK(require<TextLine>(target, "target.roli-folder").getText() == "D:\\Shared\\Documents\\ROLI");
    auto& button = require<juce::Button>(target, "target.open-roli-folder");
    CHECK(button.getButtonText() == "Open ROLI folder");
    CHECK(button.isEnabled());
    CHECK(target.getLocalBounds().contains(button.getBounds()));
    bool steps = false;
    for (auto* child : target.getChildren())
        if (auto* line = dynamic_cast<TextLine*>(child))
            steps = steps || (line->getText().contains("contents of the extracted backup")
                              && line->getText().contains("Equator2 and Soundpacks"));
    CHECK(steps);

    button.onClick();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == InstallAction::OpenRoliFolder);
}

TEST_CASE("Pack details send Select Image and Crop with the pack ID")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());

    PackDetailsModel model;
    model.id = "details";
    model.packId = "starter";
    model.name = "Solstice Starter";
    details.setModel(model);

    // Crop needs cover art.
    CHECK_FALSE(require<juce::Button>(details, "details.crop").isEnabled());
    details.requestCrop();
    details.requestSelectImage();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PackDetailsAction::SelectImage);
    CHECK(recorder.events[0].packId == "starter");

    model.coverArt = juce::Image(juce::Image::ARGB, 4, 4, true);
    details.setModel(model);
    CHECK(require<juce::Button>(details, "details.crop").isEnabled());
    details.requestCrop();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].action == PackDetailsAction::Crop);

    model.packId.clear();
    details.setModel(model);
    details.requestSelectImage();
    CHECK(recorder.events.size() == 2);
}

TEST_CASE("Target shows the resolved root as read-only text and offers no edit or browse action")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    Recorder<InstallTargetEvent> recorder;
    target.setEventCallback(recorder.callback());
    target.setModel(readyTarget());
    target.setSize(360, target.preferredHeight());

    auto& field = require<TextField>(target, "target.destination");
    CHECK(field.model().label == "Target");
    CHECK(field.model().readOnly);
    CHECK(field.text() == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(count<PathField>(target) == 0);
    CHECK(count<IconButton>(target) == count<IconButton>(field));

    // Typing and a commit change nothing and send no event.
    auto& editor = editorOf(field);
    CHECK(editor.isReadOnly());
    type(editor, "X");
    field.commitEdit();
    field.clear();
    CHECK(field.text() == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(recorder.events.empty());

    // A root error shows under Target and blocks Install Selected.
    auto blocked = readyTarget();
    blocked.destinationError = "Recovery required for Night Keys.";
    target.setModel(blocked);
    CHECK(field.model().invalid);
    CHECK(field.model().errorText == "Recovery required for Night Keys.");
}

TEST_CASE("Each pack details field sends its action with the workspace ID and the draft revision")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());
    details.setSize(360, details.preferredHeight());

    struct Field
    {
        const char* id;
        const char* typed;
        PackDetailsAction action;
        const char* text;
    };

    const std::vector<Field> fields { { "details.name", " Two", PackDetailsAction::Rename, "Solstice Starter Two" },
                                      { "details.manifestId", ".two", PackDetailsAction::SetManifestId, "com.solstice.starter.two" },
                                      { "details.version", ".1", PackDetailsAction::SetVersion, "1.0.0.1" },
                                      { "details.author", " Lab", PackDetailsAction::SetAuthor, "Solstice Lab" } };

    for (const auto& field : fields)
    {
        CAPTURE(field.id);
        auto& editor = editorOf(require<TextField>(details, field.id));
        type(editor, field.typed);
        CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        REQUIRE_FALSE(recorder.events.empty());
        CHECK(recorder.events.back().action == field.action);
        CHECK(recorder.events.back().text == field.text);
        CHECK(recorder.events.back().packId == "starter");
        CHECK(recorder.events.back().revision == 7);
    }

    CHECK(recorder.events.size() == fields.size());
}

TEST_CASE("Pack ID and Version show their field errors at the field")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    auto model = detailsModel();
    model.manifestIdError = "Another pack uses this ID.";
    model.versionError = "Use numbers and dots, for example 1.0.0.";
    details.setModel(model);

    CHECK(require<TextField>(details, "details.manifestId").model().invalid);
    CHECK(require<TextField>(details, "details.manifestId").model().errorText == "Another pack uses this ID.");
    CHECK(require<TextField>(details, "details.version").model().invalid);
    CHECK(require<TextField>(details, "details.version").model().errorText == "Use numbers and dots, for example 1.0.0.");
    CHECK_FALSE(require<TextField>(details, "details.name").model().invalid);
    CHECK_FALSE(require<TextField>(details, "details.author").model().invalid);
}

TEST_CASE("Author shows the next active pack after a switch")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());

    auto next = detailsModel();
    next.packId = "night";
    next.name = "Night Keys";
    next.author = "Night Studio";
    details.setModel(next);
    CHECK(require<TextField>(details, "details.author").text() == "Night Studio");

    auto& editor = editorOf(require<TextField>(details, "details.author"));
    type(editor, "s");
    editor.focusLost(juce::Component::focusChangedDirectly);
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].packId == "night");
    CHECK(recorder.events[0].text == "Night Studios");
}

TEST_CASE("Description is a multiline field and sends its line breaks")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());
    details.setSize(360, details.preferredHeight());

    auto& field = require<TextField>(details, "details.description");
    CHECK(field.style() == TextField::Style::Multiline);
    CHECK(field.wellBounds().getHeight() > require<TextField>(details, "details.name").wellBounds().getHeight());

    auto& editor = editorOf(field);
    type(editor, " for keys");
    // Return adds a line break and sends nothing.
    CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(recorder.events.empty());
    type(editor, "Second line");
    editor.focusLost(juce::Component::focusChangedDirectly);

    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PackDetailsAction::SetDescription);
    CHECK(recorder.events[0].text == "Ambient sounds for keys\nSecond line");
    CHECK(recorder.events[0].packId == "starter");
}

TEST_CASE("An assistive tool sets each pack details field and the field commits like typed text")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());
    details.setSize(360, details.preferredHeight());

    struct Field
    {
        const char* id;
        const char* before;
        const char* value;
        PackDetailsAction action;
        const char* text;
    };

    // An assistive tool sends Windows line breaks. Description keeps them as typed line breaks.
    const std::vector<Field> fields {
        { "details.name", "Solstice Starter", "Night Keys", PackDetailsAction::Rename, "Night Keys" },
        { "details.manifestId", "com.solstice.starter", "com.solstice.night", PackDetailsAction::SetManifestId, "com.solstice.night" },
        { "details.version", "1.0.0", "2.0.0", PackDetailsAction::SetVersion, "2.0.0" },
        { "details.author", "Solstice", "Night Studio", PackDetailsAction::SetAuthor, "Night Studio" },
        { "details.description", "Ambient sounds", "Dark keys\r\nSecond line", PackDetailsAction::SetDescription, "Dark keys\nSecond line" }
    };

    for (const auto& field : fields)
    {
        CAPTURE(field.id);
        auto& textField = require<TextField>(details, field.id);
        const auto handler = editorOf(textField).createAccessibilityHandler();
        REQUIRE(handler != nullptr);
        CHECK(handler->getRole() == juce::AccessibilityRole::editableText);
        auto* value = handler->getValueInterface();
        REQUIRE(value != nullptr);
        CHECK_FALSE(value->isReadOnly());
        CHECK(value->getCurrentValueAsString() == field.before);

        const auto count = recorder.events.size();
        value->setValueAsString(field.value);
        REQUIRE(recorder.events.size() == count + 1);
        CHECK(recorder.events.back().action == field.action);
        CHECK(recorder.events.back().text == field.text);
        CHECK(recorder.events.back().packId == "starter");
        CHECK(recorder.events.back().revision == 7);
        CHECK(value->getCurrentValueAsString() == field.text);
        CHECK_FALSE(textField.isDirty());

        // The same value again is not a change, so it sends nothing.
        value->setValueAsString(field.value);
        CHECK(recorder.events.size() == count + 1);
    }

    // The text interface uses the same commit path.
    const auto name = editorOf(require<TextField>(details, "details.name")).createAccessibilityHandler();
    REQUIRE(name->getTextInterface() != nullptr);
    name->getTextInterface()->setText("Glass Keys");
    REQUIRE(recorder.events.size() == fields.size() + 1);
    CHECK(recorder.events.back().action == PackDetailsAction::Rename);
    CHECK(recorder.events.back().text == "Glass Keys");

    // A committed value leaves no open edit, so a pack switch and Save Pack send no second commit.
    auto next = detailsModel();
    next.packId = "night";
    details.setModel(next);
    details.savePack();
    REQUIRE(recorder.events.size() == fields.size() + 2);
    CHECK(recorder.events.back().action == PackDetailsAction::SavePack);
    CHECK(recorder.events.back().packId == "night");
}

TEST_CASE("An assistive tool cannot set a read-only or disabled field")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    Recorder<InstallTargetEvent> targetEvents;
    target.setEventCallback(targetEvents.callback());
    target.setModel(readyTarget());

    auto& destination = require<TextField>(target, "target.destination");
    const auto handler = editorOf(destination).createAccessibilityHandler();
    CHECK(handler->getRole() == juce::AccessibilityRole::staticText);
    auto* value = handler->getValueInterface();
    REQUIRE(value != nullptr);
    CHECK(value->isReadOnly());
    CHECK(handler->getTextInterface()->isReadOnly());
    value->setValueAsString("D:\\Other");
    handler->getTextInterface()->setText("D:\\Other");
    CHECK(destination.text() == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(value->getCurrentValueAsString() == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(targetEvents.events.empty());

    // With no pack, each pack details field is disabled and read-only.
    PackDetails details;
    Recorder<PackDetailsEvent> detailEvents;
    details.setEventCallback(detailEvents.callback());
    details.setModel({});
    const auto name = editorOf(require<TextField>(details, ".name")).createAccessibilityHandler();
    CHECK(name->getValueInterface()->isReadOnly());
    name->getValueInterface()->setValueAsString("Night Keys");
    CHECK(require<TextField>(details, ".name").text().isEmpty());
    CHECK(detailEvents.events.empty());
}

TEST_CASE("Save Pack sends one action for the active revision and is disabled with nothing to save")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());

    auto& save = require<juce::Button>(details, "details.save");
    CHECK(save.getButtonText() == "Save Pack");
    REQUIRE(save.isEnabled());
    save.onClick();
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PackDetailsAction::SavePack);
    CHECK(recorder.events[0].packId == "starter");
    CHECK(recorder.events[0].revision == 7);

    auto saved = detailsModel();
    saved.canSave = false;
    details.setModel(saved);
    CHECK_FALSE(save.isEnabled());
    details.savePack();

    auto none = detailsModel();
    none.packId.clear();
    details.setModel(none);
    CHECK_FALSE(save.isEnabled());
    details.savePack();
    CHECK(recorder.events.size() == 1);
}

TEST_CASE("Tab moves through the pack details and the install target in display order")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    auto withCover = detailsModel();
    withCover.coverArt = juce::Image(juce::Image::ARGB, 4, 4, true);
    details.setModel(withCover);
    details.setSize(360, details.preferredHeight());

    const auto detailsOrder = juce::KeyboardFocusTraverser().getAllComponents(&details);
    std::vector<int> positions;
    for (const auto* id : { "details.name", "details.manifestId", "details.version", "details.author",
                            "details.description", "details.selectImage", "details.crop", "details.save" })
        positions.push_back(focusPosition(detailsOrder, require<juce::Component>(details, id)));

    CAPTURE(positions);
    CHECK(positions.front() == 0);
    for (std::size_t index = 1; index < positions.size(); ++index)
        CHECK(positions[index - 1] < positions[index]);

    InstallTarget target;
    auto model = readyTarget();
    model.progress = { { "starter", "Solstice Starter", PackInstallState::Installed, 1.0, {} } };
    target.setModel(model);
    target.setSize(360, target.preferredHeight());

    const auto targetOrder = juce::KeyboardFocusTraverser().getAllComponents(&target);
    const auto destination = focusPosition(targetOrder, require<TextField>(target, "target.destination"));
    const auto policy = focusPosition(targetOrder, require<ComboBox>(target, "target.policy"));
    const auto install = focusPosition(targetOrder, require<juce::Button>(target, "target.install"));
    CHECK(destination == 0);
    CHECK(destination < policy);
    CHECK(policy < install);
    // The progress rows show results. They take no focus.
    CHECK(focusPosition(targetOrder, require<juce::Component>(target, "target.progress.starter")) == -1);
}

TEST_CASE("Progress rows show the running state, the error result, and the recovery result of each pack")
{
    CHECK(packInstallStateText(PackInstallState::RecoveryRequired) == "Recovery required");
    CHECK(packInstallStateTone(PackInstallState::RecoveryRequired) == StatusTone::Error);
    CHECK(packInstallStateTone(PackInstallState::StageFailed) == StatusTone::Error);
    CHECK(packInstallStateTone(PackInstallState::RolledBack) == StatusTone::Warning);
    CHECK(packInstallStateTone(PackInstallState::Installed) == StatusTone::Success);
    CHECK(isRunningState(PackInstallState::Waiting));
    CHECK(isRunningState(PackInstallState::BackingUp));
    CHECK_FALSE(isRunningState(PackInstallState::RecoveryRequired));

    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallTarget target;
    auto model = readyTarget();
    model.installing = true;
    model.progress = { { "starter", "Solstice Starter", PackInstallState::Installing, 0.6, {} },
                       { "night", "Night Keys", PackInstallState::Waiting, 0.0, {} } };
    target.setModel(model);
    target.setSize(360, target.preferredHeight());

    auto& running = require<juce::Component>(target, "target.progress.starter");
    CHECK(running.getTitle() == "Solstice Starter");
    CHECK(running.getDescription() == "Installing, 60%");
    CHECK(count<ProgressBar>(running) == 1);
    CHECK(running.getChildComponent(1)->isVisible());
    CHECK(require<juce::Component>(target, "target.progress.night").getDescription() == "Waiting");
    CHECK_FALSE(require<juce::Button>(target, "target.install").isEnabled());

    const juce::String busy { "Night Keys.manifest is in use. Close ROLI Studio Player and restart Solstice." };
    model.installing = false;
    model.progress = { { "starter", "Solstice Starter", PackInstallState::StageFailed, 0.0,
                         "Staging failed. The installed pack did not change." },
                       { "night", "Night Keys", PackInstallState::RecoveryRequired, 0.0, busy } };
    target.setModel(model);

    auto& recovery = require<juce::Component>(target, "target.progress.night");
    CHECK(recovery.getDescription() == "Recovery required. " + busy);
    CHECK_FALSE(recovery.getChildComponent(1)->isVisible());
    CHECK(require<juce::Component>(target, "target.progress.starter").getDescription()
          == "Stage error. Staging failed. The installed pack did not change.");

    // A shorter job hides the surplus row.
    model.progress.resize(1);
    target.setModel(model);
    CHECK_FALSE(recovery.isVisible());
}

TEST_CASE("The confirmation needs an approval for each replacement and something to install")
{
    auto model = confirmationModel();
    auto readiness = confirmationReadiness(model);
    CHECK_FALSE(readiness.enabled);
    CHECK(readiness.installCount == 2);
    CHECK(readiness.buttonText == "Install 2 Packs");
    CHECK(readiness.text == "Approve the replacement of Night Keys to continue.");

    model.packs[0].action = PlannedAction::Replace;
    CHECK(confirmationReadiness(model).text == "Approve each replacement to continue.");
    model.packs[0].approved = true;
    CHECK_FALSE(confirmationReadiness(model).enabled);
    model.packs[1].approved = true;
    CHECK(confirmationReadiness(model).enabled);

    auto skips = confirmationModel();
    skips.packs[0].action = PlannedAction::Skip;
    skips.packs[1].action = PlannedAction::Skip;
    readiness = confirmationReadiness(skips);
    CHECK_FALSE(readiness.enabled);
    CHECK(readiness.installCount == 0);
    CHECK(readiness.text == "All selected packs skip an installed pack. Solstice has nothing to install.");

    // A skip next to a new pack still installs the new pack.
    skips.packs[0].action = PlannedAction::New;
    readiness = confirmationReadiness(skips);
    CHECK(readiness.enabled);
    CHECK(readiness.buttonText == "Install 1 Pack");

    auto blocked = confirmationModel();
    blocked.packs[1].approved = true;
    blocked.packs[0].action = PlannedAction::Blocked;
    blocked.packs[0].errorText = "Recovery required at Soundpacks\\Solstice Starter.";
    CHECK_FALSE(confirmationReadiness(blocked).enabled);
    CHECK(confirmationReadiness(blocked).text == "Cancel and correct the packs that cannot install.");
}

TEST_CASE("The confirmation sends approvals, Install with the approved packs, and Cancel")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    InstallConfirmation panel;
    Recorder<ConfirmationEvent> recorder;
    panel.setEventCallback(recorder.callback());
    panel.setModel(confirmationModel());
    panel.setSize(1024, panel.naturalHeight(1024));

    // Only a replacement has an approval checkbox.
    CHECK_FALSE(require<Checkbox>(panel, "confirm.approve.starter").isVisible());
    auto& approve = require<Checkbox>(panel, "confirm.approve.night");
    CHECK(approve.model().label == "Replace Night Keys and keep the backup");
    CHECK(require<juce::Component>(panel, "confirm.pack.night").getDescription().contains(
        "C:\\Users\\Public\\Documents\\ROLI\\.solstice-soundpacks\\backups\\Night Keys"));

    auto& install = panel.installButton();
    CHECK(install.getButtonText() == "Install 2 Packs");
    CHECK_FALSE(install.isEnabled());
    panel.install();
    CHECK(recorder.events.empty());

    CHECK(approve.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == ConfirmationAction::Approve);
    CHECK(recorder.events[0].packId == "night");
    CHECK(recorder.events[0].previewId == "preview-1");
    CHECK(recorder.events[0].approved);

    auto approved = confirmationModel();
    approved.packs[1].approved = true;
    panel.setModel(approved);
    REQUIRE(install.isEnabled());
    install.onClick();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].action == ConfirmationAction::Install);
    CHECK(recorder.events[1].previewId == "preview-1");
    CHECK(recorder.events[1].approvedPackIds == juce::StringArray { "night" });

    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    panel.cancelButton().onClick();
    REQUIRE(recorder.events.size() == 4);
    CHECK(recorder.events[2].action == ConfirmationAction::Cancel);
    CHECK(recorder.events[3].action == ConfirmationAction::Cancel);

    // A blocked row shows its reason and keeps the install button disabled.
    auto blocked = approved;
    blocked.packs[0].action = PlannedAction::Blocked;
    blocked.packs[0].errorText = "Recovery required at Soundpacks\\Solstice Starter.";
    panel.setModel(blocked);
    CHECK_FALSE(install.isEnabled());
    CHECK(require<juce::Component>(panel, "confirm.pack.starter").getDescription().contains(
        "Cannot install. 3 MPE"));
    CHECK(require<juce::Component>(panel, "confirm.pack.starter").getDescription().endsWith(
        "Recovery required at Soundpacks\\Solstice Starter."));
}

TEST_CASE("The confirmation takes the focus at the approval, keeps Tab in the card, and Escape returns the focus")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    AppShell shell;
    InstallTarget target;
    InstallConfirmation panel;
    target.setModel(readyTarget());
    panel.setModel(confirmationModel());
    panel.setEventCallback([&shell](const ConfirmationEvent& event)
    {
        if (event.action == ConfirmationAction::Cancel)
            shell.closeModal();
    });
    target.setEventCallback([&](const InstallTargetEvent&) { shell.showModal(&panel, nullptr); });
    shell.setPage(&target, "INSTALL");
    shell.setBounds(0, 0, 1024, 700);

    auto& opener = require<juce::Button>(target, "target.install");
    target.setEventCallback([&](const InstallTargetEvent&) { shell.showModal(&panel, &opener); });
    target.installSelected();
    REQUIRE(shell.modal() == &panel);
    auto* defaultFocus = panel.createKeyboardFocusTraverser()->getDefaultComponent(&panel);
    REQUIRE(defaultFocus != nullptr);
    CHECK(require<Checkbox>(panel, "confirm.approve.night").isParentOf(defaultFocus));
    CHECK(shell.focusedControl() == defaultFocus);

    const auto order = defaultFocus->createKeyboardFocusTraverser()->getAllComponents(&panel);
    for (auto* component : order)
        CHECK(panel.isParentOf(component));
    const auto approve = focusPosition(order, require<Checkbox>(panel, "confirm.approve.night"));
    const auto cancel = focusPosition(order, panel.cancelButton());
    CHECK(approve < cancel);
    // The disabled install button takes no focus until the user approves the replacement.
    CHECK(focusPosition(order, panel.installButton()) == -1);

    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(shell.modal() == nullptr);
    CHECK(shell.focusedControl() == &opener);
}

TEST_CASE("A pack switch commits an open field edit with the old workspace ID and shows the new pack")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    Recorder<PackDetailsEvent> recorder;
    details.setEventCallback(recorder.callback());
    details.setModel(detailsModel());

    // A click on a library row takes no focus, so the Author editor keeps its edit during the switch.
    auto& author = require<TextField>(details, "details.author");
    auto& editor = editorOf(author);
    type(editor, " Lab");

    auto night = detailsModel();
    night.packId = "night";
    night.draftRevision = 4;
    night.name = "Night Keys";
    night.author = "Night Studio";
    details.setModel(night);

    CHECK(author.text() == "Night Studio");
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].action == PackDetailsAction::SetAuthor);
    CHECK(recorder.events[0].packId == "starter");
    CHECK(recorder.events[0].revision == 7);
    CHECK(recorder.events[0].text == "Solstice Lab");

    // Focus loss after the switch sends nothing, so no edit of Starter goes to Night Keys.
    editor.focusLost(juce::Component::focusChangedDirectly);
    CHECK(recorder.events.size() == 1);
}

TEST_CASE("Save Pack commits an open field edit first and names the revision that the owner sends back")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    PackDetails details;
    std::vector<PackDetailsEvent> events;
    // The owner works like the app: it applies the edit and sends a model with the next revision at once.
    details.setEventCallback([&details, &events](const PackDetailsEvent& event)
    {
        events.push_back(event);

        if (event.action != PackDetailsAction::SetAuthor)
            return;

        auto next = details.model();
        next.author = event.text;
        ++next.draftRevision;
        next.canSave = true;
        details.setModel(next);
    });
    details.setModel(detailsModel());

    type(editorOf(require<TextField>(details, "details.author")), " Lab");
    // A mouse click on Save Pack takes no focus, so the field still holds the edit.
    require<juce::Button>(details, "details.save").onClick();

    REQUIRE(events.size() == 2);
    CHECK(events[0].action == PackDetailsAction::SetAuthor);
    CHECK(events[0].text == "Solstice Lab");
    CHECK(events[0].revision == 7);
    CHECK(events[1].action == PackDetailsAction::SavePack);
    CHECK(events[1].packId == "starter");
    CHECK(events[1].revision == 8);
}
