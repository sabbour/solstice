#pragma once

#include "panels/EditorPanelState.h"
#include "panels/EffectChain.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <variant>

namespace solstice::ui
{
class ComboBox;
class IconButton;
class Knob;
class Toggle;

/** Asks for a new effect type in a slot. slot is 0 for slot 1. type is the raw "Effect N Type" value, 0 for Empty. */
struct EffectTypeChange
{
    int slot { 0 };
    int type { 0 };
};

/** Asks to move the effect of one slot to another slot. Slots are 0 to 11. An effect in the target slot swaps. */
struct EffectSlotMove
{
    int from { 0 };
    int to { 0 };
};

/** One structural request from the EFFECTS page. */
using EffectStructureAction = std::variant<EffectTypeChange, EffectSlotMove>;
/** Receives each structural request on the JUCE message thread. */
using EffectStructureCallback = std::function<void(const EffectStructureAction&)>;

/** One action of the chain header file controls. */
enum class EffectChainFileAction { Load, Save };
/** Receives a chain file action on the JUCE message thread. */
using EffectChainFileCallback = std::function<void(EffectChainFileAction)>;

/** One selected-effect file action. slot is zero-based, as in the panel state. */
struct EffectPresetFileAction
{
    enum class Operation { Load, Save };
    Operation operation { Operation::Load };
    int slot { 0 };
};
/** Receives a selected-effect file action on the JUCE message thread. */
using EffectPresetFileCallback = std::function<void(const EffectPresetFileAction&)>;

/**
 * EFFECTS page on the fixed editor canvas. It fills the top panel with the
 * Equator2 arrangement:
 *
 * - The chain header: EFFECTS BYPASS, the CONFIGURATION selector, the chain
 *   Load... selector, and the chain save icon.
 * - The input rail on the left: the FX 1, FX 2, and DRY gain knobs. Each
 *   group shows its name above the dial and its value, such as -INF dB,
 *   under the dial.
 * - Two lanes of six slot cards in the center. Slots 1 to 6 are the FX 1
 *   lane, and slots 7 to 12 are the FX 2 and dry lane. The header of each
 *   card has the slot power toggle, the effect name or EMPTY, and a down
 *   chevron. The slot number is in a badge at the bottom of the card. The
 *   badge of the selected slot lights.
 * - The signal paths from the rail through the lanes to the output. In the
 *   Mixed configurations, the FX 1 lane feeds the FX 2 lane. In the Parallel
 *   configurations, each lane goes to the output.
 * - The inspector of the selected slot on the right: the power toggle, the
 *   effect type, the effect Load... selector, the effect save icon, and the
 *   controls of the effect type. A Bitcrusher shows its six knobs.
 *
 * The slot toggle and the inspector power toggle show one model: the
 * "Effect N Enabled" field of the slot. Both send a ControlEvent with that
 * schema ID. The header and rail controls show fields that the GLOBAL and
 * ROUTING panels also show, so they have page IDs and send their events with
 * the schema IDs. The chain and selected-effect file controls send typed actions.
 *
 * A loaded card and the inspector show the original Solstice icon of the
 * effect type. The inspector shows one knob for each setting of the effect
 * type. A Bitcrusher keeps its measured six-knob layout. Other types use a
 * grid of three columns. A setting knob sends a ControlEvent with the ID
 * "Effect N <setting>", for example "Effect 3 Chorus Depth".
 *
 * A structural model makes the effect type selector, the setting knobs, and
 * the slot moves editable. The type selector opens the SELECT EFFECT TYPE
 * panel over the lanes: one tile for each type and a wide EMPTY tile. A
 * click on the type name in a card header, or Alt+Down on a card, selects
 * the slot and opens the same panel. A type choice sends EffectTypeChange. A drag of a
 * loaded card onto another card, or Ctrl+Left and Ctrl+Right on a loaded
 * card, sends EffectSlotMove and selects the target slot. Without a
 * structural model, the type and the settings are read-only and show the
 * stored values.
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
 * detail tell that the card only selects the slot. Without a structural
 * model, an empty slot adds a notice that Solstice cannot add an effect. The
 * Load... selectors and the save icons have no catalog entry. The page gives
 * their help and a notice when no action is available. A disabled save icon keeps a frame that takes the focus and
 * the pointer with that help, so keyboard and pointer users can read it. The
 * setting knobs have no catalog entry. The page gives their help, the stored
 * value, and the notices of their fields. Without a structural model, it adds
 * a notice that Solstice does not edit the setting. The app gives the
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
    /** Sets the callback for type changes and slot moves. An empty callback drops each request. */
    void setStructureCallback(EffectStructureCallback callback);
    /** Sets the chain header file callback. An empty callback disables the chain file controls. */
    void setChainFileCallback(EffectChainFileCallback callback);
    /** Sets the selected-effect file callback. An empty callback disables the inspector file controls. */
    void setEffectPresetFileCallback(EffectPresetFileCallback callback);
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
    /**
     * Returns the setting knob of an effect that is not a Bitcrusher, in the
     * order of preset::effectSettings. An index outside the grid is limited to it.
     */
    Knob& settingKnob(int index) noexcept;
    /** Moves the effect of a slot to another slot. It is the action of a drop. A move that the model does not allow does nothing. */
    void moveSlot(int from, int to);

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
    EffectStructureCallback structureCallback_;
    EffectChainFileCallback chainFileCallback_;
    EffectPresetFileCallback effectPresetFileCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectsPage)
};
} // namespace solstice::ui
