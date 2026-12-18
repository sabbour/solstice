#include <doctest/doctest.h>

#include "GeneratedLayoutContract.h"
#include "components/IconButton.h"
#include "components/ListRow.h"
#include "components/StatusBadge.h"
#include "components/TextLine.h"
#include "editor/PresetBrowserFixture.h"
#include "panels/PresetBrowserPage.h"
#include "shell/AppShell.h"
#include "theme/SolsticeTheme.h"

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

    auto type = text(properties["solstice.control"].toString());
    std::string label = text(properties["solstice.label"].toString());
    if (auto* icon = dynamic_cast<const ui::IconButton*>(&component))
    {
        if (type.empty())
            type = "Icon button";
        if (label.empty())
            label = text(icon->model().label);
    }
    else if (auto* button = dynamic_cast<const juce::Button*>(&component); button != nullptr && label.empty())
        label = text(button->getButtonText());
    else if (label.empty())
        label = text(component.getTitle());

    if (!type.empty())
    {
        result.push_back({ region.region, region.side, label, type });
        return;
    }

    for (const auto* child : component.getChildren())
        collect(*child, region, result);
}

// Groups entries by region in first-appearance order and keeps the first entry for each label and type.
std::map<std::string, std::vector<Entry>> byRegion(const std::vector<Entry>& entries)
{
    std::map<std::string, std::vector<Entry>> result;
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    for (const auto& entry : entries)
        if (seen.insert({ entry.region, entry.label, entry.type }).second)
            result[entry.region].push_back(entry);
    return result;
}

const Rectangle& measured(std::string_view state, std::string_view panelPrefix, std::string_view occurrence)
{
    const auto found = std::find_if(rectangles.begin(), rectangles.end(), [&](const Rectangle& rectangle)
    {
        return rectangle.state == state && rectangle.panel.substr(0, panelPrefix.size()) == panelPrefix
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

juce::Component& find(juce::Component& root, const juce::String& id)
{
    std::vector<juce::Component*> stack { &root };
    while (!stack.empty())
    {
        auto* node = stack.back();
        stack.pop_back();
        if (node->getComponentID() == id)
            return *node;
        for (auto* child : node->getChildren())
            stack.push_back(child);
    }
    FAIL("no component " << text(id));
    return root;
}

ui::ListRow& row(ui::PresetBrowserPage& page, const std::string& id)
{
    return dynamic_cast<ui::ListRow&>(find(page, juce::String::fromUTF8(id.c_str())));
}

gallery::editor::PresetBrowserState state(std::string_view name)
{
    for (auto& candidate : gallery::editor::presetBrowserStates())
        if (candidate.name == name)
            return candidate;
    FAIL("no state " << std::string(name));
    return {};
}

// Shows the browser on the fixed canvas the same way as the app, and records each action.
struct Fixture
{
    explicit Fixture(std::string_view name, double scale = 1.0)
    {
        auto shown = state(name);
        page.setModel(shown.model);
        if (!shown.playlist.empty())
            page.openPlaylist(shown.playlist);
        page.showView(shown.view);
        page.setActionCallback([this](const ui::PresetBrowserPageAction& action) { actions.push_back(action); });
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&page, "PRESETS", nullptr);
        shell.setSize(juce::roundToInt(1461 * scale), juce::roundToInt(972 * scale));
    }

    ~Fixture() { shell.setPage(nullptr, {}); }

    std::vector<std::string> loads() const
    {
        std::vector<std::string> result;
        for (const auto& action : actions)
            if (const auto* library = std::get_if<ui::PresetBrowserAction>(&action))
                if (const auto* load = std::get_if<ui::LoadPreset>(library))
                    result.push_back(load->id);
        return result;
    }

    const std::string& rowId(std::size_t index) const { return page.model().library.rows[index].id; }

    ui::AppShell shell;
    ui::PresetBrowserPage page;
    std::vector<ui::PresetBrowserPageAction> actions;
};

void checkContract(std::string_view stateName, std::initializer_list<std::string_view> states, bool seaboard = false)
{
    CAPTURE(std::string(stateName));
    CAPTURE(seaboard);
    Fixture fixture(stateName);
    if (seaboard)
        fixture.page.setPianoView({ ui::PianoView::SeaboardBlock, ui::seaboardDefaultFirstNote });
    std::vector<Entry> live;
    collect(fixture.page, {}, live);
    const auto actual = byRegion(live);

    std::vector<Entry> rows;
    for (const auto& control : controls)
        if (control.page == "Preset browser" && std::find(states.begin(), states.end(), control.state) != states.end())
            rows.push_back({ std::string(control.region), std::string(control.side), std::string(control.label),
                             std::string(control.type) });
    const auto expected = byRegion(rows);

    REQUIRE(!expected.empty());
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

TEST_CASE("The preset browser controls match the layout contract in each tab and state")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    checkContract("browser", { "All", "Presets", "Selected preset", "Keytracking Piano" });
    checkContract("browser-read-error", { "All", "Presets", "Read error", "Selected preset", "Keytracking Piano" });
    checkContract("playlists", { "All", "Playlists", "Selected preset", "Keytracking Piano" });
    checkContract("edit-playlist", { "All", "Edit playlist", "Selected preset", "Keytracking Piano" });
    checkContract("browser", { "All", "Presets", "Selected preset", "Seaboard Block" }, true);
}

TEST_CASE("The preset browser columns and controls are at the measured bounds at both scales")
{
    juce::ScopedJuceInitialiser_GUI initialiser;

    for (const auto scale : { 1.0, 0.75 })
    {
        CAPTURE(scale);
        Fixture fixture("browser", scale);
        auto& shell = fixture.shell;
        auto& page = fixture.page;
        const auto check = [&](const juce::String& id, std::string_view panel, std::string_view occurrence)
        { checkBounds(shell, find(page, id), measured("Preset browser", panel, occurrence)); };

        check("browser.library", "Header row", "1");
        check("browser.librarySearch", "Header row", "2");
        check("browser.reload", "Header row", "3");
        check("browser.packs", "Soundpack tiles", "1");
        check("browser.promotion", "Soundpack tiles", "2");
        check("browser.filters", "Filters column", "1");
        const std::array<const char*, 7> groups { "TYPE", "ENGINE", "LOCATION", "SOURCE", "INSTRUMENT", "ARTICULATION",
                                                  "TIMBRE" };
        for (std::size_t index = 0; index < groups.size(); ++index)
            check(juce::String("browser.group.") + groups[index], "TYPE, ENGINE", std::to_string(index + 1));
        check("browser.tab.PRESETS", "PRESETS, PLAYLISTS", "1");
        check("browser.tab.PLAYLISTS", "PRESETS, PLAYLISTS", "2");
        check("browser.tab.EDIT PLAYLIST", "PRESETS, PLAYLISTS", "3");
        check("browser.resultsSearch", "List search", "1");
        check("browser.sort", "List search", "2");
        check("browser.favorites", "List search", "3");
        check("browser.random", "List search", "4");
        check("browser.list", "Preset list", "1");
        check("browser.info", "Preset info", "1");
        check("browser.macros", "Preset info", "2");
        check("browser.modeBox", "Preset info", "3");
        CHECK(&page.modeBox() == &find(page, "browser.modeBox"));
        // The audition strip keeps the measured bounds. The view column and the playing surface share it.
        check("browser.footer", "Audition piano", "1");

        page.showView(ui::PresetBrowserView::Playlists);
        checkBounds(shell, find(page, "browser.playlists"), measured("Playlists", "Playlist list", "1"));
    }
}

TEST_CASE("One click on a preset row requests one load, and the loaded row requests nothing")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    auto& page = fixture.page;

    row(page, fixture.rowId(2)).select();
    CHECK(fixture.loads().empty());

    row(page, fixture.rowId(5)).select();
    CHECK(fixture.loads() == std::vector<std::string> { fixture.rowId(5) });
    // The page does not move the highlight. The app moves it after the load.
    CHECK(row(page, fixture.rowId(2)).model().selected);
    CHECK_FALSE(row(page, fixture.rowId(5)).model().selected);

    auto model = page.model();
    model.library.loadedId = fixture.rowId(5);
    page.setModel(model);
    CHECK(row(page, fixture.rowId(5)).model().selected);
    CHECK_FALSE(row(page, fixture.rowId(2)).model().selected);
}

TEST_CASE("Up and Down load the previous or next row, Enter does nothing, and Escape closes with no load")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    auto& page = fixture.page;

    CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(fixture.loads() == std::vector<std::string> { fixture.rowId(3), fixture.rowId(1) });
    // The highlight stays on the loaded preset until the app sends a new model.
    CHECK(row(page, fixture.rowId(2)).model().selected);

    fixture.actions.clear();
    CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(fixture.actions.empty());

    // At the first row, Up does nothing.
    auto model = page.model();
    model.library.loadedId = fixture.rowId(0);
    page.setModel(model);
    CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(fixture.actions.empty());

    CHECK(page.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(fixture.actions.size() == 1);
    CHECK(std::holds_alternative<ui::ClosePresetBrowser>(fixture.actions.front()));
    CHECK(fixture.loads().empty());
}

TEST_CASE("An unreadable row shows its file and error and sends no load, and a play-only row loads")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser-read-error");
    auto& page = fixture.page;
    const auto& rows = page.model().library.rows;
    const auto& brokenId = rows.back().id;

    auto& broken = row(page, brokenId);
    CHECK_FALSE(broken.isEnabled());
    CHECK(broken.model().invalid);
    CHECK(broken.model().title == "Broken Pad.equatorpreset");
    CHECK(broken.model().detail == "The file is not a preset.");
    // A compact row does not draw its detail, so the badge in the row shows the error.
    const auto badges = broken.getChildren();
    const auto badge = std::find_if(badges.begin(), badges.end(),
                                    [](auto* child) { return dynamic_cast<ui::StatusBadge*>(child) != nullptr; });
    REQUIRE(badge != badges.end());
    CHECK((*badge)->isVisible());
    CHECK(static_cast<ui::StatusBadge*>(*badge)->text() == "The file is not a preset.");
    CHECK(broken.getLocalBounds().contains((*badge)->getBounds()));
    broken.select();
    CHECK(fixture.loads().empty());

    // Down from the last readable row skips the unreadable row and does nothing.
    auto model = page.model();
    model.library.loadedId = rows[rows.size() - 2].id;
    page.setModel(model);
    CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fixture.loads().empty());

    Fixture readOnly("read-only");
    auto& playOnly = row(readOnly.page, readOnly.rowId(9));
    CHECK(playOnly.isEnabled());
    CHECK(playOnly.model().statusText == "1.5.0");
    CHECK(playOnly.model().selected);
    row(readOnly.page, readOnly.rowId(0)).select();
    CHECK(readOnly.loads() == std::vector<std::string> { readOnly.rowId(0) });
}

TEST_CASE("A preset row shows the MPE or Standard icon from the stored type and names the type for screen readers")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    auto& page = fixture.page;

    const auto checkType = [&](std::size_t index, ui::Icon icon, const juce::String& label, std::uint32_t ink)
    {
        CAPTURE(index);
        auto& item = row(page, fixture.rowId(index));
        REQUIRE(item.model().marker.has_value());
        CHECK(item.model().marker->icon == icon);
        CHECK(item.model().marker->label == label);
        CHECK(item.model().marker->colour == ink);
        CHECK(item.getDescription().startsWith(label));
        CHECK(item.getTooltip().contains(label));
    };
    checkType(0, ui::Icon::Keys, "MPE preset", ui::tokens::colour::press);
    checkType(1, ui::Icon::StandardKeys, "Standard preset", ui::tokens::colour::glide);

    // The stored type sets the icon, not the name. A row with no stored type shows no icon.
    auto model = page.model();
    model.library.rows[8].type = ui::PresetKind::Standard;
    model.library.rows[0].type.reset();
    page.setModel(model);
    CHECK(model.library.rows[8].name == "Init MPE");
    checkType(8, ui::Icon::StandardKeys, "Standard preset", ui::tokens::colour::glide);
    auto& untyped = row(page, fixture.rowId(0));
    CHECK_FALSE(untyped.model().marker.has_value());
    CHECK_FALSE(untyped.getDescription().contains("MPE preset"));
    CHECK(untyped.getTooltip() == "Afterglow Pad");

    // The play-only row keeps its version badge next to the type.
    Fixture readOnly("read-only");
    CHECK(row(readOnly.page, readOnly.rowId(9)).getDescription().startsWith("MPE preset, 1.5.0"));
}

TEST_CASE("In an open playlist, Up and Down load the previous or next entry in playlist order")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    for (const auto* name : { "playlists", "edit-playlist" })
    {
        CAPTURE(std::string(name));
        Fixture fixture(name);
        auto& page = fixture.page;
        // The live playlist is Echo Bells, Afterglow Pad, Harbor Lead, and Afterglow Pad is loaded.
        REQUIRE(page.model().library.loadedId == fixture.rowId(0));

        CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::upKey)));
        CHECK(fixture.loads() == std::vector<std::string> { fixture.rowId(7), fixture.rowId(4) });

        // Harbor Lead is the last entry, so Down does nothing. Library order would load Init MPE.
        auto model = page.model();
        model.library.loadedId = fixture.rowId(7);
        page.setModel(model);
        fixture.actions.clear();
        CHECK(page.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        CHECK(fixture.loads().empty());
    }
}

TEST_CASE("Escape in the pack filter field shows the pack tiles of the text from before the edit")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    auto& page = fixture.page;
    const auto visibleTiles = [&page]
    {
        auto count = 0;
        for (auto* tile : find(page, "browser.packs").getChildren())
        {
            std::vector<juce::Component*> stack { tile };
            while (!stack.empty())
            {
                auto* node = stack.back();
                stack.pop_back();
                if (auto* button = dynamic_cast<juce::Button*>(node); button != nullptr && button->isVisible() && button->getButtonText().isNotEmpty())
                    ++count;
                for (auto* child : node->getChildren())
                    stack.push_back(child);
            }
        }
        return count;
    };
    const auto all = visibleTiles();
    REQUIRE(all > 1);

    auto& field = find(page, "browser.librarySearch");
    juce::TextEditor* editor = nullptr;
    for (auto* child : field.getChildren())
        if (auto* found = dynamic_cast<juce::TextEditor*>(child))
            editor = found;
    REQUIRE(editor != nullptr);

    editor->insertTextAtCaret("Glass");
    CHECK(visibleTiles() == 1);

    CHECK(editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(editor->getText().isEmpty());
    CHECK(visibleTiles() == all);
}
TEST_CASE("A pack tile shows its cover art, and a pack with no art shows the empty well")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    auto model = fixture.page.model();
    juce::Image art(juce::Image::ARGB, 8, 8, true, juce::SoftwareImageType());
    art.clear(art.getBounds(), juce::Colours::red);
    model.library.packs = { { "Art Pack", art, true }, { "Plain Pack", {}, false } };
    fixture.page.setModel(model);

    const auto wellCentre = [](juce::Component& tile)
    {
        REQUIRE(tile.getWidth() > 0);
        const auto image = tile.createComponentSnapshot(tile.getLocalBounds(), true, 1.0f);
        return image.getPixelAt(tile.getWidth() / 2, tile.getWidth() / 2);
    };
    CHECK(wellCentre(find(fixture.page, "browser.pack.Art Pack")) == juce::Colours::red);
    CHECK(wellCentre(find(fixture.page, "browser.pack.Plain Pack")) != juce::Colours::red);
}

TEST_CASE("A selected Soundpack tile with no library rows says that its files stay outside the library")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    Fixture fixture("browser");
    const auto emptyLabel = [&fixture]() -> ui::TextLine&
    {
        for (auto* child : find(fixture.page, "browser.list").getChildren())
            if (auto* line = dynamic_cast<ui::TextLine*>(child))
                return *line;
        FAIL("no empty label");
        throw;
    };

    auto model = fixture.page.model();
    const auto rows = model.library.rows;
    model.library.query = {};
    model.library.query.collections = { "Cinematic Soundscapes Vol 2" };
    model.library.packs = { { "Cinematic Soundscapes Vol 2", {}, true, { "2f1c" }, 0 } };
    model.library.rows.clear();
    fixture.page.setModel(model);
    auto& label = emptyLabel();
    CHECK(label.isVisible());
    CHECK(label.getText()
          == "Cinematic Soundscapes Vol 2 has no presets in the library. Soundpack files stay outside the library.");
    // The message wraps to two lines and keeps the type size.
    const auto type = ui::font(ui::tokens::type::detail);
    juce::GlyphArrangement wrapped;
    wrapped.addJustifiedText(type, label.getText(), 0.0f, 0.0f, static_cast<float>(label.getWidth()),
                             juce::Justification::centred);
    CHECK(wrapped.getBoundingBox(0, -1, true).getHeight() <= type.getHeight() * 2.0f + 1.0f);
    CHECK(type.getHeight() * 2.0f <= static_cast<float>(label.getHeight()));

    auto both = model;
    both.library.packs.push_back({ "Glass Pack", {}, true, { "9a0b" }, 0 });
    both.library.query.collections.push_back("Glass Pack");
    fixture.page.setModel(both);
    CHECK(label.getText()
          == "The selected packs have no presets in the library. Soundpack files stay outside the library.");

    // Search can hide the rows of a tile that has library rows.
    model.library.packs.front().libraryRows = 2;
    fixture.page.setModel(model);
    CHECK(label.isVisible());
    CHECK(label.getText() == "No presets match the filters.");

    model.library.rows = rows;
    fixture.page.setModel(model);
    CHECK_FALSE(label.isVisible());
}