#pragma once

#include "components/RoutingGraph.h"
#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * View model for a RoutingMatrix. The owner makes a copy for each update.
 * Plain data. Any thread can make or copy it. It cannot fail.
 */
struct RoutingMatrixModel
{
    ControlValues values; // a missing ID shows the fixture value
    bool enabled { true };
};

/**
 * Composite for the "Routing" catalog section. It shows the mixer gains from
 * Input 1, Input 2, Output, and Ring Mod into Filter 1, Filter 2, FX 1, FX 2,
 * and Dry. A RoutingGraph shows the same gains as cells. A tile for each
 * source holds the generated controls of that source.
 *
 * The composite generates one control for each visible spec through
 * ControlFactory. A cell event sends the ControlEvent of the schema ID of the
 * cell. A cell whose gain field is not editable, is missing, or has an
 * inactive dependency is read-only and sends no event. A missing field shows
 * no route. Advanced specs go into the advanced area. Hidden specs never appear.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It does not store the committed values. The owner sends a new
 * model. A disabled model sends no event. Allocation can throw an exception.
 * Other operations cannot fail. It writes no disk state.
 */
class RoutingMatrix final : public juce::Component
{
public:
    /** Makes the controls and the graph at the fixture values. */
    RoutingMatrix();
    /** Destroys the tiles and the controls. */
    ~RoutingMatrix() override;

    /** Shows a model in each control and in the graph. */
    void setModel(RoutingMatrixModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const RoutingMatrixModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SchemaPanelCallback callback);

    /** Returns the visible specs of the section, in catalog order. */
    const std::vector<const ControlSpec*>& specs() const noexcept { return specs_; }
    /** Returns the control for a schema ID, or nullptr if the composite does not have it. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Returns the graph. */
    RoutingGraph& graph() noexcept { return *graph_; }
    /** Returns the schema ID of a cell, or empty text if the cell has no route. */
    juce::String cellSchemaId(RoutingIndex index) const;
    /** Returns the advanced area. */
    AdvancedArea& advanced() noexcept { return *advanced_; }
    /** Opens or closes the advanced area. It sends no action. */
    void setAdvancedOpen(bool open);

    /** Returns the height for a width. */
    int heightForWidth(int width) const;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    void send(const ControlEvent& event) const;
    void sendRoute(const RoutingEvent& event) const;
    const ControlSpec* cellSpec(RoutingIndex index) const;
    RoutingGraphModel graphModel() const;
    std::vector<PanelTile*> tiles() const;

    std::vector<const ControlSpec*> specs_;
    juce::StringArray sources_;
    juce::StringArray destinations_;
    std::vector<const ControlSpec*> cells_; // row-major. nullptr marks a cell without a route.
    RoutingMatrixModel model_;
    SchemaPanelCallback callback_;

    RoutingGraph* graph_ { nullptr };
    std::unique_ptr<PanelTile> graphTile_;
    std::vector<std::unique_ptr<PanelTile>> groupTiles_;
    std::vector<SchemaControlGrid*> grids_;
    std::unique_ptr<AdvancedArea> advanced_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RoutingMatrix)
};
} // namespace solstice::ui
