#pragma once

#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/ScrollPanel.h"
#include "components/SearchField.h"
#include "components/TabButton.h"
#include "components/TextLine.h"
#include "panels/ContentBrowserModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a ContentBrowser. items lists the wavetables or the sample
 * instruments of one source in the order of the content list, so an index
 * in items is the content index of a ContentEvent. current is the index of
 * the loaded item, or -1. userFolder is the user content folder of the kind.
 * A model that is not enabled shows the same rows and sends no action. Plain
 * data. Any thread can make or copy it. Allocation can throw an exception.
 */
struct ContentBrowserModel
{
    int source { 0 }; // 0 is Source 1
    ContentKind kind { ContentKind::Wavetable };
    std::vector<ContentItem> items;
    int current { -1 };
    juce::String userFolder;
    bool enabled { true };
};

/** The origin filter of the content browser. All is the state with no filter tab selected. */
enum class ContentFilter
{
    All,
    Soundpacks,
    Factory,
    User
};

/** Receives each action from a ContentBrowser. The callback must not delete the browser. */
using ContentBrowserCallback = std::function<void(const ContentBrowserAction&)>;

/**
 * The content browser of a source row, as the Equator2 minibrowser. The
 * header holds the SOUNDPACKS, FACTORY, and USER filter tabs, the search
 * field, the refresh button, and the close button. The left column lists
 * the categories, with the Soundpack names above them on the SOUNDPACKS
 * filter, and the file drop target under them. The right column lists the
 * items. The footer shows the folder button and the path of the loaded item,
 * or the user folder on the USER filter.
 *
 * A filter tab click selects that filter. A second click clears it, and the
 * browser then shows each origin. A category or Soundpack click filters the
 * items, and a second click clears it. The search finds text in the item
 * name, the category, and the Soundpack name, with no case. The items show in
 * name order. The categories show "Single Cycle" first and then the other
 * names in alphabetical order. An item that is not available shows the
 * disabled state and takes no click.
 *
 * One click on an item sends a ContentEvent and the browser stays open. Down
 * and Up send a ContentEvent for the next or previous available item in the
 * shown list. Return, Escape, and the close button call the close callback.
 * The refresh button sends ContentRefresh. A drop of WAV, AIFF, or FLAC files
 * on the drop target sends ContentImport with those files. The folder button
 * sends ContentReveal with the footer path.
 *
 * Help: each part gives the "synth.source-content" topic. An item that is
 * not available adds a notice that its file is not on this computer.
 *
 * Its owner, usually an OverlayPopup, owns it. Construct, update, and use it
 * on the JUCE message thread. It does not store the loaded item: the owner
 * sends a new model after a choice. It reads and writes no files. It cannot
 * fail.
 */
class ContentBrowser final : public juce::Component, public SettableHelpTarget
{
public:
    /** Makes an empty browser with the canvas size from Tokens.h. Allocation can throw an exception. */
    ContentBrowser();
    /** Destruction cannot fail. */
    ~ContentBrowser() override;

    /**
     * Shows a model. The filter, the category, the Soundpack, the search
     * text, and the scroll positions stay. A category or Soundpack that is
     * gone is cleared. A new loaded item scrolls into view.
     */
    void setModel(ContentBrowserModel model);
    /** Returns the last model. */
    const ContentBrowserModel& model() const noexcept { return model_; }
    /**
     * Starts a new browse: selects the filter of the loaded item, clears the
     * category, the Soundpack, and the search, and scrolls the loaded item
     * into view. A loaded item with no filter, or no loaded item, selects no
     * filter.
     */
    void reset();
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(ContentBrowserCallback callback);
    /** Sets the callback for Return, Escape, and the close button. */
    void setCloseCallback(std::function<void()> callback);

    /** Returns the origin filter. */
    ContentFilter filter() const noexcept { return filter_; }
    /** Returns the selected category, or empty text. */
    const juce::String& category() const noexcept { return category_; }
    /** Returns the selected Soundpack, or empty text. */
    const juce::String& pack() const noexcept { return pack_; }
    /** Returns the search text. */
    const juce::String& searchText() const noexcept { return search_; }

    /** Returns a filter tab: 0 is SOUNDPACKS, 1 is FACTORY, and 2 is USER. The index must be 0 to 2. */
    TabButton& filterTab(int index) noexcept { return tabs_[static_cast<std::size_t>(index)]; }
    /** Returns the search field. */
    SearchField& searchField() noexcept { return searchField_; }
    /** Returns the refresh button. */
    IconButton& refreshButton() noexcept { return refresh_; }
    /** Returns the close button. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the folder button in the footer. */
    IconButton& revealButton() noexcept { return reveal_; }
    /** Returns the footer path text. */
    const juce::String& pathText() const { return path_.getText(); }
    /** Returns the file drop target. */
    juce::FileDragAndDropTarget& dropTarget() noexcept;
    /** Returns the viewport of the item list. */
    juce::Viewport& itemList() noexcept { return items_; }

    /** Returns the shown Soundpack names in order. Only the SOUNDPACKS filter shows them. */
    const juce::StringArray& shownPacks() const noexcept { return packNames_; }
    /** Returns the shown category names in order. */
    const juce::StringArray& shownCategories() const noexcept { return categoryNames_; }
    /** Returns the model index of each shown item in order. */
    const std::vector<int>& shownItems() const noexcept { return shown_; }
    /** Returns the row of a shown Soundpack. The index must be less than shownPacks().size(). */
    juce::Button& packRow(int index) const;
    /** Returns the row of a shown category. The index must be less than shownCategories().size(). */
    juce::Button& categoryRow(int index) const;
    /** Returns the row of a shown item. The index must be less than shownItems().size(). */
    juce::Button& itemRow(int index) const;

    /** Draws the panel, the separators, and the section captions. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Handles Up, Down, Return, and Escape. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Row;
    class DropZone;

    void rebuild();
    void layoutLists();
    void showListStart();
    void revealCurrent(bool centre);
    void chooseItem(int item);
    void step(int delta);
    void selectFilter(ContentFilter filter);
    void send(const ContentBrowserAction& action);
    void closeBrowser();
    bool inFilter(const ContentItem& item) const;
    juce::String footerPath() const;
    std::optional<HelpModel> help(const juce::String& value, std::vector<HelpNotice> notices = {}) const;

    ContentBrowserModel model_;
    ContentFilter filter_ { ContentFilter::All };
    juce::String category_;
    juce::String pack_;
    juce::String search_;
    bool revealPending_ { false };
    juce::StringArray packNames_;
    juce::StringArray categoryNames_;
    std::vector<int> shown_;

    std::array<TabButton, 3> tabs_;
    SearchField searchField_;
    IconButton refresh_;
    IconButton close_;
    IconButton reveal_;
    TextLine path_ { tokens::type::detail };
    juce::Component categoryContent_;
    juce::Component itemContent_;
    ScrollPanel categories_;
    ScrollPanel items_;
    std::unique_ptr<DropZone> drop_;
    std::vector<std::unique_ptr<Row>> packRows_;
    std::vector<std::unique_ptr<Row>> categoryRows_;
    std::vector<std::unique_ptr<Row>> itemRows_;
    // The rows of the last update. A row click can update the browser, so a row lives until the next update.
    std::vector<std::unique_ptr<Row>> retired_;
    int clicking_ { 0 };
    TextLine packTitle_ { tokens::type::sectionTitle };
    TextLine categoryTitle_ { tokens::type::sectionTitle };
    ContentBrowserCallback callback_;
    std::function<void()> closeCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ContentBrowser)
};

/** Returns true if a file name ends with .wav, .aif, .aiff, or .flac, with no case. Any thread can call it. */
bool isContentAudioFile(const juce::String& path);
} // namespace solstice::ui
