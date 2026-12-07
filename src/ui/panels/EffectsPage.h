#pragma once

#include "components/ScrollPanel.h"
#include "panels/EffectChain.h"

namespace solstice::ui
{
/**
 * EFFECTS page. It fills the top panel of the fixed editor canvas with the
 * EffectChain: the 12 slots and the inspector of the selected slot. The chain
 * scrolls in its panel when it needs more height. The lower workspace is a
 * separate component that AppShell places under the page. The page sizes the
 * chain again when the selected slot or the advanced area changes.
 *
 * Each ControlEvent of the chain goes to the callback. The slot selection is
 * presentation state and stays in the chain. The page does not store a
 * value. The owner sends a new model. The app owns the page. Construct,
 * update, and use it on the JUCE message thread. It writes no disk state.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class EffectsPage final : public juce::Component
{
public:
    /** Makes the chain at the fixture values. Slot 1 is selected. */
    EffectsPage();

    /** Shows a model in the chain. */
    void setModel(EffectChainModel model);
    /** Sets the one callback for the control events. An empty callback drops each event. */
    void setControlCallback(ControlEventCallback callback);
    /** Returns the chain. The page owns it. */
    EffectChain& chain() noexcept { return chain_; }
    /** Returns the panel that shows the chain. The page owns it. */
    ScrollPanel& panel() noexcept { return panel_; }

    /** Gives the panel the page area. JUCE calls it on the message thread. */
    void resized() override;

private:
    EffectChain chain_;
    ScrollPanel panel_ { chain_, [this](int width) { return chain_.heightForWidth(width); } };
    ControlEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectsPage)
};
} // namespace solstice::ui