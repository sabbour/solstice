#pragma once

#include "GallerySection.h"

#include "editor/PanelStateFixture.h"
#include "panels/LowerWorkspace.h"
#include "panels/SeaboardPage.h"
#include "shell/AppShell.h"

#include <functional>
#include <memory>
#include <vector>

namespace solstice::gallery::editor
{
/**
 * The production lower workspace on the fixed editor canvas. An AppShell
 * shows a plain top panel for SYNTH, ROUTING, or EFFECTS above one shared
 * LowerWorkspace. The SYNTH panel has destination knobs for "Source 1 Level"
 * and "Source 1 Pan". The fixture applies each typed action of the workspace
 * to one EditorPanelState, as the app does. An edit changes a fixture value,
 * a live macro and a note count as host calls, and nothing writes a file or
 * calls a plugin. The connection list has LFO 2 to "Source 1 Level".
 *
 * showBrowser puts a browser page in place of the editor page without the
 * workspace, as the preset browser does. The SEABOARD tab shows the
 * production SeaboardPage without the workspace, as the editor does. Its
 * gestures count as host calls.
 *
 * Construct and use it on the JUCE message thread. It cannot fail.
 */
class WorkspaceFixture final : public GallerySection
{
public:
    WorkspaceFixture();
    ~WorkspaceFixture() override;

    /** Applies one action as the app does and updates the workspace and the destination knobs. */
    void send(const ui::EditorPanelAction& action);
    /** Shows the browser page. The workspace leaves the canvas. */
    void showBrowser();

    /** Returns the fixture shell. */
    ui::AppShell& shell() noexcept { return shell_; }
    /** Returns the production workspace. */
    ui::LowerWorkspace& workspace() noexcept { return workspace_; }
    /** Sets stored control values without sending a preset edit or changing layout. */
    void setValues(ui::ControlValues values);
    /** Returns the production SEABOARD page. */
    ui::SeaboardPage& seaboard() noexcept { return seaboard_; }
    /** Returns the shared state. */
    const ui::EditorPanelState& state() const noexcept { return state_; }
    /** Returns the destination knob of a schema ID, or nullptr. */
    DestinationFixture* destination(const juce::String& id) noexcept;
    /** Returns the number of preset edits. */
    int presetWrites() const noexcept { return presetWrites_; }
    /** Returns the live macro actions that went to the host. */
    const std::vector<ui::MacroAction>& macroActions() const noexcept { return macros_; }
    /** Returns the piano gestures that went to the host. */
    const std::vector<ui::PianoGestureAction>& notes() const noexcept { return notes_; }
    /** Returns the edits from the workspace, in order. */
    const std::vector<ui::SynthPageAction>& edits() const noexcept { return edits_; }

    /** GallerySection overrides. JUCE calls them on the message thread. */
    int heightForWidth(int width) override;
    void resized() override;

private:
    class Page;

    void apply(const ui::EditorRequest& request);
    void showPage();
    void update();

    ui::EditorPanelState state_;
    std::vector<ui::ModulationLink> connections_;
    ui::LowerWorkspaceModel model_;
    std::vector<ui::MacroAction> macros_;
    std::vector<ui::PianoGestureAction> notes_;
    std::vector<ui::SynthPageAction> edits_;
    int presetWrites_ { 0 };

    ui::AppShell shell_;
    ui::LowerWorkspace workspace_;
    ui::SeaboardPage seaboard_;
    std::unique_ptr<Page> synth_;
    std::unique_ptr<Page> routing_;
    std::unique_ptr<Page> effects_;
    std::unique_ptr<Page> browser_;
};

/** One named workspace state for the canvas snapshots and the layout contract. */
struct WorkspaceState
{
    const char* name; // the snapshot stem, for example "macros-faders"
    std::function<void(WorkspaceFixture&)> apply;
};

/**
 * Returns the workspace states in mock order: the normal workspace, MOD
 * MATRIX, faders, Standard curves, note configuration, expanded curves,
 * RANDOM, expanded envelopes, expanded LFOs, MULTI-MOD 1, and expanded
 * MULTI-MOD 1. The list has static lifetime. Call it on the JUCE message
 * thread.
 */
const std::vector<WorkspaceState>& workspaceStates();

/**
 * Returns the SEABOARD page states: idle, disabled, mixed input, release,
 * reduced motion, the octave limit with a note outside the range, and the
 * open preset list. Each state shows the page without the workspace and
 * with three fixture presets in the preset selector. The list has static
 * lifetime. Call it on the JUCE message thread.
 */
const std::vector<WorkspaceState>& seaboardStates();
} // namespace solstice::gallery::editor
