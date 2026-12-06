#pragma once

#include "components/EnvelopeGraph.h"
#include "panels/EditorModel.h"
#include "panels/InstanceEditor.h"

namespace solstice::ui
{
/**
 * Editor for the "Amp Envelope" and "Envelope 2" to "Envelope 5" sections.
 * It shows the generated controls of one envelope and its ADSR graph.
 *
 * Each action of the tile goes to the action callback unchanged. A graph
 * node move becomes one ControlEvent for each schema field of the node,
 * with the same gesture. The Attack node sends Attack. The Decay node sends
 * Decay and Sustain. The Sustain node sends Sustain. The Release node sends
 * Release. A node moves only for editable fields that the preset has, and it
 * sends an event only for those fields. A read-only node takes no move. If
 * the preset lacks a value of the shape, the graph draws no shape and no node.
 *
 * The parent owns the editor. The editor owns its tile, controls, and graph.
 * Construct, update, and use it on the JUCE message thread. It does not store
 * committed values. The owner sends a new model. It writes no disk state.
 * The constructor can throw an exception on allocation. No other function
 * fails.
 */
class EnvelopeEditor final : public juce::Component
{
public:
    /** Makes the controls of the five envelope sections. */
    EnvelopeEditor();

    /** Shows a model in the controls and the graph. */
    void setModel(PanelModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PanelModel& model() const noexcept { return editor_.model(); }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(EditorActionCallback callback);

    /** Shows an envelope: 0 is "Amp Envelope" and 1 to 4 are "Envelope 2" to "Envelope 5". */
    void selectInstance(int index) { editor_.selectInstance(index); }
    /** Returns the index of the shown envelope. */
    int selectedInstance() const noexcept { return editor_.selectedInstance(); }
    /** Returns the tile. The editor owns it. */
    InstanceEditor& editor() noexcept { return editor_; }
    /** Returns the graph of the shown envelope. The editor owns it. */
    EnvelopeGraph& graph() noexcept { return *graph_; }
    /** Returns the height for a width. */
    int heightForWidth(int width) const { return editor_.heightForWidth(width); }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    void syncGraph();
    void moveNode(const NodeEvent& event);

    InstanceEditor editor_;
    EnvelopeGraph* graph_ { nullptr };
    EditorActionCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EnvelopeEditor)
};
} // namespace solstice::ui
