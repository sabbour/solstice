#include "panels/PresetBrowserPage.h"

#include "components/ActionButton.h"
#include "components/Chip.h"
#include "components/ComboBox.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/SeaboardSurface.h"
#include "components/ListRow.h"
#include "components/SearchField.h"
#include "components/TabButton.h"
#include "components/TextField.h"
#include "components/TextLine.h"
#include "components/Toggle.h"
#include "panels/PresetTags.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace solstice::ui
{
namespace
{
namespace geometry = tokens::canvas::browser;

// The layout contract reads these component properties.
const juce::Identifier regionKey { "solstice.region" };
const juce::Identifier sideKey { "solstice.side" };
const juce::Identifier occurrenceKey { "solstice.occurrence" };
const juce::Identifier pageKey { "solstice.page" };
const juce::Identifier controlKey { "solstice.control" };
// The contract label of a control that shows other text, for example each preset row.
const juce::Identifier labelKey { "solstice.label" };

juce::Rectangle<int> rect(tokens::canvas::Bounds bounds)
{
    return canvasRectangle(bounds);
}

juce::String toString(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str());
}

void setControl(juce::Component& component, const juce::String& type, const juce::String& label = {})
{
    component.getProperties().set(controlKey, type);
    if (label.isNotEmpty())
        component.getProperties().set(labelKey, label);
}

juce::String fileName(const std::string& id)
{
    // Row ids can use either separator, so do not rely on the platform separator.
    const auto slash = id.find_last_of("/\\");
    return toString(slash == std::string::npos ? id : id.substr(slash + 1));
}

template <typename Value>
bool hasValue(const std::vector<Value>& values, const Value& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

template <typename Value>
void setMember(std::vector<Value>& values, const Value& value, bool on)
{
    values.erase(std::remove(values.begin(), values.end(), value), values.end());
    if (on)
        values.push_back(value);
}

bool readable(const PresetRowModel& row)
{
    return row.access != PresetAccess::Unreadable;
}

/**
 * A transparent container at a canvas rectangle. A region area carries the region and side of the layout contract. An
 * area with help gives it to a child that is not a help target, for example the piano.
 */
class Area : public juce::Component, public SettableHelpTarget
{
public:
    explicit Area(bool tile = false) : tile_(tile)
    {
        setInterceptsMouseClicks(false, true);
    }

    void setRegion(const juce::String& region, const juce::String& side)
    {
        auto& values = getProperties();
        values.set(regionKey, region);
        values.set(sideKey, side);
        values.set(occurrenceKey, juce::String::fromUTF8("\xe2\x80\x94"));
        values.set(pageKey, "Preset browser");
    }

    void setCanvas(juce::Rectangle<int> canvas) { canvas_ = canvas; }
    juce::Rectangle<int> canvas() const { return canvas_; }

    // Puts a child at a canvas rectangle. A child area keeps the rectangle as its own origin.
    void place(juce::Component& child, juce::Rectangle<int> canvas)
    {
        if (auto* area = dynamic_cast<Area*>(&child))
            area->canvas_ = canvas;
        child.setBounds(canvas - canvas_.getPosition());
    }

    void setCaption(juce::String text) { caption_ = std::move(text); }

    void paint(juce::Graphics& graphics) override
    {
        if (tile_)
            drawTileFrame(graphics, getLocalBounds().toFloat());
        if (caption_.isNotEmpty())
            drawText(graphics, caption_,
                     getLocalBounds().withHeight(geometry::groupCaptionHeight).withTrimmedLeft(tokens::space::sm),
                     tokens::type::sectionTitle);
    }

private:
    bool tile_;
    juce::Rectangle<int> canvas_;
    juce::String caption_;
};

/** A caption over one value line. The caption is also the accessibility title. */
class ValueLine final : public juce::Component
{
public:
    ValueLine(juce::String caption, juce::String label)
        : caption_(std::move(caption))
    {
        setTitle(label);
        setControl(*this, "Read-only value", label);
        setInterceptsMouseClicks(false, false);
    }

    void setValue(juce::String value)
    {
        value_ = std::move(value);
        setDescription(value_);
        repaint();
    }

    const juce::String& value() const noexcept { return value_; }

    static int height(bool captioned)
    {
        return captioned ? tokens::type::caption.lineHeight + tokens::type::controlValue.lineHeight
                         : tokens::type::controlValue.lineHeight;
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        if (caption_.isNotEmpty())
            drawText(graphics, caption_, area.removeFromTop(tokens::type::caption.lineHeight), tokens::type::caption);
        drawText(graphics, value_, area.removeFromTop(tokens::type::controlValue.lineHeight), tokens::type::controlValue);
    }

private:
    juce::String caption_;
    juce::String value_;
};

/** One Soundpack tile. A click asks to toggle the pack filter. */
class PackTile final : public juce::Button, public SettableHelpTarget
{
public:
    PackTile() : juce::Button({})
    {
        setControl(*this, "Selectable tile", "Soundpack name");
        setClickingTogglesState(false);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void setPack(const juce::String& name, const juce::Image& art, bool selected)
    {
        if (art_ != art)
            repaint();
        art_ = art;
        setButtonText(name);
        setTitle(name);
        setComponentID("browser.pack." + name);
        setToggleState(selected, juce::dontSendNotification);
        attachHelp(*this, catalogHelp("browser.pack", name));
    }

    void paintButton(juce::Graphics& graphics, bool isMouseOver, bool isButtonDown) override
    {
        const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
        auto fill = colour(tokens::colour::panel);
        if (getToggleState())
            fill = colour(tokens::colour::selected);
        else if (isMouseOver || isButtonDown)
            fill = colour(tokens::colour::raisedControl);
        graphics.setColour(fill);
        graphics.fillRoundedRectangle(area, tokens::size::equator2TileRadius);

        // The art well. A pack with no art shows the display color.
        const auto art = area.withHeight(area.getWidth()).reduced(static_cast<float>(tokens::space::xs));
        const auto artRadius = tokens::size::equator2TileRadius - static_cast<float>(tokens::space::xs);
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(art, artRadius);
        if (art_.isValid())
        {
            juce::Graphics::ScopedSaveState state(graphics);
            juce::Path well;
            well.addRoundedRectangle(art, artRadius);
            graphics.reduceClipRegion(well);
            graphics.drawImage(art_, art, juce::RectanglePlacement::fillDestination);
        }

        graphics.setColour(colour(getToggleState() ? tokens::colour::primaryInk : tokens::colour::hairline));
        graphics.drawRoundedRectangle(area, tokens::size::equator2TileRadius, tokens::size::hairline);

        const auto lineHeight = tokens::type::coverName.lineHeight;
        const auto name = juce::Rectangle<int>(0, tokens::size::equator2NameCentre - lineHeight / 2, getWidth(), lineHeight);
        drawText(graphics, getButtonText(), name.reduced(tokens::space::xs, 0), tokens::type::coverName,
                 juce::Justification::centred);
    }

private:
    juce::Image art_;
};

/** The drag handle of one playlist entry. A vertical drag asks to move the entry by whole rows. */
class DragHandle final : public juce::Component, public SettableHelpTarget
{
public:
    DragHandle()
    {
        setTitle("Reorder preset");
        setControl(*this, "Drag handle");
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }

    std::function<void(int)> onMove;

    void paint(juce::Graphics& graphics) override
    {
        graphics.setColour(colour(tokens::colour::caption));
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(static_cast<float>(tokens::size::icon / 2),
                                                                         static_cast<float>(tokens::space::sm));
        for (auto line = 0; line < 3; ++line)
            graphics.fillRect(area.withHeight(tokens::size::hairline)
                                  .translated(0.0f, static_cast<float>(line) * area.getHeight() / 2.0f));
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        const auto rows = juce::roundToInt(static_cast<float>(event.getDistanceFromDragStartY())
                                           / static_cast<float>(geometry::rowStep));
        if (rows != 0 && onMove)
            onMove(rows);
    }
};

/** The drop target under the playlist entries. */
class DropTarget final : public juce::Component
{
public:
    static constexpr const char* text { "Drag a preset here to add it" };

    DropTarget()
    {
        setTitle(text);
        setControl(*this, "Drop target");
        setInterceptsMouseClicks(false, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        drawInsetFrame(graphics, getLocalBounds().toFloat());
        drawText(graphics, text, getLocalBounds(), tokens::type::caption, juce::Justification::centred);
    }
};

/** Sends the list keys of a preset row to the page before the row uses them. */
class ListKeys final : public juce::KeyListener
{
public:
    explicit ListKeys(PresetBrowserPage& page) : page_(page) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return page_.listKeyPressed(key); }

private:
    PresetBrowserPage& page_;
};

/** One chip group of the FILTERS column. */
struct ChipGroup
{
    Area area;
    std::vector<std::unique_ptr<Chip>> chips;
};

/** One readable or unreadable preset row and its heart. */
struct PresetRow
{
    ListRow row;
    IconButton heart;
    std::string uuid;
};

/** One entry of the playlist in EDIT PLAYLIST. */
struct EditRow
{
    DragHandle handle;
    ListRow row;
    IconButton remove;
};

/** Makes or reuses the item at an index. Items stay alive, so a callback can send a new model safely. */
template <typename Item, typename Setup>
Item& pooled(std::vector<std::unique_ptr<Item>>& pool, std::size_t index, Setup setup)
{
    while (pool.size() <= index)
    {
        pool.push_back(std::make_unique<Item>());
        setup(*pool.back(), pool.size() - 1);
    }
    return *pool[index];
}

IconButtonModel iconModel(const juce::String& id, const juce::String& label, Icon icon, bool selected = false)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = icon;
    model.compact = true;
    model.selected = selected;
    return model;
}

/** A scrolling list column. The content is as wide as the viewport. */
struct ScrollList
{
    ScrollList()
    {
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(true, false);
    }

    juce::Viewport viewport;
    juce::Component content;
};
} // namespace

struct PresetBrowserPage::Parts
{
    explicit Parts(PresetBrowserPage& page) : keys(page) {}

    ListKeys keys;

    // Library and Soundpacks
    Area library;
    IconButton libraryButton;
    SearchField librarySearch;
    IconButton libraryClear;
    IconButton reload;
    Area packs;
    ScrollList packList;
    std::vector<std::unique_ptr<PackTile>> tiles;
    juce::String packSearch;
    Area promotion { true };
    TextLine promotionCaption { tokens::type::controlLabel, juce::Justification::centred };
    ActionButton store { "VISIT THE SOUNDPACK STORE", ActionButton::Variant::Secondary };

    // FILTERS
    Area filters { true };
    TextLine filterCount { tokens::type::detail, juce::Justification::centredRight };
    IconButton filterClear;
    std::array<ChipGroup, 7> groups;
    Toggle autoDetect;

    // Preset list
    Area tabs;
    std::array<TabButton, 3> tabButtons;
    Area search;
    SearchField resultsSearch;
    IconButton resultsClear;
    Area tools;
    IconButton sort;
    IconButton favorites;
    IconButton random;
    Area list { true };
    ScrollList rows;
    std::vector<std::unique_ptr<PresetRow>> presetRows;
    TextLine empty { tokens::type::detail, juce::Justification::centred };
    Area scanFooter;
    TextLine scanSummary { tokens::type::detail };
    ActionButton refresh { "Refresh", ActionButton::Variant::Secondary };

    // PLAYLISTS
    Area playlists { true };
    ScrollList playlistList;
    std::vector<std::unique_ptr<ListRow>> playlistRows;
    Area entries;
    std::vector<std::unique_ptr<PresetRow>> entryRows;
    Area playlistFooter;
    TextLine stepCaption { tokens::type::detail };
    ActionButton newPlaylist { "New Playlist", ActionButton::Variant::Secondary };

    // EDIT PLAYLIST
    Area nameArea;
    TextField playlistName;
    ActionButton deletePlaylist { "Delete", ActionButton::Variant::Secondary };
    Area order;
    std::vector<std::unique_ptr<EditRow>> editRows;
    Area editFooter;
    DropTarget drop;
    ActionButton done { "Done", ActionButton::Variant::Primary };

    // PRESET INFO
    Area info { true };
    ValueLine lastModified { "LAST MODIFIED", "LAST MODIFIED" };
    TextLine name { tokens::type::itemTitle };
    IconButton reveal;
    ValueLine path { {}, "Preset path" };
    ValueLine tags { "TAGS", "TAGS" };
    Area macros { true };
    std::array<Knob, 5> macroKnobs;
    Area modeBox { true };
    ValueLine voiceMode { "VOICE MODE", "VOICE MODE" };
    ValueLine slideMode { "PRESET SLIDE MODE", "PRESET SLIDE MODE" };

    // Footer
    Area footer;
    PianoKeyboard piano;
    // The piano view column and the Seaboard Block. The selector frame clips the label line of the selector.
    juce::Component viewFrame;
    ComboBox viewSelector;
    IconButton octaveDown;
    TextLine noteRange { tokens::type::controlValue, juce::Justification::centred };
    IconButton octaveUp;
    SeaboardSurface seaboard;

    std::size_t editCount { 0 };
};

namespace
{
constexpr std::array<const char*, 7> groupNames { "TYPE", "ENGINE", "LOCATION", "SOURCE", "INSTRUMENT", "ARTICULATION", "TIMBRE" };
constexpr std::array<const char*, 7> groupSides { "Filter or tag side", "Center left", "Center left", "Filter or tag side",
                                                  "Filter or tag side", "Filter or tag side", "Filter or tag side" };
constexpr std::array<const char*, 3> tabLabels { "PRESETS", "PLAYLISTS", "EDIT PLAYLIST" };
constexpr std::array<const char*, 5> macroLabels { "Macro 1", "Macro 2", "Macro 3", "Macro X", "Macro Y" };
constexpr std::array<const char*, 5> macroHelp { "browser.macro.1", "browser.macro.2", "browser.macro.3", "browser.macro.x",
                                                 "browser.macro.y" };
constexpr std::array<const char*, 7> groupHelp { "browser.filter.type",       "browser.filter.engine",
                                                 "browser.filter.location",   "browser.filter.source",
                                                 "browser.filter.instrument", "browser.filter.articulation",
                                                 "browser.filter.timbre" };
constexpr std::array<const char*, 3> tabHelp { "browser.tab.presets", "browser.tab.playlists", "browser.tab.edit-playlist" };

std::vector<juce::String> chipLabels(std::size_t group)
{
    switch (group)
    {
    case 0: return { "MPE", "Standard" };
    case 1: return { "Equator", "Equator2" };
    case 2: return { "Soundpacks", "Factory", "User" };
    default: break;
    }
    std::vector<juce::String> labels;
    const auto& tags = preset_tags::groups[group - 3];
    for (std::size_t index = 0; index < tags.count; ++index)
        labels.emplace_back(juce::String(tags.labels[index].data(), tags.labels[index].size()));
    return labels;
}

std::vector<std::string>* tagValues(PresetQuery& query, std::size_t group)
{
    switch (group)
    {
    case 3: return &query.sources;
    case 4: return &query.instruments;
    case 5: return &query.articulations;
    case 6: return &query.timbres;
    default: return nullptr;
    }
}

bool chipSelected(const PresetQuery& query, std::size_t group, std::size_t chip)
{
    switch (group)
    {
    case 0: return hasValue(query.types, chip == 0 ? PresetKind::Mpe : PresetKind::Standard);
    case 1: return hasValue(query.engines, chip == 0 ? PresetEngine::Equator : PresetEngine::Equator2);
    case 2: return hasValue(query.locations, static_cast<PresetLocation>(chip));
    default:
    {
        auto copy = query;
        const auto label = chipLabels(group)[chip].toStdString();
        return hasValue(*tagValues(copy, group), label);
    }
    }
}

void setChip(PresetQuery& query, std::size_t group, std::size_t chip, bool on)
{
    switch (group)
    {
    case 0: setMember(query.types, chip == 0 ? PresetKind::Mpe : PresetKind::Standard, on); break;
    case 1: setMember(query.engines, chip == 0 ? PresetEngine::Equator : PresetEngine::Equator2, on); break;
    case 2: setMember(query.locations, static_cast<PresetLocation>(chip), on); break;
    default: setMember(*tagValues(query, group), chipLabels(group)[chip].toStdString(), on); break;
    }
}

std::size_t activeFilters(const PresetQuery& query)
{
    return query.types.size() + query.engines.size() + query.locations.size() + query.tags.size() + query.sources.size()
         + query.instruments.size() + query.articulations.size() + query.timbres.size() + query.collections.size();
}

// The reason why a row is play-only or unreadable. An editable row has no notice.
std::vector<HelpNotice> rowNotices(const PresetRowModel& row)
{
    switch (row.access)
    {
    case PresetAccess::PlayOnly:
        return { { HelpNoticeKind::PlayOnly, "The preset is play-only. Solstice edits format 2.0.11 presets.",
                   "Load it to play it. Open a format 2.0.11 preset to edit." } };
    case PresetAccess::Unreadable:
        return { { HelpNoticeKind::InvalidInput,
                   row.error.empty() ? juce::String("The file did not open.") : toString(row.error),
                   "Fix or replace the file, then click Refresh." } };
    case PresetAccess::Editable:
        break;
    }
    return {};
}

ListRowModel rowModel(const PresetRowModel& row, bool loaded)
{
    ListRowModel model;
    model.id = toString(row.id);
    model.compact = true;
    model.selected = loaded;
    if (!readable(row))
    {
        model.title = fileName(row.id);
        model.detail = toString(row.error);
        // A compact row does not draw its detail, so the badge shows the read error.
        model.statusText = row.error.empty() ? juce::String("Did not open") : toString(row.error);
        model.statusTone = StatusTone::Error;
        model.enabled = false;
        model.invalid = true;
        model.help = catalogHelp("browser.preset", model.title, rowNotices(row));
        return model;
    }

    model.title = toString(row.name);
    if (row.type.has_value())
        model.marker = *row.type == PresetKind::Mpe
            ? RowMarker { Icon::Keys, "MPE preset", tokens::colour::press }
            : RowMarker { Icon::StandardKeys, "Standard preset", tokens::colour::glide };
    model.trailingWidth = geometry::firstRow.height + tokens::space::xs;
    if (row.access == PresetAccess::PlayOnly)
    {
        model.statusText = toString(row.version);
        model.statusTone = StatusTone::Warning;
    }
    model.help = catalogHelp("browser.preset", model.title, rowNotices(row));
    return model;
}
} // namespace

PresetBrowserPage::PresetBrowserPage() : parts_(std::make_unique<Parts>(*this))
{
    setTitle("Preset browser");
    // The page takes the focus when it opens, so Escape closes it before the user clicks a row.
    setWantsKeyboardFocus(true);
    auto& parts = *parts_;

    // Library and Soundpacks
    parts.library.setRegion("Library", "Left");
    parts.libraryButton.setModel(iconModel("browser.library", "Library", Icon::Folder));
    attachHelp(parts.libraryButton, catalogHelp("browser.library"));
    parts.libraryButton.setEventCallback([this](const ItemEvent&) { send(RevealLibrary {}); });
    TextModel search;
    search.id = "browser.librarySearch";
    search.label = "Search";
    search.placeholder = "Search";
    search.labelVisible = false;
    search.compact = true;
    search.help = catalogHelp("browser.library-search");
    parts.librarySearch.setModel(search);
    setControl(parts.librarySearch, "Search field");
    parts.librarySearch.setEventCallback(
        [this](const TextEvent& event)
        {
            // Cancel gives the text from before the edit. The pack filter uses that text again.
            parts_->packSearch = event.text;
            update();
        });
    parts.libraryClear.setModel(iconModel("browser.libraryClear", "Clear library search", Icon::Clear));
    attachHelp(parts.libraryClear, catalogHelp("browser.library-clear"));
    parts.libraryClear.setEventCallback(
        [this](const ItemEvent&)
        {
            parts_->librarySearch.clear();
            parts_->packSearch = {};
            update();
        });
    parts.reload.setModel(iconModel("browser.reload", "Reload library", Icon::Reset));
    attachHelp(parts.reload, catalogHelp("browser.reload"));
    parts.reload.setEventCallback([this](const ItemEvent&) { send(PresetBrowserAction { RefreshLibrary {} }); });
    parts.packs.setRegion("Library/Packs", "Left");
    parts.packs.setComponentID("browser.packs");
    parts.packs.addAndMakeVisible(parts.packList.viewport);
    parts.promotion.setComponentID("browser.promotion");
    parts.promotionCaption.setText("Want to explore more sounds?");
    parts.store.setComponentID("browser.store");
    setControl(parts.store, "Button");
    parts.store.setCompact(true);
    attachHelp(parts.store, catalogHelp("browser.store"));
    parts.store.onClick = [this] { send(OpenSoundpackStore {}); };
    parts.promotion.addAndMakeVisible(parts.promotionCaption);
    parts.promotion.addAndMakeVisible(parts.store);
    for (auto* child : std::initializer_list<juce::Component*> { &parts.libraryButton, &parts.librarySearch,
                                                                 &parts.libraryClear, &parts.reload, &parts.packs,
                                                                 &parts.promotion })
        parts.library.addAndMakeVisible(*child);

    // FILTERS
    parts.filters.setRegion("Filters", "Center left");
    parts.filters.setComponentID("browser.filters");
    parts.filters.setCaption("FILTERS");
    setControl(parts.filterCount, "Read-only text", "Active filter count");
    parts.filterClear.setModel(iconModel("browser.filterClear", "Clear filters", Icon::Clear));
    attachHelp(parts.filterClear, catalogHelp("browser.filter-clear"));
    parts.filterClear.setEventCallback(
        [this](const ItemEvent&)
        {
            auto query = model_.library.query;
            query.types.clear();
            query.engines.clear();
            query.locations.clear();
            query.tags.clear();
            query.sources.clear();
            query.instruments.clear();
            query.articulations.clear();
            query.timbres.clear();
            query.collections.clear();
            sendQuery(std::move(query));
        });
    parts.filters.addAndMakeVisible(parts.filterCount);
    parts.filters.addAndMakeVisible(parts.filterClear);
    for (std::size_t group = 0; group < parts.groups.size(); ++group)
    {
        auto& chipGroup = parts.groups[group];
        chipGroup.area.setRegion(groupNames[group], groupSides[group]);
        chipGroup.area.setCaption(groupNames[group]);
        chipGroup.area.setComponentID(juce::String("browser.group.") + groupNames[group]);
        const auto labels = chipLabels(group);
        for (std::size_t chip = 0; chip < labels.size(); ++chip)
        {
            auto& item = *chipGroup.chips.emplace_back(std::make_unique<Chip>(labels[chip]));
            setControl(item, "Chip");
            item.setComponentID("browser.chip." + juce::String(groupNames[group]) + "." + labels[chip]);
            attachHelp(item, catalogHelp(groupHelp[group], labels[chip]));
            item.setSelectCallback(
                [this, group, chip](bool on)
                {
                    auto query = model_.library.query;
                    setChip(query, group, chip, on);
                    sendQuery(std::move(query));
                });
            chipGroup.area.addAndMakeVisible(item);
        }
        parts.filters.addAndMakeVisible(chipGroup.area);
    }
    setControl(parts.autoDetect, "Toggle", "AUTO DETECT");
    parts.autoDetect.setComponentID("browser.autoDetect");
    parts.autoDetect.setEventCallback([this](const ControlEvent& event)
                                      { send(SetAutoDetect { event.value >= 0.5 }); });
    parts.groups[0].area.addAndMakeVisible(parts.autoDetect);

    // Preset list
    parts.tabs.setRegion("Results/Tabs", "Center right");
    for (std::size_t index = 0; index < parts.tabButtons.size(); ++index)
    {
        auto& tab = parts.tabButtons[index];
        setControl(tab, "Tab");
        tab.setEventCallback([this, index](const ItemEvent&) { showView(static_cast<PresetBrowserView>(index)); });
        parts.tabs.addAndMakeVisible(tab);
    }
    parts.search.setRegion("Results/Search", "Center right");
    TextModel results;
    results.id = "browser.resultsSearch";
    results.label = "Search results";
    results.placeholder = "Search";
    results.labelVisible = false;
    results.compact = true;
    results.help = catalogHelp("browser.results-search");
    parts.resultsSearch.setModel(results);
    setControl(parts.resultsSearch, "Search field");
    parts.resultsSearch.setEventCallback(
        [this](const TextEvent& event)
        {
            auto query = model_.library.query;
            query.search = event.text.toStdString();
            if (query.search != model_.library.query.search)
                sendQuery(std::move(query));
        });
    parts.resultsClear.setModel(iconModel("browser.resultsClear", "Clear results search", Icon::Clear));
    attachHelp(parts.resultsClear, catalogHelp("browser.results-clear"));
    parts.resultsClear.setEventCallback(
        [this](const ItemEvent&)
        {
            auto query = model_.library.query;
            query.search.clear();
            sendQuery(std::move(query));
        });
    parts.search.addAndMakeVisible(parts.resultsSearch);
    parts.search.addAndMakeVisible(parts.resultsClear);

    parts.tools.setRegion("Results/Tools", "Center right");
    parts.sort.setEventCallback(
        [this](const ItemEvent&)
        {
            auto query = model_.library.query;
            query.sort = query.sort == PresetSort::Name ? PresetSort::LastModified : PresetSort::Name;
            sendQuery(std::move(query));
        });
    parts.favorites.setEventCallback(
        [this](const ItemEvent&)
        {
            auto query = model_.library.query;
            query.favoritesOnly = !query.favoritesOnly;
            sendQuery(std::move(query));
        });
    setControl(parts.favorites, "Icon toggle");
    parts.random.setModel(iconModel("browser.random", "Random preset", Icon::Duplicate));
    attachHelp(parts.random, catalogHelp("browser.random"));
    parts.random.setEventCallback(
        [this](const ItemEvent&)
        {
            std::vector<std::string> choices;
            for (const auto& row : model_.library.rows)
                if (readable(row) && row.id != model_.library.loadedId)
                    choices.push_back(row.id);
            if (!choices.empty())
                load(choices[static_cast<std::size_t>(
                    juce::Random::getSystemRandom().nextInt(static_cast<int>(choices.size())))]);
        });
    for (auto* tool : { &parts.sort, &parts.favorites, &parts.random })
        parts.tools.addAndMakeVisible(*tool);

    parts.list.setRegion("Results/Preset row", "Center right");
    parts.list.setComponentID("browser.list");
    parts.list.addAndMakeVisible(parts.rows.viewport);
    parts.list.addChildComponent(parts.empty);
    parts.empty.setMaximumLines(2);
    parts.scanFooter.setRegion("Results/Scan footer", "Center right");
    setControl(parts.scanSummary, "Read-only text", "Scan summary");
    setControl(parts.refresh, "Button");
    parts.refresh.setCompact(true);
    parts.refresh.setComponentID("browser.refresh");
    attachHelp(parts.refresh, catalogHelp("browser.refresh"));
    parts.refresh.onClick = [this] { send(PresetBrowserAction { RefreshLibrary {} }); };
    parts.scanFooter.addAndMakeVisible(parts.scanSummary);
    parts.scanFooter.addAndMakeVisible(parts.refresh);

    // PLAYLISTS
    parts.playlists.setRegion("Results/Playlist", "Center right");
    parts.playlists.setComponentID("browser.playlists");
    parts.playlists.addAndMakeVisible(parts.playlistList.viewport);
    parts.entries.setRegion("Results/Preset row", "Center right");
    parts.playlistList.content.addChildComponent(parts.entries);
    parts.playlistFooter.setRegion("Results/Playlist footer", "Center right");
    setControl(parts.stepCaption, "Read-only text", "Step caption");
    parts.stepCaption.setText("Open a playlist to see its presets.");
    setControl(parts.newPlaylist, "Button");
    parts.newPlaylist.setCompact(true);
    parts.newPlaylist.setComponentID("browser.newPlaylist");
    attachHelp(parts.newPlaylist, catalogHelp("browser.new-playlist"));
    parts.newPlaylist.onClick = [this] { send(PresetPlaylistAction { NewPlaylist {} }); };
    parts.playlistFooter.addAndMakeVisible(parts.stepCaption);
    parts.playlistFooter.addAndMakeVisible(parts.newPlaylist);

    // EDIT PLAYLIST
    parts.nameArea.setRegion("Results/Playlist name", "Center right");
    setControl(parts.playlistName, "Text field");
    parts.playlistName.setEventCallback(
        [this](const TextEvent& event)
        {
            if (event.gesture == TextGesture::Commit && !openPlaylist_.empty() && event.text.isNotEmpty())
                send(PresetPlaylistAction { RenamePlaylist { openPlaylist_, event.text.toStdString() } });
        });
    setControl(parts.deletePlaylist, "Button");
    parts.deletePlaylist.setCompact(true);
    parts.deletePlaylist.setComponentID("browser.deletePlaylist");
    attachHelp(parts.deletePlaylist, catalogHelp("browser.delete-playlist"));
    parts.deletePlaylist.onClick = [this]
    {
        if (!openPlaylist_.empty())
            send(PresetPlaylistAction { DeletePlaylist { openPlaylist_ } });
    };
    parts.nameArea.addAndMakeVisible(parts.playlistName);
    parts.nameArea.addAndMakeVisible(parts.deletePlaylist);
    parts.order.setRegion("Results/Playlist order", "Center right");
    parts.editFooter.setRegion("Results/Playlist footer", "Center right");
    parts.drop.setComponentID("browser.drop");
    setControl(parts.done, "Button");
    parts.done.setCompact(true);
    parts.done.setComponentID("browser.done");
    attachHelp(parts.done, catalogHelp("browser.done"));
    parts.done.onClick = [this] { showView(PresetBrowserView::Playlists); };
    parts.editFooter.addAndMakeVisible(parts.drop);
    parts.editFooter.addAndMakeVisible(parts.done);

    // PRESET INFO
    parts.info.setRegion("Info", "Right");
    parts.info.setComponentID("browser.info");
    parts.info.setCaption("PRESET INFO");
    setControl(parts.name, "Read-only text", "Preset name");
    parts.reveal.setModel(iconModel("browser.reveal", "Reveal preset file", Icon::Folder));
    attachHelp(parts.reveal, catalogHelp("browser.reveal"));
    parts.reveal.setEventCallback(
        [this](const ItemEvent&)
        {
            if (model_.library.loadedId)
                send(PresetBrowserAction { RevealPreset { *model_.library.loadedId } });
        });
    for (auto* child : std::initializer_list<juce::Component*> { &parts.lastModified, &parts.name, &parts.reveal,
                                                                 &parts.path, &parts.tags })
        parts.info.addChildComponent(*child);
    parts.macros.setRegion("Info/Macros", "Right");
    parts.macros.setComponentID("browser.macros");
    parts.macros.setCaption("MACROS");
    for (std::size_t index = 0; index < parts.macroKnobs.size(); ++index)
    {
        auto& knob = parts.macroKnobs[index];
        setControl(knob, "Knob");
        knob.setEventCallback(
            [this, index](const ControlEvent& event)
            {
                if (event.gesture != ControlGesture::Cancel)
                    send(PlayMacro { static_cast<int>(index), event.value });
            });
        parts.macros.addChildComponent(knob);
    }
    parts.modeBox.setRegion("Info", "Right");
    parts.modeBox.setComponentID("browser.modeBox");
    parts.modeBox.addChildComponent(parts.voiceMode);
    parts.modeBox.addChildComponent(parts.slideMode);

    // Footer
    parts.footer.setRegion("Footer", "Full");
    parts.footer.setComponentID("browser.footer");
    PianoKeyboardModel piano;
    piano.id = "browser.piano";
    piano.label = "Audition piano";
    parts.piano.setModel(piano);
    setControl(parts.piano, "Piano");
    parts.piano.setGestureCallback([this](const PianoGestureAction& action) { send(AuditionNote { action }); });
    parts.seaboard.setGestureCallback([this](const PianoGestureAction& action) { send(AuditionNote { action }); });
    setControl(parts.seaboard, "Piano");
    parts.viewSelector.setOptions({ "Keytracking Piano", "Seaboard Block" });
    parts.viewSelector.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit)
            return;
        auto next = pianoView_;
        next.view = event.value >= 0.5 ? PianoView::SeaboardBlock : PianoView::Keytracking;
        changePianoView(next);
    });
    parts.octaveDown.setEventCallback([this](const ItemEvent&)
    {
        auto next = pianoView_;
        next.firstNote -= 12;
        changePianoView(next);
    });
    parts.octaveUp.setEventCallback([this](const ItemEvent&)
    {
        auto next = pianoView_;
        next.firstNote += 12;
        changePianoView(next);
    });
    parts.noteRange.setComponentID("browser.piano.range");
    setControl(parts.noteRange, "Read-only value", "Note range");
    setControl(parts.viewSelector, "Selector", "Piano view");
    parts.viewFrame.setInterceptsMouseClicks(false, true);
    parts.viewFrame.addAndMakeVisible(parts.viewSelector);
    parts.footer.addAndMakeVisible(parts.viewFrame);
    parts.footer.addChildComponent(parts.octaveDown);
    parts.footer.addChildComponent(parts.noteRange);
    parts.footer.addChildComponent(parts.octaveUp);
    parts.footer.addAndMakeVisible(parts.piano);
    parts.footer.addChildComponent(parts.seaboard);

    for (auto* area : std::initializer_list<juce::Component*> { &parts.library, &parts.filters, &parts.tabs, &parts.search,
                                                                &parts.tools, &parts.list, &parts.scanFooter,
                                                                &parts.playlists, &parts.playlistFooter, &parts.nameArea,
                                                                &parts.order, &parts.editFooter, &parts.info,
                                                                &parts.macros, &parts.modeBox, &parts.footer })
        addAndMakeVisible(*area);

    update();
}

PresetBrowserPage::~PresetBrowserPage() = default;

void PresetBrowserPage::setModel(PresetBrowserPageModel model)
{
    auto& parts = *parts_;
    const auto rowHadFocus = std::any_of(parts.presetRows.begin(), parts.presetRows.end(),
                                         [](const auto& item) { return item->row.hasKeyboardFocus(false); });
    model_ = std::move(model);

    // The open playlist goes away when the app deletes it.
    if (std::none_of(model_.playlists.begin(), model_.playlists.end(),
                     [this](const auto& playlist) { return playlist.id == openPlaylist_; }))
        openPlaylist_.clear();
    update();

    if (rowHadFocus)
        for (auto& item : parts.presetRows)
            if (item->row.isVisible() && item->row.model().selected)
                item->row.grabKeyboardFocus();
}

const PresetBrowserPageModel& PresetBrowserPage::model() const noexcept
{
    return model_;
}

void PresetBrowserPage::setActionCallback(PresetBrowserPageCallback callback)
{
    callback_ = std::move(callback);
}

void PresetBrowserPage::showView(PresetBrowserView view)
{
    if (view == PresetBrowserView::EditPlaylist)
    {
        const auto open = std::find_if(model_.playlists.begin(), model_.playlists.end(),
                                       [this](const auto& playlist) { return playlist.id == openPlaylist_; });
        if (open == model_.playlists.end() || open->readOnly || open->factory)
            return;
    }
    view_ = view;
    update();
}

PresetBrowserView PresetBrowserPage::view() const noexcept
{
    return view_;
}

void PresetBrowserPage::openPlaylist(const std::string& id)
{
    if (openPlaylist_ == id)
    {
        openPlaylist_.clear();
        update();
        return;
    }
    openPlaylist_ = id;
    update();
    send(PresetPlaylistAction { OpenPlaylist { id } });
}

const std::string& PresetBrowserPage::openPlaylistId() const noexcept
{
    return openPlaylist_;
}

bool PresetBrowserPage::listKeyPressed(const juce::KeyPress& key)
{
    // Enter does not load a row. On the loaded row it also does nothing.
    if (key.isKeyCode(juce::KeyPress::returnKey))
        return true;

    const auto up = key.isKeyCode(juce::KeyPress::upKey);
    if (!up && !key.isKeyCode(juce::KeyPress::downKey))
        return false;

    // An open playlist in PLAYLISTS or EDIT PLAYLIST gives the order. Otherwise the library list gives it.
    std::vector<const PresetRowModel*> rows;
    const auto open = std::find_if(model_.playlists.begin(), model_.playlists.end(),
                                   [this](const auto& playlist) { return playlist.id == openPlaylist_; });
    if (view_ != PresetBrowserView::Presets && open != model_.playlists.end())
    {
        for (const auto& entry : open->entries)
        {
            const auto source = std::find_if(model_.library.rows.begin(), model_.library.rows.end(),
                                             [&entry](const auto& row) { return entry.rowId && row.id == *entry.rowId; });
            if (source != model_.library.rows.end())
                rows.push_back(&*source);
        }
    }
    else
    {
        for (const auto& row : model_.library.rows)
            rows.push_back(&row);
    }

    const auto loaded = std::find_if(rows.begin(), rows.end(),
                                     [this](const auto* row) { return row->id == model_.library.loadedId; });
    auto index = loaded == rows.end() ? (up ? static_cast<std::ptrdiff_t>(rows.size()) : -1)
                                      : std::distance(rows.begin(), loaded);
    const auto step = up ? -1 : 1;
    for (index += step; index >= 0 && index < static_cast<std::ptrdiff_t>(rows.size()); index += step)
    {
        const auto& row = *rows[static_cast<std::size_t>(index)];
        if (readable(row))
        {
            load(row.id);
            break;
        }
    }
    return true;
}

juce::Component& PresetBrowserPage::modeBox() noexcept
{
    return parts_->modeBox;
}

void PresetBrowserPage::setPianoFeedback(std::vector<PianoNoteFeedback> feedback)
{
    parts_->seaboard.setFeedback(feedback);
    parts_->piano.setFeedback(std::move(feedback));
}

PianoKeyboard& PresetBrowserPage::piano() noexcept
{
    return parts_->piano;
}

SeaboardSurface& PresetBrowserPage::seaboard() noexcept
{
    return parts_->seaboard;
}

void PresetBrowserPage::setPianoView(PianoViewAction view)
{
    view.firstNote = clampSeaboardFirstNote(view.firstNote);
    if (view.view == pianoView_.view && view.firstNote == pianoView_.firstNote
        && view.reducedMotion == pianoView_.reducedMotion)
        return;
    // The local notes end before the note map changes.
    if (view.view != pianoView_.view || view.firstNote != pianoView_.firstNote)
        releaseNotes();
    pianoView_ = view;
    updatePianoView();
}

void PresetBrowserPage::setPianoViewCallback(PianoViewCallback callback)
{
    pianoViewCallback_ = std::move(callback);
}

void PresetBrowserPage::releaseNotes()
{
    parts_->piano.releaseGestures();
    parts_->seaboard.releaseGestures();
}

void PresetBrowserPage::parentHierarchyChanged()
{
    juce::Component::parentHierarchyChanged();
    // The shell removes the page when the browser closes. Notes that the user holds must not stay on.
    if (getParentComponent() == nullptr)
        releaseNotes();
}

void PresetBrowserPage::changePianoView(PianoViewAction view)
{
    view.firstNote = clampSeaboardFirstNote(view.firstNote);
    if (view.view == pianoView_.view && view.firstNote == pianoView_.firstNote)
        return;
    if (pianoViewCallback_)
    {
        releaseNotes();
        auto callback = pianoViewCallback_;
        callback(view);
        return;
    }
    setPianoView(view);
}

void PresetBrowserPage::updatePianoView()
{
    auto& parts = *parts_;
    const auto block = pianoView_.view == PianoView::SeaboardBlock;
    const auto first = pianoView_.firstNote;

    ControlModel selector;
    selector.id = "browser.piano.view";
    selector.label = "Piano view";
    selector.value = block ? 1.0 : 0.0;
    selector.maximum = 1.0;
    selector.step = 1.0;
    selector.compact = true;
    selector.help = catalogHelp("browser.piano.view");
    parts.viewSelector.setModel(std::move(selector));

    auto down = iconModel("browser.piano.octave-down", "Octave down", Icon::Remove);
    down.enabled = first > seaboardLowestFirstNote;
    parts.octaveDown.setModel(down);
    attachHelp(parts.octaveDown, catalogHelp("browser.piano.octave-down"));
    auto up = iconModel("browser.piano.octave-up", "Octave up", Icon::Add);
    up.enabled = first < seaboardHighestFirstNote;
    parts.octaveUp.setModel(up);
    attachHelp(parts.octaveUp, catalogHelp("browser.piano.octave-up"));
    parts.noteRange.setAccessibleName("Note range");
    parts.noteRange.setText(PianoKeyboard::noteName(first) + " - " + PianoKeyboard::noteName(first + seaboardNoteCount - 1));

    MpePianoModel surface;
    surface.view = pianoView_.view;
    surface.firstNote = first;
    surface.keyboard.id = "browser.seaboard";
    surface.keyboard.label = "Seaboard Block";
    surface.keyboard.enabled = model_.auditionNotices.empty();
    surface.keyboard.statusCaption = surface.keyboard.enabled ? juce::String() : juce::String("Audition unavailable");
    surface.reducedMotion = pianoView_.reducedMotion;
    const auto& shown = parts.seaboard.model();
    if (shown.reducedMotion != surface.reducedMotion || shown.firstNote != surface.firstNote || shown.keyboard.enabled != surface.keyboard.enabled
        || shown.keyboard.id != surface.keyboard.id)
        parts.seaboard.setModel(surface);

    parts.piano.setVisible(!block);
    for (auto* control : std::initializer_list<juce::Component*> { &parts.octaveDown, &parts.noteRange, &parts.octaveUp,
                                                                   &parts.seaboard })
        control->setVisible(block);
}

void PresetBrowserPage::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));
}

void PresetBrowserPage::resized()
{
    auto& parts = *parts_;
    const auto origin = rect(geometry::page).getPosition();
    const auto put = [origin](Area& area, juce::Rectangle<int> canvas)
    {
        area.setCanvas(canvas);
        area.setBounds(canvas - origin);
    };

    // Library and Soundpacks
    put(parts.library, rect(geometry::library).getUnion(rect(geometry::packs)).getUnion(rect(geometry::promotion)));
    parts.library.place(parts.libraryButton, rect(geometry::library));
    parts.library.place(parts.librarySearch, rect(geometry::librarySearch));
    parts.library.place(parts.libraryClear, rect(geometry::libraryClear));
    parts.library.place(parts.reload, rect(geometry::reload));
    parts.library.place(parts.packs, rect(geometry::packs));
    parts.packList.viewport.setBounds(parts.packs.getLocalBounds());
    parts.library.place(parts.promotion, rect(geometry::promotion));
    parts.promotion.place(parts.promotionCaption, rect(geometry::promotionCaption));
    parts.promotion.place(parts.store, rect(geometry::store));

    // FILTERS
    put(parts.filters, rect(geometry::filters));
    parts.filters.place(parts.filterCount, rect(geometry::filterCount));
    parts.filters.place(parts.filterClear, rect(geometry::filterClear));
    for (std::size_t group = 0; group < parts.groups.size(); ++group)
    {
        auto& chipGroup = parts.groups[group];
        const auto canvas = rect(geometry::groups[group]);
        parts.filters.place(chipGroup.area, canvas);
        // The chips flow from left to right under the caption and wrap at the right edge.
        const auto inner = chipGroup.area.getLocalBounds()
                               .withTrimmedTop(geometry::groupCaptionHeight)
                               .reduced(tokens::space::sm, 0);
        auto x = inner.getX();
        auto y = inner.getY();
        for (auto& chip : chipGroup.chips)
        {
            const auto width = chip->preferredWidth();
            if (x > inner.getX() && x + width > inner.getRight())
            {
                x = inner.getX();
                y += geometry::chipHeight + geometry::chipGap;
            }
            chip->setBounds(x, y, width, geometry::chipHeight);
            x += width + geometry::chipGap;
        }
        if (group == 0)
            parts.autoDetect.setBounds(inner.withLeft(x + tokens::space::sm).withHeight(parts.autoDetect.preferredHeight()));
    }

    // Preset list
    put(parts.tabs, rect(geometry::tabs.front()).getUnion(rect(geometry::tabs.back())));
    for (std::size_t index = 0; index < parts.tabButtons.size(); ++index)
        parts.tabs.place(parts.tabButtons[index], rect(geometry::tabs[index]));
    put(parts.search, rect(geometry::resultsSearch).getUnion(rect(geometry::resultsClear)));
    parts.search.place(parts.resultsSearch, rect(geometry::resultsSearch));
    parts.search.place(parts.resultsClear, rect(geometry::resultsClear));
    put(parts.tools, rect(geometry::sort).getUnion(rect(geometry::random)));
    parts.tools.place(parts.sort, rect(geometry::sort));
    parts.tools.place(parts.favorites, rect(geometry::favorites));
    parts.tools.place(parts.random, rect(geometry::random));
    put(parts.list, rect(geometry::list));
    put(parts.scanFooter, rect(geometry::footer));
    const auto footerInner = rect(geometry::footer).reduced(rect(geometry::firstRow).getX() - rect(geometry::footer).getX(),
                                                            tokens::space::xs);
    parts.scanFooter.place(parts.refresh, footerInner.withLeft(footerInner.getRight() - parts.refresh.preferredWidth(tokens::space::sm)));
    parts.scanFooter.place(parts.scanSummary, footerInner.withTrimmedRight(parts.refresh.getWidth() + tokens::space::sm));

    // PLAYLISTS
    put(parts.playlists, rect(geometry::playlistList));
    parts.playlistList.viewport.setBounds(parts.playlists.getLocalBounds());
    put(parts.playlistFooter, rect(geometry::footer));
    parts.playlistFooter.place(parts.newPlaylist,
                               footerInner.withLeft(footerInner.getRight() - parts.newPlaylist.preferredWidth(tokens::space::sm)));
    parts.playlistFooter.place(parts.stepCaption, footerInner.withTrimmedRight(parts.newPlaylist.getWidth() + tokens::space::sm));

    // EDIT PLAYLIST
    put(parts.nameArea, rect(geometry::playlistName).getUnion(rect(geometry::playlistDelete)));
    parts.nameArea.place(parts.playlistName, rect(geometry::playlistName));
    parts.nameArea.place(parts.deletePlaylist, rect(geometry::playlistDelete));
    put(parts.order, rect(geometry::playlistEntries).withBottom(rect(geometry::footer).getY()));
    put(parts.editFooter, rect(geometry::footer));
    parts.editFooter.place(parts.done, footerInner.withLeft(footerInner.getRight() - parts.done.preferredWidth(tokens::space::sm)));
    parts.editFooter.place(parts.drop, footerInner.withTrimmedRight(parts.done.getWidth() + tokens::space::sm));

    // PRESET INFO. The lines stack under the caption with the token gaps.
    const auto info = rect(geometry::info).reduced(tokens::space::md, 0);
    put(parts.info, rect(geometry::info));
    auto y = info.getY() + geometry::groupCaptionHeight + tokens::space::xs;
    const auto line = [&y, &info](int height)
    {
        const auto result = info.withY(y).withHeight(height);
        y += height + tokens::space::sm;
        return result;
    };
    parts.info.place(parts.lastModified, line(ValueLine::height(true)));
    parts.info.place(parts.name, line(tokens::type::itemTitle.lineHeight));
    const auto pathLine = line(geometry::firstRow.height);
    parts.info.place(parts.reveal, pathLine.withWidth(geometry::firstRow.height));
    parts.info.place(parts.path, pathLine.withTrimmedLeft(geometry::firstRow.height + tokens::space::sm)
                                     .withSizeKeepingCentre(pathLine.getWidth() - geometry::firstRow.height - tokens::space::sm,
                                                            ValueLine::height(false)));
    parts.info.place(parts.tags, line(ValueLine::height(true)));

    put(parts.macros, rect(geometry::macros));
    const auto macros = rect(geometry::macros).reduced(tokens::space::md, 0).withTrimmedTop(geometry::groupCaptionHeight + tokens::space::sm);
    const auto cellWidth = macros.getWidth() / static_cast<int>(parts.macroKnobs.size());
    for (std::size_t index = 0; index < parts.macroKnobs.size(); ++index)
        parts.macros.place(parts.macroKnobs[index],
                           juce::Rectangle<int>(macros.getX() + static_cast<int>(index) * cellWidth, macros.getY(), cellWidth,
                                                parts.macroKnobs[index].preferredHeight()));

    put(parts.modeBox, rect(geometry::modeBox));
    const auto modes = rect(geometry::modeBox).reduced(tokens::space::md);
    parts.modeBox.place(parts.voiceMode, modes.withWidth(modes.getWidth() / 2).withHeight(ValueLine::height(true)));
    parts.modeBox.place(parts.slideMode, modes.withTrimmedLeft(modes.getWidth() / 2).withHeight(ValueLine::height(true)));

    put(parts.footer, rect(geometry::piano));
    parts.footer.place(parts.piano, rect(geometry::playing));
    parts.footer.place(parts.seaboard, rect(geometry::playing));
    parts.footer.place(parts.octaveDown, rect(geometry::octaveDown));
    parts.footer.place(parts.noteRange, rect(geometry::noteRange));
    parts.footer.place(parts.octaveUp, rect(geometry::octaveUp));
    parts.footer.place(parts.viewFrame, rect(geometry::pianoView));
    {
        // The selector draws its label line above the field. The frame shows only the field.
        const auto top = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        parts.viewSelector.setBounds(0, -top, parts.viewFrame.getWidth(), parts.viewFrame.getHeight() + top);
    }

    layoutRows();
}

bool PresetBrowserPage::keyPressed(const juce::KeyPress& key)
{
    // Escape closes the browser. The loaded preset stays loaded.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send(ClosePresetBrowser {});
        return true;
    }
    return false;
}

void PresetBrowserPage::send(PresetBrowserPageAction action)
{
    // The callback can replace itself, so it runs from a copy.
    if (auto callback = callback_)
        callback(action);
}

void PresetBrowserPage::sendQuery(PresetQuery query)
{
    send(PresetBrowserAction { SetQuery { std::move(query) } });
}

void PresetBrowserPage::load(const std::string& id)
{
    // The loaded row is already open, so a click on it sends nothing. An unreadable file never loads.
    if (id == model_.library.loadedId)
        return;
    const auto& rows = model_.library.rows;
    const auto found = std::find_if(rows.begin(), rows.end(), [&id](const auto& row) { return row.id == id; });
    if (found != rows.end() && readable(*found))
        send(PresetBrowserAction { LoadPreset { id } });
}

void PresetBrowserPage::update()
{
    auto& parts = *parts_;
    const auto& query = model_.library.query;

    // Library tiles. The search text narrows the tiles.
    std::size_t shown = 0;
    for (const auto& packModel : model_.library.packs)
    {
        const auto name = toString(packModel.name);
        if (parts.packSearch.isNotEmpty() && !name.containsIgnoreCase(parts.packSearch))
            continue;
        auto& tile = pooled(parts.tiles, shown, [this](PackTile& item, std::size_t)
                            {
                                parts_->packList.content.addChildComponent(item);
                                item.onClick = [this, &item]
                                {
                                    auto next = model_.library.query;
                                    const auto pack = item.getButtonText().toStdString();
                                    setMember(next.collections, pack, !hasValue(next.collections, pack));
                                    sendQuery(std::move(next));
                                };
                            });
        tile.setPack(name, packModel.art, hasValue(query.collections, packModel.name));
        tile.setVisible(true);
        ++shown;
    }
    for (auto index = shown; index < parts.tiles.size(); ++index)
        parts.tiles[index]->setVisible(false);

    // FILTERS
    const auto count = activeFilters(query);
    parts.filterCount.setText(count == 0 ? juce::String("No filters") : juce::String(count) + (count == 1 ? " filter" : " filters"));
    for (std::size_t group = 0; group < parts.groups.size(); ++group)
        for (std::size_t chip = 0; chip < parts.groups[group].chips.size(); ++chip)
            parts.groups[group].chips[chip]->setSelected(chipSelected(query, group, chip));
    ControlModel autoDetect;
    autoDetect.id = "browser.autoDetect";
    autoDetect.label = "AUTO DETECT";
    autoDetect.value = model_.autoDetect ? 1.0 : 0.0;
    autoDetect.compact = true;
    autoDetect.help = catalogHelp("browser.auto-detect");
    parts.autoDetect.setModel(autoDetect);

    // Tabs and tools
    const auto open = std::find_if(model_.playlists.begin(), model_.playlists.end(),
                                   [this](const auto& playlist) { return playlist.id == openPlaylist_; });
    const auto editable = open != model_.playlists.end() && !open->readOnly && !open->factory;
    if (view_ == PresetBrowserView::EditPlaylist && !editable)
        view_ = PresetBrowserView::Playlists;
    for (std::size_t index = 0; index < parts.tabButtons.size(); ++index)
    {
        TabModel tab;
        tab.id = juce::String("browser.tab.") + tabLabels[index];
        tab.label = tabLabels[index];
        tab.selected = static_cast<std::size_t>(view_) == index;
        tab.enabled = index != 2 || editable;
        tab.compact = true;
        parts.tabButtons[index].setModel(tab);
        std::vector<HelpNotice> notices;
        if (!tab.enabled)
            notices.push_back({ HelpNoticeKind::DisabledDependency, "No editable playlist is open.",
                                "Open a playlist in PLAYLISTS that is not read-only." });
        attachHelp(parts.tabButtons[index], catalogHelp(tabHelp[index], std::nullopt, std::move(notices)));
    }
    if (parts.resultsSearch.text().toStdString() != query.search)
    {
        TextModel results;
        results.id = "browser.resultsSearch";
        results.label = "Search results";
        results.placeholder = "Search";
        results.text = toString(query.search);
        results.labelVisible = false;
        results.compact = true;
        results.help = catalogHelp("browser.results-search");
        parts.resultsSearch.setModel(results);
    }
    parts.sort.setModel(iconModel("browser.sort", "Sort presets", Icon::Menu, query.sort == PresetSort::LastModified));
    attachHelp(parts.sort, catalogHelp("browser.sort", query.sort == PresetSort::Name ? "Name" : "Date modified"));
    parts.favorites.setModel(iconModel("browser.favorites", "Show favorites", Icon::Check, query.favoritesOnly));
    attachHelp(parts.favorites, catalogHelp("browser.favorites", query.favoritesOnly ? "On" : "Off"));
    // The piano is not a help target, so its footer area carries the help. The piano keeps the accessible text.
    const auto pianoHelp = catalogHelp("browser.piano", std::nullopt, model_.auditionNotices);
    parts.footer.setHelpModel(pianoHelp);
    parts.piano.setDescription(pianoHelp.has_value() ? descriptionText(*pianoHelp) : juce::String());
    PianoKeyboardModel piano;
    piano.id = "browser.piano";
    piano.label = "Audition piano";
    piano.enabled = model_.auditionNotices.empty();
    piano.statusCaption = piano.enabled
        ? juce::String()
        : juce::String("Audition unavailable");
    parts.piano.setModel(piano);
    parts.seaboard.setDescription(pianoHelp.has_value() ? descriptionText(*pianoHelp) : juce::String());
    updatePianoView();

    const auto presets = view_ == PresetBrowserView::Presets;
    const auto playlists = view_ == PresetBrowserView::Playlists;
    const auto edit = view_ == PresetBrowserView::EditPlaylist;
    const auto unreadable = model_.library.status.unreadableCount > 0
                         || std::any_of(model_.library.rows.begin(), model_.library.rows.end(),
                                        [](const auto& row) { return !readable(row); });
    parts.search.setVisible(presets || playlists);
    parts.tools.setVisible(presets);
    parts.list.setVisible(presets);
    parts.scanFooter.setVisible(presets && unreadable);
    parts.playlists.setVisible(playlists);
    parts.playlistFooter.setVisible(playlists);
    parts.nameArea.setVisible(edit);
    parts.order.setVisible(edit);
    parts.editFooter.setVisible(edit);

    const auto& status = model_.library.status;
    parts.scanSummary.setText(juce::String(status.unreadableCount) + " of " + juce::String(status.fileCount)
                              + " files did not open.");

    updateRows();
    updatePlaylists();
    updateEditor();
    updateInfo();
    layoutRows();
    repaint();
}

void PresetBrowserPage::updateRows()
{
    auto& parts = *parts_;
    const auto& rows = model_.library.rows;
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        const auto& row = rows[index];
        auto& item = pooled(parts.presetRows, index, [this](PresetRow& created, std::size_t)
                            {
                                auto& content = parts_->rows.content;
                                created.row.addKeyListener(&parts_->keys);
                                created.row.setEventCallback([this](const ItemEvent& event)
                                                             { load(event.id.toStdString()); });
                                setControl(created.heart, "Icon toggle");
                                created.heart.setEventCallback(
                                    [this, &created](const ItemEvent&)
                                    { send(PresetPlaylistAction { ToggleFavorite { created.uuid } }); });
                                content.addChildComponent(created.row);
                                content.addChildComponent(created.heart);
                            });
        const auto loaded = row.id == model_.library.loadedId;
        item.row.setModel(rowModel(row, loaded));
        setControl(item.row, readable(row) ? "Load row" : "Read-only row",
                   readable(row) ? "Preset name" : "File name and read error");
        item.uuid = row.uuid;
        item.heart.setModel(iconModel("browser.favorite." + toString(row.uuid), "Favorite preset", Icon::Check, row.favorite));
        attachHelp(item.heart, catalogHelp("browser.favorite", toString(row.name)));
        item.row.setVisible(true);
        item.heart.setVisible(readable(row) && model_.library.favoritesAvailable);
    }
    for (auto index = rows.size(); index < parts.presetRows.size(); ++index)
    {
        parts.presetRows[index]->row.setVisible(false);
        parts.presetRows[index]->heart.setVisible(false);
    }

    const auto& query = model_.library.query;
    std::vector<const PackTileModel*> selected;
    for (const auto& pack : model_.library.packs)
        if (hasValue(query.collections, pack.name))
            selected.push_back(&pack);
    const auto noLibraryRows = !selected.empty()
                            && std::none_of(selected.begin(), selected.end(),
                                            [](const auto* pack) { return pack->libraryRows > 0; });
    if (hasValue(query.locations, PresetLocation::Soundpacks) || hasValue(query.engines, PresetEngine::Equator))
        parts.empty.setText("Soundpacks and Equator 1 presets are outside the library.");
    else if (noLibraryRows)
        parts.empty.setText((selected.size() == 1 ? toString(selected.front()->name) + " has"
                                                  : juce::String("The selected packs have"))
                            + " no presets in the library. Soundpack files stay outside the library.");
    else
        parts.empty.setText("No presets match the filters.");
    parts.empty.setVisible(rows.empty());
}

void PresetBrowserPage::updatePlaylists()
{
    auto& parts = *parts_;
    for (std::size_t index = 0; index < model_.playlists.size(); ++index)
    {
        const auto& playlist = model_.playlists[index];
        auto& row = pooled(parts.playlistRows, index, [this](ListRow& created, std::size_t)
                           {
                               setControl(created, "Expandable row", "Playlist name and count");
                               created.setEventCallback([this](const ItemEvent& event)
                                                        { openPlaylist(event.id.toStdString()); });
                               parts_->playlistList.content.addChildComponent(created);
                           });
        ListRowModel model;
        model.id = toString(playlist.id);
        model.title = toString(playlist.name);
        model.statusText = juce::String(playlist.entries.size());
        model.compact = true;
        model.selected = playlist.id == openPlaylist_;
        model.help = catalogHelp("browser.playlist", model.title);
        row.setModel(model);
        row.setVisible(true);
    }
    for (auto index = model_.playlists.size(); index < parts.playlistRows.size(); ++index)
        parts.playlistRows[index]->setVisible(false);

    // The entries of the open playlist show under its row. An entry with no library row shows only its name.
    const auto open = std::find_if(model_.playlists.begin(), model_.playlists.end(),
                                   [this](const auto& playlist) { return playlist.id == openPlaylist_; });
    std::size_t shown = 0;
    if (open != model_.playlists.end())
        for (const auto& entry : open->entries)
        {
            const auto source = std::find_if(model_.library.rows.begin(), model_.library.rows.end(),
                                             [&entry](const auto& row) { return entry.rowId && row.id == *entry.rowId; });
            if (source == model_.library.rows.end() || !readable(*source))
                continue;
            auto& item = pooled(parts.entryRows, shown, [this](PresetRow& created, std::size_t)
                                {
                                    created.row.addKeyListener(&parts_->keys);
                                    created.row.setEventCallback([this](const ItemEvent& event)
                                                                 { load(event.id.toStdString()); });
                                    setControl(created.row, "Load row", "Preset name");
                                    setControl(created.heart, "Icon toggle");
                                    created.heart.setEventCallback(
                                        [this, &created](const ItemEvent&)
                                        { send(PresetPlaylistAction { ToggleFavorite { created.uuid } }); });
                                    parts_->entries.addChildComponent(created.row);
                                    parts_->entries.addChildComponent(created.heart);
                                });
            item.row.setModel(rowModel(*source, source->id == model_.library.loadedId));
            item.uuid = source->uuid;
            item.heart.setModel(iconModel("browser.entryFavorite." + toString(source->uuid), "Favorite preset", Icon::Check,
                                          source->favorite));
            attachHelp(item.heart, catalogHelp("browser.favorite", toString(source->name)));
            item.row.setVisible(true);
            item.heart.setVisible(model_.library.favoritesAvailable);
            ++shown;
        }
    for (auto index = shown; index < parts.entryRows.size(); ++index)
    {
        parts.entryRows[index]->row.setVisible(false);
        parts.entryRows[index]->heart.setVisible(false);
    }
    parts.entries.setVisible(shown > 0);
}

void PresetBrowserPage::updateEditor()
{
    auto& parts = *parts_;
    const auto open = std::find_if(model_.playlists.begin(), model_.playlists.end(),
                                   [this](const auto& playlist) { return playlist.id == openPlaylist_; });
    TextModel name;
    name.id = "browser.playlistName";
    name.label = "Playlist name";
    name.labelVisible = false;
    name.compact = true;
    name.text = open != model_.playlists.end() ? toString(open->name) : juce::String();
    name.help = catalogHelp("browser.playlist-name");
    if (!parts.playlistName.isDirty())
        parts.playlistName.setModel(name);

    const auto entries = open != model_.playlists.end() ? open->entries.size() : std::size_t { 0 };
    for (std::size_t index = 0; index < entries; ++index)
    {
        const auto& entry = open->entries[index];
        auto& item = pooled(parts.editRows, index, [this](EditRow& created, std::size_t at)
                            {
                                setControl(created.row, "Read-only row", "Playlist preset name");
                                created.handle.getProperties().set(labelKey, "Reorder preset");
                                created.handle.onMove = [this, at](int rows)
                                {
                                    const auto count = static_cast<int>(parts_->editCount);
                                    const auto to = juce::jlimit(0, count - 1, static_cast<int>(at) + rows);
                                    if (to != static_cast<int>(at))
                                        send(PresetPlaylistAction { MovePlaylistEntry { openPlaylist_, at,
                                                                                        static_cast<std::size_t>(to) } });
                                };
                                created.remove.setEventCallback(
                                    [this, at](const ItemEvent&)
                                    { send(PresetPlaylistAction { RemovePlaylistEntry { openPlaylist_, at } }); });
                                for (auto* child : std::initializer_list<juce::Component*> { &created.handle, &created.row,
                                                                                             &created.remove })
                                    parts_->order.addChildComponent(*child);
                            });
        ListRowModel row;
        row.id = "browser.entry." + juce::String(index);
        row.title = toString(entry.name);
        row.compact = true;
        row.help = catalogHelp("browser.playlist-entry", row.title);
        item.row.setModel(row);
        const auto handleHelp = catalogHelp("browser.reorder", row.title);
        item.handle.setHelpModel(handleHelp);
        item.handle.setDescription(handleHelp.has_value() ? descriptionText(*handleHelp) : juce::String());
        item.remove.setModel(iconModel("browser.remove." + juce::String(index), "Remove preset", Icon::Remove));
        attachHelp(item.remove, catalogHelp("browser.remove-entry", row.title));
        for (auto* child : std::initializer_list<juce::Component*> { &item.handle, &item.row, &item.remove })
            child->setVisible(true);
    }
    for (auto index = entries; index < parts.editRows.size(); ++index)
        for (auto* child : std::initializer_list<juce::Component*> { &parts.editRows[index]->handle,
                                                                     &parts.editRows[index]->row,
                                                                     &parts.editRows[index]->remove })
            child->setVisible(false);
    parts.editCount = entries;
}

void PresetBrowserPage::updateInfo()
{
    auto& parts = *parts_;
    const auto shown = model_.details.has_value();
    for (auto* child : std::initializer_list<juce::Component*> { &parts.lastModified, &parts.name, &parts.reveal,
                                                                 &parts.path, &parts.tags, &parts.voiceMode,
                                                                 &parts.slideMode })
        child->setVisible(shown);
    for (auto& knob : parts.macroKnobs)
        knob.setVisible(shown);
    if (!shown)
        return;

    const auto& details = *model_.details;
    parts.lastModified.setValue(toString(details.lastModified));
    parts.name.setText(toString(details.name));
    parts.path.setValue(toString(details.path));
    juce::StringArray tags;
    for (const auto& tag : details.tags)
        tags.add(toString(tag));
    parts.tags.setValue(tags.joinIntoString(", "));
    parts.voiceMode.setValue(toString(details.voiceMode));
    parts.slideMode.setValue(toString(details.slideMode));
    for (std::size_t index = 0; index < parts.macroKnobs.size(); ++index)
    {
        ControlModel knob;
        knob.id = juce::String("browser.macro.") + juce::String(static_cast<int>(index) + 1);
        knob.label = macroLabels[index];
        knob.value = details.macros[index];
        knob.defaultValue = 0.0;
        knob.format = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
        knob.help = catalogHelp(macroHelp[index], std::nullopt, model_.auditionNotices);
        parts.macroKnobs[index].setModel(knob);
    }
}

void PresetBrowserPage::layoutRows()
{
    auto& parts = *parts_;
    const auto row = rect(geometry::firstRow);
    const auto inset = row.getPosition() - rect(geometry::list).getPosition();
    const auto heart = geometry::firstRow.height;

    // Preset rows. The scan footer covers the bottom of the list when it shows.
    auto listHeight = parts.list.getHeight();
    if (parts.scanFooter.isVisible())
        listHeight = geometry::footer.y - geometry::list.y;
    parts.rows.viewport.setBounds(0, 0, parts.list.getWidth(), listHeight);
    parts.empty.setBounds(parts.list.getLocalBounds().withHeight(geometry::rowStep * 2));
    std::size_t visible = 0;
    int loadedY = -1;
    for (auto& item : parts.presetRows)
    {
        if (!item->row.isVisible())
            continue;
        const auto y = inset.y + static_cast<int>(visible) * geometry::rowStep;
        item->row.setBounds(inset.x, y, row.getWidth(), row.getHeight());
        item->heart.setBounds(inset.x + row.getWidth() - heart, y, heart, heart);
        if (item->row.model().selected)
            loadedY = y;
        ++visible;
    }
    parts.rows.content.setSize(parts.list.getWidth(), inset.y * 2 + static_cast<int>(visible) * geometry::rowStep);
    // The loaded row stays in view.
    const auto& viewport = parts.rows.viewport;
    if (loadedY >= 0 && (loadedY < viewport.getViewPositionY()
                         || loadedY + row.getHeight() > viewport.getViewPositionY() + viewport.getMaximumVisibleHeight()))
        parts.rows.viewport.setViewPosition(0, loadedY - inset.y);

    // Playlist rows, with the entries of the open playlist under its row.
    auto y = inset.y;
    const auto entryIndent = tokens::space::lg;
    for (auto& playlistRow : parts.playlistRows)
    {
        if (!playlistRow->isVisible())
            continue;
        playlistRow->setBounds(inset.x, y, row.getWidth(), row.getHeight());
        y += geometry::rowStep;
        if (playlistRow->model().selected && parts.entries.isVisible())
        {
            auto shown = 0;
            for (auto& item : parts.entryRows)
                if (item->row.isVisible())
                {
                    item->row.setBounds(0, shown * geometry::rowStep, row.getWidth() - entryIndent, row.getHeight());
                    item->heart.setBounds(row.getWidth() - entryIndent - heart, shown * geometry::rowStep, heart, heart);
                    ++shown;
                }
            parts.entries.setBounds(inset.x + entryIndent, y, row.getWidth() - entryIndent, shown * geometry::rowStep);
            y += shown * geometry::rowStep;
        }
    }
    parts.playlistList.content.setSize(parts.playlists.getWidth(), y + inset.y);

    // EDIT PLAYLIST entries: the handle, the name, and the remove button.
    auto index = 0;
    for (auto& item : parts.editRows)
    {
        if (!item->row.isVisible())
            continue;
        const auto top = index * geometry::rowStep;
        const auto width = parts.order.getWidth();
        item->handle.setBounds(0, top, heart, heart);
        item->row.setBounds(heart + tokens::space::xs, top, width - 2 * (heart + tokens::space::xs), row.getHeight());
        item->remove.setBounds(width - heart, top, heart, heart);
        ++index;
    }

    // Three Soundpack tiles in each row, centred in the column.
    const auto tileWidth = tokens::size::equator2TileWidth;
    const auto tileHeight = tokens::size::equator2TileHeight;
    const auto rowWidth = tileWidth * 3 + geometry::packGap * 2;
    const auto left = (geometry::packs.width - rowWidth) / 2;
    auto tile = 0;
    for (auto& item : parts.tiles)
    {
        if (!item->isVisible())
            continue;
        item->setBounds(left + (tile % 3) * (tileWidth + geometry::packGap),
                        geometry::packGap + (tile / 3) * (tileHeight + geometry::packGap), tileWidth, tileHeight);
        ++tile;
    }
    parts.packList.content.setSize(geometry::packs.width,
                                   geometry::packGap + ((tile + 2) / 3) * (tileHeight + geometry::packGap));
}
} // namespace solstice::ui
