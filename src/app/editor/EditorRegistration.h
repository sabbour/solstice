#pragma once

#include "EditorViewState.h"
#include "HostService.h"
#include "PresetSession.h"
#include "PresetWiring.h"

#include "panels/EditorPanelState.h"
#include "panels/EffectsPage.h"
#include "panels/GlobalPanel.h"
#include "panels/LowerWorkspace.h"
#include "panels/RoutingPage.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <functional>
#include <string>
#include <vector>

namespace solstice::app::editor
{
/**
 * The editor objects that one UI slice of issue #66 connects in its
 * registration. Each slice owns one registration file under src/app/editor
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
    PresetSession& session;
    EditorViewState& state;
    PresetWiring& wiring;
    HostService& host;
    std::vector<std::function<void()>> modelUpdates;
    std::function<void()> refresh;
    std::function<void(const std::string&)> showMessage;
    ui::EditorPanelState panel;
    ui::EditorPanelCallback panelAction;
};

// The main window calls the registrations in this order. Each comment names the slice of
// docs/design/equator2-replica.md that owns the function.

/** Slice N: shared selection and cross-panel actions. */
void registerPanelState(EditorParts& parts);
/** Slice C: top bar and app commands. */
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
} // namespace solstice::app::editor