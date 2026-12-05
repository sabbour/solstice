#pragma once

#include "components/LfoGraph.h"
#include "panels/EditorModel.h"
#include "panels/InstanceEditor.h"

namespace solstice::ui
{
/**
 * Maps a "Wave Shape" fixture index to a typed LFO shape. This is a
 * placeholder: 0 is Sine, 1 is Triangle, 2 is RampUp, 3 is RampDown, and 4
 * is Square. Other indexes give None. Issue #6 adds the real index mapping
 * from evidence. Any thread can call it. It cannot fail.
 */
LfoShape lfoShapeFromFixtureIndex(int index);

/**
 * Editor for the "LFO 1" to "LFO 5" and "Multi-mod 1" and "Multi-mod 2"
 * sections. It shows the generated controls of one instance and one cycle in
 * an LFO graph.
 *
 * The graph shows the "Wave Shape" value through lfoShapeFromFixtureIndex. A
 * Multi-mod section has no "Wave Shape", so its graph shows the empty state.
 * The graph has no nodes, because no schema field stores an LFO phase. Each
 * action of the tile goes to the action callback unchanged.
 *
 * The parent owns the editor. The editor owns its tile, controls, and graph.
 * Construct, update, and use it on the JUCE message thread. It does not store
 * committed values. The owner sends a new model. It writes no disk state.
 * The constructor can throw an exception on allocation. No other function
 * fails.
 */
class LfoEditor final : public juce::Component
{
public:
    /** Makes the controls of the seven LFO and Multi-mod sections. */
    LfoEditor();

    /** Shows a model in the controls and the graph. */
    void setModel(PanelModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PanelModel& model() const noexcept { return editor_.model(); }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(EditorActionCallback callback);

    /** Shows an instance: 0 to 4 are "LFO 1" to "LFO 5". 5 and 6 are "Multi-mod 1" and "Multi-mod 2". */
    void selectInstance(int index) { editor_.selectInstance(index); }
    /** Returns the index of the shown instance. */
    int selectedInstance() const noexcept { return editor_.selectedInstance(); }
    /** Returns the tile. The editor owns it. */
    InstanceEditor& editor() noexcept { return editor_; }
    /** Returns the graph of the shown instance. The editor owns it. */
    CurveGraph& graph() noexcept { return *graph_; }
    /** Returns the height for a width. */
    int heightForWidth(int width) const { return editor_.heightForWidth(width); }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    void syncGraph();

    InstanceEditor editor_;
    CurveGraph* graph_ { nullptr };
    EditorActionCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LfoEditor)
};
} // namespace solstice::ui
