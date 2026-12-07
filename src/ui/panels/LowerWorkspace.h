#pragma once

#include "components/ScrollPanel.h"
#include "panels/EnvelopeEditor.h"
#include "panels/LfoEditor.h"
#include "panels/MacroPad.h"
#include "panels/MathEditor.h"
#include "panels/ModulationEditor.h"
#include "panels/PianoKeytracking.h"
#include "panels/SynthStructure.h"

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * View model for LowerWorkspace. The owner makes a copy for each update.
 * Plain data. Any thread can make or copy it. Allocation can throw an
 * exception.
 */
struct LowerWorkspaceModel
{
    ControlValues values; // a missing ID shows the fixture value
    SynthStructure structure;
    bool enabled { true };
    LiveMacros liveMacros; // performance state from the plugin, not preset data
};

/**
 * The lower workspace of the editor canvas. One instance follows the SYNTH,
 * ROUTING, and EFFECTS pages. AppShell places it under the top panel of the
 * page. It shows the MacroPad, the ModulationEditor, the MathEditor, the
 * EnvelopeEditor, the LfoEditor, and the PianoKeytracking strip at their
 * canvas rectangles from tokens::canvas. A composite that needs more height
 * than its rectangle scrolls in its own panel.
 *
 * The workspace owns the open advanced area of the macro pad. It sends each
 * edit to the action callback. It does not store an edit. The owner sends a
 * new model. The piano sends its gestures to the piano callback. The macro
 * pad sends its live macro actions to the macro callback. When the workspace
 * leaves its parent, the piano ends each gesture.
 *
 * The app owns the workspace. Construct, update, and use it on the JUCE
 * message thread. It writes no disk state and calls no plugin. A disabled
 * model sends no edit. Allocation can throw an exception. Other operations
 * cannot fail.
 */
class LowerWorkspace final : public juce::Component
{
public:
    /** Makes the composites at the fixture values. */
    LowerWorkspace();
    /** Destruction cannot fail. */
    ~LowerWorkspace() override;

    /** Shows a model in each composite. */
    void setModel(LowerWorkspaceModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const LowerWorkspaceModel& model() const noexcept { return model_; }
    /** Sets the one callback for all edits. An empty callback drops each edit. */
    void setActionCallback(SynthPageCallback callback);
    /**
     * Sets the one callback for the keytracking piano gestures. A gesture is
     * not an edit, so a disabled workspace still sends the End of an active
     * gesture. An empty callback drops each gesture.
     */
    void setPianoCallback(PianoGestureCallback callback);
    /**
     * Sets the one callback for the live macro actions of the macro pad. A
     * live action is performance input, not an edit. A disabled workspace or a
     * model with unavailable live macros sends no action. An empty callback
     * drops each action.
     */
    void setMacroCallback(MacroActionCallback callback);
    /** Shows the feedback notes on the keytracking piano. A model update keeps them. */
    void setPianoFeedback(std::vector<PianoNoteFeedback> feedback);
    /**
     * Shows new live macro values in the macro pad. It does not rebuild the
     * other composites or the layout, so the app can call it on each feedback
     * tick. Equal values do nothing and request no repaint. The next setModel
     * replaces the values.
     */
    void setLiveMacros(const LiveMacros& live);

    /** Returns the macro pad. The workspace owns it. */
    MacroPad& macros() noexcept { return macros_; }
    /** Returns the Math editor. The workspace owns it. */
    MathEditor& math() noexcept { return math_; }
    /** Returns the modulation editor. The workspace owns it. */
    ModulationEditor& modulation() noexcept { return modulation_; }
    /** Returns the envelope editor. The workspace owns it. */
    EnvelopeEditor& envelopes() noexcept { return envelopes_; }
    /** Returns the LFO editor. The workspace owns it. */
    LfoEditor& lfos() noexcept { return lfos_; }
    /** Returns the keytracking strip. The workspace owns it. */
    PianoKeytracking& keytracking() noexcept { return keytracking_; }
    /** Returns the panel that shows a composite of the workspace, or nullptr for another component. */
    ScrollPanel* panelOf(const juce::Component& composite) noexcept;

    /** Places the panels at their canvas rectangles. JUCE calls it on the message thread. */
    void resized() override;
    /** Ends each piano gesture when the workspace leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    void updateComposites();
    void send(const SynthPageAction& action);

    LowerWorkspaceModel model_;
    SynthPageCallback callback_;
    PianoGestureCallback pianoCallback_;
    MacroActionCallback macroCallback_;
    bool macroAdvanced_ { false };

    MacroPad macros_;
    MathEditor math_;
    ModulationEditor modulation_;
    EnvelopeEditor envelopes_;
    LfoEditor lfos_;
    PianoKeytracking keytracking_;
    std::vector<std::unique_ptr<ScrollPanel>> panels_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LowerWorkspace)
};
} // namespace solstice::ui
