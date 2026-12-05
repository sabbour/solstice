#include "components/SectionTile.h"

#include "theme/SolsticeTheme.h"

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

void SectionTile::paint(juce::Graphics& graphics)
{
    drawTileFrame(graphics, getLocalBounds().toFloat());
    drawText(graphics,
             title_.toUpperCase(),
             getLocalBounds()
                 .reduced(tokens::space::tilePaddingX, 0)
                 .withTrimmedTop(tokens::space::tilePaddingY)
                 .withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);
}

std::unique_ptr<juce::AccessibilityHandler> SectionTile::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}
} // namespace solstice::ui
