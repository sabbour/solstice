#pragma once

#include "components/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace solstice::ui
{
/**
 * The place of the help in the canvas. InfoPanel is tokens::canvas::info in
 * the editor and over an editor overlay. ModeBox is the browser mode box
 * tokens::canvas::browser::modeBox. Strip is the bottom of the page area of
 * INSTALL and onboarding. None shows no help. Any thread can read it.
 */
enum class HelpPlace
{
    None,
    InfoPanel,
    ModeBox,
    Strip
};

/**
 * Read-only view of one help model. AppShell owns one HelpView on the canvas
 * and puts it at the help place. The view draws the title, the value, each
 * notice, the summary, the detail, and the domain. Text that is taller than
 * the view scrolls, and a thin vertical scroll bar shows. In the
 * InfoPanel and ModeBox places it draws the tile frame of the panel under it.
 * In the Strip place it draws the chrome fill with a top hairline.
 *
 * The view is a named help region for a screen reader. Its description is
 * the full help text. A click does not give it the keyboard focus. Only
 * AppShell moves the focus into it with F1. With the focus, Up and Down
 * scroll by one line, and Page Up and Page Down scroll by one view height.
 * F1, Escape, Tab, and Shift+Tab call the return callback.
 *
 * Construct and call every method on the JUCE message thread. It cannot fail
 * and writes no disk state.
 */
class HelpView final : public juce::Component
{
public:
    /** Construction cannot fail. The view starts with no model and the None place. */
    HelpView();
    /** Destruction cannot fail. */
    ~HelpView() override;

    /** Shows a model, or no text. It sends no announcement. A new model ID scrolls to the top. */
    void setModel(std::optional<HelpModel> model);
    /** Returns the model that shows now. */
    const std::optional<HelpModel>& model() const noexcept { return model_; }

    /**
     * Sets the place. The place sets the frame and the layout contract row:
     * InfoPanel is Control help in Footer/Info, ModeBox is Control help in
     * the browser Info region, and Strip is Help in the Help strip region.
     * stripPage is the contract page of the strip, INSTALL or Onboarding.
     * The other places ignore it.
     */
    void setPlace(HelpPlace place, const juce::String& stripPage = {});
    /** Returns the place. */
    HelpPlace place() const noexcept { return place_; }

    /** Sets the callback for F1, Escape, Tab, and Shift+Tab while the view has focus. An empty callback ignores them. */
    void setReturnCallback(std::function<void()> callback);

    /** Sends the help text to the screen reader one time. AppShell calls it only when F1 moves the focus in. */
    void announce();
    /** Returns the number of announcements since construction. */
    int announcementCount() const noexcept { return announcements_; }

    /** Returns the vertical scroll position of the text in px. */
    int scrollPosition() const;
    /** Returns the height of the full text in px. */
    int contentHeight() const;
    /** Returns the height of the text area that shows in px. */
    int visibleHeight() const;
    /** Returns true when the vertical scroll bar shows because the text is taller than the text area. */
    bool showsScrollBar() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. It scrolls and returns focus as the class comment describes. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. It returns a group handler named by the title. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class Body;

    void scrollBy(int delta);
    void updateBody();
    void layoutBody();

    std::optional<HelpModel> model_;
    HelpPlace place_ { HelpPlace::None };
    std::unique_ptr<Body> body_;
    juce::Viewport viewport_;
    std::function<void()> returnCallback_;
    int announcements_ { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HelpView)
};
} // namespace solstice::ui
