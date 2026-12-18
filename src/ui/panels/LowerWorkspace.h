#pragma once

#include "panels/EditorPanelState.h"
#include "panels/SynthStructure.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::ui
{
class PianoKeyboard;
class SeaboardSurface;
class XyPad;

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
    bool pianoEnabled { true }; // false dims the piano and shows pianoStatus until VST3 is ready
    juce::String pianoStatus;
};

/** The control type of the five macros. */
enum class MacroLayout
{
    Dials,
    Faders
};

/** The view in the center of the first workspace row. */
enum class ModulationView
{
    Panels, // MOD PANELS: the five expression curves
    Matrix  // MOD MATRIX: the modulation connections
};

/** The source set of the expression curves and of the note configuration. */
enum class ExpressionBank
{
    Mpe,
    Standard
};

/**
 * Workspace choices that no other panel reads. The shared selections, for
 * example the envelope tab and the expansion, are in EditorPanelState. No
 * field is a preset field. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct WorkspaceView
{
    MacroLayout macros { MacroLayout::Dials };
    ModulationView modulation { ModulationView::Panels };
    ExpressionBank bank { ExpressionBank::Mpe };
    int math { 0 };               // MATH 1 to MATH 4 is 0 to 3
    bool noteConfiguration { false };
    ExpressionBank noteMode { ExpressionBank::Mpe };
    int keytrackingCurve { 0 };   // the shown Keytracking curve, 0 to 3
    std::array<int, 5> expressionCurve {}; // the shown instance of each expression curve, 0 to 3
    std::optional<int> matrixCurve; // the open MOD MATRIX connection
};

/** Field-by-field equality. Any thread can call it. It cannot fail. */
bool operator==(const WorkspaceView& left, const WorkspaceView& right) noexcept;

/** A panel of the workspace with a measured canvas rectangle. */
enum class WorkspacePanel
{
    Macros,
    ModulationTabs,
    ModulationBody,
    Math,
    Envelopes,
    Lfos,
    Info,
    Keytracking,
    KeytrackingStrip, // the shared note axis of the curve and the piano
    NoteConfiguration
};

/**
 * The lower workspace of the editor canvas. One instance follows the SYNTH,
 * ROUTING, and EFFECTS pages. AppShell places it under the top panel of the
 * page at tokens::canvas::workspace. Its panels use the canvas rectangles of
 * the Equator2 geometry record: MACROS, the modulation tabs with MOD PANELS
 * or MOD MATRIX, the Math and Random tabs, the envelope group, the LFO and
 * Multi-mod group, the Info panel, and the Keytracking curve on the piano.
 *
 * The shared selections come from setPanelState: the envelope tab, the LFO
 * or Multi-mod tab, the expression curve, the Math or Random tab, the active
 * modulation source, and the expanded panel. A click on a tab, a source dot,
 * a curve, or an expand button sends a typed EditorPanelAction to the panel
 * callback. The owner applies it and sends the new state. Without a panel
 * callback, the workspace applies the action to its own copy of the state.
 * WorkspaceView holds the choices that only the workspace reads. The
 * workspace changes them itself and keeps them while the user changes pages.
 *
 * A value control sends each edit to the action callback with its schema ID.
 * The workspace does not store an edit. The owner sends a new model. The
 * macro dials, faders, and X/Y pad send live macro actions to the macro
 * callback. The pad, Macro X, and Macro Y show the same live values. The
 * piano sends its gestures to the piano callback. When the workspace leaves
 * its parent, the piano ends each gesture.
 *
 * The Info panel shows the VOICE MODE and PRESET SLIDE MODE readout from
 * the values. The shell draws control help over the Info panel. The
 * workspace does not draw help.
 *
 * Each MPE expression curve has four squares, one for each stored instance
 * of its gesture. A square click shows that instance, stores the choice in
 * WorkspaceView::expressionCurve, and sends SelectCurve. A square with no
 * stored curve is disabled. With structureEditable or structuralEdits, and
 * a modulation model that is not read-only, a point move, add, or remove on
 * the shown curve sends a NodeEvent with the curve ID. With structuralEdits,
 * the first and last points are read-only.
 *
 * A right-click on an MPE gesture dot or on the gesture name, or Shift+F10 on
 * the dot, sends OpenModulation for the Expression source. Its lane is the
 * shown curve instance, from 0 to 3. The opener is the dot. The Standard
 * inputs have no connections and send no OpenModulation.
 *
 * Each structural control of the workspace has a help model from the
 * catalog. Examples are the tabs, source dots, curve squares, graphs, the
 * X/Y pad, and the piano. The help of a control that is unavailable has a
 * notice with the reason and the next action. The help also is the
 * accessible description of the control. The shell finds the help under the
 * pointer or in keyboard focus. A read of the help sends no action.
 *
 * The app owns the workspace. Construct, update, and use it on the JUCE
 * message thread. It writes no disk state and calls no plugin. A disabled
 * model sends no edit. The callbacks must not delete the workspace.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class LowerWorkspace final : public juce::Component
{
public:
    /** Makes the panels at the fixture values. */
    LowerWorkspace();
    /** Destruction cannot fail. */
    ~LowerWorkspace() override;

    /** Shows a model in each panel. */
    void setModel(LowerWorkspaceModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const LowerWorkspaceModel& model() const noexcept { return model_; }
    /** Shows the shared selections of the editor. */
    void setPanelState(const EditorPanelState& state);
    /** Returns the last shared state. */
    const EditorPanelState& panelState() const noexcept { return state_; }
    /** Shows workspace choices. An index outside its range is limited to the range. */
    void setView(WorkspaceView view);
    /** Returns the workspace choices. */
    const WorkspaceView& view() const noexcept { return view_; }

    /** Sets the one callback for all edits. An empty callback drops each edit. */
    void setActionCallback(SynthPageCallback callback);
    /**
     * Sets the callback for the selection actions. An empty callback makes the
     * workspace apply each action to its own state.
     */
    void setPanelCallback(EditorPanelCallback callback);
    /**
     * Sets the one callback for the piano gestures. A gesture is not an edit,
     * so a disabled workspace still sends the End of an active gesture. An
     * empty callback drops each gesture.
     */
    void setPianoCallback(PianoGestureCallback callback);
    /**
     * Sets the one callback for the live macro actions. A live action is
     * performance input, not an edit. A disabled workspace or a model with
     * unavailable live macros sends no action. An empty callback drops each
     * action.
     */
    void setMacroCallback(MacroActionCallback callback);
    /** Shows the feedback notes on the piano. A model update keeps them. */
    void setPianoFeedback(std::vector<PianoNoteFeedback> feedback);
    /**
     * Shows new live macro values on the dials, the faders, and the pad. It
     * does not rebuild the other panels, so the app can call it on each
     * feedback tick. Equal values do nothing. The next setModel replaces the
     * values.
     */
    void setLiveMacros(const LiveMacros& live);
    /**
     * Shows the live marker on each expression curve graph, in the order
     * Strike, Glide, Slide, Press, Lift. A value is the input on the graph
     * from 0 to 1. An empty value hides the marker. It does not rebuild the
     * panels, so the app can call it on each feedback tick.
     */
    void setExpressionMarkers(const std::array<std::optional<double>, 5>& inputs);
    /** Ends each held piano gesture. The piano and the Seaboard Block send End for each one. */
    void releaseNotes();
    /**
     * Shows a piano view and a Seaboard Block range. A change ends the local
     * notes first. A first note outside the range moves to the nearest octave
     * in the range. The curve selection stays while its controls are hidden.
     */
    void setPianoView(PianoViewAction view);
    /** Returns the shown piano view and range. */
    const PianoViewAction& pianoView() const noexcept { return pianoView_; }
    /**
     * Sets the callback for the view selector and the octave buttons. The
     * workspace ends its local notes, then sends the action. The owner sends
     * the new view back with setPianoView. An empty callback makes the
     * workspace apply each action itself.
     */
    void setPianoViewCallback(PianoViewCallback callback);

    /** Returns the voice mode text of the Info panel, for example "Poly". Empty text if the field is absent. */
    juce::String voiceModeText() const;
    /** Returns the slide mode text of the Info panel, for example "Relative". Empty text if the field is absent. */
    juce::String slideModeText() const;

    /** Returns a panel. The workspace owns it. A hidden panel keeps its last bounds. */
    juce::Component& panel(WorkspacePanel panel) noexcept;
    /**
     * Returns the control with a component ID, or nullptr. A schema control
     * has its schema ID. Other controls have a "workspace." ID, for example
     * "workspace.envelope.2". The workspace owns the control.
     */
    juce::Component* findControl(const juce::String& id) const;
    /** Returns the piano. The workspace owns it. */
    PianoKeyboard& piano() noexcept;
    /** Returns the Seaboard Block. The workspace owns it. */
    SeaboardSurface& seaboard() noexcept;
    /** Returns the X/Y pad. The workspace owns it. */
    XyPad& macroPad() noexcept;

    /** Places the panels at their canvas rectangles. JUCE calls it on the message thread. */
    void resized() override;
    /** Ends each piano gesture when the workspace leaves its parent. JUCE calls it on the message thread. */
    void parentHierarchyChanged() override;

private:
    struct Parts;

    void send(const SynthPageAction& action);
    void sendPanel(const EditorPanelAction& action);
    void sendLive(int macro, ControlGesture gesture, double value);
    void endLive(int macro);
    void changeView(WorkspaceView view);
    void changePianoView(PianoViewAction view);
    void update();

    LowerWorkspaceModel model_;
    EditorPanelState state_;
    WorkspaceView view_;
    SynthPageCallback callback_;
    EditorPanelCallback panelCallback_;
    PianoGestureCallback pianoCallback_;
    PianoViewCallback pianoViewCallback_;
    PianoViewAction pianoView_;
    MacroActionCallback macroCallback_;
    std::array<double, liveMacroCount> shownMacros_ {};
    std::array<std::uint64_t, liveMacroCount> macroGestures_ {};
    std::uint64_t nextMacroGesture_ { 1 };
    std::unique_ptr<Parts> parts_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LowerWorkspace)
};
} // namespace solstice::ui
