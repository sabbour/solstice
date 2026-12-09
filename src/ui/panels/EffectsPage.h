#pragma once

#include "panels/EditorPanelState.h"
#include "panels/EffectChain.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
class ComboBox;
class IconButton;
class Knob;
class Toggle;

/**
 * EFFECTS page on the fixed editor canvas. It fills the top panel with the
 * Equator2 arrangement:
 *
 * - The chain header: EFFECTS BYPASS, the CONFIGURATION selector, the chain
 *   Load... selector, and the chain save icon.
 * - The input rail on the left: the FX 1, FX 2, and DRY gain knobs.
 * - Two lanes of six slot cards in the center. Slots 1 to 6 are the FX 1
 *   lane, and slots 7 to 12 are the FX 2 and dry lane. Each card shows the
 *   effect name or EMPTY with a chevron, and the slot power toggle.
 * - The inspector of the selected slot on the right: the power toggle, the
 *   effect type, the effect Load... selector, the effect save icon, and the
 *   controls of the effect type. A Bitcrusher shows its six knobs.
 *
 * The slot toggle and the inspector power toggle show one model: the
 * "Effect N Enabled" field of the slot. Both send a ControlEvent with that
 * schema ID. The header and rail controls show fields that the GLOBAL and
 * ROUTING panels also show, so they have page IDs and send their events with
 * the schema IDs. The effect type is read-only in preset format 2.0.11. The
 * Bitcrusher knobs are read-only and show the stored decimal. The chain and
 * effect presets have no file format, so Load... and save stay disabled.
 *
 * A click on a card sends SelectEffectSlot. It is not a preset edit. Without
 * a panel callback, the page applies the action to its own state. The owner
 * sends the shared state back through setPanelState.
 *
 * Each control is a help target for the Info panel, the tooltip, and the
 * screen reader description. A schema control shows the catalog topic of its
 * schema ID, also when it has a page ID: EFFECTS BYPASS, CONFIGURATION, the
 * gain knobs, the power toggles, and the effect type. A slot card shows the
 * topic of "Effect N Type" with the effect name as the value. Its summary and
 * detail tell that the card only selects the slot. An empty slot
 * adds a notice that Solstice cannot add an effect. The Load... selectors and
 * the save icons have no catalog entry. The page gives their help and a
 * notice that Solstice cannot read or write chain and effect preset files. A
 * disabled save icon keeps a frame that takes the focus and the pointer with
 * that help, so keyboard and pointer users can read it. The Bitcrusher knobs have no catalog entry. The page
 * gives their help, the stored value, the notices of their fields, and a
 * notice that the stored value has no display format. The app gives the
 * EFFECTS page topic through the shell page help. Reading the help sends no
 * event.
 *
 * The app owns the page. Construct, update, and use it on the JUCE message
 * thread. The page does not store committed values. The owner sends a new
 * model. A disabled model sends no ControlEvent. It writes no disk state.
 * Allocation can throw an exception. Other operations cannot fail.
 */
class EffectsPage final : public juce::Component
{
public:
    /** Makes the page at the fixture values. Slot 1 is selected. */
    EffectsPage();
    /** Destruction cannot fail. */
    ~EffectsPage() override;

    /** Shows a model. A missing ID shows the fixture value. */
    void setModel(EffectChainModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const EffectChainModel& model() const noexcept { return model_; }
    /** Sets the one callback for the control events. An empty callback drops each event. */
    void setControlCallback(ControlEventCallback callback);
    /** Sets the callback for the slot selection. An empty callback makes the page apply each action to its own state. */
    void setPanelCallback(EditorPanelCallback callback);
    /** Shows the shared selection. A slot outside the 12 slots moves to the nearest slot. */
    void setPanelState(const EditorPanelState& state);
    /** Returns the last shared state. */
    const EditorPanelState& panelState() const noexcept { return state_; }
    /** Returns the index of the selected slot, from 0 to 11. */
    int selectedSlot() const noexcept;

    /** Returns the chain header region. The page owns it. */
    juce::Component& chainHeader() noexcept;
    /** Returns the input rail region. The page owns it. */
    juce::Component& inputRail() noexcept;
    /** Returns the gain group 0 (FX 1), 1 (FX 2), or 2 (DRY). An index outside that range is limited to it. */
    juce::Component& gainGroup(int index) noexcept;
    /** Returns the gain knob of a group. An index outside 0 to 2 is limited to that range. */
    Knob& gainKnob(int index) noexcept;
    /** Returns the lane 0 (slots 1 to 6) or 1 (slots 7 to 12). An index outside that range is limited to it. */
    juce::Component& lane(int index) noexcept;
    /** Returns the region of a slot card. An index outside 0 to 11 is limited to that range. */
    juce::Component& slot(int index) noexcept;
    /** Returns the selectable card of a slot. A click on it selects the slot. */
    juce::Button& card(int index) noexcept;
    /** Returns the power toggle of a slot. */
    Toggle& slotPower(int index) noexcept;
    /** Returns the inspector region. The page owns it. */
    juce::Component& inspector() noexcept;
    /** Returns the inspector header. */
    juce::Component& inspectorHeader() noexcept;
    /** Returns the power toggle of the selected slot. */
    Toggle& inspectorPower() noexcept;
    /** Returns the effect type selector of the selected slot. */
    ComboBox& inspectorType() noexcept;
    /** Returns the Bitcrusher knob 0 (Drive) to 5 (Dry / Wet). An index outside that range is limited to it. */
    Knob& bitcrusherKnob(int index) noexcept;

    /** Places the regions on the canvas. JUCE calls it on the message thread. */
    void resized() override;

private:
    struct Parts;

    void update();
    void select(int slot);
    void send(const ControlEvent& event) const;

    std::unique_ptr<Parts> parts_;
    EffectChainModel model_;
    EditorPanelState state_;
    ControlEventCallback callback_;
    EditorPanelCallback panelCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectsPage)
};
} // namespace solstice::ui
