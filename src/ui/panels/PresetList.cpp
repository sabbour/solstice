#include "panels/PresetList.h"

#include "theme/SolsticeTheme.h"

#include "components/SegmentedSelector.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int emptyHeight { tokens::space::xl * 2 + tokens::type::detail.lineHeight };

int typeCellWidth()
{
    // Both segments get the width of the longer option, so MPE and Standard have equal targets.
    const auto option = static_cast<int>(std::ceil(textWidth("Standard", tokens::type::compactButton)));
    return (option + tokens::space::sm * 2) * 2;
}

double typeValue(PresetType type)
{
    return type == PresetType::Mpe ? 0.0 : 1.0;
}
} // namespace

/**
 * Holds the compact type selector of one row. The selector reserves a label
 * line above its strip. The cell shows only the strip, so the strip centres in
 * the row and the label line stays out of the row.
 */
class PresetList::TypeCell final : public juce::Component
{
public:
    TypeCell()
    {
        selector_.setOptions({ presetTypeName(PresetType::Mpe), presetTypeName(PresetType::Standard) });
        addAndMakeVisible(selector_);
    }

    SegmentedSelector& selector() noexcept { return selector_; }

    void resized() override
    {
        const auto labelLine = tokens::type::controlLabel.lineHeight + tokens::space::xs;
        selector_.setBounds(0, -labelLine, getWidth(), selector_.preferredHeight());
    }

private:
    SegmentedSelector selector_;
};

PresetList::PresetList()
    : SectionTile("Presets")
{
    search_.setEventCallback([this](const TextEvent& event)
    {
        // Preview, Commit, and Cancel all carry the text that the field shows. The owner filters on each change.
        if (event.text != model_.searchText)
            send({ PresetAction::Search, model_.packId, {}, false, PresetType::Mpe, event.text });
    });
    selectAll_.onClick = [this] { selectAllVisible(); };
    clear_.onClick = [this] { clearVisible(); };
    addFromFile_.onClick = [this] { requestAddFromFile(); };

    for (auto* button : { &selectAll_, &clear_, &addFromFile_ })
        addAndMakeVisible(*button);

    addAndMakeVisible(search_);
    setModel({});
}

PresetList::~PresetList()
{
    for (auto* button : { &selectAll_, &clear_, &addFromFile_ })
        button->onClick = nullptr;
}

bool PresetList::acceptsInput() const noexcept
{
    return model_.enabled && model_.packId.isNotEmpty();
}

std::vector<HelpNotice> PresetList::inputNotices() const
{
    if (!model_.enabled)
        return { installRunningNotice() };
    if (model_.packId.isEmpty())
        return { { HelpNoticeKind::DisabledDependency, "No pack is active.", "Click a pack in the library." } };
    return {};
}

void PresetList::setModel(PresetListModel model)
{
    model_ = std::move(model);
    visible_ = filterPresets(model_.presets, model_.searchText);
    setComponentID(model_.id);

    const auto checkedCount = std::count_if(model_.presets.begin(), model_.presets.end(),
                                            [](const PresetItem& preset) { return preset.checked; });
    TextModel search;
    search.id = model_.id + ".search";
    search.label = "Search presets";
    search.labelVisible = false;
    search.text = model_.searchText;
    search.placeholder = "Search presets";
    search.detail = juce::String(checkedCount) + " of " + juce::String(model_.presets.size()) + " presets selected";
    search.enabled = acceptsInput();
    search.help = catalogHelp("install.presets.search", std::nullopt, inputNotices());
    search_.setModel(search);

    selectAll_.setComponentID(model_.id + ".selectAll");
    clear_.setComponentID(model_.id + ".clear");
    addFromFile_.setComponentID(model_.id + ".addFromFile");
    // Select All and Clear act on the visible rows only. Each button is enabled when it can change a visible row.
    selectAll_.setEnabled(acceptsInput() && !visibleIds(false).isEmpty());
    clear_.setEnabled(acceptsInput() && !visibleIds(true).isEmpty());
    addFromFile_.setEnabled(acceptsInput());

    auto selectAllNotices = inputNotices();
    if (selectAllNotices.empty() && visibleIds(false).isEmpty())
        selectAllNotices.push_back({ HelpNoticeKind::DisabledDependency, "Each preset in the list is selected.", {} });
    attachHelp(selectAll_, catalogHelp("install.presets.select-all", std::nullopt, std::move(selectAllNotices)));
    auto clearNotices = inputNotices();
    if (clearNotices.empty() && visibleIds(true).isEmpty())
        clearNotices.push_back({ HelpNoticeKind::DisabledDependency, "No preset in the list is selected.", {} });
    attachHelp(clear_, catalogHelp("install.presets.clear", std::nullopt, std::move(clearNotices)));
    attachHelp(addFromFile_, catalogHelp("install.presets.add-from-file", std::nullopt, inputNotices()));

    while (rows_.size() < visible_.size())
        addRow();

    const auto trailing = typeCellWidth() + tokens::space::md;

    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        const auto shown = index < visible_.size();
        rows_[index]->setVisible(shown);
        types_[index]->setVisible(shown);

        if (!shown)
            continue;

        const auto& preset = model_.presets[visible_[index]];
        ListRowModel row;
        row.id = model_.id + ".preset." + preset.id;
        row.title = preset.name;
        row.detail = preset.uuid;
        row.checkable = true;
        row.checked = preset.checked;
        row.enabled = acceptsInput();
        row.trailingWidth = trailing;
        row.help = catalogHelp("install.presets.preset", std::nullopt, inputNotices());
        rows_[index]->setModel(row);

        ControlModel type;
        type.id = model_.id + ".type." + preset.id;
        type.label = "Type of " + preset.name;
        type.value = typeValue(preset.type);
        type.defaultValue = type.value;
        type.enabled = acceptsInput();
        type.compact = true;
        type.help = catalogHelp("install.presets.type", std::nullopt, inputNotices());
        types_[index]->selector().setModel(type);
    }

    resized();
    repaint();
}

void PresetList::setEventCallback(PresetListCallback callback)
{
    callback_ = std::move(callback);
}

void PresetList::addRow()
{
    const auto index = rows_.size();
    auto row = std::make_unique<ListRow>();
    row->setEventCallback([this, index](const ItemEvent& event) { rowEvent(index, event); });
    addChildComponent(*row);
    rows_.push_back(std::move(row));

    // The cell is added after its row, so it paints over the trailing area of the row.
    auto cell = std::make_unique<TypeCell>();
    cell->selector().setEventCallback([this, index](const ControlEvent& event) { typeEvent(index, event); });
    addChildComponent(*cell);
    types_.push_back(std::move(cell));
}

juce::StringArray PresetList::visibleIds(bool checked) const
{
    juce::StringArray ids;

    for (const auto index : visible_)
        if (model_.presets[index].checked == checked)
            ids.add(model_.presets[index].id);

    return ids;
}

void PresetList::send(PresetListEvent event)
{
    if (acceptsInput() && callback_)
        callback_(event);
}

void PresetList::rowEvent(std::size_t row, const ItemEvent& event)
{
    if (row >= visible_.size())
        return;

    // A preset has no active state. A click or Return on the row toggles its checkbox, as Space does.
    const auto& preset = model_.presets[visible_[row]];
    const auto checked = event.gesture == ItemGesture::Check ? event.checked : !preset.checked;
    send({ PresetAction::Check, model_.packId, juce::StringArray { preset.id }, checked, preset.type, {} });
}

void PresetList::typeEvent(std::size_t row, const ControlEvent& event)
{
    if (row >= visible_.size() || event.gesture != ControlGesture::Commit)
        return;

    const auto& preset = model_.presets[visible_[row]];
    const auto type = event.value >= 0.5 ? PresetType::Standard : PresetType::Mpe;

    if (type != preset.type)
        send({ PresetAction::SetType, model_.packId, juce::StringArray { preset.id }, preset.checked, type, {} });
}

void PresetList::selectAllVisible()
{
    if (const auto ids = visibleIds(false); !ids.isEmpty())
        send({ PresetAction::Check, model_.packId, ids, true, PresetType::Mpe, {} });
}

void PresetList::clearVisible()
{
    if (const auto ids = visibleIds(true); !ids.isEmpty())
        send({ PresetAction::Check, model_.packId, ids, false, PresetType::Mpe, {} });
}

void PresetList::requestAddFromFile()
{
    send({ PresetAction::AddFromFile, model_.packId, {}, false, PresetType::Mpe, {} });
}

juce::String PresetList::emptyText() const
{
    if (model_.packId.isEmpty())
        return "Select a pack to show its presets.";

    if (model_.presets.empty())
        return "This pack has no presets. Select Add From File.";

    if (visible_.empty())
        return "No preset matches the search.";

    return {};
}

int PresetList::rowsHeight() const
{
    if (visible_.empty())
        return emptyHeight;

    auto height = 0;

    for (std::size_t index = 0; index < visible_.size(); ++index)
        height += rows_[index]->preferredHeight();

    return height;
}

int PresetList::preferredHeight() const
{
    return heightForContent(search_.preferredHeight() + tokens::space::sm + tokens::size::controlHeight
                            + tokens::space::md + rowsHeight());
}

juce::Rectangle<int> PresetList::emptyBounds() const
{
    return contentBounds().withTrimmedTop(search_.preferredHeight() + tokens::space::sm + tokens::size::controlHeight
                                          + tokens::space::md)
        .withHeight(emptyHeight);
}

void PresetList::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);

    if (const auto text = emptyText(); text.isNotEmpty())
    {
        const auto area = emptyBounds();
        drawInsetFrame(graphics, area.toFloat());
        drawText(graphics, text, area.reduced(tokens::space::md, 0), tokens::type::detail, juce::Justification::centred);
    }
}

void PresetList::resized()
{
    auto content = contentBounds();
    search_.setBounds(content.removeFromTop(search_.preferredHeight()));
    content.removeFromTop(tokens::space::sm);

    auto toolbar = content.removeFromTop(tokens::size::controlHeight);

    for (auto* button : { &selectAll_, &clear_, &addFromFile_ })
    {
        button->setBounds(toolbar.removeFromLeft(button->preferredWidth(tokens::space::md)));
        toolbar.removeFromLeft(tokens::space::sm);
    }

    content.removeFromTop(tokens::space::md);
    const auto cellWidth = typeCellWidth();

    for (std::size_t index = 0; index < visible_.size(); ++index)
    {
        const auto row = content.removeFromTop(rows_[index]->preferredHeight());
        rows_[index]->setBounds(row);
        types_[index]->setBounds(row.reduced(tokens::space::rowPaddingX, 0)
                                     .removeFromRight(cellWidth)
                                     .withSizeKeepingCentre(cellWidth, tokens::size::compactControlHeight));
    }
}
} // namespace solstice::ui
