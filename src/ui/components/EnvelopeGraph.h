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
 * The envelope mode, in the order of the "Repeat Type" choices. Any thread can
 * read the values. Conversion cannot fail.
 */
enum class EnvelopeMode
{
    AdsR,  // ADS-R: Attack, Decay, a held Sustain, and Release
    Adr,   // ADR: Release follows Decay. There is no held Sustain stage.
    AdAdr, // ADADR: Attack and Decay repeat while the note is on. The graph shows one cycle and Release.
    AdsPr  // ADS-PR: a Pluck stage between Sustain and Release
};

/**
 * Returns the mode of a raw "Repeat Type" value. A value that is not 1, 2, or
 * 3 gives ADS-R. Any thread can call it. It cannot fail.
 */
EnvelopeMode envelopeMode(double raw) noexcept;

/**
 * View model for one envelope. Times, the sustain level, and the pluck level
 * and width go from 0 to 1. A slope goes from -1 to 1. A slope of 0 draws a
 * straight segment. A positive slope makes the change start slowly. A negative
 * slope makes it start fast. The mode sets the stages that the graph shows.
 * If the preset does not have a value of the shape, complete is false: the
 * graph then draws no trace and no node, so it shows no substitute value. It
 * is plain data. Any thread can make or copy it. It cannot fail.
 */
struct EnvelopeModel
{
    juce::String id;    // schema ID or automation ID
    juce::String label; // accessible name and tooltip
    EnvelopeMode mode { EnvelopeMode::AdsR };
    double attack { 0.0 };
    double decay { 0.5 };
    double sustain { 1.0 };
    double release { 0.5 };
    double pluckLevel { 1.0 }; // "Pluck Off Level": the pluck peak goes from the sustain level toward 1 by this part
    double pluckWidth { 0.1 }; // "Pluck Off Width": the time of the pluck rise and fall together
    double attackSlope { 0.0 };
    double decaySlope { 0.0 };
    double releaseSlope { 0.0 };
    EnvelopeAccess attackAccess { EnvelopeAccess::Editable };
    EnvelopeAccess decayAccess { EnvelopeAccess::Editable };
    EnvelopeAccess sustainAccess { EnvelopeAccess::Editable };
    EnvelopeAccess releaseAccess { EnvelopeAccess::Editable };
    EnvelopeAccess pluckLevelAccess { EnvelopeAccess::Editable };
    EnvelopeAccess pluckWidthAccess { EnvelopeAccess::Editable };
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
    Start,    // the note start at zero level. It does not move. Its segment bend is the attack slope.
    Attack,   // the peak. It moves on X and sets the attack time. Its segment bend is the decay slope.
    Decay,    // the decay end. It moves on X and Y and sets the decay time and the sustain level. In ADR and ADADR its
              // segment bend is the release slope.
    Sustain,  // the sustain end. It moves on Y and sets the sustain level. Its segment bend is the release slope.
    Pluck,    // the pluck peak in ADS-PR. It moves on X for the pluck width and on Y for the pluck level.
    PluckEnd, // the pluck end in ADS-PR. It does not move. Its segment bend is the release slope.
    Release   // the release end. It moves on X and sets the release time.
};

/**
 * Makes the curve model of an envelope: the nodes with the stage slopes as
 * segment bends, and the stage labels. The graph draws the line from the
 * shown nodes. ADS-R shows Start, Attack, Decay, Sustain, and Release with
 * the A, D, S, and R labels. ADR and ADADR hide the Sustain node, so Release
 * starts at the Decay node and the labels are A, D, and R. ADS-PR also shows
 * the Pluck and PluckEnd nodes between Sustain and Release. The other modes
 * hide them. A node moves only on the axis of an editable value. The Decay
 * node moves on X for decay and on Y for sustain. A node with no editable
 * value is read-only. The Attack, Decay, and Release segments have a bend
 * handle when their slope is editable and their time is not zero. The attack
 * bend is the negative attack slope. Thus on each stage a positive slope puts
 * the curve and its handle above the straight line, the same as the sound
 * engine. An incomplete envelope hides each node, so it draws no line. Any
 * thread can call it. It cannot fail.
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
 * Returns the slope field that a bend of the segment from a node changes in a
 * mode: "Attack Slope", "Decay Slope", or "Release Slope". The Release
 * segment starts at the Decay node in ADR and ADADR, and at the PluckEnd node
 * in ADS-PR. A node with no bend gives an empty view. Any thread can call it.
 * It cannot fail.
 */
std::string_view envelopeSlopeField(int node, EnvelopeMode mode = EnvelopeMode::AdsR) noexcept;

/**
 * Returns the envelope after the segment from a node gets a bend. Only the
 * slope of that segment changes, as envelopeSlopeField gives for the model
 * mode. The bend is limited to -1 through 1. A node with no bend returns the
 * model unchanged. Any thread can call it. It cannot
 * fail.
 */
EnvelopeModel envelopeWithBend(EnvelopeModel model, int node, double bend);

/**
 * Envelope graph. It shows the envelope shape of the model mode in a curve
 * graph. The user can drag the moving nodes or move them with the keyboard. The user can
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
