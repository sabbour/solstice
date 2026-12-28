#pragma once

#include "components/ActionButton.h"
#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/StatusBadge.h"
#include "components/TabButton.h"
#include "components/Tooltip.h"
#include "components/ValueControl.h"
#include "shell/HelpView.h"
#include "shell/ShellProfile.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * One page that the top bar selects. SYNTH, ROUTING, and EFFECTS are icon
 * tabs. SEABOARD is an icon tab at the left end of the center group. INSTALL
 * is a button at the right end of the top bar. PRISM is the full PRISM page
 * that the PRISM button opens. Any thread can read it. It cannot fail.
 */
enum class EditorTab
{
    Synth,
    Routing,
    Effects,
    Seaboard,
    Install,
    Prism
};

/** The three editor icon tabs in top bar order. Static data. Any thread can read it. */
inline constexpr std::array<EditorTab, 3> editorTabs { EditorTab::Synth, EditorTab::Routing, EditorTab::Effects };

/** Returns the top bar label of a page, for example "SYNTH". Any thread can call it. It cannot fail. */
juce::String editorTabName(EditorTab tab);
/** Returns the component ID of a page control, for example "tab.synth". Any thread can call it. It cannot fail. */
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
 * The badge help gives the detail: in the Ready state after the text in the
 * value, and in the Error state as the reason of the notice. A value type. Any thread can make and copy
 * it. It cannot fail. The default model is the state before the app sets a
 * status: Loading with the text "VST3 Loading". presetBlocked is true when
 * the engine rejected the current preset and the previous sound continues. The
 * detail then names the preset and the first rule that blocks it.
 */
struct HostStatusModel
{
    HostState state { HostState::Loading };
    juce::String text { "VST3 Loading" };
    juce::String detail;
    bool presetBlocked { false };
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
 * View model of the current preset in the top bar and the preset banner. The
 * name shows with a trailing "*" while the preset has unsaved edits. SAVE
 * shows only while the preset is unsaved and canSave is true. A factory preset
 * sets canSave to false. SAVE AS and NEW always show. SAVE AS is disabled
 * while canSaveAs is false, for example for a play-only preset.
 *
 * A bannerText that is not empty shows the preset banner under the top bar on
 * the editor pages and the preset browser. bannerText names the source, the
 * collection, and the version. bannerReason tells why the preset is read-only.
 * bannerTone sets the color of the banner dot. The banner shows its own
 * `Save As` button only while canSaveAs is true. An empty bannerText shows no
 * banner. notices tell why the preset accepts no edits. The help of both
 * `Save As` buttons shows them. A value type. Any thread can make and copy it. Copy can throw an
 * allocation exception.
 */
struct DocumentModel
{
    juce::String name { "init MPE" };
    bool unsaved { false };
    bool canSave { true };
    bool canSaveAs { true };
    juce::String bannerText;
    juce::String bannerReason;
    StatusTone bannerTone { StatusTone::Information };
    std::vector<HelpNotice> notices;
};

/**
 * One top bar action that is not a file action or a page selection. The shell
 * only sends the action. The app owns the overlays, the preset history, and
 * the host. Any thread can read it. It cannot fail.
 */
enum class TopBarCommand
{
    About,          // the wordmark
    PreviousPreset, // <
    NextPreset,     // >
    Browse,         // the preset name
    Undo,
    Redo,
    Analyzer,       // the waveform toggle
    MidiReset,      // the diamond
    Menu            // the menu icon
};

/** The three top bar groups of the fixed canvas, from left to right. Any thread can read it. It cannot fail. */
enum class TopBarSide
{
    Left,
    Center,
    Right
};

/**
 * View model of the top bar controls that the app owns. Undo and Redo are
 * available only with canUndo and canRedo. The previous and next buttons are
 * available only with canStep. While they are not available, their help gives
 * stepReason and stepAction as an unavailable notice. While Undo or Redo is
 * not available, historyNotice gives the preset state that blocks the
 * history, for example a factory preset. Without historyNotice, the help says
 * that the history is empty. The waveform toggle shows the analyzer state.
 * The MASTER knob shows the master model. The shell keeps the ID "master" and
 * the label "MASTER" in place of the IDs and labels of the model. A value
 * type. Any thread can make and copy it. Copy can throw an allocation
 * exception.
 */
struct TopBarModel
{
    bool canUndo { false };
    bool canRedo { false };
    bool canStep { false };
    juce::String stepReason;
    juce::String stepAction;
    std::optional<HelpNotice> historyNotice;
    bool analyzer { false };
    ControlModel master;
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
 * The top bar has two modes. Without navigation, it shows the wordmark at the
 * left and the page name at the right, as onboarding needs. With navigation,
 * it shows its controls in three groups. In the fixed mode the groups have the
 * measured rectangles tokens::canvas::topBarLeft, topBarCenter, and
 * topBarRight. The left group has the wordmark with the Solstice mark, the
 * SYNTH, ROUTING, and EFFECTS icon tabs, and GLOBAL. The center group has the
 * SEABOARD icon tab, the previous and next buttons, the preset name, SAVE,
 * SAVE AS, and NEW. SEABOARD is not in the arrow-key group of the three tabs. The
 * right group has Undo, Redo, the waveform toggle, MASTER, MIDI reset, the
 * menu button, INSTALL, the VST3 status badge, and Select VST3 in the Error
 * state. Each group holds one container for each region of the layout
 * contract, so a test reads the region and the side from the component tree.
 * SAVE keeps its place while it hides, and a long preset name shortens inside
 * its own slot, so the row never moves.
 *
 * The preset banner shows under the top bar while the navigation shows, the
 * document model has a bannerText, INSTALL is not selected, and the page is
 * not the SEABOARD page or the PRISM page. It has the
 * rectangle tokens::canvas::presetBanner. It shows a tone dot, bannerText, and
 * bannerReason, and `Save As` at the right end while canSaveAs is true. The
 * banner `Save As` sends DocumentCommand::SaveAs, as SAVE AS in the top bar
 * does. While the banner shows, the page, the workspace, and the help places
 * move down by the banner height. In the fixed mode the canvas grows by the
 * same height, so the scale fit uses the taller canvas. A modal still covers
 * the whole canvas.
 *
 * The flow mode shows only the wordmark text, the three editor tabs, GLOBAL,
 * the preset name, the file buttons, the menu button, INSTALL, and the VST3 status. Below
 * the narrow breakpoint the buttons use the compact height. If these items
 * and the wordmark do not fit in one row, the preset name and the file buttons
 * move to a second row. The row count reserves space for SAVE, so an edit does
 * not move the page. A host error adds Select VST3 and can add the second row.
 * If the first row still does not fit with the wordmark, the shell hides the
 * wordmark.
 *
 * The shell sends a tab or INSTALL to the tab callback, each file action to
 * the document callback, each other action to the command callback, and each
 * MASTER event to the master callback. The app changes the page, the
 * document, and the host, and sends new models.
 *
 * Keyboard: Left and Right move between the tabs and select them. Tab moves
 * through the left group, then to the banner `Save As`, then into the page and
 * the workspace, then through
 * the center group and the right group. Only the selected tab is in the Tab
 * order. While INSTALL, SEABOARD, or PRISM shows, the SYNTH tab takes its place. A disabled
 * control is not in the Tab order. When a control in a viewport gets the
 * focus, the shell scrolls the viewport to show the control. The canvas
 * scroll is one of these viewports.
 *
 * A modal panel covers the whole canvas. The shell does not own it. When the
 * modal closes, focus returns to the opener control.
 *
 * Help: the shell owns one HelpView and one Tooltip. Both are canvas
 * children above the page, the workspace, and the modal, so the canvas
 * transform scales them. The help topic comes from the pointer first and
 * from the keyboard focus second. The shell finds the nearest HelpTarget
 * above the component under the pointer or in focus. A focus change that a
 * click or the shell itself makes does not select a topic. While a modal
 * shows, only its controls give a topic. While the pointer is on HelpView,
 * the topic stays. HelpView shows a topic at once in the help place (see
 * helpPlace). The tooltip shows after tokens::size::tooltipDelayMs next to
 * the target. It shows tooltipText of the help model, or the getTooltip text
 * of a juce::TooltipClient without a help model. It does not cover its
 * target, the focused control, or HelpView. If no position fits, it does not
 * show. A pointer press hides it. A page change or a modal change clears
 * the topic, the pin, and the tooltip.
 *
 * F1 pins the topic, or the page topic without a target, and moves the focus
 * into HelpView. F1 or Escape in HelpView returns the focus to the control
 * that had it, then to the modal, then to the selected tab. HelpView is not
 * in the Tab order.
 *
 * Each top bar control has the catalog help of its ID. The help of the VST3
 * badge has the status text as its value. In the Error state it has the
 * error detail as an unavailable notice that points to Select VST3. A
 * disabled control has a notice with the reason, and the next action where
 * one exists. The accessible description of each control gives each notice
 * and the explanation, so a screen reader reads them. A disabled button
 * keeps this description. An unavailable MASTER knob also keeps the
 * keyboard focus.
 *
 * Construct and call every method on the JUCE message thread. A callback can
 * change the shell. A callback must not delete the shell. It cannot fail and
 * writes no disk state.
 */
class AppShell final : public juce::Component, private juce::FocusChangeListener, private juce::Timer
{
public:
    /**
     * Returns the help of the page that shows, or of the modal if one shows.
     * The shell calls it on the JUCE message thread for the page topic. It
     * must not change the shell. An empty result means no page topic.
     */
    using PageHelpProvider = std::function<std::optional<HelpModel>(const juce::String& pageName, const juce::Component* modal)>;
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
     * A control in a workspace that stays keeps the focus. While INSTALL or
     * PRISM is selected, that focus goes to the INSTALL or PRISM button.
     * After a change of the page, the shell calls the page callback.
     */
    void setPage(juce::Component* page, juce::String pageName, juce::Component* workspace = nullptr);
    /**
     * Sets the callback that runs after each setPage call that shows a
     * different page, also nullptr. The callback reads page() for the new
     * page. The shell keeps one callback. An empty callback removes it.
     */
    void setPageCallback(std::function<void()> callback);
    /**
     * Returns the page area in canvas coordinates. With withWorkspace true, it
     * returns the area above the workspace. The area ends above the Help
     * strip while the strip shows.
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
    /**
     * Returns one top bar group. In the fixed mode it has the measured group
     * rectangle. In the flow mode each group covers the whole top bar. Each
     * child of a group is the container of one layout region. The shell owns
     * the groups.
     */
    juce::Component& topBarGroup(TopBarSide side) noexcept;
    /**
     * Returns the container of the "Preset banner" layout region. Its
     * children are the banner status and the banner `Save As` button. It is
     * hidden while no banner shows. The shell owns it.
     */
    juce::Component& presetBanner() noexcept;
    /** Returns the status text of the preset banner. Its accessible name is "Preset source and version". The shell owns it. */
    juce::Component& presetBannerStatus() noexcept;
    /** Returns the `Save As` button of the preset banner. It sends DocumentCommand::SaveAs. The shell owns it. */
    juce::Button& presetBannerSaveAsButton() noexcept { return bannerSaveAs_; }
    /** Returns true if the preset banner shows after the last document or page change. */
    bool isPresetBannerVisible() const noexcept;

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
     * modal, HelpView, the tooltip, and each menu. The shell owns it.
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
    /**
     * Selects the host profile. The default is Desktop. Plugin hides INSTALL
     * and keeps its slot empty, so no other control moves. It names the host
     * regions "Engine" and "Engine recovery", and the recovery button reads
     * Retry. Retry runs the Select VST3 callback. The badge text still comes
     * from setHostStatus. It sends no event.
     */
    void setProfile(ShellProfile profile);
    /** Returns the host profile. */
    ShellProfile profile() const noexcept { return profile_; }
    /** Marks a tab, INSTALL, or PRISM as selected. It sends no event. */
    void setSelectedTab(EditorTab tab);
    /** Returns the selected tab. */
    EditorTab selectedTab() const noexcept { return selectedTab_; }
    /** Sets the callback for a tab or INSTALL selection by mouse or keyboard. An empty callback drops each selection. */
    void setTabCallback(std::function<void(EditorTab)> callback);
    /** Sets the callback for the GLOBAL button. An empty callback drops each press. */
    void setGlobalCallback(std::function<void()> callback);

    /**
     * Shows the preset name, the unsaved marker, SAVE, the SAVE AS state, and
     * the preset banner for a document. The shell copies the model. It sends
     * no event.
     */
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
    /** Returns the document callback, so the app can wrap it with a step before a command. It can be empty. */
    const std::function<void(DocumentCommand)>& documentCallback() const noexcept { return documentCallback_; }
    /** Returns the text of the preset name, with " *" while the preset is unsaved. */
    juce::String presetNameText() const;

    /** Shows the undo, redo, step, analyzer, and MASTER states. The shell copies the model. It sends no event. */
    void setTopBarModel(TopBarModel model);
    /** Returns the top bar model that shows now. */
    const TopBarModel& topBarModel() const noexcept { return topBar_; }
    /** Sets the callback for each top bar command. It runs one time for each press. An empty callback drops each press. */
    void setCommandCallback(std::function<void(TopBarCommand)> callback);
    /** Sets the callback for each MASTER event. An empty callback drops each event. */
    void setMasterCallback(ControlEventCallback callback);

    /**
     * Shows the VST3 status in the badge. The Error state also shows the
     * Select VST3 button. The shell copies the model. It sends no event.
     */
    void setHostStatus(HostStatusModel model);
    /** Returns the VST3 status that shows now. */
    const HostStatusModel& hostStatus() const noexcept { return hostStatus_; }
    /**
     * Sets the callback for the Select VST3 button, or the Retry button in
     * the Plugin profile. It runs one time for each press. An empty callback
     * drops each press.
     */
    void setSelectPluginCallback(std::function<void()> callback);
    /**
     * Sets the callback for the PRISM top bar button. With a callback, the
     * button shows while the navigation shows in the Desktop profile. It runs
     * one time for each press. An empty callback hides the button. The app
     * shows the PRISM page: it selects EditorTab::Prism and calls setPage
     * with the "PRISM" page name. The button has the selected style while
     * EditorTab::Prism is selected.
     */
    void setPrismCallback(std::function<void()> callback);
    /**
     * Shows a job tray below the top bar at the right edge of the editor area,
     * or removes it with nullptr. The shell does not own the tray. It shows
     * only while the PRISM button shows and the PRISM page does not show. It
     * stays above the page and below a modal and Help. The shell sets its
     * position and width, tokens::canvas::jobTrayWidth, and keeps the height
     * that the tray sets.
     */
    void setJobTray(juce::Component* tray);
    /** Returns the job tray that the app set, or nullptr. The app owns it. */
    juce::Component* jobTray() const noexcept { return jobTray_.getComponent(); }
    /**
     * Sets the number of running PRISM jobs. A number above zero shows a
     * badge with the number, for example "1", beside the PRISM button while the
     * button shows. Zero hides the badge.
     */
    void setPrismJobCount(int count);
    /** Returns the badge of running PRISM jobs. The shell owns it. */
    StatusBadge& prismJobBadge() noexcept { return prismJobs_; }

    /** Returns the wordmark button. It sends About. The shell owns it. */
    juce::Button& wordmarkButton() noexcept;
    /** Returns the button of an icon tab, SEABOARD included. The tab must not be INSTALL or PRISM. The shell owns it. */
    TabButton& tabButton(EditorTab tab) noexcept;
    /** Returns the GLOBAL button. The shell owns it. */
    juce::Button& globalButton() noexcept { return global_; }
    /** Returns the previous preset button. The shell owns it. */
    IconButton& previousButton() noexcept { return previous_; }
    /** Returns the next preset button. The shell owns it. */
    IconButton& nextButton() noexcept { return next_; }
    /** Returns the preset name button. It sends Browse. Its accessible name is "Preset name". The shell owns it. */
    juce::Button& presetName() noexcept;
    /** Returns the SAVE button. The shell owns it. */
    juce::Button& saveButton() noexcept { return save_; }
    /** Returns the SAVE AS button. The shell owns it. */
    juce::Button& saveAsButton() noexcept { return saveAs_; }
    /** Returns the NEW button. The shell owns it. */
    juce::Button& newButton() noexcept { return new_; }
    /** Returns the Undo button. The shell owns it. */
    IconButton& undoButton() noexcept { return undo_; }
    /** Returns the Redo button. The shell owns it. */
    IconButton& redoButton() noexcept { return redo_; }
    /** Returns the waveform analyzer toggle. The shell owns it. */
    IconButton& analyzerButton() noexcept { return analyzer_; }
    /** Returns the MASTER knob. The shell owns it. */
    juce::Component& masterKnob() noexcept;
    /** Returns the MIDI reset button. The shell owns it. */
    IconButton& midiResetButton() noexcept { return midiReset_; }
    /** Returns the menu button. It sends Menu. The shell owns it. */
    IconButton& menuButton() noexcept { return menu_; }
    /** Returns the INSTALL button. It sends the INSTALL page to the tab callback. It is hidden in the Plugin profile. The shell owns it. */
    juce::Button& installButton() noexcept { return install_; }
    /** Returns the VST3 status badge. The shell owns it. */
    StatusBadge& hostBadge() noexcept { return hostBadge_; }
    /** Returns the Select VST3 button. It reads Retry in the Plugin profile. The shell owns it. */
    juce::Button& selectPluginButton() noexcept { return selectPlugin_; }
    /** Returns the PRISM button. It shows only with a PRISM callback. The shell owns it. */
    juce::Button& prismButton() noexcept { return prism_; }

    /**
     * Shows a modal panel over the whole canvas and gives it the keyboard
     * focus. The shell does not own the panel or the opener. The opener gets
     * the focus back when the modal closes. A nullptr opener uses the control
     * that has the focus now. A second call replaces the modal and keeps the
     * first opener. A focus component inside the modal gets the focus in
     * place of the first control. A nullptr focus uses the first control.
     */
    void showModal(juce::Component* modal, juce::Component* opener, juce::Component* focus = nullptr);
    /** Removes the modal and gives the focus back to the opener if it still shows. Without a modal, it does nothing. */
    void closeModal();
    /** Returns the modal panel, or nullptr. */
    juce::Component* modal() const noexcept { return modal_.getComponent(); }

    /**
     * Sets the provider of the page and modal topics. The shell copies it.
     * With a provider, INSTALL and onboarding show the Help strip. An empty
     * provider removes the page topics and the strip.
     */
    void setPageHelp(PageHelpProvider provider);
    /**
     * Returns the help place now. A page with the navigation hidden, or the
     * INSTALL page, is a workflow page: Strip with a page help provider, else
     * None. The flow mode otherwise gives None. The fixed mode gives
     * InfoPanel with a workspace or a modal. Without them, it gives None on
     * the SEABOARD and PRISM pages and ModeBox on another page.
     */
    HelpPlace helpPlace() const;
    /** Returns the help view. The shell owns it. */
    HelpView& helpView() noexcept { return helpView_; }
    /** Returns the tooltip bubble. The shell owns it. */
    Tooltip& tooltip() noexcept { return tooltip_; }
    /** Returns the topic from the pin, the pointer, or the focus, or nothing. It does not include the idle page topic. */
    std::optional<HelpModel> helpTopic() const;
    /** Returns the page or modal topic from the provider, or nothing. */
    std::optional<HelpModel> pageTopic() const;
    /** Returns true while the tooltip delay runs. */
    bool isTooltipPending() const noexcept { return tooltipPending_; }
    /**
     * Ends the tooltip delay now and shows the tooltip if its target still
     * shows and a position fits. The delay timer calls it. Returns true if the
     * tooltip shows.
     */
    bool showPendingTooltip();
    /**
     * Sets the component under the pointer, as a pointer move does. The
     * pointer listener of the canvas calls it. A fixture without a window can
     * call it too. nullptr means the pointer is not on the canvas. During a
     * drag it does nothing.
     */
    void setPointerTarget(juce::Component* component);
    /** Hides the tooltip and stops its delay. */
    void hideTooltip();
    /**
     * JUCE calls this method on the message thread. F1 moves into HelpView as
     * the class comment describes. Escape hides a visible tooltip and returns
     * false, so the overlay behavior continues.
     */
    bool keyPressed(const juce::KeyPress& key) override;

    /** JUCE calls this method on the message thread. It fills the space around the canvas with the window token. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Returns the traverser that keeps only the selected tab in the Tab order. JUCE calls it on the message thread. */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;

private:
    class Canvas;
    class Wordmark;
    class PresetName;
    class MasterKnob;
    class Traverser;
    class HelpPointer;
    class PresetBanner;
    class BannerStatus;
    struct Region;

    void globalFocusChanged(juce::Component* focusedComponent) override;
    void timerCallback() override;
    void updateHelp();
    void clearHelp();
    void raiseHelp();
    void enterHelp();
    void leaveHelp();
    void moveFocus(juce::Component& target);
    juce::Component* tooltipOwner(juce::Component* source) const;
    bool isHelpSource(const juce::Component* component) const;
    juce::Rectangle<int> helpBounds(HelpPlace place) const;
    int stripHeight() const;
    void paintCanvas(juce::Graphics&);
    void paintFocusRing(juce::Graphics&);
    void layoutViewport();
    void layoutCanvas();
    void layoutFixedBar();
    void layoutFlowBar();
    void updateTabs();
    void updateHostStatus();
    void updateDocument();
    void updateTopBar();
    std::vector<HelpNotice> historyNotices(bool available, const juce::String& emptyText,
                                           const juce::String& emptyAction) const;
    void sendDocument(DocumentCommand command);
    void sendCommand(TopBarCommand command);
    void selectPage(EditorTab tab);
    bool isUnselectedTab(const juce::Component* component) const;
    // The editor tab that is the Tab stop of the tab group. INSTALL, SEABOARD, and PRISM give SYNTH.
    EditorTab rovingTab() const noexcept;
    // True while the page has the SEABOARD name. The preset browser can open over it with another name.
    bool showsSeaboard() const;
    bool fitsOneRow(int width) const;
    int barRowHeight() const noexcept;
    int bannerHeight() const noexcept;
    int canvasHeight() const noexcept;
    void layoutBanner();
    bool isCompactBar(int width) const noexcept;
    void updatePrism();
    // True while the page has the PRISM name. The preset browser can open over it with another name.
    bool showsPrism() const;
    // The top bar control of a page: the INSTALL or PRISM button, or the tab button.
    juce::Component& pageButton(EditorTab tab) noexcept;
    // The canvas area. The top bar, the banner, the page, and the workspace use it.
    juce::Rectangle<int> editorArea() const;

    SolsticeLookAndFeel lookAndFeel_;
    juce::Viewport viewport_;
    juce::Component holder_;
    std::unique_ptr<Canvas> canvas_;
    juce::Component::SafePointer<juce::Component> page_;
    juce::Component::SafePointer<juce::Component> workspace_;
    juce::String pageName_;
    std::array<juce::Component, 3> groups_;
    std::vector<std::unique_ptr<Region>> regions_;
    std::unique_ptr<Region> seaboardRegion_;
    std::unique_ptr<Wordmark> wordmark_;
    juce::Component tabs_;
    std::array<TabButton, 3> tabButtons_;
    TabButton seaboard_;
    ActionButton global_ { "GLOBAL", ActionButton::Variant::Secondary };
    IconButton previous_;
    IconButton next_;
    std::unique_ptr<PresetName> presetName_;
    ActionButton save_ { "SAVE", ActionButton::Variant::Secondary };
    ActionButton saveAs_ { "SAVE AS", ActionButton::Variant::Secondary };
    ActionButton new_ { "NEW", ActionButton::Variant::Secondary };
    IconButton undo_;
    IconButton redo_;
    IconButton analyzer_;
    std::unique_ptr<MasterKnob> master_;
    IconButton midiReset_;
    IconButton menu_;
    ActionButton install_ { "INSTALL", ActionButton::Variant::Secondary };
    StatusBadge hostBadge_;
    ActionButton selectPlugin_ { "Select VST3", ActionButton::Variant::Secondary };
    ActionButton prism_ { "PRISM", ActionButton::Variant::Secondary };
    StatusBadge prismJobs_;
    int prismJobCount_ { 0 };
    juce::Component::SafePointer<juce::Component> jobTray_;
    std::function<void()> prismCallback_;
    std::function<void()> pageCallback_;
    std::unique_ptr<PresetBanner> banner_;
    std::unique_ptr<BannerStatus> bannerStatus_;
    ActionButton bannerSaveAs_ { "Save As", ActionButton::Variant::Secondary };
    juce::Component::SafePointer<juce::Component> modal_;
    juce::Component::SafePointer<juce::Component> opener_;
    juce::Component::SafePointer<juce::Component> focusedControl_;
    std::function<void(EditorTab)> tabCallback_;
    std::function<void()> globalCallback_;
    std::function<void()> selectPluginCallback_;
    std::function<void(DocumentCommand)> documentCallback_;
    std::function<void(TopBarCommand)> commandCallback_;
    HostStatusModel hostStatus_;
    DocumentModel document_;
    TopBarModel topBar_;
    EditorTab selectedTab_ { EditorTab::Synth };
    ShellProfile profile_ { ShellProfile::Desktop };
    bool navigationVisible_ { false };
    bool compactBar_ { false };
    bool wordmarkVisible_ { true };
    bool fixedCanvas_ { false };
    double minimumScale_ { tokens::canvas::minimumScale };
    double scale_ { 1.0 };

    HelpView helpView_;
    Tooltip tooltip_;
    std::unique_ptr<HelpPointer> helpPointer_;
    PageHelpProvider pageHelp_;
    juce::Component::SafePointer<juce::Component> hover_;
    juce::Component::SafePointer<juce::Component> keyboard_;
    juce::Component::SafePointer<juce::Component> dragTarget_;
    juce::Component::SafePointer<juce::Component> ignoredFocus_;
    juce::Component::SafePointer<juce::Component> lastFocus_;
    juce::Component::SafePointer<juce::Component> helpReturn_;
    juce::Component::SafePointer<juce::Component> tooltipOwner_;
    std::optional<HelpModel> pinned_;
    std::optional<HelpModel> topic_;
    bool tooltipPending_ { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AppShell)
};
} // namespace solstice::ui
