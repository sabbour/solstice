#include <doctest/doctest.h>

#include "components/ComboBox.h"
#include "panels/ContentBrowser.h"
#include "panels/SourceCard.h"

#include <variant>
#include <vector>

namespace
{
using namespace solstice::ui;

ContentItem item(const char* name, const char* category, ContentOrigin origin, const char* pack = "",
                 const char* path = "", bool available = true)
{
    return { name, category, pack, origin, path, available };
}

// Six wavetables from each origin and one stored name with no file.
ContentBrowserModel browserFixture()
{
    ContentBrowserModel model;
    model.source = 2;
    model.kind = ContentKind::Wavetable;
    model.items = { item("Sine", "Single Cycle", ContentOrigin::BuiltIn),
                    item("Digi Wow", "Digital", ContentOrigin::Factory, "", "C:\\Factory\\Digi Wow.wav"),
                    item("Analog Pad", "Analog", ContentOrigin::Factory, "", "C:\\Factory\\Analog Pad.wav"),
                    item("Nylon Guitar", "Keys", ContentOrigin::Soundpack, "Chillwave Drifting", "C:\\Packs\\Nylon.wav"),
                    item("Mellow Keys", "Keys", ContentOrigin::Soundpack, "Night Keys", "C:\\Packs\\Mellow.wav"),
                    item("My Wave", "", ContentOrigin::User, "", "C:\\User\\My Wave.wav"),
                    item("Lost Table", "", ContentOrigin::Stored, "", "", false) };
    model.current = 1;
    model.userFolder = "C:\\User";
    return model;
}

std::vector<juce::String> shownNames(const ContentBrowser& browser)
{
    std::vector<juce::String> names;
    for (const auto index : browser.shownItems())
        names.push_back(browser.model().items[static_cast<std::size_t>(index)].name);
    return names;
}

juce::TextEditor* findEditor(juce::Component& component)
{
    for (auto* child : component.getChildren())
    {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            return editor;
        if (auto* found = findEditor(*child))
            return found;
    }
    return nullptr;
}

void typeSearch(ContentBrowser& browser, const juce::String& text)
{
    auto* editor = findEditor(browser.searchField());
    REQUIRE(editor != nullptr);
    editor->selectAll();
    editor->insertTextAtCaret(text);
}
} // namespace

TEST_CASE("The content browser filters by origin, Soundpack, category, and search")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ContentBrowser browser;
    browser.setModel(browserFixture());
    browser.reset();

    // The loaded Factory item selects FACTORY. Single Cycle comes first, then the other categories in order.
    CHECK(browser.filter() == ContentFilter::Factory);
    CHECK(browser.filterTab(1).model().selected);
    CHECK(browser.shownCategories() == juce::StringArray { "Single Cycle", "Analog", "Digital" });
    CHECK(browser.shownPacks().isEmpty());
    CHECK(shownNames(browser) == std::vector<juce::String> { "Analog Pad", "Digi Wow", "Sine" });
    CHECK(browser.itemRow(1).getToggleState());
    CHECK(browser.pathText() == "C:\\Factory\\Digi Wow.wav");

    // A category click filters the items, and a second click clears it.
    browser.categoryRow(2).onClick();
    CHECK(browser.category() == "Digital");
    CHECK(shownNames(browser) == std::vector<juce::String> { "Digi Wow" });
    browser.categoryRow(2).onClick();
    CHECK(browser.category().isEmpty());
    CHECK(browser.shownItems().size() == 3);

    // A second click on the selected tab shows each origin, the stored item too.
    browser.filterTab(1).select();
    CHECK(browser.filter() == ContentFilter::All);
    CHECK(browser.shownItems().size() == 7);

    // SOUNDPACKS lists the Soundpack names. A Soundpack click shows only its items.
    browser.filterTab(0).select();
    CHECK(browser.filter() == ContentFilter::Soundpacks);
    CHECK(browser.shownPacks() == juce::StringArray { "Chillwave Drifting", "Night Keys" });
    CHECK(browser.shownCategories() == juce::StringArray { "Keys" });
    browser.packRow(1).onClick();
    CHECK(browser.pack() == "Night Keys");
    CHECK(shownNames(browser) == std::vector<juce::String> { "Mellow Keys" });
    browser.packRow(1).onClick();
    CHECK(browser.shownItems().size() == 2);

    // USER shows the user folder in the footer.
    browser.filterTab(2).select();
    CHECK(shownNames(browser) == std::vector<juce::String> { "My Wave" });
    CHECK(browser.pathText() == "C:\\User");

    // The search finds the name, the Soundpack, and the category with no case, in the selected filter.
    browser.filterTab(2).select();
    typeSearch(browser, "GUITAR");
    CHECK(shownNames(browser) == std::vector<juce::String> { "Nylon Guitar" });
    typeSearch(browser, "night");
    CHECK(shownNames(browser) == std::vector<juce::String> { "Mellow Keys" });
    typeSearch(browser, "digital");
    CHECK(shownNames(browser) == std::vector<juce::String> { "Digi Wow" });

    // A new model keeps the filter and the search.
    auto model = browserFixture();
    model.items.push_back(item("Digital Dream", "Digital", ContentOrigin::User));
    browser.setModel(model);
    CHECK(browser.filter() == ContentFilter::All);
    CHECK(shownNames(browser) == std::vector<juce::String> { "Digi Wow", "Digital Dream" });
}

TEST_CASE("The content browser sends a choice and stays open, and its keys step or close")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ContentBrowser browser;
    std::vector<ContentBrowserAction> actions;
    auto closed = 0;
    browser.setActionCallback([&actions](const ContentBrowserAction& action) { actions.push_back(action); });
    browser.setCloseCallback([&closed] { ++closed; });
    browser.setModel(browserFixture());
    browser.reset();
    browser.filterTab(1).select();

    // All items in name order: Analog Pad, Digi Wow, Lost Table, Mellow Keys, My Wave, Nylon Guitar, Sine.
    browser.itemRow(0).onClick();
    REQUIRE(actions.size() == 1);
    const auto chosen = std::get<ContentEvent>(actions[0]);
    CHECK(chosen.source == 2);
    CHECK(chosen.content == 2);
    CHECK(chosen.kind == ContentKind::Wavetable);
    CHECK(closed == 0);

    // The loaded item and an item that is not available send nothing.
    browser.itemRow(1).onClick();
    CHECK_FALSE(browser.itemRow(2).isEnabled());
    browser.itemRow(2).onClick();
    CHECK(actions.size() == 1);

    // Down goes past the stored item with no file. Up goes to the previous item.
    CHECK(browser.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(actions.size() == 2);
    CHECK(std::get<ContentEvent>(actions[1]).content == 4);
    CHECK(browser.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(actions.size() == 3);
    CHECK(std::get<ContentEvent>(actions[2]).content == 2);

    CHECK(browser.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    CHECK(browser.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    browser.closeButton().press();
    CHECK(closed == 3);

    // Refresh, a file drop, and the folder button send their requests.
    browser.refreshButton().press();
    REQUIRE(actions.size() == 4);
    CHECK(std::get<ContentRefresh>(actions[3]).kind == ContentKind::Wavetable);
    auto& drop = browser.dropTarget();
    CHECK_FALSE(drop.isInterestedInFileDrag({ "C:\\Docs\\notes.txt" }));
    CHECK(drop.isInterestedInFileDrag({ "C:\\Docs\\notes.txt", "C:\\Audio\\Pad.WAV" }));
    drop.filesDropped({ "C:\\Docs\\notes.txt", "C:\\Audio\\Pad.WAV", "C:\\Audio\\Bell.flac" }, 0, 0);
    REQUIRE(actions.size() == 5);
    const auto imported = std::get<ContentImport>(actions[4]);
    CHECK(imported.source == 2);
    CHECK(imported.files == juce::StringArray { "C:\\Audio\\Pad.WAV", "C:\\Audio\\Bell.flac" });
    browser.revealButton().press();
    REQUIRE(actions.size() == 6);
    CHECK(std::get<ContentReveal>(actions[5]).path == "C:\\Factory\\Digi Wow.wav");

    // A built-in item has no file, so the footer shows no path and the folder button is disabled.
    auto model = browserFixture();
    model.current = 0;
    browser.setModel(model);
    CHECK(browser.pathText().isEmpty());
    CHECK_FALSE(browser.revealButton().model().enabled);
}

TEST_CASE("A click on the content name opens the content browser in place of the list")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::Component window;
    window.setSize(tokens::canvas::width, tokens::canvas::height);
    SourceCard row(1);
    window.addAndMakeVisible(row);
    row.setBounds(0, tokens::canvas::leftSources.y, tokens::canvas::sourceRowWidth, tokens::canvas::sourceRowHeight);
    std::vector<SourceCardAction> actions;
    row.setActionCallback([&actions](const SourceCardAction& action) { actions.push_back(action); });

    SourceCardModel model;
    model.values = { { "Source 1 Type", 3.0 }, { "Source 1 Enabled", 1.0 } };
    model.contents = { "Grand Piano", "Lost Strings", "Glass Bell" };
    model.contentAvailable = { true, false, true };
    model.contentItems = { item("Grand Piano", "Keys", ContentOrigin::Factory),
                           item("Lost Strings", "Strings", ContentOrigin::Soundpack, "Night Keys"), {} };
    model.content = 0;
    model.userFolder = "C:\\User\\Samples";
    row.setModel(model);

    row.content().showMenu();
    CHECK(row.content().openMenu() == nullptr);
    auto* browser = row.contentBrowser();
    REQUIRE(browser != nullptr);
    CHECK(browser->isVisible());
    CHECK(browser->getParentComponent() == &window);
    CHECK(browser->model().kind == ContentKind::Instrument);
    CHECK(browser->filter() == ContentFilter::Factory);
    // An item with no row data takes the content name. The flag of the list marks the missing instrument.
    REQUIRE(browser->model().items.size() == 3);
    CHECK(browser->model().items[2].name == "Glass Bell");
    CHECK_FALSE(browser->model().items[1].available);

    browser->filterTab(1).select();
    REQUIRE(shownNames(*browser) == std::vector<juce::String> { "Glass Bell", "Grand Piano", "Lost Strings" });
    browser->itemRow(0).onClick();
    REQUIRE(actions.size() == 1);
    CHECK(std::get<ContentEvent>(actions[0]).content == 2);
    CHECK(std::get<ContentEvent>(actions[0]).kind == ContentKind::Instrument);
    CHECK(row.contentBrowser() == browser);

    // The new model moves the loaded item, and the browser keeps its filter.
    model.content = 2;
    row.setModel(model);
    CHECK(browser->model().current == 2);
    CHECK(browser->filter() == ContentFilter::All);
    CHECK(browser->itemRow(0).getToggleState());

    browser->refreshButton().press();
    REQUIRE(actions.size() == 2);
    CHECK(std::get<ContentRefresh>(actions[1]).kind == ContentKind::Instrument);

    CHECK(browser->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(row.contentBrowser() == nullptr);

    // A Noise source lists no content, so its name opens nothing.
    model.values["Source 1 Type"] = 2.0;
    row.setModel(model);
    row.openContentBrowser();
    CHECK(row.contentBrowser() == nullptr);
}

TEST_CASE("A category click shows the item list from its first row")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    ContentBrowserModel model;
    model.kind = ContentKind::Wavetable;
    for (int number = 1; number <= 60; ++number)
        model.items.push_back(item("", number <= 44 ? "Equator1" : "Digital", ContentOrigin::BuiltIn));
    for (int number = 0; number < 60; ++number)
        model.items[static_cast<std::size_t>(number)].name = "Table " + juce::String(number + 100);
    model.current = 59;
    ContentBrowser browser;
    browser.setBounds(0, 0, 450, 400);
    browser.setModel(model);
    browser.reset();
    browser.itemList().setViewPosition(0, 100000);
    REQUIRE(browser.itemList().getViewPositionY() > 0);

    // The current item is not in Equator1, so the list starts at its first row.
    browser.categoryRow(1).onClick();
    REQUIRE(browser.category() == "Equator1");
    CHECK(browser.itemList().getViewPositionY() == 0);
}
