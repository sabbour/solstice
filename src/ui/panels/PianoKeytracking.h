#pragma once

#include "components/CurveGraph.h"
#include "components/PianoKeyboard.h"
#include "components/SectionTile.h"
#include "panels/SourceParts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace solstice::ui
{
/**
 * How a keytracking curve combines with the other routes to a destination.
 * Equator2 stores Add, Scale, Limit MAX, and Limit MIN as the mode tokens 0
 * to 3. Unknown is a stored token with no known meaning.
 */
enum class KeytrackingMode
{
    Add,
    Scale,
    LimitMax,
    LimitMin,
    Unknown
};

/**
 * One keytracking curve. X goes from note 0 (C-2) to note 120 (C8). Y is the
 * curve output from 0 to 1. The ID is the ID of the graph and of its node
 * events. instance is the zero-based stored curve instance, 0 to 3. The
 * lower workspace shows it on square instance + 1, and its source dot selects
 * Keytracking instance + 1. modeToken is the stored mode text. The view shows
 * it when mode is Unknown. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct KeytrackingCurve
{
    juce::String id;
    juce::String name;
    std::vector<GraphPoint> points;
    int instance { 0 }; // zero-based stored curve instance
    KeytrackingMode mode { KeytrackingMode::Add };
    juce::String modeToken { "0" };
};

/**
 * View model for PianoKeytracking. The curves are fixture data. The preset
 * format keeps them in a structural block that issue #6 reads. The owner
 * makes a copy for each update and sends it with setModel. Plain data. Any
 * thread can make or copy it. It cannot fail.
 */
struct PianoKeytrackingModel
{
    std::vector<KeytrackingCurve> curves;
    PianoKeyboardModel keyboard;
    bool selected { false };
    bool enabled { true };   // false disables the curves and the piano
    bool readOnly { false }; // true blocks curve edits. The piano still plays.
    bool modified { false };
    bool pianoEnabled { true }; // false disables only the piano, e.g. while the VST3 host loads
    juce::String pianoStatus;
};

/** One user action from PianoKeytracking. */
using PianoKeytrackingAction = std::variant<NodeEvent, PianoGestureAction, SelectEvent>;
/** Receives each action from PianoKeytracking. */
using PianoKeytrackingCallback = std::function<void(const PianoKeytrackingAction&)>;

/**
 * Returns the graph model of a keytracking curve. Each point becomes a node
 * that can move only between its neighbours, so the curve keeps its note
 * order. The X labels name C-2, C3, and C8. Any thread can call it.
 * Allocation can throw an exception.
 */
CurveModel keytrackingCurveModel(const KeytrackingCurve& curve);

/**
 * Tile with the keytracking curves and the C-2 to C8 piano. The curves sit in
 * a grid above the piano. Four curves use one row in a wide tile and two rows
 * in a narrow tile. The piano fills the tile width.
 *
 * Each graph sends a NodeEvent with its curve ID. The piano sends a
 * PianoGestureAction with its keyboard ID. A click on the tile background
 * sends a SelectEvent with the ID "Keytracking". A disabled model disables
 * input on each graph and the piano. It sends no event except the End of a
 * gesture that was active. A read-only model disables curve input only, so
 * the piano can play a read-only preset. The tile does not store a committed
 * point. The owner sends a new model.
 *
 * The piano shows the feedback notes from setFeedback. A model update keeps
 * them.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The callback can send a new model. The callback must not delete the
 * tile. A new count of curves makes new graphs and drops the node selection.
 * Thus a NodeEvent callback must not change the count of curves. It cannot
 * fail and writes no disk state.
 */
class PianoKeytracking final : public SectionTile
{
public:
    /** Construction cannot fail. */
    PianoKeytracking();

    /** Shows a model. */
    void setModel(PianoKeytrackingModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PianoKeytrackingModel& model() const noexcept { return model_; }
    /** Shows the feedback notes on the piano. The list replaces the last list. */
    void setFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(PianoKeytrackingCallback callback);
    /** Returns the graph of a curve, or nullptr for an index outside the curves. */
    CurveGraph* graph(int curve) const;
    /** Returns the piano. */
    PianoKeyboard& keyboard() noexcept { return keyboard_; }
    /** Returns the tile height for a width and the current model. */
    int heightForWidth(int width);

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Sends a SelectEvent for a click on the background. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;

private:
    int layout(juce::Rectangle<int> content, bool apply);
    void send(PianoKeytrackingAction action);

    PianoKeytrackingModel model_;
    PianoKeytrackingCallback callback_;
    std::vector<std::unique_ptr<CurveGraph>> graphs_;
    std::vector<juce::Rectangle<int>> names_;
    PianoKeyboard keyboard_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoKeytracking)
};
} // namespace solstice::ui
