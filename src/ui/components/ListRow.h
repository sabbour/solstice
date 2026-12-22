#pragma once

#include "components/HelpModel.h"
#include "components/StatusBadge.h"
#include "components/WorkflowModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * One row of a list. It shows an optional checkbox, an optional marker icon,
 * the title, the detail line, and a status badge at the right end. The marker
 * label is in the tooltip and the accessible description, so the icon does
 * not rely on sight alone. A selected row has the selected
 * surface and a bar at its left edge, so selection does not rely on color
 * alone. An invalid row has an error outline. A model trailing width keeps
 * the text and the badge out of an area at the right end, and a model leading
 * width keeps them out of an area at the left end. The owner can put a
 * control or a view over those areas.
 *
 * A click or Return sends Select. Space or a click on the checkbox sends
 * Check with the new state. Space on a row with no checkbox sends Select. The
 * Up and Down keys move focus to the previous or next ListRow in the same
 * parent.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled or busy model sends no event. It does not store the
 * selection or the check state. The owner sends a new model. It cannot fail
 * and writes no disk state.
 */
class ListRow final : public juce::Component, public juce::SettableTooltipClient, public SettableHelpTarget
{
public:
    /** Construction cannot fail. */
    ListRow();
    /** Destruction cannot fail. */
    ~ListRow() override;

    /**
     * Shows a model. The model ID is the component ID. The title is the
     * accessible name. A model with help replaces the help of the row and adds
     * the help text to the accessible description.
     */
    void setModel(ListRowModel model);
    /** Returns the last model. */
    const ListRowModel& model() const noexcept { return model_; }
    /** Sets the one callback for Select and Check events. An empty callback drops each event. */
    void setEventCallback(ItemEventCallback callback);
    /** Returns the row height: two lines with a detail, or the dense row height. */
    int preferredHeight() const;

    /** Sends Select if the model accepts input. */
    void select();
    /** Sends Check with the other check state if the row has a checkbox and accepts input. */
    void toggleCheck();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** A click on the row sends Select. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles Return, Space, Up, and Down. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. It returns a list item handler with select and toggle actions. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;
    bool showsDetail() const noexcept;
    void send(ItemGesture gesture, bool checked);

    ListRowModel model_;
    ItemEventCallback callback_;
    juce::ToggleButton check_;
    StatusBadge badge_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ListRow)
};
} // namespace solstice::ui
