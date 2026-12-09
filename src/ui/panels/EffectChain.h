#pragma once

#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * State of one effect slot. Empty: the type is at its minimum and the slot is
 * off. On: the slot is enabled. Bypassed: the slot has a type and is off.
 * Any thread can read it. It cannot fail.
 */
enum class EffectSlotState
{
    Empty,
    On,
    Bypassed
};

/**
 * View model for an EffectChain. The owner makes a copy for each update.
 * Plain data. Any thread can make or copy it. It cannot fail.
 */
struct EffectChainModel
{
    ControlValues values; // a missing ID shows the fixture value
    bool enabled { true };
    // true: the owner accepts effect type changes, slot moves, and setting edits. The values hold the stored setting
    // of each loaded effect with the ID "Effect N <setting>".
    bool structural { false };
};

/**
 * Composite for the "Effect 1" to "Effect 12" catalog sections. A grid of
 * slots shows the type and the enabled state of each slot. The inspector
 * shows the generated controls of the selected slot.
 *
 * The composite generates one control for each visible spec of each slot
 * through ControlFactory. Only the controls of the selected slot are visible.
 * Advanced specs go into the advanced area of the slot. Hidden specs never
 * appear. A click on a slot or an arrow key in the slot grid selects a slot
 * and sends SelectSlot. A control sends Control with its schema ID.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It does not store the committed values. The owner sends a new
 * model. A disabled model sends no Control action. Allocation can throw an
 * exception. Other operations cannot fail. It writes no disk state.
 */
class EffectChain final : public juce::Component
{
public:
    /** Makes the slots and the controls at the fixture values. Slot 0 is selected. */
    EffectChain();
    /** Destroys the tiles and the controls. */
    ~EffectChain() override;

    /** Shows a model in each slot and each control. */
    void setModel(EffectChainModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const EffectChainModel& model() const noexcept { return model_; }
    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setActionCallback(SchemaPanelCallback callback);

    /** Returns the visible specs of all slots, in catalog order. */
    const std::vector<const ControlSpec*>& specs() const noexcept { return specs_; }
    /** Returns the count of slots. */
    int slotCount() const noexcept;
    /** Returns the catalog section of a slot, for example "Effect 3". An index outside the slots gives empty text. */
    juce::String slotName(int slot) const;
    /** Returns the index of the selected slot. */
    int selectedSlot() const noexcept { return selected_; }
    /** Selects a slot and shows its controls. An index outside the slots moves to the nearest slot. It sends no action. */
    void setSelectedSlot(int slot);
    /** Returns the state of a slot from the model values. An index outside the slots gives Empty. */
    EffectSlotState slotState(int slot) const;
    /** Returns true if a value of the slot differs from its fixture value. */
    bool isSlotModified(int slot) const;
    /** Returns the slot button, or nullptr for an index outside the slots. */
    juce::Button* slotButton(int slot) const;
    /** Returns the control for a schema ID, or nullptr if the composite does not have it. */
    juce::Component* control(const juce::String& schemaId) const;
    /** Opens or closes the advanced area of each slot. It sends no action. */
    void setAdvancedOpen(bool open);

    /** Returns the height for a width. */
    int heightForWidth(int width) const;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    class SlotButton;
    class SlotGrid;
    class Inspector;
    struct Slot;

    void select(int slot, bool notify);
    void send(const SchemaPanelAction& action) const;
    void refreshSlots();
    std::vector<PanelTile*> tiles() const;

    std::vector<const ControlSpec*> specs_;
    std::vector<std::unique_ptr<Slot>> slots_;
    EffectChainModel model_;
    SchemaPanelCallback callback_;
    int selected_ { 0 };

    SlotGrid* slotGrid_ { nullptr };
    Inspector* inspector_ { nullptr };
    std::unique_ptr<PanelTile> chainTile_;
    std::unique_ptr<PanelTile> inspectorTile_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectChain)
};
} // namespace solstice::ui
