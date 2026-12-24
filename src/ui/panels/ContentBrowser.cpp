#include "panels/ContentBrowser.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <utility>

namespace solstice::ui
{
namespace
{
namespace geometry = tokens::canvas::contentBrowser;

const juce::String topic { "synth.source-content" };
const juce::String singleCycle { "Single Cycle" };
constexpr std::array<const char*, 3> filterLabels { "SOUNDPACKS", "FACTORY", "USER" };

ContentFilter filterOf(ContentOrigin origin)
{
    switch (origin)
    {
        case ContentOrigin::Soundpack:
            return ContentFilter::Soundpacks;
        case ContentOrigin::BuiltIn:
        case ContentOrigin::Factory:
            return ContentFilter::Factory;
        case ContentOrigin::User:
            return ContentFilter::User;
        case ContentOrigin::Stored:
            break;
    }
    return ContentFilter::All;
}

IconButtonModel iconModel(const juce::String& id, const juce::String& label, Icon icon, bool enabled = true)
{
    IconButtonModel model;
    model.id = id;
    model.label = label;
    model.icon = icon;
    model.framed = false;
    model.enabled = enabled;
    model.compact = true;
    return model;
}

// "Single Cycle" comes first, as in Equator2. The other categories are in alphabetical order.
bool categoryBefore(const juce::String& left, const juce::String& right)
{
    const auto leftFirst = left.equalsIgnoreCase(singleCycle);
    const auto rightFirst = right.equalsIgnoreCase(singleCycle);
    if (leftFirst != rightFirst)
        return leftFirst;
    return left.compareNatural(right) < 0;
}

juce::String kindName(ContentKind kind, bool plural)
{
    if (kind == ContentKind::Wavetable)
        return plural ? "WAVETABLES" : "wavetable";
    return plural ? "SAMPLES" : "instrument";
}

// Counts the row clicks in progress, so an update during a click keeps the clicked row alive.
class ClickScope final
{
public:
    explicit ClickScope(int& depth) : depth_(depth) { ++depth_; }
    ~ClickScope() { --depth_; }
    ClickScope(const ClickScope&) = delete;
    ClickScope& operator=(const ClickScope&) = delete;

private:
    int& depth_;
};
} // namespace

bool isContentAudioFile(const juce::String& path)
{
    const auto extension = juce::File::createFileWithoutCheckingPath(path).getFileExtension();
    for (const auto* known : { ".wav", ".aif", ".aiff", ".flac" })
        if (extension.equalsIgnoreCase(known))
            return true;
    return false;
}

// One category, Soundpack, or item row. A selected row has the selected fill and an accent bar at the left edge, as
// the loaded item in Equator2.
class ContentBrowser::Row final : public juce::Button, public SettableHelpTarget
{
public:
    Row(const juce::String& label, bool separator) : juce::Button(label), separator_(separator)
    {
        setTitle(label);
        setClickingTogglesState(false);
        setToggleable(true);
        // The browser keeps the keyboard focus, so Up and Down step through the items after a click.
        setWantsKeyboardFocus(false);
    }

    void paintButton(juce::Graphics& graphics, bool highlighted, bool down) override
    {
        const auto selected = getToggleState();
        auto area = getLocalBounds().toFloat();
        if (selected || ((highlighted || down) && isEnabled()))
        {
            graphics.setColour(colour(selected ? tokens::colour::selected : tokens::colour::raisedControl));
            graphics.fillRect(area);
        }
        if (selected)
        {
            graphics.setColour(colour(tokens::colour::focus));
            graphics.fillRect(area.withWidth(tokens::size::indicatorWidth));
        }
        if (separator_)
        {
            graphics.setColour(colour(tokens::colour::hairline));
            graphics.fillRect(area.removeFromBottom(tokens::size::hairline));
        }
        const auto ink = !isEnabled() ? tokens::colour::disabledInk
                       : selected     ? tokens::colour::primaryInk
                                      : tokens::colour::secondaryInk;
        drawText(graphics, getButtonText(),
                 getLocalBounds().withTrimmedLeft(geometry::rowTextInset).withTrimmedRight(tokens::space::xs),
                 tokens::type::controlValue, colour(ink));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        // Each row reports its selected state, so a screen reader names the loaded item and the active filter.
        class Handler final : public juce::AccessibilityHandler
        {
        public:
            explicit Handler(Row& row)
                : juce::AccessibilityHandler(row, juce::AccessibilityRole::listItem,
                                             juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press,
                                                                                    [&row] { row.triggerClick(); })),
                  row_(row)
            {
            }

            juce::AccessibleState getCurrentState() const override
            {
                const auto state = juce::AccessibilityHandler::getCurrentState().withSelectable();
                return row_.getToggleState() ? state.withSelected() : state;
            }

        private:
            Row& row_;
        };
        return std::make_unique<Handler>(*this);
    }

private:
    bool separator_;
};

// The dashed area under the categories. A drop of audio files on it asks the owner to import them.
class ContentBrowser::DropZone final : public juce::Component, public juce::FileDragAndDropTarget,
                                       public SettableHelpTarget
{
public:
    explicit DropZone(ContentBrowser& owner) : owner_(owner)
    {
        setTitle("Drop files");
        setWantsKeyboardFocus(false);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return owner_.model_.enabled && std::any_of(files.begin(), files.end(), isContentAudioFile);
    }

    void fileDragEnter(const juce::StringArray&, int, int) override
    {
        setActive(true);
    }

    void fileDragExit(const juce::StringArray&) override
    {
        setActive(false);
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        setActive(false);
        juce::StringArray audio;
        for (const auto& file : files)
            if (isContentAudioFile(file))
                audio.add(file);
        if (!audio.isEmpty())
            owner_.send(ContentImport { owner_.model_.source, owner_.model_.kind, audio });
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto frame = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
        graphics.setColour(colour(active_ ? tokens::colour::raisedControl : tokens::colour::controlWell));
        graphics.fillRoundedRectangle(frame, tokens::size::controlRadius);

        juce::Path outline;
        outline.addRoundedRectangle(frame.reduced(static_cast<float>(tokens::space::sm)), tokens::size::controlRadius);
        juce::Path dashed;
        const float dashes[] { geometry::dropDash, geometry::dropDash };
        juce::PathStrokeType(tokens::size::hairline).createDashedStroke(dashed, outline, dashes, 2);
        graphics.setColour(colour(active_ ? tokens::colour::focus : tokens::colour::caption));
        graphics.fillPath(dashed);

        const auto line = tokens::type::sectionTitle.lineHeight;
        auto text = getLocalBounds().withSizeKeepingCentre(getWidth(), line * 2);
        drawText(graphics, "DROP " + kindName(owner_.model_.kind, true), text.removeFromTop(line),
                 tokens::type::sectionTitle, juce::Justification::centred);
        drawText(graphics, "HERE", text, tokens::type::sectionTitle, colour(tokens::colour::focus),
                 juce::Justification::centred);
    }

private:
    void setActive(bool active)
    {
        active_ = active;
        repaint();
    }

    ContentBrowser& owner_;
    bool active_ { false };
};

ContentBrowser::ContentBrowser()
    : categories_(categoryContent_,
                  [this](int)
                  {
                      const auto packRows = packNames_.isEmpty() ? 0 : packNames_.size() + 2;
                      return (packRows + categoryNames_.size()) * geometry::rowHeight;
                  }),
      items_(itemContent_, [this](int) { return static_cast<int>(shown_.size()) * geometry::rowHeight; }),
      drop_(std::make_unique<DropZone>(*this))
{
    setName("content browser");
    setComponentID("contentBrowser");
    setTitle("Content browser");
    setWantsKeyboardFocus(true);

    for (std::size_t index = 0; index < tabs_.size(); ++index)
    {
        auto& tab = tabs_[index];
        tab.setEventCallback([this, index](const ItemEvent&)
                             { selectFilter(static_cast<ContentFilter>(static_cast<int>(index) + 1)); });
        addAndMakeVisible(tab);
    }

    TextModel search;
    search.id = "contentBrowser.search";
    search.label = "Search for content by name";
    search.placeholder = "Search";
    search.labelVisible = false;
    search.compact = true;
    search.help = help({});
    searchField_.setModel(search);
    searchField_.setEventCallback([this](const TextEvent& event)
    {
        if (event.text == search_)
            return;
        search_ = event.text;
        rebuild();
    });
    addAndMakeVisible(searchField_);

    refresh_.setModel(iconModel("contentBrowser.refresh", "Scan the Soundpack, Factory, and User folders again", Icon::Reset));
    refresh_.setEventCallback([this](const ItemEvent&) { send(ContentRefresh { model_.kind }); });
    addAndMakeVisible(refresh_);
    close_.setModel(iconModel("contentBrowser.close", "Close the content browser", Icon::Close));
    close_.setEventCallback([this](const ItemEvent&) { closeBrowser(); });
    addAndMakeVisible(close_);
    reveal_.setEventCallback([this](const ItemEvent&)
    {
        if (const auto path = footerPath(); path.isNotEmpty())
            send(ContentReveal { path });
    });
    addAndMakeVisible(reveal_);
    addAndMakeVisible(path_);

    categoryContent_.setTitle("Categories");
    itemContent_.setTitle("Items");
    packTitle_.setText(filterLabels[0]);
    categoryTitle_.setText("CATEGORIES");
    categoryContent_.addChildComponent(packTitle_);
    categoryContent_.addChildComponent(categoryTitle_);
    addAndMakeVisible(categories_);
    addAndMakeVisible(items_);
    addAndMakeVisible(*drop_);

    setSize(geometry::width, geometry::height);
    setModel({});
}

ContentBrowser::~ContentBrowser() = default;

juce::FileDragAndDropTarget& ContentBrowser::dropTarget() noexcept
{
    return *drop_;
}

juce::Button& ContentBrowser::packRow(int index) const
{
    return *packRows_.at(static_cast<std::size_t>(index));
}

juce::Button& ContentBrowser::categoryRow(int index) const
{
    return *categoryRows_.at(static_cast<std::size_t>(index));
}

juce::Button& ContentBrowser::itemRow(int index) const
{
    return *itemRows_.at(static_cast<std::size_t>(index));
}

void ContentBrowser::setModel(ContentBrowserModel model)
{
    const auto moved = model.current != model_.current;
    model_ = std::move(model);
    if (moved)
        revealPending_ = true;
    rebuild();
}

void ContentBrowser::reset()
{
    const auto& items = model_.items;
    const auto current = model_.current;
    filter_ = current >= 0 && current < static_cast<int>(items.size())
                ? filterOf(items[static_cast<std::size_t>(current)].origin)
                : ContentFilter::All;
    category_ = {};
    pack_ = {};
    search_ = {};
    searchField_.clear();
    items_.setViewPosition(0, 0);
    categories_.setViewPosition(0, 0);
    revealPending_ = true;
    rebuild();
}

void ContentBrowser::setActionCallback(ContentBrowserCallback callback)
{
    callback_ = std::move(callback);
}

void ContentBrowser::setCloseCallback(std::function<void()> callback)
{
    closeCallback_ = std::move(callback);
}

std::optional<HelpModel> ContentBrowser::help(const juce::String& value, std::vector<HelpNotice> notices) const
{
    return catalogHelp(topic.toStdString(), value.isNotEmpty() ? std::optional<juce::String>(value) : std::nullopt,
                       std::move(notices));
}

bool ContentBrowser::inFilter(const ContentItem& item) const
{
    return filter_ == ContentFilter::All || filterOf(item.origin) == filter_;
}

juce::String ContentBrowser::footerPath() const
{
    const auto current = model_.current;
    const auto loaded = current >= 0 && current < static_cast<int>(model_.items.size());
    if (filter_ == ContentFilter::User || !loaded)
        return model_.userFolder;
    return model_.items[static_cast<std::size_t>(current)].path;
}

void ContentBrowser::rebuild()
{
    const auto& items = model_.items;
    const auto soundpacks = filter_ == ContentFilter::Soundpacks;
    const auto currentIndex = model_.current;
    const auto currentName = currentIndex >= 0 && currentIndex < static_cast<int>(items.size())
                               ? items[static_cast<std::size_t>(currentIndex)].name
                               : juce::String();

    // The Soundpack list and the category list follow the filter tab. The search changes only the items.
    packNames_.clear();
    categoryNames_.clear();
    for (const auto& item : items)
    {
        if (!inFilter(item))
            continue;
        if (soundpacks && item.pack.isNotEmpty())
            packNames_.addIfNotAlreadyThere(item.pack);
        if (item.category.isNotEmpty() && (pack_.isEmpty() || item.pack == pack_))
            categoryNames_.addIfNotAlreadyThere(item.category);
    }
    packNames_.sortNatural();
    std::sort(categoryNames_.begin(), categoryNames_.end(), categoryBefore);
    if (!packNames_.contains(pack_))
        pack_ = {};
    if (!categoryNames_.contains(category_))
        category_ = {};

    shown_.clear();
    for (int index = 0; index < static_cast<int>(items.size()); ++index)
    {
        const auto& item = items[static_cast<std::size_t>(index)];
        if (!inFilter(item) || (pack_.isNotEmpty() && item.pack != pack_)
            || (category_.isNotEmpty() && item.category != category_))
            continue;
        if (search_.isNotEmpty() && !item.name.containsIgnoreCase(search_) && !item.category.containsIgnoreCase(search_)
            && !item.pack.containsIgnoreCase(search_))
            continue;
        shown_.push_back(index);
    }
    std::stable_sort(shown_.begin(), shown_.end(),
                     [&items](int left, int right)
                     {
                         return items[static_cast<std::size_t>(left)].name.compareNatural(
                                    items[static_cast<std::size_t>(right)].name)
                              < 0;
                     });

    const auto enabled = model_.enabled;
    if (clicking_ == 0)
        retired_.clear();
    for (auto* rows : { &packRows_, &categoryRows_, &itemRows_ })
    {
        for (auto& row : *rows)
        {
            if (auto* parent = row->getParentComponent())
                parent->removeChildComponent(row.get());
            retired_.push_back(std::move(row));
        }
        rows->clear();
    }

    const auto makeRows = [this, enabled](std::vector<std::unique_ptr<Row>>& rows, const juce::StringArray& names,
                                          const juce::String& selected, std::function<void(const juce::String&)> click)
    {
        for (const auto& name : names)
        {
            auto row = std::make_unique<Row>(name, false);
            row->setToggleState(name == selected, juce::dontSendNotification);
            row->setEnabled(enabled);
            row->setHelpModel(help(name));
            row->onClick = [this, click, name]
            {
                const ClickScope scope(clicking_);
                click(name);
            };
            categoryContent_.addAndMakeVisible(*row);
            rows.push_back(std::move(row));
        }
    };
    makeRows(packRows_, packNames_, pack_, [this](const juce::String& name)
    {
        pack_ = pack_ == name ? juce::String() : name;
        category_ = {};
        rebuild();
        showListStart();
    });
    makeRows(categoryRows_, categoryNames_, category_, [this](const juce::String& name)
    {
        category_ = category_ == name ? juce::String() : name;
        rebuild();
        showListStart();
    });
    packTitle_.setVisible(!packNames_.isEmpty());
    categoryTitle_.setVisible(!packNames_.isEmpty());

    for (const auto index : shown_)
    {
        const auto& item = items[static_cast<std::size_t>(index)];
        auto row = std::make_unique<Row>(item.name, true);
        row->setToggleState(index == currentIndex, juce::dontSendNotification);
        row->setEnabled(enabled && item.available);
        std::vector<HelpNotice> notices;
        if (!item.available)
            notices.push_back({ HelpNoticeKind::DisabledDependency,
                                "The file of " + item.name + " is not on this computer.",
                                "Install the pack that has this " + kindName(model_.kind, false)
                                    + ", or select an available " + kindName(model_.kind, false) + "." });
        row->setHelpModel(help(item.name, std::move(notices)));
        row->onClick = [this, index]
        {
            const ClickScope scope(clicking_);
            chooseItem(index);
        };
        itemContent_.addAndMakeVisible(*row);
        itemRows_.push_back(std::move(row));
    }

    for (std::size_t index = 0; index < tabs_.size(); ++index)
    {
        TabModel tab;
        tab.id = juce::String("contentBrowser.filter.") + filterLabels[index];
        tab.label = filterLabels[index];
        tab.selected = static_cast<int>(filter_) == static_cast<int>(index) + 1;
        tab.enabled = enabled;
        tab.compact = true;
        tabs_[index].setModel(tab);
        attachHelp(tabs_[index], help(tab.label));
    }

    const auto path = footerPath();
    path_.setText(path);
    reveal_.setModel(iconModel("contentBrowser.reveal", "Show the folder in File Explorer", Icon::Folder,
                               enabled && path.isNotEmpty()));
    attachHelp(reveal_, help(path));
    auto refresh = refresh_.model();
    refresh.enabled = enabled;
    refresh_.setModel(refresh);
    attachHelp(refresh_, help({}));
    attachHelp(close_, help(currentName));
    drop_->setHelpModel(help({}));
    drop_->repaint();
    setHelpModel(help(currentName));

    categories_.relayout();
    items_.relayout();
    // The tab widths follow their labels, so the header layout runs again.
    resized();
    repaint();
}

void ContentBrowser::layoutLists()
{
    const auto row = geometry::rowHeight;
    auto y = 0;
    const auto width = categoryContent_.getWidth();
    if (!packNames_.isEmpty())
    {
        packTitle_.setBounds(geometry::rowTextInset, y, width - geometry::rowTextInset, row);
        y += row;
        for (auto& pack : packRows_)
        {
            pack->setBounds(0, y, width, row);
            y += row;
        }
        categoryTitle_.setBounds(geometry::rowTextInset, y, width - geometry::rowTextInset, row);
        y += row;
    }
    for (auto& category : categoryRows_)
    {
        category->setBounds(0, y, width, row);
        y += row;
    }

    const auto itemWidth = itemContent_.getWidth();
    for (std::size_t index = 0; index < itemRows_.size(); ++index)
        itemRows_[index]->setBounds(0, static_cast<int>(index) * row, itemWidth, row);

    if (revealPending_ && items_.getHeight() > 0)
    {
        revealPending_ = false;
        revealCurrent(true);
    }
}

// A new category or Soundpack list starts at its first row, or at the current item when the list has it.
void ContentBrowser::showListStart()
{
    items_.setViewPosition(0, 0);
    revealCurrent(true);
}

void ContentBrowser::revealCurrent(bool centre)
{
    const auto found = std::find(shown_.begin(), shown_.end(), model_.current);
    if (found == shown_.end())
        return;

    const auto row = geometry::rowHeight;
    const auto top = static_cast<int>(found - shown_.begin()) * row;
    const auto view = items_.getViewArea();
    if (top >= view.getY() && top + row <= view.getBottom())
        return;
    items_.setViewPosition(0, centre ? top - (view.getHeight() - row) / 2 : top);
}

void ContentBrowser::chooseItem(int item)
{
    if (item < 0 || item >= static_cast<int>(model_.items.size()) || item == model_.current
        || !model_.items[static_cast<std::size_t>(item)].available)
        return;
    send(ContentEvent { model_.source, item, model_.kind });
}

void ContentBrowser::step(int delta)
{
    const auto count = static_cast<int>(shown_.size());
    if (count == 0)
        return;

    // The step starts at the loaded item in the shown list. With no loaded item there, Down starts at the top and Up
    // at the bottom. Each item that is not available is skipped.
    const auto found = std::find(shown_.begin(), shown_.end(), model_.current);
    auto position = found != shown_.end() ? static_cast<int>(found - shown_.begin()) : (delta > 0 ? -1 : count);
    for (position += delta; position >= 0 && position < count; position += delta)
    {
        const auto index = shown_[static_cast<std::size_t>(position)];
        if (model_.items[static_cast<std::size_t>(index)].available)
        {
            chooseItem(index);
            return;
        }
    }
}

void ContentBrowser::selectFilter(ContentFilter filter)
{
    filter_ = filter_ == filter ? ContentFilter::All : filter;
    category_ = {};
    pack_ = {};
    items_.setViewPosition(0, 0);
    categories_.setViewPosition(0, 0);
    revealPending_ = true;
    rebuild();
}

void ContentBrowser::send(const ContentBrowserAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void ContentBrowser::closeBrowser()
{
    if (closeCallback_)
        closeCallback_();
}

bool ContentBrowser::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown() || key.getModifiers().isCommandDown())
        return false;
    if (code == juce::KeyPress::escapeKey || code == juce::KeyPress::returnKey)
    {
        closeBrowser();
        return true;
    }
    if (code == juce::KeyPress::downKey || code == juce::KeyPress::upKey)
    {
        step(code == juce::KeyPress::downKey ? 1 : -1);
        return true;
    }
    return false;
}

void ContentBrowser::paint(juce::Graphics& graphics)
{
    const auto area = getLocalBounds();
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRect(area);

    // Hairlines under the header, between the two columns, and over the footer.
    graphics.setColour(colour(tokens::colour::hairline));
    const auto line = static_cast<int>(tokens::size::hairline);
    graphics.fillRect(0, geometry::headerHeight - line, getWidth(), line);
    graphics.fillRect(geometry::categoryWidth, geometry::headerHeight, line,
                      getHeight() - geometry::headerHeight - geometry::footerHeight);
    graphics.fillRect(0, getHeight() - geometry::footerHeight, getWidth(), line);
    graphics.drawRect(area, line);
}

void ContentBrowser::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(geometry::headerHeight).withTrimmedBottom(static_cast<int>(tokens::size::hairline));
    auto footer = area.removeFromBottom(geometry::footerHeight).withTrimmedTop(static_cast<int>(tokens::size::hairline));

    const auto button = tokens::editor::headerButton;
    header.removeFromRight(tokens::space::xs);
    close_.setBounds(header.removeFromRight(button).withSizeKeepingCentre(button, button));
    header.removeFromRight(tokens::space::xs);
    refresh_.setBounds(header.removeFromRight(button).withSizeKeepingCentre(button, button));
    header.removeFromRight(tokens::space::sm);
    const auto searchHeight = juce::jmin(header.getHeight(), searchField_.preferredHeight());
    searchField_.setBounds(header.removeFromRight(geometry::searchWidth).withSizeKeepingCentre(geometry::searchWidth, searchHeight));
    for (auto& tab : tabs_)
        tab.setBounds(header.removeFromLeft(tab.preferredWidth(geometry::tabPadding)));

    reveal_.setBounds(footer.removeFromLeft(button + tokens::space::sm * 2).withSizeKeepingCentre(button, button));
    path_.setBounds(footer.withTrimmedRight(tokens::space::sm));

    auto left = area.removeFromLeft(geometry::categoryWidth);
    area.removeFromLeft(static_cast<int>(tokens::size::hairline));
    items_.setBounds(area);
    const auto dropHeight = juce::jmin(left.getHeight(), geometry::listHeight - geometry::categoryHeight);
    drop_->setBounds(left.removeFromBottom(dropHeight).reduced(tokens::space::sm));
    categories_.setBounds(left);
    layoutLists();
}
} // namespace solstice::ui
