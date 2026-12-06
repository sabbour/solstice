#pragma once

#include "panels/InstallPage.h"
#include "panels/SynthPage.h"

namespace solstice::app
{
/**
 * Fixture state of the Phase 2 editor pages. The values start at the
 * catalog fixture values. The SYNTH structure and the Soundpack workspace
 * start at their fixtures. Phase 2 writes no preset, no pack, and no
 * setting, and calls no plugin.
 *
 * unsaved is true after the first Commit or Reset of a preset value, a
 * modulation curve, a keytracking curve, or the macro pad. A Preview or a
 * Cancel changes nothing: the control shows its live value. A Soundpack
 * action changes only the workspace. The unsaved flag stays the same.
 *
 * Plain data. The app owns one copy and changes it on the JUCE message
 * thread. Allocation can throw an exception.
 */
struct EditorViewState
{
    ui::ControlValues values;
    ui::SynthStructure synth;
    ui::SoundpackWorkspace workspace;
    bool unsaved { false };
};

/** Result of one action on the state. */
enum class EditResult
{
    Ignored, // the state did not change
    Changed  // the state changed. The app sends new models to the pages.
};

/**
 * Makes the fixture state. Call it on the JUCE message thread, because the
 * workspace fixture draws its cover art. Allocation can throw an exception.
 */
EditorViewState makeEditorViewState();

/**
 * Applies a control event from any editor page. A schema ID changes its value.
 * A modulation connection ID changes the connection. Commit and Reset change
 * the state and set unsaved. Preview, Cancel, and an unknown ID give Ignored.
 * Call it on the JUCE message thread. It cannot fail.
 */
EditResult applyControl(EditorViewState& state, const ui::ControlEvent& event);

/**
 * Applies an edit from the SYNTH page: a control event, a 5D or keytracking
 * curve node, or a macro pad point. The gesture rules of applyControl apply.
 * Call it on the JUCE message thread. It cannot fail.
 */
EditResult applySynthAction(EditorViewState& state, const ui::SynthPageAction& action);

/**
 * Applies an INSTALL page action to the in-memory workspace. Import and
 * Duplicate add fixture copies. A metadata edit that changes the stored value
 * adds one draft revision, and Save Pack marks the current revision as saved. Add From File, Select
 * Image, Crop, and Install Selected change nothing in the fixture. Call it on
 * the JUCE message thread. Allocation can throw an exception.
 */
EditResult applyInstallAction(EditorViewState& state, const ui::InstallPageAction& action);
} // namespace solstice::app
