#include "components/ScrollPanel.h"

namespace solstice::ui
{
ScrollPanel::ScrollPanel(juce::Component& content, std::function<int(int)> height)
    : content_(content), height_(std::move(height))
{
    setTitle(content.getTitle());
    setViewedComponent(&content_, false);
    setScrollBarsShown(true, false);
    setWantsKeyboardFocus(false);
}

void ScrollPanel::relayout()
{
    resized();
}

void ScrollPanel::resized()
{
    auto width = getWidth();
    auto height = height_(width);

    // A vertical scroll bar takes width from the composite. The composite then measures again at the smaller width.
    if (height > getHeight())
    {
        width = juce::jmax(0, width - getScrollBarThickness());
        height = height_(width);
    }

    content_.setSize(width, juce::jmax(height, getHeight()));
    juce::Viewport::resized();
}
} // namespace solstice::ui
