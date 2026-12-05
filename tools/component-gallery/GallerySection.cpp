#include "GallerySection.h"

#include "theme/SolsticeTheme.h"

namespace solstice::gallery
{
namespace
{
namespace tokens = ui::tokens;

constexpr int minimumCellWidth()
{
    // 96 px fits a slider, a combo box, and a stepper. At 1024 px this gives eight columns, one for each state.
    return tokens::space::xxl * 3;
}

int columnCount(int contentWidth, int cells)
{
    const auto fit = (contentWidth + tokens::space::gutter) / (minimumCellWidth() + tokens::space::gutter);
    // A tile never makes more columns than it has cells.
    return juce::jlimit(1, juce::jmax(1, cells), fit);
}

// A static render has no keyboard focus.
// The tile draws the ring around the control that would take focus first.
juce::Component* firstFocusable(juce::Component& component)
{
    if (component.getWantsKeyboardFocus())
        return &component;

    for (auto* child : component.getChildren())
        if (auto* match = firstFocusable(*child))
            return match;

    return nullptr;
}

int titleHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::md;
}
} // namespace

juce::String cellStateName(CellState state)
{
    switch (state)
    {
        case CellState::Normal:
            return "Normal";
        case CellState::Hover:
            return "Hover";
        case CellState::Focus:
            return "Focus";
        case CellState::Disabled:
            return "Disabled";
        case CellState::ReadOnly:
            return "Read-only";
        case CellState::Invalid:
            return "Invalid";
        case CellState::Busy:
            return "Busy";
        case CellState::Compact:
            return "Compact";
    }

    return {};
}

StateCell::StateCell(CellState state, std::unique_ptr<juce::Component> control, std::function<int()> controlHeight)
    : StateCell(cellStateName(state), std::move(control), std::move(controlHeight))
{
    focus_ = state == CellState::Focus;

    // The look and feel reads this property from each ancestor. The control draws hover without a mouse.
    if (state == CellState::Hover)
        getProperties().set(ui::property::visualState, "hover");
}

StateCell::StateCell(juce::String caption, std::unique_ptr<juce::Component> control, std::function<int()> controlHeight)
    : caption_(std::move(caption)), control_(std::move(control)), controlHeight_(std::move(controlHeight))
{
    addAndMakeVisible(*control_);
}

int StateCell::preferredHeight() const
{
    return controlHeight_() + tokens::space::sm + tokens::type::caption.lineHeight;
}

juce::Component* StateCell::focusTarget() const
{
    return focus_ ? firstFocusable(*control_) : nullptr;
}

void StateCell::paint(juce::Graphics& graphics)
{
    ui::drawText(graphics,
                 caption_,
                 getLocalBounds().removeFromBottom(tokens::type::caption.lineHeight),
                 tokens::type::caption,
                 juce::Justification::centred);
}

void StateCell::resized()
{
    control_->setBounds(getLocalBounds().withHeight(controlHeight_()));
}

StateTile::StateTile(juce::String title) : ui::SectionTile(std::move(title)) {}

void StateTile::addCell(std::unique_ptr<StateCell> cell)
{
    addAndMakeVisible(*cell);
    cells_.push_back(std::move(cell));
}

int StateTile::heightForWidth(int width) const
{
    const auto contentWidth = width - tokens::space::tilePaddingX * 2;
    const auto columns = columnCount(contentWidth, static_cast<int>(cells_.size()));
    auto total = 0;

    for (std::size_t first = 0; first < cells_.size(); first += static_cast<std::size_t>(columns))
    {
        auto row = 0;
        for (auto index = first; index < juce::jmin(cells_.size(), first + static_cast<std::size_t>(columns)); ++index)
            row = juce::jmax(row, cells_[index]->preferredHeight());

        total += row + (first > 0 ? tokens::space::lg : 0);
    }

    return heightForContent(total);
}

void StateTile::resized()
{
    const auto content = contentBounds();
    const auto columns = columnCount(content.getWidth(), static_cast<int>(cells_.size()));
    const auto cellWidth = (content.getWidth() - tokens::space::gutter * (columns - 1)) / columns;
    auto top = content.getY();

    for (std::size_t first = 0; first < cells_.size(); first += static_cast<std::size_t>(columns))
    {
        const auto last = juce::jmin(cells_.size(), first + static_cast<std::size_t>(columns));
        auto row = 0;
        for (auto index = first; index < last; ++index)
            row = juce::jmax(row, cells_[index]->preferredHeight());

        for (auto index = first; index < last; ++index)
        {
            const auto column = static_cast<int>(index - first);
            cells_[index]->setBounds(content.getX() + column * (cellWidth + tokens::space::gutter), top, cellWidth, row);
        }

        top += row + tokens::space::lg;
    }
}

// The tile draws the ring, not the cell. The ring extends past the control, and the cell bounds would clip it.
void StateTile::paintOverChildren(juce::Graphics& graphics)
{
    for (const auto& cell : cells_)
        if (auto* target = cell->focusTarget())
            ui::drawFocusRing(graphics, getLocalArea(target, target->getLocalBounds()).toFloat(),
                              ui::hasRoundFocusRing(*target));
}

TileSection::TileSection(juce::String title) : title_(std::move(title))
{
    setTitle(title_);
}

void TileSection::addTile(std::unique_ptr<StateTile> tile)
{
    addAndMakeVisible(*tile);
    tiles_.push_back(std::move(tile));
}

// This sum must match resized. The snapshot test sets the shell height from it.
int TileSection::heightForWidth(int width)
{
    const auto tileWidth = width - tokens::space::pageMinMargin * 2;
    auto total = tokens::space::xl + titleHeight() + tokens::space::xl;

    for (const auto& tile : tiles_)
        total += tile->heightForWidth(tileWidth) + tokens::space::gutter;

    return total;
}

void TileSection::paint(juce::Graphics& graphics)
{
    ui::drawText(graphics,
                 title_,
                 getLocalBounds()
                     .reduced(tokens::space::pageMinMargin, 0)
                     .withTrimmedTop(tokens::space::xl)
                     .withHeight(tokens::type::pageTitle.lineHeight),
                 tokens::type::pageTitle);
}

void TileSection::resized()
{
    auto area = getLocalBounds().reduced(tokens::space::pageMinMargin, 0).withTrimmedTop(tokens::space::xl + titleHeight());

    for (const auto& tile : tiles_)
    {
        tile->setBounds(area.removeFromTop(tile->heightForWidth(area.getWidth())));
        area.removeFromTop(tokens::space::gutter);
    }
}
} // namespace solstice::gallery
