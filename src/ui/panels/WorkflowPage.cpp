#include "panels/WorkflowPage.h"

#include "theme/SolsticeTheme.h"

#include <numeric>

namespace solstice::ui
{
namespace
{
// The fade goes from clear to the window color, so the content under it seems to continue below the edge.
class ScrollCue final : public juce::Component
{
public:
    ScrollCue()
    {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto window = colour(tokens::colour::window);
        const auto area = getLocalBounds().toFloat();
        graphics.setGradientFill(juce::ColourGradient(window.withAlpha(0.0f), area.getCentreX(), area.getY(), window,
                                                      area.getCentreX(), area.getBottom(), false));
        graphics.fillRect(area);
    }
};
} // namespace

int layoutPageRow(const std::vector<PageItem>& items, juce::Rectangle<int> area, bool stack, bool apply)
{
    if (items.empty())
        return 0;

    // A narrow page stacks the items, so each composite keeps a usable width.
    if (stack)
    {
        auto y = area.getY();
        for (const auto& item : items)
        {
            const auto height = item.height(area.getWidth());
            if (apply)
                item.component->setBounds(area.getX(), y, area.getWidth(), height);
            y += height + tokens::space::gutter;
        }
        return y - tokens::space::gutter - area.getY();
    }

    const auto totalWeight = std::accumulate(items.begin(), items.end(), 0.0f,
                                             [](float sum, const PageItem& item) { return sum + item.weight; });
    const auto free = area.getWidth() - tokens::space::gutter * static_cast<int>(items.size() - 1);

    std::vector<int> widths;
    auto used = 0;
    for (const auto& item : items)
    {
        widths.push_back(juce::roundToInt(static_cast<float>(free) * item.weight / totalWeight));
        used += widths.back();
    }
    // Rounding can leave a pixel. The last item takes it, so the row ends at the right edge.
    widths.back() += free - used;

    auto rowHeight = 0;
    for (std::size_t index = 0; index < items.size(); ++index)
        rowHeight = juce::jmax(rowHeight, items[index].height(widths[index]));

    if (apply)
    {
        auto x = area.getX();
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            items[index].component->setBounds(x, area.getY(), widths[index], rowHeight);
            x += widths[index] + tokens::space::gutter;
        }
    }

    return rowHeight;
}

WorkflowPage::WorkflowPage(juce::String title)
{
    setTitle(title);
    content_.setTitle(title);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, true);
    // The viewport is not a Tab stop. AppShell scrolls it to the focused control.
    viewport_.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport_);

    scrollCue_ = std::make_unique<ScrollCue>();
    addChildComponent(*scrollCue_);
    content_.addComponentListener(this);
}

WorkflowPage::~WorkflowPage()
{
    content_.removeComponentListener(this);
}

bool WorkflowPage::showsScrollCue() const noexcept
{
    return scrollCue_->isVisible();
}

void WorkflowPage::componentMovedOrResized(juce::Component&, bool, bool)
{
    updateScrollCue();
}

void WorkflowPage::updateScrollCue()
{
    // The content moves up as the viewport scrolls. Its bottom passes the view bottom at the end of the scroll range.
    const auto viewHeight = viewport_.getViewHeight();
    const auto below = content_.getBottom() > viewHeight;
    scrollCue_->setBounds(viewport_.getX(), viewport_.getY() + viewHeight - tokens::space::xxl,
                          viewport_.getViewWidth(), tokens::space::xxl);
    scrollCue_->setVisible(below);
}

int WorkflowPage::naturalHeight(int width)
{
    return contentHeight(juce::jmax(width, tokens::size::workflowMinWidth), false);
}

void WorkflowPage::relayout()
{
    resized();
}

void WorkflowPage::resized()
{
    viewport_.setBounds(getLocalBounds());

    // The content never gets narrower than the minimum editor width. A narrower page scrolls horizontally.
    auto width = juce::jmax(getWidth(), tokens::size::workflowMinWidth);
    auto height = contentHeight(width, false);

    // A vertical scroll bar takes width from the content. The content then lays out again at the smaller width.
    if (height > getHeight() && width == getWidth())
    {
        width = juce::jmax(getWidth() - viewport_.getScrollBarThickness(), tokens::size::workflowMinWidth);
        height = contentHeight(width, false);
    }

    content_.setSize(width, height);
    contentHeight(width, true);
    updateScrollCue();
}

int WorkflowPage::contentHeight(int width, bool apply)
{
    const auto gutter = tokens::space::gutter;
    const auto area = juce::Rectangle<int>(gutter, gutter, width - gutter * 2, 0);
    return layoutContent(area, apply) + gutter * 2;
}
} // namespace solstice::ui
