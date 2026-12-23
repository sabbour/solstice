#pragma once

#include "components/ActionButton.h"
#include "components/TextLine.h"
#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * The page where the user signs in to YouTube for PRISM. AppShell shows it as
 * a page. It has the title, a status line, Cancel, and a browser area below
 * them. The app gives the browser view, and the page places it in that area
 * without owning it. Cancel calls onCancel. The page calls no service and
 * writes no disk state.
 *
 * The app owns the page. Construct and use it on the JUCE message thread.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class YouTubeSignInPage final : public juce::Component
{
public:
    static constexpr const char* titleText { "Sign in to YouTube" };
    static constexpr const char* startText { "Sign in here. This page closes when your sign-in is saved." };

    YouTubeSignInPage();
    ~YouTubeSignInPage() override;

    /** Shows one status text below the title. */
    void setStatus(juce::String status);
    /** Returns the status text. */
    const juce::String& status() const noexcept { return status_.getText(); }
    /**
     * Places a browser view in the page, or removes it with nullptr. The
     * caller owns the view and must remove it before the view is destroyed.
     */
    void setBrowser(juce::Component* browser);
    /** Returns the browser view, or nullptr. */
    juce::Component* browser() const noexcept { return browser_; }
    /** Returns Cancel. The page owns it. */
    ActionButton& cancelButton() noexcept { return cancel_; }

    /** Called when the user selects Cancel. */
    std::function<void()> onCancel;

    /** JUCE calls these methods on the message thread. */
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    TextLine status_ { tokens::type::detail };
    ActionButton cancel_ { "Cancel", ActionButton::Variant::Secondary };
    juce::Component* browser_ { nullptr };
    juce::Rectangle<int> title_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeSignInPage)
};
} // namespace solstice::ui
