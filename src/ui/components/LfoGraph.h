#pragma once

#include "components/CurveGraph.h"

namespace solstice::ui
{
/**
 * Base shape of an LFO cycle. None shows the empty state. The primitive knows
 * only these typed shapes. The LFO composite maps schema values to them. Any
 * thread can read the values. Conversion cannot fail.
 */
enum class LfoShape
{
    Sine,
    Triangle,
    RampUp,
    RampDown,
    Square,
    None
};

/**
 * View model for one LFO cycle. The phase goes from 0 to 1 and delays the base
 * shape. If the points are not empty, the graph shows them
 * as a custom cycle and ignores the shape and the phase. Points use graph
 * space, where Y 0 is -1 and Y 1 is +1. It is plain data. Any thread can make
 * or copy it. It cannot fail.
 */
struct LfoModel
{
    juce::String id;    // schema ID or automation ID
    juce::String label; // accessible name and tooltip
    LfoShape shape { LfoShape::Sine };
    double phase { 0.0 };
    std::vector<GraphPoint> points;
    bool enabled { true };
    bool readOnly { false };
};

/**
 * Returns the output of a base shape at a cycle position from 0 to 1. The
 * output goes from -1 to 1. None gives 0. Any thread can call it.
 * It cannot fail.
 */
double lfoShapeValue(LfoShape shape, double position);

/**
 * Makes the curve model of an LFO preview. A base shape shows two cycles, as in
 * Equator2, and gets one Phase node that moves on X in the first cycle. A custom cycle gets one node for each point. Any thread can call
 * it. It cannot fail.
 */
CurveModel lfoCurve(const LfoModel& model);

/**
 * Returns the LFO after one node moves to a position in graph space. For a
 * base shape, node 0 sets the phase from its X in the first cycle. For a custom cycle, the node sets its
 * point. An unknown node index returns the model unchanged. Any thread can
 * call it. It cannot fail.
 */
LfoModel lfoWithNode(LfoModel model, int node, GraphPoint position);

/**
 * LFO graph. It shows two cycles of a base shape, or one custom cycle, in a
 * curve graph with -1 to 1 and 0 to 2 cycle axis labels. The user can drag the nodes or move them with the keyboard.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. The inner graph sends the events and follows the CurveGraph rules.
 * It does not store the committed values. The owner sends a new model. It
 * cannot fail and writes no disk state.
 */
class LfoGraph final : public juce::Component
{
public:
    /** Construction cannot fail. */
    LfoGraph();

    /** Shows a model. The model ID is the component ID of the inner graph. */
    void setModel(LfoModel model);
    /** Returns the last model. */
    const LfoModel& model() const noexcept { return model_; }
    /** Sets the one callback for all node events. */
    void setEventCallback(NodeEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Returns the inner graph. It takes the keyboard focus. The LFO graph owns it. */
    CurveGraph& graph() noexcept { return graph_; }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. The inner graph holds the accessible state. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    LfoModel model_;
    CurveGraph graph_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfoGraph)
};
} // namespace solstice::ui
