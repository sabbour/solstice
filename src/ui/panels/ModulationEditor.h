#pragma once

#include "components/CurveGraph.h"
#include "components/SectionTile.h"
#include "panels/EditorModel.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace solstice::ui
{
/** Returns the visible name of a dimension, for example "Strike". Any thread can call it. It cannot fail. */
juce::String dimensionName(MpeDimension dimension);

/**
 * One 5D curve. X is the dimension input and Y is the output, both from 0 to
 * 1. The first and last points stay at X 0 and X 1. The preset stores four
 * curves for each dimension. The instance gives the stored curve, 0 to 3, and
 * curve square instance + 1 shows it. It is plain data. Any thread can make
 * or copy it. Allocation can throw an exception.
 */
struct DimensionCurveModel
{
    juce::String id; // automation ID of the curve graph
    MpeDimension dimension { MpeDimension::Strike };
    std::vector<GraphPoint> points;
    int instance { 0 };
    std::vector<double> bends;      // the bend of the segment after each point, -1 to 1, or empty for none
    std::vector<GraphPoint> trace;  // the line that the engine plays, or empty for straight segments
    std::uint64_t revision { 0 };
    std::uint64_t generation { 0 };
    bool fileSave { false }; // the stored document supports standalone Expression export
};

/**
 * One modulation connection. The source and destination are indexes into the
 * option lists of the ModulationModel. The weight goes from -1 to 1. The
 * curve uses graph space. Bends has one value for each outgoing curve
 * segment, or it stays empty. It is plain data. Any thread can make or copy
 * it. Allocation can throw an exception.
 */
struct ModulationConnectionModel
{
    juce::String id; // automation ID prefix of the row controls
    int source { 0 };
    int destination { 0 };
    double weight { 0.0 };
    std::vector<GraphPoint> curve;
    std::vector<double> bends; // outgoing segment bends, -1 to 1
    std::uint64_t revision { 0 };
    std::uint64_t generation { 0 };
    std::string storedSource;
    std::string storedDestination;
    juce::String curveLocked;
};

/**
 * Structural modulation view model. Phase 2 uses the typed fixture from
 * modulationFixture. Issue #6 reads the real curves and connections from the
 * preset. It is plain data. Any thread can make or copy it. Allocation can
 * throw an exception.
 */
struct ModulationModel
{
    std::vector<DimensionCurveModel> curves; // the 5D curves in MpeDimension order, then in instance order
    juce::StringArray sources;
    juce::StringArray destinations;
    std::vector<ModulationConnectionModel> connections;
    bool enabled { true };
    bool readOnly { false };
    bool modified { false }; // the owner sets it if the model differs from the loaded preset
};

/**
 * Returns the Phase 2 fixture: the five 5D curves and four connections. Any
 * thread can call it. Allocation can throw an exception.
 */
ModulationModel modulationFixture();

/**
 * Structural modulation editor. The top tile shows the five 5D curves. Each
 * curve has its dimension name above it and draws its trace in the dimension
 * hue. The name is also the accessible name of the curve graph, so the
 * dimension does not depend on color. The bottom tile lists the modulation
 * connections. Each row has a source, a destination, a weight, and a curve
 * preview.
 *
 * A curve node move goes to the action callback as a NodeEvent with the curve
 * ID. A row control sends a ControlEvent. Its ID is the connection ID with
 * ".source", ".destination", or ".weight". The value of a source or
 * destination is the option index.
 *
 * The parent owns the editor. The editor owns its tiles, graphs, and rows.
 * Construct, update, and use it on the JUCE message thread. It does not store
 * committed values. The owner sends a new model. It writes no disk state.
 * setModel can throw an exception on allocation. No other function fails.
 */
class ModulationEditor final : public juce::Component
{
public:
    /** Construction cannot fail. Allocation can throw an exception. */
    ModulationEditor();
    /** Destruction cannot fail. */
    ~ModulationEditor() override;

    /**
     * Shows a model. A change in the count of curves or connections makes new
     * child components. Do not change a count inside an action callback,
     * because that deletes the component that sends the action.
     */
    void setModel(ModulationModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const ModulationModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(EditorActionCallback callback);

    /** Returns the graph of a dimension, or nullptr if the model has no curve for it. The editor owns it. */
    CurveGraph* curveGraph(MpeDimension dimension) const;
    /** Returns the height for a width. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Draws the empty state of the connection list. JUCE calls it on the message thread. */
    void paintOverChildren(juce::Graphics&) override;

private:
    class CurvePanel;
    class ConnectionRow;

    int curvesHeight() const;
    int connectionsHeight() const;
    void send(const EditorAction& action);

    ModulationModel model_;
    EditorActionCallback callback_;
    SectionTile curvesTile_ { "5D modulation" };
    SectionTile connectionsTile_ { "Modulation connections" };
    std::vector<std::unique_ptr<CurvePanel>> curves_;
    std::vector<std::unique_ptr<ConnectionRow>> rows_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulationEditor)
};
} // namespace solstice::ui
