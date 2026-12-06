#pragma once

#include "components/CurveGraph.h"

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
    bool complete { true };
    bool enabled { true };
    bool readOnly { false };
};

/** Node index of each envelope node in a NodeEvent. Any thread can read the values. Conversion cannot fail. */
enum class EnvelopeNode
{
    Attack,  // the peak. It moves on X and sets the attack time.
    Decay,   // the decay end. It moves on X and Y and sets the decay time and the sustain level.
    Sustain, // the sustain end. It moves on Y and sets the sustain level.
    Release  // the release end. It moves on X and sets the release time.
};

/**
 * Makes the curve model of an envelope: the trace, the four nodes, and the
 * A, D, S, and R labels. A node moves only on the axis of an editable value.
 * The Decay node moves on X for decay and on Y for sustain. A node with no
 * editable value is read-only. An incomplete envelope has no trace and hides
 * each node. Any thread can call it. It cannot fail.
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
 * ADSR envelope graph. It shows the envelope shape in a curve graph. The user
 * can drag the four nodes or move them with the keyboard. The node index in a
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
