#pragma once

#include "EditorViewState.h"
#include "EditorEngine.h"
#include "EditorPlatform.h"
#include "PresetHistory.h"
#include "RuntimeLog.h"
#include "PresetCollections.h"
#include "PresetLibrary.h"
#include "PresetSave.h"
#include "PresetSession.h"
#include "PresetWiring.h"

#include "panels/EditorPanelState.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/LowerWorkspace.h"
#include "panels/PresetBrowserPage.h"
#include "panels/RoutingPage.h"
#include "panels/SaveAsPanel.h"
#include "panels/PerformancePanel.h"
#include "panels/SeaboardPage.h"
#include "panels/SynthPage.h"
#include "panels/UnsavedDialog.h"
#include "shell/AppShell.h"

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace solstice::editor
{
/**
 * The editor objects that one UI slice of issue #66 connects in its
 * registration. Each slice owns one registration file under src/editor/registrations
 * and edits only that file. The main window owns each object and keeps it
 * alive while the window exists. The references stay valid for the life of
 * the window.
 *
 * A registration can set callbacks on the views and add functions to
 * modelUpdates. The main window calls each function in modelUpdates, in
 * registration order, after it sends new models to the editor views. A
 * registration that adds nothing has no effect.
 *
 * refresh sends new models to every editor view and then calls modelUpdates.
 * showMessage shows an error to the user. The main window sets both before
 * the first registration. registerPanelState sets panelAction. A later slice
 * gives panelAction to its views and reads panel in its model update. Only
 * panelAction changes panel.
 *
 * saveDocument writes the current preset and then calls its continuation.
 * The main window sets it before the first registration. It calls the
 * continuation one time after a successful write. After a write error or a
 * cancelled file choice, it does not call it, and the preset keeps its
 * edits. registerUnsaved sets continueAfterUnsaved. A browser load, the
 * preset arrows, the SEABOARD preset selector, NEW, Open, and the window
 * close give their action to it. It
 * runs the action at once if the preset has no edits. Otherwise it shows the
 * unsaved dialog and keeps the action pending until the user chooses.
 *
 * The main window sets browser before the first registration. A null
 * browser gives no preset browser. registerPresetBrowser sets
 * openPresetBrowser. It shows the browser page in place of the editor
 * page. Escape in the browser shows the last editor page again.
 *
 * The main window sets seaboard before the first registration. A null
 * seaboard gives no SEABOARD preset selector. registerPresetBrowser sends
 * the page the rows that stepPreset uses, in the same order, at each
 * browser update. A preset choice on the page loads the row in the same
 * way as a browser load, and the SEABOARD page stays open.
 *
 * The main window sets saveAs and userPresets before the first
 * registration. A null saveAs gives no SAVE AS panel. userPresets returns
 * the My presets folder at the time of the call. registerSaveAs sets
 * openSaveAs. It shows the SAVE AS panel as the modal with the current
 * preset name, tags, and description. The SAVE AS command of the top bar
 * calls openSaveAs. The panel writes only after the user clicks `Save As`
 * or `Update`. A write error keeps the panel open with its values. The
 * optional continuation runs one time after a successful write.
 * openCandidateSaveAs shows the same panel for a candidate document. It
 * checks the candidate when it opens and again at the write, and writes a
 * new file only. Cancel keeps the open preset and the candidate.
 *
 * The main window owns library and collections. RegisterPresetBrowser reads
 * their models on the message thread and sends file operations to them.
 * StepPreset loads one adjacent row. RefreshLibrary starts a background
 * scan. These callbacks perform no work on the audio thread. File and store
 * errors appear in browser actions or showMessage.
 *
 * The main window makes one instance and calls every registration on the
 * JUCE message thread before the window shows. A registration must not
 * delete an object. It cannot fail. Allocation can throw an exception.
 */
struct EditorParts
{
    ui::AppShell& shell;
    ui::SynthPage& synth;
    ui::RoutingPage& routing;
    ui::EffectsPage& effects;
    ui::LowerWorkspace& workspace;
    ui::GlobalPanel& global;
    ui::UnsavedDialog& unsaved;
    PresetSession& session;
    solstice::editor::EditorViewState& state;
    solstice::editor::PresetWiring& wiring;
    EditorEngine& engine;
    std::vector<std::function<void()>> modelUpdates;
    std::function<void()> refresh;
    std::function<void(const std::string&)> showMessage;
    // Runs the one selected-route file action from the matrix and both pop-ups. Empty: no file action.
    std::function<void(const ui::RouteCurveFileAction&)> routeCurveFile;
    // Runs the file action of the selected MPE Expression slot. Empty: no file action.
    std::function<void(const ui::ExpressionCurveFileAction&)> expressionCurveFile;
    ui::EditorPanelState panel;
    ui::EditorPanelCallback panelAction;
    std::function<void(std::function<void()>)> saveDocument;
    std::function<void(std::function<void()>)> continueAfterUnsaved;
    ui::PresetBrowserPage* browser { nullptr };
    std::function<void()> openPresetBrowser;
    ui::SeaboardPage* seaboard { nullptr };
    /** The PERFORM view of the SEABOARD tab. The attached view owns it. */
    ui::PerformancePanel* perform { nullptr };
    ui::SaveAsPanel* saveAs { nullptr };
    std::function<std::filesystem::path()> userPresets;
    std::function<void(std::function<void()>)> openSaveAs;
    // Shows the SAVE AS panel for a document that is not the open preset. registerSaveAs sets it. The write makes
    // a new file with saveCandidateAs, so the open preset and its unsaved edits stay. An existing name is refused.
    std::function<void(CandidateSaveAs)> openCandidateSaveAs;
    // The candidate that is open in the editor, or null. The owner keeps it alive. While it owns the editor, SAVE AS
    // writes the edited candidate as a new file only and then restores the earlier preset, and a navigation handles
    // the candidate first and then the earlier preset with the normal unsaved check.
    PresetCandidate* candidate { nullptr };
    PresetLibrary* library { nullptr };
    PresetCollections* collections { nullptr };
    std::function<void()> updateBrowserModel;
    std::function<void()> updateTopBar;
    std::function<void()> refreshLibrary;
    // Opens a folder in the file manager. It returns an empty string or the error text.
    std::function<std::string(const std::filesystem::path&)> openFolder;
    // Runs one action of the source content browser: refresh, import, reveal, or a content choice. Empty: the
    // browser actions do nothing.
    std::function<void(const ui::ContentBrowserAction&)> contentBrowser;
    // Opens the chain file action of the EFFECTS header. Empty: the chain file controls stay disabled.
    std::function<void(ui::EffectChainFileAction)> effectChainFile;
    // Opens a file action of the selected effect. Empty: the inspector file controls stay disabled.
    std::function<void(const ui::EffectPresetFileAction&)> effectPresetFile;
    std::function<void(int)> stepPreset;
    std::function<bool()> canStepPreset;
    // Shows the live curve markers of the feedback timer in Strike, Glide, Slide, Press, Lift order. Empty: no pop-up marker.
    std::function<void(const std::array<std::optional<double>, 5>&)> showCurveMarkers;
    solstice::win::RuntimeLog* log = nullptr;
    // Asks the user to accept a change. It shows the text and calls the action only after OK. Empty: no question.
    std::function<void(std::string, std::function<void()>)> confirm;
    // Desktop shows the Solstice audio and MIDI settings. Plugin shows the MIDI settings of the plug-in.
    ShellProfile profile { ShellProfile::Desktop };
    // Opens the audio device settings of the product. Empty: the menu command opens the MIDI settings.
    std::function<void()> openDeviceSettings;
    // Opens the audio device settings with the focus on Tuning mode. Empty: showTuning opens the MIDI settings.
    std::function<void(juce::Component& opener)> openTuningSettings;
    // Set by the top bar. Opens the tuning settings for the Tuning button. The opener gets the focus back on close.
    std::function<void(juce::Component& opener)> showTuning;
    // Desktop opens optional ROLI setup. Plugin leaves this empty.
    std::function<void()> openRoliSetup;
    // Opens the Windows Touch settings page. Empty: the menu has no Touch Settings row.
    std::function<void()> openTouchSettings;
    // The update state and commands of the desktop app. Empty: the menu has no update rows.
    std::function<UpdateMenu()> updateMenu;
    std::function<void(UpdateCommand)> updateCommand;
    // The undo history of the owner. Null: the top bar keeps its own history for the life of the registration.
    PresetHistory* history { nullptr };
};

/**
 * Shows the result of one edit and refreshes the views when the edit changed
 * the document or failed. An error shows its text. With showWarnings, the
 * warnings of a changed document show as one message. Call it on the message
 * thread.
 */
void finishEdit(EditorParts& parts, const PresetWiringResult& result, bool showWarnings = true);

/**
 * Applies one SYNTH or lower workspace edit through PresetWiring::synth. A
 * source type change that has warnings asks for confirm first, and the edit
 * runs only after OK. Call it on the message thread.
 */
void runSynthEdit(EditorParts& parts, const ui::SynthPageAction& action);

/**
 * Restores the preset from before the candidate when the candidate of parts owns the editor, and sends the restored
 * document to the views and the engine. It returns false and changes nothing when no candidate owns the editor or
 * the restore fails. Call it on the message thread.
 */
bool restoreCandidate(EditorParts& parts);

// The main window calls the registrations in this order. Each comment names the slice of
// docs/design/equator2-replica.md that owns the function.

/** Slice N: shared selection and cross-panel actions. */
void registerPanelState(EditorParts& parts);
/**
 * Slice C: top bar and app commands. It owns the host status callback. Each status also updates the open preset
 * browser, so its audition notices follow the VST3 engine.
 */
void registerTopBar(EditorParts& parts);
/** Slice D: SYNTH. */
void registerSynth(EditorParts& parts);
/** Slice E: ROUTING. */
void registerRouting(EditorParts& parts);
/** Slice F: EFFECTS. */
void registerEffects(EditorParts& parts);
/** Slice G: lower workspace. */
void registerWorkspace(EditorParts& parts);
/** Slice H: GLOBAL modal. */
void registerGlobal(EditorParts& parts);
/** Slice I: modulation pop-up. */
void registerModulationPopup(EditorParts& parts);
/** Slice J: shared gestures and choice labels. */
void registerGestures(EditorParts& parts);
/** Slice K: unsaved navigation. */
void registerUnsaved(EditorParts& parts);
/** Slice L: preset browser. */
void registerPresetBrowser(EditorParts& parts);
/** Slice M: SAVE AS. */
void registerSaveAs(EditorParts& parts);
/**
 * #63 Slice B: page and modal help topics from docs/design/help-and-tooltips.md. #63 Slice D adds the notice of a
 * factory or play-only preset to the editor and PRESETS topics, and the audition notice to PRESETS.
 */
void registerHelp(EditorParts& parts);

/**
 * Returns the reason why the preset browser macros and piano send no sound, and the next action. The list is empty
 * while the VST3 audition engine is ready. Call it on the message thread. It cannot fail. Allocation can throw an
 * exception.
 */
std::vector<ui::HelpNotice> auditionNotices(const EditorEngine& engine, ShellProfile profile = ShellProfile::Desktop);
} // namespace solstice::editor