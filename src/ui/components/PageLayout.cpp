#include "components/PageLayout.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
PageHeader::PageHeader(juce::String title, juce::String subtitle)
    : title_(std::move(title)),
      subtitle_(std::move(subtitle))
{
    setInterceptsMouseClicks(false, false);
    setTitle(title_);
    setDescription(subtitle_);
}

int PageHeader::preferredHeight()
{
    return tokens::type::pageTitle.lineHeight + tokens::space::xs + tokens::type::pageSubtitle.lineHeight;
}

void PageHeader::paint(juce::Graphics& graphics)
{
    auto bounds = getLocalBounds();
    drawText(graphics,
             title_,
             bounds.removeFromTop(tokens::type::pageTitle.lineHeight),
             tokens::type::pageTitle,
             juce::Justification::centred);
    bounds.removeFromTop(tokens::space::xs);
    drawText(graphics,
             subtitle_,
             bounds.removeFromTop(tokens::type::pageSubtitle.lineHeight),
             tokens::type::pageSubtitle,
             juce::Justification::centred);
}

std::unique_ptr<juce::AccessibilityHandler> PageHeader::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

juce::Rectangle<int> pageBodyBounds(juce::Rectangle<int> page)
{
    // The shell centres one bounded page column instead of stretching wide windows.
    const auto width = juce::jlimit(0, tokens::size::pageMaxWidth, page.getWidth() - tokens::space::pageMinMargin * 2);
    const auto body = page.withTrimmedTop(tokens::space::pagePaddingTop);
    return body.withSizeKeepingCentre(width, body.getHeight());
}

PageColumns splitColumns(juce::Rectangle<int> area)
{
    // The right column receives any odd-pixel remainder after the fixed gutter.
    const auto columnWidth = (area.getWidth() - tokens::space::gutter) / 2;
    return { area.withWidth(columnWidth),
             area.withTrimmedLeft(columnWidth + tokens::space::gutter) };
}
} // namespace solstice::ui
