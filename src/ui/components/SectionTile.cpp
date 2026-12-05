#include "components/SectionTile.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int headerHeight()
{
    // The title and content share one tile padding rule.
    return tokens::space::tilePaddingY + tokens::type::sectionTitle.lineHeight + tokens::space::md;
}
} // namespace

SectionTile::SectionTile(juce::String title)
    : title_(std::move(title))
{
    setTitle(title_);
}

juce::Rectangle<int> SectionTile::contentBounds() const
{
    return getLocalBounds()
        .withTrimmedTop(headerHeight())
        .withTrimmedBottom(tokens::space::lg)
        .reduced(tokens::space::tilePaddingX, 0);
}

int SectionTile::heightForContent(int contentHeight)
{
    return headerHeight() + contentHeight + tokens::space::lg;
}

void SectionTile::setSelected(bool selected)
{
    if (selected_ != selected)
    {
        selected_ = selected;
        repaint();
    }
}

void SectionTile::setModified(bool modified)
{
    if (modified_ != modified)
    {
        modified_ = modified;
        repaint();
    }
}

void SectionTile::paint(juce::Graphics& graphics)
{
    drawTileFrame(graphics, getLocalBounds().toFloat());
    const auto titleRow = getLocalBounds()
                              .reduced(tokens::space::tilePaddingX, 0)
                              .withTrimmedTop(tokens::space::tilePaddingY)
                              .withHeight(tokens::type::sectionTitle.lineHeight);
    drawText(graphics, title_.toUpperCase(), titleRow, tokens::type::sectionTitle);

    // The selection outline uses ink, not a hue, so selection does not rely on color.
    if (selected_)
    {
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f),
                                      tokens::size::tileRadius, tokens::size::hairline);
    }

    // The marker uses the title row, so it takes no content line. The text names the state, so the dot is not the only cue.
    if (modified_)
    {
        const juce::String label { "Modified" };
        auto row = titleRow;
        drawText(graphics, label, row.removeFromRight(static_cast<int>(std::ceil(textWidth(label, tokens::type::caption)))),
                 tokens::type::caption);
        row.removeFromRight(tokens::space::xs);
        drawStatusDot(graphics, row.removeFromRight(static_cast<int>(tokens::size::statusDot)).toFloat().getCentre(),
                      StatusTone::Warning);
    }
}

std::unique_ptr<juce::AccessibilityHandler> SectionTile::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}
} // namespace solstice::ui
