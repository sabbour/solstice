#pragma once

#include "components/ActionButton.h"
#include "components/IconButton.h"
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
/** Returns the component ID of a tab button, for example "tab.synth". Any thread can call it. It cannot fail. */
juce::String editorTabId(EditorTab tab);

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
 * One preset file action from the top bar or the menu. The shell only sends
 * the action. The app owns the document session, the dialogs, and the files.
 * Any thread can read it. It cannot fail.
 */
enum class DocumentCommand
{
    New,
    Open,
    Save,
    SaveAs
};

/**
 * View model of the current preset in the top bar. The name shows with a
 * trailing "*" while the preset has unsaved edits. SAVE shows only while the
 * preset is unsaved and canSave is true. A factory preset sets canSave to
 * false. SAVE AS and NEW always show. A value type. Any thread can make and
 * copy it. Copy can throw an allocation exception.
 */
struct DocumentModel
{
    juce::String name { "init MPE" };
    bool unsaved { false };
    bool canSave { true };
};

/**
 * The one window frame for every Solstice screen. It draws the top bar with
 * the wordmark, hosts one page below it, and draws the keyboard focus ring
 * for every control in the page. It owns the look and feel for its component
 * tree. The app owns the shell and each page.
 *
 * The shell puts the top bar, the page, the lower workspace, the modal, and
 * each menu and tooltip on one canvas component. It has two canvas modes. In
 * the flow mode, the default, the canvas fills the shell at scale 1 and the
 * page gets the area below the top bar. The component gallery and the
 * workflow snapshots use it. In the fixed mode, the app mode, the canvas has
 * the fixed editor size of tokens::canvas at all times. The top bar is one
 * row of tokens::editor::topBarHeight. A JUCE AffineTransform scales the
 * canvas uniformly to the smaller of the two client-to-canvas ratios. The
 * spare space of another client ratio shows the window token on each side of
 * the centered canvas and takes no editor events. If the client cannot show
 * the canvas at the minimum scale, the canvas stays at that scale and
 * scrolls on the axis that overflows. Workflow pages such as INSTALL and
 * onboarding keep their own layout inside the canvas page area.
 *
 * The top bar has two modes. Without navigation, it shows the page name at
 * the right, as onboarding needs. With navigation, it shows the SYNTH,
 * ROUTING, EFFECTS, and INSTALL tabs, the GLOBAL button, the preset name,
 * SAVE, SAVE AS, NEW, the VST3 status badge, and the menu button at the far
 * right. In the Error state, a Select VST3 button shows at the right of the
 * badge. The menu has the Open command. The shell sends the tab that the user
 * selects to the tab callback and each file action to the document callback.
 * The app changes the page and the document. In the flow mode, below the
 * narrow breakpoint, the buttons use the compact height. If the top bar items
 * and the wordmark do not fit in one row, the preset name and the file
 * buttons move to a second row, so each action stays visible. The row count
 * reserves space for SAVE, so an edit does not move the page. A host error
 * adds Select VST3 and can add the second row. If the first row still does
 * not fit with the wordmark, the shell hides the wordmark. In the fixed mode,
 * the buttons always use the compact height and the bar has one row.
 *
 * Keyboard: Left and Right move between the tabs and select them. Tab moves
 * from the selected tab into the page, then to the workspace, GLOBAL, SAVE,
 * SAVE AS, NEW, Select VST3, and the menu button. Only the selected tab is in
 * the Tab order. When a control in a viewport gets the focus, the shell
 * scrolls the viewport to show the control. The canvas scroll is one of
 * these viewports.
 *
 * A modal panel covers the whole canvas. The shell does not own it. When the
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
    /** Removes the page, the workspace, the modal, and the look and feel. The app keeps ownership of them. */
    ~AppShell() override;

    /**
     * Shows a page and its name in the top bar. The shell does not own the
     * page or the workspace. A page removes itself when the app deletes it.
     * Pass nullptr to show no page. With a workspace, the page gets the top
     * panel and the workspace gets the area under it. In the fixed mode these
     * are tokens::canvas::topPanel and tokens::canvas::workspace. Without a
     * workspace, the page gets the full page area. If the workspace is the
     * same as in the last call, it stays in place and keeps its state.
     * If the keyboard focus is in a page or a workspace that leaves the
     * canvas, the focus goes to the selected tab while the navigation shows.
     * A control in a workspace that stays keeps the focus.
     */
    void setPage(juce::Component* page, juce::String pageName, juce::Component* workspace = nullptr);
    /**
     * Returns the page area in canvas coordinates. With withWorkspace true, it
     * returns the area above the workspace.
     */
    juce::Rectangle<int> pageBounds(bool withWorkspace = false) const;
    /** Returns the page that shows now, or nullptr. The app owns it. */
    juce::Component* page() const noexcept { return page_.getComponent(); }
    /** Returns the workspace that shows now, or nullptr. The app owns it. */
    juce::Component* workspace() const noexcept { return workspace_.getComponent(); }
    /** Returns the top bar height at a canvas width: one row, or two rows if the navigation does not fit in one row. */
    int topBarHeight(int width) const;
    /** Returns true if the top bar shows the wordmark after the last layout. */
    bool isWordmarkVisible() const noexcept { return wordmarkVisible_; }

    /** Selects the fixed canvas mode (true) or the flow mode (false). The default is the flow mode. */
    void setFixedCanvas(bool fixed);
    /** Returns true in the fixed canvas mode. */
    bool isFixedCanvas() const noexcept { return fixedCanvas_; }
    /**
     * Sets the minimum canvas scale of the fixed mode. The value is held
     * between tokens::canvas::minimumScale and
     * tokens::canvas::largeDisplayMinimumScale. A client that cannot show the
     * canvas at this scale scrolls the canvas. The default is
     * tokens::canvas::minimumScale.
     */
    void setMinimumCanvasScale(double scale);
    /** Returns the canvas scale after the last layout. The flow mode gives 1. */
    double canvasScale() const noexcept { return scale_; }
    /**
     * Returns the canvas. It holds the top bar, the page, the workspace, the
     * modal, and each menu and tooltip. The shell owns it. Give it to a
     * juce::TooltipWindow as the parent component, so the tooltips scale with
     * the canvas.
     */
    juce::Component& canvas() noexcept;
    /**
     * Scrolls a focused control into view and redraws the focus ring.
     * Call it on the JUCE message thread. It cannot fail.
     */
    void setFocusedControl(juce::Component* focused);
    /** Returns the last focus input from the app or desktop listener. */
    juce::Component* focusedControl() const noexcept { return focusedControl_.getComponent(); }
    /** Returns the viewport that scrolls the canvas in the fixed mode. The shell owns it. */
    juce::Viewport& canvasViewport() noexcept { return viewport_; }

    /** Shows or hides the tabs, GLOBAL, the preset items, the VST3 status, and the menu. Hiding also closes the modal. */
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

    /** Shows the preset name, the unsaved marker, and SAVE for a document. The shell copies the model. It sends no event. */
    void setDocument(DocumentModel model);
    /** Returns the document model that shows now. */
    const DocumentModel& document() const noexcept { return document_; }
    /** Sets only the unsaved flag of the document model. */
    void setUnsaved(bool unsaved);
    /** Returns true if the preset name shows the unsaved marker. */
    bool isUnsaved() const noexcept { return document_.unsaved; }
    /**
     * Sets the callback for NEW, SAVE, SAVE AS, and the Open menu command. It
     * runs one time for each press. An empty callback drops each press.
     */
    void setDocumentCallback(std::function<void(DocumentCommand)> callback);
    /** Returns the text of the preset name, with " *" while the preset is unsaved. */
    juce::String presetNameText() const;
    /**
     * Returns the app menu. It has the Open command. Each item action sends
     * its command to the document callback. The menu button shows this menu
     * as a child of the canvas.
     */
    juce::PopupMenu menu();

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
    /** Returns the preset name component. The shell owns it. */
    juce::Component& presetName() noexcept;
    /** Returns the SAVE button. The shell owns it. */
    juce::Button& saveButton() noexcept { return save_; }
    /** Returns the SAVE AS button. The shell owns it. */
    juce::Button& saveAsButton() noexcept { return saveAs_; }
    /** Returns the NEW button. The shell owns it. */
    juce::Button& newButton() noexcept { return new_; }
    /** Returns the menu button. The shell owns it. */
    IconButton& menuButton() noexcept { return menu_; }
    /** Returns the VST3 status badge. The shell owns it. */
    StatusBadge& hostBadge() noexcept { return hostBadge_; }
    /** Returns the Select VST3 button. The shell owns it. */
    juce::Button& selectPluginButton() noexcept { return selectPlugin_; }

    /**
     * Shows a modal panel over the whole canvas and gives it the keyboard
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

    /** JUCE calls this method on the message thread. It fills the space around the canvas with the window token. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Returns the traverser that keeps only the selected tab in the Tab order. JUCE calls it on the message thread. */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
    class Canvas;
    class PresetName;
    class Traverser;

    void globalFocusChanged(juce::Component* focusedComponent) override;
    void paintCanvas(juce::Graphics&);
    void paintFocusRing(juce::Graphics&);
    void layoutViewport();
    void layoutCanvas();
    void updateTabs();
    void updateHostStatus();
    void updateDocument();
    void sendDocument(DocumentCommand command);
    bool isUnselectedTab(const juce::Component* component) const;
    bool fitsOneRow(int width) const;
    int barRowHeight() const noexcept;
    bool isCompactBar(int width) const noexcept;

    SolsticeLookAndFeel lookAndFeel_;
    juce::Viewport viewport_;
    juce::Component holder_;
    std::unique_ptr<Canvas> canvas_;
    juce::Component::SafePointer<juce::Component> page_;
    juce::Component::SafePointer<juce::Component> workspace_;
    juce::String pageName_;
    juce::Component tabs_;
    std::array<TabButton, 4> tabButtons_;
    ActionButton global_ { "GLOBAL", ActionButton::Variant::Secondary };
    std::unique_ptr<PresetName> presetName_;
    ActionButton save_ { "SAVE", ActionButton::Variant::Secondary };
    ActionButton saveAs_ { "SAVE AS", ActionButton::Variant::Secondary };
    ActionButton new_ { "NEW", ActionButton::Variant::Secondary };
    StatusBadge hostBadge_;
    ActionButton selectPlugin_ { "Select VST3", ActionButton::Variant::Secondary };
    IconButton menu_;
    juce::Component::SafePointer<juce::Component> modal_;
    juce::Component::SafePointer<juce::Component> opener_;
    juce::Component::SafePointer<juce::Component> focusedControl_;
    std::function<void(EditorTab)> tabCallback_;
    std::function<void()> globalCallback_;
    std::function<void()> selectPluginCallback_;
    std::function<void(DocumentCommand)> documentCallback_;
    HostStatusModel hostStatus_;
    DocumentModel document_;
    EditorTab selectedTab_ { EditorTab::Synth };
    bool navigationVisible_ { false };
    bool compactBar_ { false };
    bool wordmarkVisible_ { true };
    bool fixedCanvas_ { false };
    double minimumScale_ { tokens::canvas::minimumScale };
    double scale_ { 1.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppShell)
};
} // namespace solstice::ui
