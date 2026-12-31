#pragma once

#include "components/ControlModel.h"
#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * One point in graph space. X goes from 0 at the left to 1 at the right. Y goes
 * from 0 at the bottom to 1 at the top. It is plain data. Any thread can make
 * or copy it. It cannot fail.
 */
struct GraphPoint
{
    double x { 0.0 };
    double y { 0.0 };
};

/** Returns true if two points are equal. Any thread can call it. It cannot fail. */
bool operator==(const GraphPoint& a, const GraphPoint& b) noexcept;
/** Returns true if two points are not equal. Any thread can call it. It cannot fail. */
bool operator!=(const GraphPoint& a, const GraphPoint& b) noexcept;

/**
 * One node that the user can move. The bounds limit the node in graph space.
 * If an axis does not move, the node keeps its value on that axis. A read-only
 * node shows in the read-only colors, can get the selection, and takes no
 * move. A hidden node keeps its index for NodeEvent, draws nothing, and takes
 * no selection or move. It is plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct CurveNode
{
    juce::String label;      // accessible name of the node, for example "Attack"
    GraphPoint position;
    GraphPoint minimum { 0.0, 0.0 };
    GraphPoint maximum { 1.0, 1.0 };
    bool movesX { true };
    bool movesY { true };
    bool readOnly { false };
    bool hidden { false };
    double bend { 0.0 };     // bend of the segment from this node to the next shown node, from -1 to 1
    bool fixedBend { false }; // true gives the segment from this node no bend handle
};

/**
 * One axis label. The position is in graph space on its axis. It is plain
 * data. Any thread can make or copy it. It cannot fail.
 */
struct AxisLabel
{
    double position { 0.0 };
    juce::String text;
};

/**
 * View model for one curve graph. The owner makes a copy for each update and
 * sends it with setModel. If the trace is empty, the graph draws a line
 * through the nodes. If the trace and the nodes are empty, the graph shows its
 * empty state. It is plain data. Any thread can make or copy it. It cannot fail.
 */
struct CurveModel
{
    juce::String id;                // schema ID or automation ID
    juce::String label;             // accessible name and tooltip
    std::vector<GraphPoint> trace;  // line in graph space, from left to right
    bool fillUnderTrace { false };
    std::vector<CurveNode> nodes;
    std::vector<AxisLabel> xLabels; // labels under the graph
    std::vector<AxisLabel> yLabels; // labels at the left of the graph
    MpeDimension dimension { MpeDimension::None }; // a named dimension draws the trace and nodes of an enabled graph in its hue
    bool enabled { true };
    bool readOnly { false };
    // True lets the user ask for a new node or the removal of a node. The graph sends Add or Remove events. The owner
    // changes the nodes and sends a new model.
    bool editsNodes { false };
    // True makes the node bends part of the line. Without a trace, the graph draws the bent segments. A graph that
    // accepts input shows one bend handle at the middle of each segment with a positive width.
    bool bends { false };
    bool expression { false }; // Expression bends change output height. Route bends change progress.
    bool envelope { false };   // Envelope bends use the envelope stage curve of envelopeSegment and the Equator2 handle rules.
    std::optional<std::uint32_t> traceColour; // Theme token for enabled graphs without a gesture dimension.
};

/**
 * One node action from a graph. The gesture is Preview, Commit, or Cancel. A
 * graph never sends Reset. The position is the new node position in graph
 * space. Cancel gives the start position or bend. The graph sends the event on
 * the JUCE message thread. The event is a copy. The receiver can keep it.
 */
/** The kind of a node action. */
enum class NodeChange
{
    Move,   // the node moves to the position
    Add,    // a new node at the position. The node index is -1.
    Remove, // the node goes. The position is its current position.
    Bend    // the segment that starts at the node gets the bend. The position is the node position.
};

struct NodeEvent
{
    juce::String id;
    int node { -1 };
    ControlGesture gesture { ControlGesture::Commit };
    GraphPoint position;
    NodeChange change { NodeChange::Move };
    double bend { 0.0 };
};

/** Receives each node event from a graph. */
using NodeEventCallback = std::function<void(const NodeEvent&)>;

/**
 * Returns the model that the graph shows while a node moves. The graph gives
 * the node index and the limited position. An empty function moves only that
 * node. The function runs on the message thread and must not throw.
 */
using NodeMover = std::function<CurveModel(int node, GraphPoint position)>;

/**
 * Limits a position to the bounds of a node and to the graph. An axis that
 * does not move keeps the node value. Any thread can call it. It cannot fail.
 */
GraphPoint limitNode(const CurveNode& node, GraphPoint position);

/**
 * Returns the value of one bent segment at a fraction from 0 to 1 of its
 * width. Zero bend gives a straight line. A positive bend delays the change
 * and a negative bend advances it, the same as the sound engine. Any thread
 * can call it. It cannot fail.
 */
double bendSegment(double from, double to, double fraction, double bend) noexcept;

/**
 * Returns the value of one envelope stage at a fraction from 0 to 1 of its
 * width. It uses the stage curve of the sound engine:
 * expm1(10 × bend × fraction) / expm1(10 × bend). Zero bend gives a straight
 * line. A positive bend delays the change and a negative bend advances it.
 * Any thread can call it. It cannot fail.
 */
double envelopeSegment(double from, double to, double fraction, double bend) noexcept;

/**
 * Point curve in a recessed display well with a quarter grid. The user can drag a
 * node, or select a node and move it with the arrow keys.
 *
 * A drag sends Preview events and one Commit on release. Escape during a drag
 * sends Cancel with the start position. Tab selects the next node and Shift+Tab
 * selects the previous node. At the last node, Tab moves the focus to the next
 * control. An arrow key moves the selected node by 1/100 of the graph and sends
 * Commit. Shift gives 1/1000. A disabled or read-only model sends no event. A
 * read-only or hidden node sends no event.
 *
 * If the model sets editsNodes, a double click on an empty point sends one Add
 * Commit at that point. Insert sends one Add Commit on the line halfway across
 * the selected segment. Delete or Backspace sends one Remove Commit for the
 * selected node, if that node accepts input.
 *
 * If the model sets bends, Tab also visits the bend handle after each node
 * that starts a segment with a positive width, unless the node sets
 * fixedBend. A vertical drag of a handle
 * sends Bend Preview events and one Bend Commit on release. Up and Down move
 * the selected handle up or down by a bend step of 0.05, and Shift gives 0.01.
 * Home or a double click on the handle sets the bend to zero. Escape during a
 * drag sends Bend Cancel with the start bend.
 *
 * An envelope model follows Equator2. Its handle is at the middle of the
 * curve length, with the stage time and change both scaled to 1. A press
 * anywhere over a stage with a handle starts a bend drag of that stage. The
 * drag adds 2 to the stage slope for each plot height that the pointer moves
 * up, so up raises the curve of each stage.
 *
 * The graph does not store a committed position. The owner sends a new model.
 * The selected node is view state, the same as focus. Its parent owns it.
 * Construct, update, and use it on the JUCE message thread. The callback can
 * send a new model. The callback must not delete the graph. It cannot fail and
 * writes no disk state.
 */
class CurveGraph final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** Construction cannot fail. */
    CurveGraph();

    /**
     * Shows a model. An active drag continues. If the dragged node no longer
     * exists, the drag ends with no event. A selected node that no longer
     * exists is cleared.
     */
    void setModel(CurveModel model);
    /**
     * Replaces only the trace of the model and repaints. It keeps the nodes,
     * the selection, and an active drag. It sends no accessibility event, so
     * a live trace can call it at the display rate.
     */
    void setTrace(std::vector<GraphPoint> trace);
    /**
     * Shows the live marker at an input from 0 to 1 on the shown curve, or
     * hides it. The marker follows the curve during a drag. Equal values do
     * nothing, so a feedback timer can call it at the display rate. It sends
     * no event. The next setModel keeps the marker.
     */
    void setMarker(std::optional<double> input);
    /**
     * Returns the graph point of the live marker: the input and the output of
     * the shown curve at that input. A point at the input of a vertical step
     * gives the first output. Empty without a marker or with fewer than two
     * shown nodes.
     */
    std::optional<GraphPoint> markerPoint() const;
    /** Returns the last model. The reference is valid until the next setModel. */
    const CurveModel& model() const noexcept { return model_; }
    /** Sets the one callback for all node events. An empty callback drops each event. */
    void setEventCallback(NodeEventCallback callback);
    /** Sets the function that gives the shown model during a move. */
    void setNodeMover(NodeMover mover);
    /** Returns the height for the current model: the well and the label row. */
    int preferredHeight() const;

    /** Returns true if the model is enabled and not read-only. */
    bool acceptsInput() const noexcept;
    /** Returns true if the graph accepts input and the node exists, is not read-only, and is not hidden. */
    bool nodeAcceptsInput(int node) const noexcept;
    /** Returns the selected node index, or -1. If a bend handle is selected, it is the start node of the segment. */
    int selectedNode() const noexcept { return selected_; }
    /** Returns true if the selection is the bend handle of the selected node. */
    bool bendSelected() const noexcept { return selectedBend_; }
    /** Selects a node. An index outside the nodes or of a hidden node clears the selection. */
    void selectNode(int node);
    /** Selects the bend handle of a node. A node without a handle clears the selection. */
    void selectBend(int node);
    /** Returns true if the graph accepts input and the segment that starts at the node has a bend handle. */
    bool hasBendHandle(int node) const noexcept;
    /** Returns the local centre of the bend handle of a node. The node must have a handle. */
    juce::Point<float> bendHandlePosition(int node) const;
    /** Returns the dragged node index, or -1. */
    int draggedNode() const noexcept { return drag_.node; }

    /** Starts a drag of a node and selects it. If the node does not accept input, it does nothing. */
    void beginDrag(int node);
    /** Moves the dragged node to a limited position and sends Preview if the position changes. */
    void dragTo(GraphPoint position);
    /** Ends the drag. If the drag is open and the node moved, it sends one Commit. */
    void endDrag();
    /** Sends Cancel with the start position and closes the drag. Returns false if no drag is open. */
    bool cancelDrag();
    /**
     * Moves the selected node by a delta and sends Commit if the limited
     * position changes. A node that does not accept input does not move.
     * Returns false if no node is selected.
     */
    bool moveSelected(double dx, double dy);

    /** Starts a bend drag on a node with a handle and selects the handle. Otherwise it does nothing. */
    void beginBendDrag(int node);
    /** Sets the bend of the dragged handle, limited to -1 to 1, and sends Bend Preview if it changes. */
    void bendTo(double bend);
    /** Sends one Bend Commit for the selected handle if the limited bend changes. Returns false if no handle is selected. */
    bool setSelectedBend(double bend);

    /** Returns the plot area in local coordinates. Node centres are inside it. */
    juce::Rectangle<float> plotBounds() const;
    /** Converts a graph point to a local pixel position. */
    juce::Point<float> toLocal(GraphPoint point) const;
    /** Converts a local pixel position to a graph point. It does not limit the point. */
    GraphPoint toGraph(juce::Point<float> position) const;
    /**
     * Returns the accessible text of the selection, for example "Attack: 0.25, 1"
     * or "Point 1 bend: 0.5". Empty if nothing is selected.
     */
    juce::String selectedNodeText() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Selects the node under the pointer and starts a drag. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Moves the dragged node. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Ends the drag. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** A double click on an empty point sends Add if the model sets editsNodes. JUCE calls it on the message thread. */
    void mouseDoubleClick(const juce::MouseEvent&) override;
    /** Repaints the hover state. JUCE calls it on the message thread. */
    void mouseEnter(const juce::MouseEvent&) override;
    /** Repaints the hover state. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /** Handles Tab, Shift+Tab, Escape, and the arrow keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Selects the first node if no node is selected. JUCE calls it on the message thread. */
    void focusGained(FocusChangeType) override;
    /** JUCE calls this method on the message thread. The handler announces the selected node. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    struct Drag
    {
        int node { -1 };
        bool closed { false };
        GraphPoint start;
        GraphPoint shown;
        juce::Point<float> grabOffset;
        bool bend { false };
        double startBend { 0.0 };
        double shownBend { 0.0 };
    };

    CurveModel shownModel() const;
    int nodeAt(juce::Point<float> position) const;
    int bendHandleAt(juce::Point<float> position) const;
    void sendBend(int node, ControlGesture gesture, double bend);
    int nextShownNode(int from, int direction) const;
    void send(int node, ControlGesture gesture, GraphPoint position);
    void sync();
    void announce();

    CurveModel model_;
    NodeEventCallback callback_;
    NodeMover mover_;
    Drag drag_;
    std::optional<double> marker_;
    int selected_ { -1 };
    bool selectedBend_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CurveGraph)
};
} // namespace solstice::ui
