#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * One component in a page row. The weight sets its share of the row width.
 * The height function gives the component height for a width. The page owns
 * the component. Plain data. Use it on the JUCE message thread. It cannot
 * fail.
 */
struct PageItem
{
    juce::Component* component { nullptr };
    float weight { 1.0f };
    std::function<int(int)> height;
};

/**
 * Places one row of items at the top of an area and returns the row height.
 * If stack is false, the items are side by side with the gutter between them.
 * Each item takes the height of the tallest item, so the tile edges align. If
 * stack is true, each item takes the full width under the item before it. If
 * apply is false, it only measures. Call it on the JUCE message thread. It
 * cannot fail.
 */
int layoutPageRow(const std::vector<PageItem>& items, juce::Rectangle<int> area, bool stack, bool apply);

/**
 * Base of the workflow pages, such as INSTALL. The editor pages use the
 * fixed canvas instead. The page shows its content in a vertical
 * viewport at the full page width. It does not use pageMaxWidth. The content
 * has the gutter on each side. A page narrower than workflowMinWidth keeps the
 * content at that width and scrolls horizontally. If the content is taller
 * than the page, a vertical scroll bar shows and the content takes the
 * remaining width. While more content is below the visible area, a fade at the
 * bottom edge of the viewport shows that the page scrolls. The fade does not
 * take mouse clicks or keyboard focus. The viewport is not a Tab stop.
 * AppShell scrolls it to the control that gets the keyboard focus.
 *
 * A subclass adds its composites to content() and places them in
 * layoutContent. The app owns each page and shows it inside AppShell.
 * Construct, update, and use it on the JUCE message thread. It writes no disk
 * state. Allocation can throw an exception. Other operations cannot fail.
 */
class WorkflowPage : public juce::Component, private juce::ComponentListener
{
public:
    /** Copies the title. It is the accessibility title of the page. */
    explicit WorkflowPage(juce::String title);
    /** Destruction cannot fail. */
    ~WorkflowPage() override;

    /** Returns the page height that shows all content with no vertical scroll bar at a page width. */
    int naturalHeight(int width);
    /** Returns true if a page width uses the narrow layout. */
    static bool isNarrow(int width) noexcept { return width < tokens::size::workflowNarrowWidth; }
    /** Returns true if a page width uses the wide layout. */
    static bool isWide(int width) noexcept { return width >= tokens::size::workflowWideWidth; }
    /** Returns true while the bottom fade shows, because more content is below the visible area. */
    bool showsScrollCue() const noexcept;

    /** Returns the viewport. The page owns it. */
    juce::Viewport& viewport() noexcept { return viewport_; }
    /** Returns the content component in the viewport. The page owns it. */
    juce::Component& content() noexcept { return content_; }

    /** Lays out the content again, for example after a composite changes its height. It cannot fail. */
    void relayout();
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

protected:
    /**
     * Places the composites in the area inside the gutter and returns the used
     * height. The area width is the content width less two gutters. If apply
     * is false, it only measures. A subclass must give the same height for
     * both values of apply.
     */
    virtual int layoutContent(juce::Rectangle<int> area, bool apply) = 0;

private:
    int contentHeight(int width, bool apply);
    void componentMovedOrResized(juce::Component& component, bool moved, bool resized) override;
    void updateScrollCue();

    juce::Viewport viewport_;
    juce::Component content_;
    std::unique_ptr<juce::Component> scrollCue_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WorkflowPage)
};
} // namespace solstice::ui
