#pragma once

#include "panels/EditorPage.h"
#include "panels/EnvelopeEditor.h"
#include "panels/FilterCard.h"
#include "panels/LfoEditor.h"
#include "panels/MacroPad.h"
#include "panels/MathEditor.h"
#include "panels/ModulationEditor.h"
#include "panels/PianoKeytracking.h"
#include "panels/SourceCard.h"
#include "panels/WavetableSlots.h"

#include <array>
#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * Structural SYNTH data that has no schema field. Phase 2 fills it from
 * synthStructureFixture. Issue #6 reads it from the preset. Plain data. Any
 * thread can make or copy it. Allocation can throw an exception.
 */
struct SynthStructure
{
    std::vector<std::vector<GraphPoint>> sourcePreviews; // index 0 is Source 1. A missing entry draws a flat line.
    std::vector<WavetableSlot> wavetableSlots;           // slot list of each source
    std::vector<MacroDescription> macroDescriptions;
    XyPadModel macroPad;
    ModulationModel modulation;
    std::vector<KeytrackingCurve> keytracking;
    bool keytrackingModified { false };
    // True when the schema confirms edits for the modulation connections, the 5D curves, and the keytracking
    // curves. The preset format 2.0.11 schema has no edit evidence for these blocks, so they are read-only. The piano still plays.
    bool structureEditable { false };
};

/** Returns the Phase 2 fixture of the SYNTH structure. Any thread can call it. Allocation can throw an exception. */
SynthStructure synthStructureFixture();

/**
 * View model for SynthPage. The owner makes a copy for each update. Plain
 * data. Any thread can make or copy it. Allocation can throw an exception.
 */
struct SynthPageModel
{
    ControlValues values; // a missing ID shows the fixture value
    SynthStructure structure;
    bool enabled { true };
    LiveMacros liveMacros; // performance state from the plugin, not preset data
};

/**
 * One edit from SynthPage. A ControlEvent has a schema ID or a modulation
 * connection ID. A NodeEvent has a 5D curve ID or a keytracking curve ID. The
 * page sends no XyEvent: the macro pad sends live MacroAction values to the
 * macro callback. The XyEvent alternative stays until the app stops reading
 * it. The page sends the edit on the JUCE message thread. The event is a
 * copy. The receiver can keep it.
 */
using SynthPageAction = std::variant<ControlEvent, NodeEvent, XyEvent>;
/** Receives each edit from SynthPage. The callback must not delete the page. */
using SynthPageCallback = std::function<void(const SynthPageAction&)>;

/**
 * SYNTH page. It shows a static analyzer well and the WavetableSlots of the
 * selected source above the six SourceCards, then the two FilterCards, the
 * MacroPad, the MathEditor, the ModulationEditor, the EnvelopeEditor, the
 * LfoEditor, and the PianoKeytracking strip at the full width at the bottom.
 * The analyzer shows no audio in Phase 2.
 *
 * The page owns the presentation state: the selected source, the selected
 * wavetable slot of each source, and the open advanced areas. It sends each
 * edit to the callback. It does not store an edit. The owner sends a new
 * model. The piano sends its gestures to the piano callback. The macro pad
 * sends its live macro actions to the macro callback. When the page leaves
 * AppShell, the piano ends each gesture.
 *
 * The app owns the page. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state and calls no plugin. A disabled model sends
 * no edit. Allocation can throw an exception. Other operations cannot fail.
 */
class SynthPage final : public EditorPage
{
public:
    /** Makes the composites at the fixture values. Source 1 is selected. */
    SynthPage();
    /** Destruction cannot fail. */
    ~SynthPage() override;

    /** Shows a model in each composite. */
    void setModel(SynthPageModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const SynthPageModel& model() const noexcept { return model_; }
    /** Sets the one callback for all edits. An empty callback drops each edit. */
    void setActionCallback(SynthPageCallback callback);
    /**
     * Sets the one callback for the keytracking piano gestures. A gesture is
     * not an edit, so a disabled page still sends the End of an active
     * gesture. An empty callback drops each gesture.
     */
    void setPianoCallback(PianoGestureCallback callback);
    /**
     * Sets the one callback for the live macro actions of the macro pad. A
     * live action is performance input, not an edit. A disabled page or a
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

    /** Returns the index of the selected source: 0 is Source 1. */
    int selectedSource() const noexcept { return selectedSource_; }
    /** Returns a source card: 0 is Source 1. The index must be 0 to 5. The page owns it. */
    SourceCard& source(int index) noexcept { return *sources_[static_cast<std::size_t>(index)]; }
    /** Returns the wavetable slot list. The page owns it. */
    WavetableSlots& wavetableSlots() noexcept { return slots_; }
    /** Returns the macro pad. The page owns it. */
    MacroPad& macros() noexcept { return macros_; }
    /** Returns the modulation editor. The page owns it. */
    ModulationEditor& modulation() noexcept { return modulation_; }
    /** Returns the keytracking strip. The page owns it. */
    PianoKeytracking& keytracking() noexcept { return keytracking_; }

    /** Ends each piano gesture when the page leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

protected:
    /** Places the composites. The normal layout has two columns of source cards. The narrow layout has one column. */
    int layoutContent(juce::Rectangle<int> area, bool apply) override;

private:
    class Analyzer;

    void updateComposites();
    void send(const SynthPageAction& action);
    void selectSource(int index);

    SynthPageModel model_;
    SynthPageCallback callback_;
    int selectedSource_ { 0 };
    std::array<int, 6> selectedSlots_ {};
    std::array<bool, 6> sourceAdvanced_ {};
    std::array<bool, 2> filterAdvanced_ {};
    bool macroAdvanced_ { false };
    PianoGestureCallback pianoCallback_;
    MacroActionCallback macroCallback_;

    std::array<std::unique_ptr<SourceCard>, 6> sources_;
    std::unique_ptr<Analyzer> analyzer_;
    WavetableSlots slots_;
    std::array<std::unique_ptr<FilterCard>, 2> filters_;
    MacroPad macros_;
    MathEditor math_;
    ModulationEditor modulation_;
    EnvelopeEditor envelopes_;
    LfoEditor lfos_;
    PianoKeytracking keytracking_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SynthPage)
};
} // namespace solstice::ui
