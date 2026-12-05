#include <doctest/doctest.h>

#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/SegmentedSelector.h"
#include "panels/InstallTarget.h"
#include "panels/PackDetails.h"
#include "panels/PresetList.h"
#include "panels/SoundpackLibrary.h"

#include <vector>

namespace
{
using namespace solstice::ui;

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
    badPath.destinationError = "The folder does not exist.";
    CHECK(installReadiness(badPath).text == "Correct the target folder.");

    auto noPath = readyTarget();
    noPath.destination = "  ";
    CHECK(installReadiness(noPath).text == "Enter a target folder.");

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
    CHECK(recorder.events[0].text == "C:\\Users\\Public\\Documents\\ROLI\\Soundpacks");
    CHECK(recorder.events[0].policy == CollisionPolicy::BackUpAndReplace);

    auto blocked = readyTarget();
    blocked.destinationError = "The folder does not exist.";
    target.setModel(blocked);
    CHECK_FALSE(button.isEnabled());
    CHECK(target.readiness().text == "Correct the target folder.");
    target.installSelected();
    CHECK(recorder.events.size() == 1);

    auto installing = readyTarget();
    installing.installing = true;
    target.setModel(installing);
    require<PathField>(target, "target.destination").requestBrowse();
    target.installSelected();
    CHECK(recorder.events.size() == 1);
}

TEST_CASE("The package preview has the manifest and both preset folders with the checked presets")
{
    const auto nodes = packagePreview("Solstice Starter", presets(), true);
    REQUIRE(nodes.size() == 7);
    CHECK(nodes[0].name == "Solstice Starter\\");
    CHECK(nodes[0].depth == 0);
    CHECK(nodes[1].name == "Solstice Starter.manifest");
    CHECK_FALSE(nodes[1].folder);
    CHECK(nodes[2].name == "CoverArt\\");
    CHECK(nodes[3].name == "Equator2\\Presets\\MPE\\");
    CHECK(nodes[4].name == "Airglass Pluck.equatorpreset");
    CHECK(nodes[4].depth == 2);
    CHECK(nodes[5].name == "Equator2\\Presets\\Standard\\");
    CHECK(nodes[6].name == "Tidal Bass.equatorpreset");

    CHECK(packagePreview("Solstice Starter", {}, false).size() == 4);
    CHECK(packagePreview("  ", presets(), true).empty());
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
