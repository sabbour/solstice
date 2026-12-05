#pragma once

#include "components/IconButton.h"
#include "components/SectionTile.h"
#include "panels/GlobalSettings.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * GLOBAL modal panel. It covers the whole AppShell with the scrim and shows
 * one card with the GlobalSettings composite. The card has the token modal
 * width and scrolls when the window is too short. AppShell::showModal shows
 * the panel, and the panel is a keyboard focus container, so Tab stays in the
 * card. The panel gives the focus to the Close button when it opens.
 *
 * Escape or the Close button sends one close request. The panel does not
 * remove itself. The owner calls AppShell::closeModal, which gives the focus
 * back to the opener. Each ControlEvent of GlobalSettings goes to the control
 * callback. The panel does not store a value. The owner sends a new model.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class GlobalPanel final : public juce::Component
{
public:
    /** Makes the settings at the fixture values. */
    GlobalPanel();
    /** Destruction cannot fail. */
    ~GlobalPanel() override;

    /** Shows a model in the settings. */
    void setModel(GlobalSettingsModel model);
    /** Sets the one callback for the control events. An empty callback drops each event. */
    void setControlCallback(ControlEventCallback callback);
    /** Sets the callback for a close request. An empty callback drops each request. */
    void setCloseCallback(std::function<void()> callback);
    /** Sends a close request. Escape and the Close button call it. */
    void requestClose();

    /** Returns the settings. The panel owns them. */
    GlobalSettings& settings() noexcept { return settings_; }
    /** Returns the Close button. The panel owns it. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the panel height that shows the full card with no scroll bar at a width. */
    int naturalHeight(int width) const;

    /** Draws the scrim. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends a close request. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    int cardHeightForWidth(int width) const;

    SectionTile card_ { "Global preset settings" };
    IconButton close_;
    juce::Viewport viewport_;
    GlobalSettings settings_;
    ControlEventCallback controlCallback_;
    std::function<void()> closeCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlobalPanel)
};
} // namespace solstice::ui
