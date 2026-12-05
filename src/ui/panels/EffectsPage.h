#pragma once

#include "panels/EditorPage.h"
#include "panels/EffectChain.h"

namespace solstice::ui
{
/**
 * EFFECTS page. It shows the EffectChain with its 12 slots and the inspector
 * of the selected slot at the full page width. The page lays out again when
 * the selected slot or the advanced area changes.
 *
 * Each ControlEvent of the chain goes to the callback. The slot selection is
 * presentation state and stays in the chain. The page does not store a
 * value. The owner sends a new model. The app owns the page. Construct,
 * update, and use it on the JUCE message thread. It writes no disk state.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class EffectsPage final : public EditorPage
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

protected:
    /** Places the chain at the full content width. */
    int layoutContent(juce::Rectangle<int> area, bool apply) override;

private:
    EffectChain chain_;
    ControlEventCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectsPage)
};
} // namespace solstice::ui
