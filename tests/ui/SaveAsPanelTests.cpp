#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "editor/SaveAsFixture.h"
#include "panels/PresetTags.h"
#include "panels/SaveAsPanel.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace
{
using namespace solstice;
using namespace solstice::layout_contract;

struct Entry
{
    std::string region;
    std::string side;
    std::string label;
    std::string type;
};

std::string text(const juce::String& value)
{
    return value.toStdString();
}

// Reads the visible controls in tree order. Each region component names the region of the controls under it.
void collect(const juce::Component& component, Entry region, std::vector<Entry>& result)
{
    if (!component.isVisible())
        return;

    const auto& properties = component.getProperties();
    if (properties.contains("solstice.region"))
    {
        region.region = text(properties["solstice.region"].toString());
        region.side = text(properties["solstice.side"].toString());
    }

    const auto type = text(properties["solstice.control"].toString());
    auto label = text(properties["solstice.label"].toString());
    if (auto* button = dynamic_cast<const juce::Button*>(&component); button != nullptr && label.empty())
        label = text(button->getButtonText());

    if (!type.empty())
    {
        result.push_back({ region.region, region.side, label, type });
        return;
    }

    for (const auto* child : component.getChildren())
        collect(*child, region, result);
}

std::map<std::string, std::vector<Entry>> byRegion(const std::vector<Entry>& entries)
{
    std::map<std::string, std::vector<Entry>> result;
    for (const auto& entry : entries)
        result[entry.region].push_back(entry);
    return result;
}

const Rectangle& measured(std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == "Save As" && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix
            && rectangle.occurrence == occurrence;
    });
    REQUIRE_MESSAGE(found != rectangles.end(), std::string(panelPrefix));
    return *found;
}

// Checks the live bounds of a component, read through the canvas transform, against canvas px.
void checkBounds(ui::AppShell& shell, const juce::Component& component, const Rectangle& canvas)
{
    auto* holder = shell.canvas().getParentComponent();
    REQUIRE(holder != nullptr);
    REQUIRE(shell.canvas().isParentOf(&component));
    const auto scale = static_cast<float>(shell.canvasScale());
    const auto area = holder->getLocalArea(&component, component.getLocalBounds().toFloat());
    CAPTURE(text(component.getComponentID() + " " + component.getTitle()));
    CAPTURE(text(area.toString()));
    constexpr float tolerance { 2.0f };
    CHECK(std::abs(area.getX() - static_cast<float>(canvas.x) * scale) <= tolerance);
    CHECK(std::abs(area.getY() - static_cast<float>(canvas.y) * scale) <= tolerance);
    CHECK(std::abs(area.getRight() - static_cast<float>(canvas.x + canvas.width) * scale) <= tolerance);
    CHECK(std::abs(area.getBottom() - static_cast<float>(canvas.y + canvas.height) * scale) <= tolerance);
}

ui::SaveAsModel state(std::string_view name)
{
    for (auto& candidate : gallery::editor::saveAsStates())
        if (candidate.name == name)
            return candidate.model;
    FAIL("no state " << std::string(name));
    return {};
}

// Shows the panel over SYNTH the same way as the app, and records each action.
struct Fixture
{
    explicit Fixture(std::string_view name, double scale = 1.0)
    {
        panel.setModel(state(name));
        panel.setActionCallback([this](const ui::SaveAsAction& action) { actions.push_back(action); });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH");
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
        shell.showModal(&panel, &shell.saveAsButton());
        REQUIRE(shell.modal() == &panel);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    const ui::SaveAsRequest& lastEdit() const
    {
        REQUIRE(!actions.empty());
        const auto* edit = std::get_if<ui::EditSaveAs>(&actions.back());
        REQUIRE(edit != nullptr);
        return edit->request;
    }

    ui::AppShell shell;
    ui::SynthPage synth;
    ui::SaveAsPanel panel;
    std::vector<ui::SaveAsAction> actions;
};

void checkContract(std::string_view stateName, std::string_view contractState)
{
    CAPTURE(std::string(stateName));
    Fixture fixture(stateName);
    std::vector<Entry> live;
    collect(fixture.panel, {}, live);
    const auto actual = byRegion(live);

    std::vector<Entry> rows;
    for (const auto& control : controls)
        if (control.page == "SAVE AS" && (control.state == "All" || control.state == contractState))
            rows.push_back({ std::string(control.region), std::string(control.side), std::string(control.label),
                             std::string(control.type) });
    const auto expected = byRegion(rows);

    REQUIRE(expected.size() == 7);
    CHECK(actual.size() == expected.size());
    for (const auto& [name, entries] : expected)
    {
        CAPTURE(name);
        const auto found = actual.find(name);
        REQUIRE(found != actual.end());
        REQUIRE(found->second.size() == entries.size());
        for (std::size_t index = 0; index < entries.size(); ++index)
        {
            CAPTURE(index);
            CHECK(found->second[index].side == entries[index].side);
            CHECK(found->second[index].label == entries[index].label);
            CHECK(found->second[index].type == entries[index].type);
        }
    }
}
} // namespace

TEST_CASE("The SAVE AS controls match the layout contract for a new name and for an existing name")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    checkContract("preset-save-as", "New name");
    checkContract("preset-save-as-update", "Existing name");
}

TEST_CASE("The SAVE AS parts sit at the measured bounds and the chips fit in their groups at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture("preset-save-as-update", scale);
        auto& shell = fixture.shell;
        auto& panel = fixture.panel;

        checkBounds(shell, panel.tagColumn(), measured("Tag column", "1"));
        checkBounds(shell, panel.header(), measured("Tag column", "2"));
        for (std::size_t group = 0; group < 5; ++group)
            checkBounds(shell, panel.group(group), measured("TYPE", std::to_string(group + 1)));
        checkBounds(shell, panel.nameField(), measured("Name field", "1"));
        checkBounds(shell, panel.descriptionField(), measured("Name field", "2"));
        checkBounds(shell, panel.cancelButton(), measured("Cancel", "1"));
        checkBounds(shell, panel.saveButton(), measured("Cancel", "2"));

        // The multiline well fills the measured description.
        CHECK(panel.descriptionField().wellBounds() == panel.descriptionField().getLocalBounds());

        for (std::size_t group = 0; group < 5; ++group)
        {
            auto& area = panel.group(group);
            CAPTURE(text(area.getComponentID()));
            for (const auto* child : area.getChildren())
                CHECK(area.getLocalBounds().contains(child->getBounds()));
        }
    }
}

TEST_CASE("SAVE AS shows the tags, the type, and the target of the view model")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("preset-save-as");
    auto& panel = fixture.panel;
    const auto model = state("preset-save-as");

    CHECK(panel.nameField().text() == "Night Keys Copy");
    CHECK(panel.descriptionField().text() == juce::String(model.request.description));
    CHECK(panel.targetLine().getText() == juce::String(model.target.u8string()));
    CHECK(panel.typeChip(ui::SaveAsPresetType::Mpe).isSelected());
    CHECK_FALSE(panel.typeChip(ui::SaveAsPresetType::Standard).isSelected());
    CHECK_FALSE(panel.autoDetect().model().enabled);

    std::set<std::string> selected;
    for (std::size_t group = 0; group < ui::preset_tags::groups.size(); ++group)
    {
        const auto& tags = ui::preset_tags::groups[group];
        for (std::size_t index = 0; index < tags.count; ++index)
        {
            const auto label = juce::String(tags.labels[index].data(), tags.labels[index].size());
            auto* chip = panel.tagChip(group, label);
            REQUIRE(chip != nullptr);
            if (chip->isSelected())
                selected.insert(text(label));
        }
    }
    CHECK(selected == std::set<std::string>(model.request.tags.begin(), model.request.tags.end()));

    CHECK(panel.saveButton().getButtonText() == "Save As");
    CHECK_FALSE(panel.warningLine().isVisible());
    CHECK_FALSE(panel.errorLine().isVisible());

    auto update = state("preset-save-as-update");
    update.error = "The destination exists.";
    panel.setModel(update);
    CHECK(panel.saveButton().getButtonText() == "Update");
    CHECK(panel.warningLine().isVisible());
    CHECK(panel.errorLine().isVisible());
    CHECK(panel.errorLine().getText() == "The destination exists.");
}

TEST_CASE("SAVE AS sends one typed action for each chip, field, and button and does not close itself")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("preset-save-as");
    auto& panel = fixture.panel;
    auto& actions = fixture.actions;

    CHECK(fixture.shell.focusedControl() == &panel.nameField());

    panel.typeChip(ui::SaveAsPresetType::Standard).clicked();
    CHECK(fixture.lastEdit().type == ui::SaveAsPresetType::Standard);

    // Sharp is in ARTICULATION and in TIMBRE. The file keeps one flat tag list, so the label shows one time.
    auto* sharp = panel.tagChip(2, "Sharp");
    REQUIRE(sharp != nullptr);
    sharp->clicked();
    auto tags = fixture.lastEdit().tags;
    CHECK(std::count(tags.begin(), tags.end(), "Sharp") == 1);

    auto* keys = panel.tagChip(1, "Keys");
    REQUIRE(keys != nullptr);
    keys->clicked();
    tags = fixture.lastEdit().tags;
    CHECK(std::find(tags.begin(), tags.end(), "Keys") == tags.end());

    panel.saveButton().onClick();
    const auto* submit = std::get_if<ui::SubmitSaveAs>(&actions.back());
    REQUIRE(submit != nullptr);
    CHECK(submit->mode == ui::SaveAsMode::SaveAs);
    CHECK(submit->request.name == "Night Keys Copy");

    panel.cancelButton().onClick();
    CHECK(std::holds_alternative<ui::CancelSaveAs>(actions.back()));
    const auto count = actions.size();
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(actions.size() == count + 1);
    CHECK(std::holds_alternative<ui::CancelSaveAs>(actions.back()));

    // The panel does not close itself. The owner closes the modal after it applies the action.
    CHECK(fixture.shell.modal() == &panel);
}
