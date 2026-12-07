#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * Shows one composite in a fixed panel rectangle of the editor canvas. The
 * composite gets the panel width and at least the panel height. If it needs
 * more height, a vertical scroll bar shows and the composite gets the
 * remaining width. The panel is not a Tab stop. AppShell scrolls it to the
 * control that gets the keyboard focus.
 *
 * The owner owns the panel and the composite. The composite must stay alive
 * while the panel shows it. The height function gives the composite height
 * for a width. Construct and use it on the JUCE message thread. It cannot
 * fail.
 */
class ScrollPanel final : public juce::Viewport
{
public:
    /** Shows the composite. Construction cannot fail. */
    ScrollPanel(juce::Component& content, std::function<int(int)> height);

    /** Sizes the composite again, for example after its advanced area opens. It cannot fail. */
    void relayout();
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    juce::Component& content_;
    std::function<int(int)> height_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ScrollPanel)
};
} // namespace solstice::ui
