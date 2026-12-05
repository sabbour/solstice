#pragma once

#include "panels/EditorModel.h"
#include "panels/InstanceEditor.h"

namespace solstice::ui
{
/**
 * Editor for the "Math 1" to "Math 4" sections. It shows the generated
 * controls of one Math instance. Each action of the tile goes to the action
 * callback unchanged.
 *
 * The parent owns the editor. The editor owns its tile and controls.
 * Construct, update, and use it on the JUCE message thread. It does not store
 * committed values. The owner sends a new model. It writes no disk state.
 * The constructor can throw an exception on allocation. No other function
 * fails.
 */
class MathEditor final : public juce::Component
{
public:
    /** Makes the controls of the four Math sections. */
    MathEditor();

    /** Shows a model in the controls. */
    void setModel(PanelModel model) { editor_.setModel(std::move(model)); }
    /** Returns the last model. The reference is valid until the next setModel. */
    const PanelModel& model() const noexcept { return editor_.model(); }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(EditorActionCallback callback);

    /** Shows a Math instance: 0 to 3 are "Math 1" to "Math 4". */
    void selectInstance(int index) { editor_.selectInstance(index); }
    /** Returns the index of the shown instance. */
    int selectedInstance() const noexcept { return editor_.selectedInstance(); }
    /** Returns the tile. The editor owns it. */
    InstanceEditor& editor() noexcept { return editor_; }
    /** Returns the height for a width. */
    int heightForWidth(int width) const { return editor_.heightForWidth(width); }

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    InstanceEditor editor_;
    EditorActionCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MathEditor)
};
} // namespace solstice::ui
