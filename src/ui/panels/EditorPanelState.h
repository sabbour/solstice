#pragma once

#include "panels/SynthStructure.h"
#include "shell/AppShell.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace solstice::ui
{
/** Number of source rows on SYNTH and ROUTING. */
inline constexpr int editorSourceCount { 6 };
/** Number of envelope tabs: AMP ENV and ENV 2 to ENV 5. */
inline constexpr int editorEnvelopeCount { 5 };
/** Number of LFO group tabs: LFO 1 to LFO 5, then MULTI-MOD 1 and MULTI-MOD 2. */
inline constexpr int editorLfoTabCount { 7 };
/** Number of expression curves in the expression bank. */
inline constexpr int editorCurveCount { 5 };
/** Number of effect slots in the two lanes. */
inline constexpr int editorEffectSlotCount { 12 };

/** The kind of a modulation source. Envelope and Lfo tabs can be the active source. */
enum class ModulatorKind
{
    Envelope,
    Lfo, // index 0 to 4 is LFO 1 to LFO 5. Index 5 and 6 are MULTI-MOD 1 and MULTI-MOD 2.
    Macro,
    Expression, // index 0 to 4 is Strike, Glide, Slide, Press, and Lift
    Math,       // index 0 to 3 is Math 1 to Math 4
    Random,     // index 0 to 3 is Random 1 to Random 4
    FlipFlop,
    Keytracking // index 0 to 3 is Keytracking 1 to Keytracking 4
};

/**
 * One modulation source. A value type. Any thread can make and copy it.
 *
 * lane is set only for a gesture of the Expression panel. It is the Expression
 * curve 0 to 3, and the source is the numbered gesture, for example "Press 2".
 * Without a lane, an Expression source is the catalog source: Strike 1,
 * Glidetracking, Slide 1, Press 1, or Lift 1.
 */
struct ModulationSourceId
{
    ModulatorKind kind { ModulatorKind::Envelope };
    int index { 0 };
    std::optional<int> lane;
};

/**
 * One modulation connection in the shared projection. The matrix, the source
 * dots, the destination rings, and the modulation pop-up read the same list.
 * The destination is the schema ID of the target control, for example
 * "Source 1 Level". The amount is in percent, -100 to 100. Plain data. Any
 * thread can make and copy it. Copy can throw an allocation exception.
 */
struct ModulationLink
{
    ModulationSourceId source;
    juce::String destination;
    double amount { 0.0 };
};

/** The structural change of one connection edit. */
enum class ConnectionChange
{
    Set,   // add the connection, or change the amount of the existing connection
    Delete // remove the connection
};

/** One request to change a modulation connection. The app owns the write. Plain data. */
struct ConnectionEdit
{
    ConnectionChange change { ConnectionChange::Set };
    ModulationLink link;
};

/** The panel that a lower workspace expansion fills. */
enum class WorkspaceExpansion
{
    None,
    Expression, // five curve panels replace both lower rows
    Envelopes,  // five envelope panels replace the second lower row
    Lfos        // the LFO and Multi-mod panels replace the second lower row
};

/** The tab of the Math and Random panel. */
enum class MathTab
{
    Math,
    Random
};

/** The overlay above the editor canvas. */
enum class EditorOverlay
{
    None,
    Global,
    Modulation
};

/** The canvas part of a focused control. */
enum class FocusArea
{
    TopBar,
    Page,
    Workspace,
    Overlay
};

/**
 * One focused control. The ID is the component ID of the control, for example
 * the schema ID of a value control, "tab.synth", or "GLOBAL". A value type.
 * Copy can throw an allocation exception.
 */
struct FocusTarget
{
    FocusArea area { FocusArea::Page };
    juce::String id;
};

/** Field-by-field equality of the value types above. Any thread can call them. They cannot fail. */
bool operator==(const ModulationSourceId& left, const ModulationSourceId& right) noexcept;
bool operator==(const ModulationLink& left, const ModulationLink& right) noexcept;
bool operator==(const ConnectionEdit& left, const ConnectionEdit& right) noexcept;
bool operator==(const FocusTarget& left, const FocusTarget& right) noexcept;

/**
 * The shared selection of the editor pages. SYNTH, ROUTING, and EFFECTS read
 * it, and the lower workspace follows all three pages. No field is a preset
 * field. A change to this state writes no preset byte and reloads no host.
 *
 * Plain data. The app owns one copy. The gallery fixtures own their own copy.
 * The owner changes it only through applyPanelAction on the JUCE message
 * thread. Copy can throw an allocation exception.
 */
struct EditorPanelState
{
    EditorTab page { EditorTab::Synth };
    std::optional<int> source { 0 }; // no value shows the analyzer in the SYNTH center
    int lastSource { 0 };             // source to restore when the analyzer closes
    int envelope { 0 };
    int lfo { 0 };
    int curve { 0 };
    MathTab math { MathTab::Math };
    std::optional<ModulationSourceId> activeSource;
    WorkspaceExpansion expansion { WorkspaceExpansion::None };
    int effectSlot { 0 };
    EditorOverlay overlay { EditorOverlay::None };
    juce::String modulationTarget; // the destination of the open modulation pop-up
    std::optional<ModulationSourceId> modulationSource; // the source of a pop-up that a source tab opens
    std::optional<FocusTarget> focus;
    std::optional<FocusTarget> opener; // the control that gets the focus when the overlay closes
    juce::String pointed;              // the control under the pointer, or empty
};

/** Field-by-field equality of two states. Any thread can call it. It cannot fail. */
bool operator==(const EditorPanelState& left, const EditorPanelState& right) noexcept;

/** The part of a source row that the user clicks. */
enum class SourceClick
{
    Badge,
    Row
};

/** A click on a source row. poweredOff is the power state that the row shows. */
struct SelectSource
{
    int source { 0 };
    SourceClick click { SourceClick::Row };
    bool poweredOff { false };
};

/** A click on the analyzer toggle. */
struct ShowAnalyzer
{
};

/** A click on an envelope tab, an LFO or Multi-mod tab, a macro dot, or an expression source. */
struct SelectModulator
{
    ModulationSourceId modulator;
};

/** A shown Keytracking curve. The index is the stored one-based instance minus one. */
struct SelectKeytrackingCurve
{
    int curve { 0 };
};

/** A click on an expression curve tab. */
struct SelectCurve
{
    int curve { 0 };
};

/** A click on the Math or the Random tab. */
struct SelectMathTab
{
    MathTab tab { MathTab::Math };
};

/** A click on the expand button of a lower workspace group. */
struct ToggleExpansion
{
    WorkspaceExpansion panel { WorkspaceExpansion::None };
};

/** A click on an effect slot card. */
struct SelectEffectSlot
{
    int slot { 0 };
};

/** A page tab selection. */
struct SelectPage
{
    EditorTab page { EditorTab::Synth };
};

/** A click on the GLOBAL button. */
struct ToggleGlobal
{
};

/**
 * A context request on a destination control or a source tab. The target is the control that opens the pop-up. A
 * source tab also sets the source, and the pop-up then shows the connections from that source.
 */
struct OpenModulation
{
    FocusTarget target;
    std::optional<ModulationSourceId> source;
};

/** Escape, the close button, or a click outside the overlay. */
struct CloseOverlay
{
};

/** The pointer enters (inside true) or leaves a control. */
struct PointControl
{
    juce::String id;
    bool inside { true };
};

/** A control gets the keyboard focus. No value means that the focus left the editor controls. */
struct FocusControl
{
    std::optional<FocusTarget> target;
};

/** A drag on the outer ring of a destination knob. The amount is in percent. */
struct RingDrag
{
    juce::String destination;
    double amount { 0.0 };
    ControlGesture gesture { ControlGesture::Commit };
};

/** A preset edit from a source, filter, content, or curve control. */
struct EditPreset
{
    SynthPageAction edit;
};

/** An add, amount, or delete request from the modulation pop-up. */
struct EditConnection
{
    ConnectionEdit edit;
};

/** The file operation of a selected stored route. Any thread can copy it. It cannot fail. */
enum class RouteCurveFileOperation { Import, Export };

/**
 * One route selected at a document revision. The action owns its endpoint text.
 * The editor rechecks both stored endpoints before file work. Any thread can copy it. Allocation can throw.
 */
struct RouteCurveFileAction
{
    RouteCurveFileOperation operation { RouteCurveFileOperation::Import };
    std::size_t index { 0 };
    std::uint64_t revision { 0 };
    std::uint64_t generation { 0 };
    std::string source;
    std::string destination;
};

/** The file operation of a selected MPE Expression curve. */
enum class ExpressionCurveFileOperation { Load, Save };

/** Captures one stored Expression slot and document revision. Any thread can copy it. Allocation can throw. */
struct ExpressionCurveFileAction
{
    ExpressionCurveFileOperation operation { ExpressionCurveFileOperation::Load };
    std::string curve;
    std::uint64_t revision { 0 };
    std::uint64_t generation { 0 };
};

/** A file request for a zero-based Multi-mod lane. Any thread can copy it without failure. */
struct MultiModFileAction
{
    enum class Operation { Load, Save };
    Operation operation;
    int lane;
};

/** A live macro move from a fader, a dial, or the X/Y pad. */
struct MoveMacro
{
    MacroAction macro;
};

/** A note gesture from the editor piano. */
struct PlayNote
{
    PianoGestureAction note;
};

/**
 * One typed action from an editor view to the shared state. A view sends it
 * on the JUCE message thread. The action is a copy. The receiver can keep it.
 */
using EditorPanelAction = std::variant<SelectSource, ShowAnalyzer, SelectModulator, SelectKeytrackingCurve, SelectCurve,
                                       SelectMathTab, ToggleExpansion, SelectEffectSlot, SelectPage, ToggleGlobal,
                                       OpenModulation, CloseOverlay, PointControl, FocusControl, RingDrag, EditPreset,
                                       EditConnection, RouteCurveFileAction, ExpressionCurveFileAction, MultiModFileAction,
                                       MoveMacro, PlayNote>;
/** Receives each typed action of an editor view. The callback must not delete the view. */
using EditorPanelCallback = std::function<void(const EditorPanelAction&)>;

/**
 * The work that the app must do after an action. The shared state does not
 * write the preset and does not call the host. An edit goes to the preset
 * session. A macro move and a note go to the host. A connection edit needs a
 * structural plan.
 */
using EditorRequest = std::variant<std::monostate, SynthPageAction, ConnectionEdit, RouteCurveFileAction,
                                   ExpressionCurveFileAction, MultiModFileAction, MacroAction, PianoGestureAction>;

/** Result of one action. */
struct EditorPanelResult
{
    bool stateChanged { false }; // the views must read the new state
    EditorRequest request;       // std::monostate when the app has no work
};

/**
 * Applies one action to the state and returns the work for the app.
 *
 * A source click selects the source and closes the analyzer. A badge click on
 * the selected source clears the selection and shows the analyzer. A click
 * anywhere in a powered-off row selects that source and requests
 * "Source N Enabled" on, also if the source is selected already. The
 * analyzer button toggles between the analyzer and the last selected source.
 * It restores Source 1 if no source was selected. An envelope or LFO tab
 * click selects the tab and makes it the active source. A second click on
 * the active tab clears the active source and keeps the tab. A Random,
 * Flip Flop, or Keytracking dot uses the same select and clear action. A
 * curve change follows an active Keytracking source. A macro dot or an
 * expression source keeps the active source as it is. A committed ring
 * drag with an active source requests a connection. Without an active source,
 * the knob handles the drag as a value change, so the state ignores it.
 *
 * A page change keeps every selection. If the focus is in the page, it goes
 * to the tab of the new page. An overlay keeps its opener and gives it the
 * focus again when it closes. GLOBAL toggles its overlay.
 *
 * An index outside its range, a repeated selection, and an action that the
 * rules reject give stateChanged false and no request. Call it on the JUCE
 * message thread. Copy can throw an allocation exception.
 */
EditorPanelResult applyPanelAction(EditorPanelState& state, const EditorPanelAction& action);

/**
 * Returns the destinations of the active source in the connection list, in
 * list order. Without an active source it returns an empty list. Any thread
 * can call it. Allocation can throw an exception.
 */
std::vector<juce::String> activeDestinations(const EditorPanelState& state,
                                             const std::vector<ModulationLink>& connections);

/**
 * Returns the ID of the control that the footer help shows: the control under
 * the pointer, else the focused control outside an overlay. An empty ID means
 * that the footer shows the voice and slide readout. Any thread can call it.
 * Copy can throw an allocation exception.
 */
juce::String helpControl(const EditorPanelState& state);

/**
 * Applies a connection edit to a connection list. Set adds the link, or
 * changes the amount of the link with the same source and destination. Delete
 * removes that link. Returns true if the list changed. The fixtures use it for
 * the connection state until the app has a structural plan. Any thread can
 * call it. Allocation can throw an exception.
 */
bool applyConnectionEdit(std::vector<ModulationLink>& connections, const ConnectionEdit& edit);

/**
 * Returns the focus target of a focused component in the shell. A component in
 * the modal is in the Overlay area, a component in the page is in the Page
 * area, and a component in the workspace is in the Workspace area. Each other
 * shell component is in the TopBar area. The ID is the component ID, else the
 * title. A component outside the shell, or nullptr, gives no value. Call it on
 * the JUCE message thread. Copy can throw an allocation exception.
 */
std::optional<FocusTarget> focusTargetOf(const AppShell& shell, const juce::Component* focused);
} // namespace solstice::ui
