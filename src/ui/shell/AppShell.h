#pragma once

#include "components/ActionButton.h"
#include "components/StatusBadge.h"
#include "components/TabButton.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace solstice::ui
{
/** One editor page tab in the top bar. Any thread can read it. It cannot fail. */
enum class EditorTab
{
    Synth,
    Routing,
    Effects,
    Install
};

/** All editor tabs in top bar order. Static data. Any thread can read it. */
inline constexpr std::array<EditorTab, 4> editorTabs { EditorTab::Synth, EditorTab::Routing, EditorTab::Effects,
                                                       EditorTab::Install };

/** Returns the top bar label of a tab, for example "SYNTH". Any thread can call it. It cannot fail. */
juce::String editorTabName(EditorTab tab);

/** Load state of the VST3 plugin in the top bar. Any thread can read it. It cannot fail. */
enum class HostState
{
    Loading,
    Ready,
    Error
};

/**
 * View model of the VST3 status in the top bar. The text shows in the badge.
 * The detail is the badge tooltip. A value type. Any thread can make and copy
 * it. It cannot fail. The default model is the state before the app sets a
 * status: Loading with the text "VST3 Loading".
 */
struct HostStatusModel
{
    HostState state { HostState::Loading };
    juce::String text { "VST3 Loading" };
    juce::String detail;
};

/** Returns the badge tone of a state: Ready is Success, Loading is Caption, and Error is Error. Any thread can call it. */
StatusTone hostStatusTone(HostState state) noexcept;

/**
 * The one window frame for every Solstice screen. It draws the top bar with
 * the wordmark, hosts one page below it, and draws the keyboard focus ring
 * for every control in the page. It owns the look and feel for its component
 * tree. The app owns the shell and each page.
 *
 * The top bar has two modes. Without navigation, it shows the page name at
 * the right, as onboarding needs. With navigation, it shows the SYNTH,
 * ROUTING, EFFECTS, and INSTALL tabs, the GLOBAL button, the unsaved marker,
 * and the VST3 status badge at the far right. In the Error state, a
 * Select VST3 button shows at the right of the badge. The shell sends the tab
 * that the user selects to the tab callback. The app changes the page. Below
 * the narrow breakpoint, the tabs, GLOBAL, and Select VST3 use the compact
 * height. If the top bar items do not fit with the wordmark, the shell hides
 * the wordmark.
 *
 * Keyboard: Left and Right move between the tabs and select them. Tab moves
 * from the selected tab into the page, then to GLOBAL, then to Select VST3.
 * Only the selected tab is in the Tab order. When a control in a viewport
 * gets the focus, the shell scrolls the viewport to show the control.
 *
 * A modal panel covers the whole shell. The shell does not own it. When the
 * modal closes, focus returns to the opener control.
 *
 * Construct and call every method on the JUCE message thread. A callback can
 * change the shell. A callback must not delete the shell. It cannot fail and
 * writes no disk state.
 */
class AppShell final : public juce::Component, private juce::FocusChangeListener
{
public:
    /** Installs the look and feel and starts to track keyboard focus. Navigation starts hidden. */
    AppShell();
    /** Removes the page, the modal, and the look and feel. The app keeps ownership of them. */
    ~AppShell() override;

    /**
     * Shows a page and its name in the top bar. The shell does not own the
     * page. A page removes itself when the app deletes it. Pass nullptr to show
     * no page.
     */
    void setPage(juce::Component* page, juce::String pageName);
    /** Returns the page area in local coordinates. */
    juce::Rectangle<int> pageBounds() const;

    /** Shows or hides the tabs, the GLOBAL button, the unsaved marker, and the VST3 status. Hiding also closes the modal. */
    void setNavigationVisible(bool visible);
    /** Returns true if the navigation shows. */
    bool isNavigationVisible() const noexcept { return navigationVisible_; }
    /** Marks a tab as selected. It sends no event. */
    void setSelectedTab(EditorTab tab);
    /** Returns the selected tab. */
    EditorTab selectedTab() const noexcept { return selectedTab_; }
    /** Sets the callback for a tab selection by mouse or keyboard. An empty callback drops each selection. */
    void setTabCallback(std::function<void(EditorTab)> callback);
    /** Sets the callback for the GLOBAL button. An empty callback drops each press. */
    void setGlobalCallback(std::function<void()> callback);
    /** Shows or hides the unsaved marker in the top bar. */
    void setUnsaved(bool unsaved);
    /** Returns true if the unsaved marker shows. */
    bool isUnsaved() const noexcept { return unsaved_; }

    /**
     * Shows the VST3 status in the badge. The Error state also shows the
     * Select VST3 button. The shell copies the model. It sends no event.
     */
    void setHostStatus(HostStatusModel model);
    /** Returns the VST3 status that shows now. */
    const HostStatusModel& hostStatus() const noexcept { return hostStatus_; }
    /** Sets the callback for the Select VST3 button. It runs one time for each press. An empty callback drops each press. */
    void setSelectPluginCallback(std::function<void()> callback);

    /** Returns the button of a tab. The shell owns it. */
    TabButton& tabButton(EditorTab tab) noexcept;
    /** Returns the GLOBAL button. The shell owns it. */
    juce::Button& globalButton() noexcept { return global_; }
    /** Returns the unsaved marker. The shell owns it. */
    StatusBadge& unsavedBadge() noexcept { return unsavedBadge_; }
    /** Returns the VST3 status badge. The shell owns it. */
    StatusBadge& hostBadge() noexcept { return hostBadge_; }
    /** Returns the Select VST3 button. The shell owns it. */
    juce::Button& selectPluginButton() noexcept { return selectPlugin_; }

    /**
     * Shows a modal panel over the whole shell and gives it the keyboard
     * focus. The shell does not own the panel or the opener. The opener gets
     * the focus back when the modal closes. A nullptr opener uses the control
     * that has the focus now. A second call replaces the modal and keeps the
     * first opener.
     */
    void showModal(juce::Component* modal, juce::Component* opener);
    /** Removes the modal and gives the focus back to the opener if it still shows. Without a modal, it does nothing. */
    void closeModal();
    /** Returns the modal panel, or nullptr. */
    juce::Component* modal() const noexcept { return modal_.getComponent(); }

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread to draw the focus ring. It cannot fail. */
    void paintOverChildren(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Returns the traverser that keeps only the selected tab in the Tab order. JUCE calls it on the message thread. */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
    class Traverser;

    void globalFocusChanged(juce::Component* focusedComponent) override;
    void updateTabs();
    void updateHostStatus();
    bool isUnselectedTab(const juce::Component* component) const;

    SolsticeLookAndFeel lookAndFeel_;
    juce::Component::SafePointer<juce::Component> page_;
    juce::String pageName_;
    juce::Component tabs_;
    std::array<TabButton, 4> tabButtons_;
    ActionButton global_ { "GLOBAL", ActionButton::Variant::Secondary };
    StatusBadge unsavedBadge_;
    StatusBadge hostBadge_;
    ActionButton selectPlugin_ { "Select VST3", ActionButton::Variant::Secondary };
    juce::Component::SafePointer<juce::Component> modal_;
    juce::Component::SafePointer<juce::Component> opener_;
    std::function<void(EditorTab)> tabCallback_;
    std::function<void()> globalCallback_;
    std::function<void()> selectPluginCallback_;
    HostStatusModel hostStatus_;
    EditorTab selectedTab_ { EditorTab::Synth };
    bool navigationVisible_ { false };
    bool unsaved_ { false };
    bool compactBar_ { false };
    bool wordmarkVisible_ { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppShell)
};
} // namespace solstice::ui
