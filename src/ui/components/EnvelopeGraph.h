#pragma once

#include "components/CurveGraph.h"

#include <string_view>

namespace solstice::ui
{
/**
 * Edit state of one envelope value in the preset. Any thread can read it. It
 * cannot fail.
 */
enum class EnvelopeAccess
{
    Editable, // the node moves on the axis of this value
    ReadOnly  // the node keeps this value. A node with no editable value is read-only.
};

/**
 * View model for one ADSR envelope. Times and the sustain level go from 0 to
 * 1. A slope goes from -1 to 1. A slope of 0 draws a straight segment. A
 * positive slope makes the change start slowly. A negative slope makes it
 * start fast. Issue #6 adds the real units. If the preset does not have a
 * value of the shape, complete is false: the graph then draws no trace and no
 * node, so it shows no substitute value. It is plain data. Any thread can make
 * or copy it. It cannot fail.
 */
struct EnvelopeModel
{
    juce::String id;    // schema ID or automation ID
    juce::String label; // accessible name and tooltip
    double attack { 0.0 };
    double decay { 0.5 };
    double sustain { 1.0 };
    double release { 0.5 };
    double attackSlope { 0.0 };
    double decaySlope { 0.0 };
    double releaseSlope { 0.0 };
    EnvelopeAccess attackAccess { EnvelopeAccess::Editable };
    EnvelopeAccess decayAccess { EnvelopeAccess::Editable };
    EnvelopeAccess sustainAccess { EnvelopeAccess::Editable };
    EnvelopeAccess releaseAccess { EnvelopeAccess::Editable };
    EnvelopeAccess attackSlopeAccess { EnvelopeAccess::Editable };
    EnvelopeAccess decaySlopeAccess { EnvelopeAccess::Editable };
    EnvelopeAccess releaseSlopeAccess { EnvelopeAccess::Editable };
    bool complete { true };
    bool enabled { true };
    bool readOnly { false };
};

/** Node index of each envelope node in a NodeEvent. Any thread can read the values. Conversion cannot fail. */
enum class EnvelopeNode
{
    Start,   // the note start at zero level. It does not move. Its segment bend is the attack slope.
    Attack,  // the peak. It moves on X and sets the attack time. Its segment bend is the decay slope.
    Decay,   // the decay end. It moves on X and Y and sets the decay time and the sustain level.
    Sustain, // the sustain end. It moves on Y and sets the sustain level. Its segment bend is the release slope.
    Release  // the release end. It moves on X and sets the release time.
};

/**
 * Makes the curve model of an envelope: the five nodes with the stage slopes
 * as segment bends, and the A, D, S, and R labels. The graph draws the line
 * from the nodes. A node moves only on the axis of an editable value. The
 * Decay node moves on X for decay and on Y for sustain. A node with no
 * editable value is read-only. The Attack, Decay, and Release segments have a
 * bend handle when their slope is editable and their time is not zero. The
 * attack bend is the negative attack slope. Thus on each stage a positive
 * slope puts the curve and its handle above the straight line, the same as
 * the sound engine. An incomplete envelope hides each node, so it
 * draws no line. Any thread can call it. It cannot fail.
 */
CurveModel envelopeCurve(const EnvelopeModel& model);

/**
 * Returns the envelope after one node moves to a position in graph space. The
 * owner calls it for a NodeEvent. An unknown node index returns the model
 * unchanged. Values are limited to their ranges. Any thread can call it. It
 * cannot fail.
 */
EnvelopeModel envelopeWithNode(EnvelopeModel model, int node, GraphPoint position);

/**
 * Returns the slope field that a bend of the segment from a node changes:
 * "Attack Slope", "Decay Slope", or "Release Slope". Another node gives an
 * empty view. Any thread can call it. It cannot fail.
 */
std::string_view envelopeSlopeField(int node) noexcept;

/**
 * Returns the envelope after the segment from a node gets a bend. Only the
 * slope of that segment changes. The bend is limited to -1 through 1. An
 * unknown node returns the model unchanged. Any thread can call it. It cannot
 * fail.
 */
EnvelopeModel envelopeWithBend(EnvelopeModel model, int node, double bend);

/**
 * ADSR envelope graph. It shows the envelope shape in a curve graph. The user
 * can drag the four moving nodes or move them with the keyboard. The user can
 * also drag the bend handle of the Attack, Decay, or Release segment, or move
 * it with Up and Down, to change the slope of that stage. The node index in a
 * NodeEvent is an EnvelopeNode value. The other nodes follow a moved node.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The inner graph sends the events and follows the CurveGraph rules.
 * It does not store the committed values. The owner sends a new model. It
 * cannot fail and writes no disk state.
 */
class EnvelopeGraph final : public juce::Component
{
public:
    /** Construction cannot fail. */
    EnvelopeGraph();

    /** Shows a model. The model ID is the component ID of the inner graph. */
    void setModel(EnvelopeModel model);
    /** Returns the last model. */
    const EnvelopeModel& model() const noexcept { return model_; }
    /** Sets the one callback for all node events. */
    void setEventCallback(NodeEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Returns the inner graph. It takes the keyboard focus. The envelope graph owns it. */
    CurveGraph& graph() noexcept { return graph_; }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. The inner graph holds the accessible state. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    EnvelopeModel model_;
    CurveGraph graph_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EnvelopeGraph)
};
} // namespace solstice::ui
