#pragma once

#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * The one window frame for every Solstice screen. It draws the top bar with
 * the wordmark and the page name, hosts one page below it, and draws the
 * keyboard focus ring for every control in the page. It owns the look and
 * feel for its component tree. The app owns the shell and each page.
 * Construct and call every method on the JUCE message thread. It cannot fail
 * and writes no disk state.
 */
class AppShell final : public juce::Component, private juce::FocusChangeListener
{
public:
    /** Installs the look and feel and starts to track keyboard focus. */
    AppShell();
    /** Removes the page and the look and feel. The app keeps ownership of the page. */
    ~AppShell() override;

    /**
     * Shows a page and its name in the top bar. The shell does not own the
     * page. A page removes itself when the app deletes it. Pass nullptr to show
     * no page.
     */
    void setPage(juce::Component* page, juce::String pageName);
    /** Returns the page area in local coordinates. */
    juce::Rectangle<int> pageBounds() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread to draw the focus ring. It cannot fail. */
    void paintOverChildren(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    void globalFocusChanged(juce::Component* focusedComponent) override;

    SolsticeLookAndFeel lookAndFeel_;
    juce::Component::SafePointer<juce::Component> page_;
    juce::String pageName_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppShell)
};
} // namespace solstice::ui
