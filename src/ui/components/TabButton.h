#pragma once

#include "components/HelpModel.h"
#include "components/WorkflowModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * One tab of a tab group. The group is each TabButton in the same parent, in
 * the child order. A selected tab has the selected surface and a bar under
 * its label, so selection does not rely on color alone. A model with an icon
 * shows the icon left of the label.
 *
 * A click, Return, or Space sends Select. The Left and Right keys move focus
 * to the previous or next enabled tab and send Select for it. The movement
 * wraps at the ends. Home and End go to the first and last enabled tab.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model sends no event. It does not store the selection.
 * The owner sends a new model to each tab. It cannot fail and writes no disk
 * state.
 */
class TabButton final : public juce::Component, public juce::SettableTooltipClient, public SettableHelpTarget
{
public:
    /** Construction cannot fail. */
    TabButton();

    /** Shows a model. The model ID is the component ID. The label is the accessible name. */
    void setModel(TabModel model);
    /** Returns the last model. */
    const TabModel& model() const noexcept { return model_; }
    /** Sets the one callback for Select events. An empty callback drops each event. */
    void setEventCallback(ItemEventCallback callback);
    /** Returns the tab height: the control height, or the compact height. */
    int preferredHeight() const;
    /** Returns the width that fits the label with the token padding. */
    int preferredWidth() const;
    /** Returns the width that fits the icon and the label with a padding on each side. They stay centred. */
    int preferredWidth(int horizontalPadding) const;

    /** Sends Select if the model is enabled. */
    void select();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** A click sends Select. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles Return, Space, Left, Right, Home, and End. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** JUCE calls this method on the message thread. It returns a radio button handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    TabModel model_;
    ItemEventCallback callback_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TabButton)
};
} // namespace solstice::ui
