#pragma once

#include "components/SelectorMenu.h"
#include "components/ValueControl.h"
#include "schema/ControlCatalog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Maximum count of decimals that a Knob shows for a raw fixture value. A raw
 * text with more decimals shows the rounded value without trailing zeros. The
 * tooltip and the accessible value keep the exact raw text. Static data. Any
 * thread can read it.
 */
inline constexpr int rawValueDecimals { 3 };

/**
 * The value of one schema field in the shown preset. A fixture view sets only
 * the raw value. A document view also sets the raw token, the presence, and
 * the dependency state. The owner sets error text when the edit path rejects
 * an entry. Plain data. Any thread can make or copy it. Copy can throw an
 * allocation exception.
 */
struct FieldValue
{
    /** Makes a present field at 0. */
    FieldValue() = default;
    /** Makes a present field at a raw value, for example a fixture value. */
    FieldValue(double rawValue) : raw(rawValue) {}
    /** Returns the raw value. */
    operator double() const noexcept { return raw; }

    double raw { 0.0 };
    juce::String token;             // exact raw token in the document. Empty text uses the fixture text or the number.
    bool present { true };          // false: the preset has no such field, so the editor offers no control
    // true: the preset has no such field, but an edit adds it. The control shows "No value" until the user sets it.
    bool settable { false };
    bool dependenciesHold { true }; // false: the control shows its raw token in the disabled state
    // true: the preset accepts no edits, for example a factory original or a play-only version. The control shows its
    // raw token in the disabled state. The owner notices give the reason, and the help gives no dependency reason.
    bool presetLocked { false };
    juce::String error;             // the last rejected entry. Text shows the invalid state.
    // Reasons from the owner of the session state, such as a factory preset or a play-only version. The help shows
    // them before the field reasons.
    std::vector<HelpNotice> notices;
    // The movement span of the modulation routes that name this field as their destination. No value: no route.
    std::optional<ModulationVisual> modulation;
    // The PRISM marker of the field in an open candidate, and its reason. The help shows the reason as a notice.
    PrismMark prism { PrismMark::None };
    juce::String prismReason;
};

/**
 * Returns true if the editor can offer an edit for a field: the spec is
 * editable, the field is present or settable, its dependencies hold, and the
 * preset is not locked. Graphs and
 * routing cells use the same check as the value controls. Any thread can call
 * it. It cannot fail.
 */
bool fieldEditable(const ControlSpec& spec, const FieldValue& field) noexcept;

/**
 * Makes the view model of a catalog control for a field. The model gets the
 * schema ID, the label, the range, and the fixture value as the default.
 *
 * - A field with choices shows the label of its stored choice in each state:
 *   editable, read-only, and with an inactive dependency. A stored value
 *   that matches no choice, or a token that is not a number, shows the
 *   stored token. The edit state below comes only from the descriptor and the field.
 * - An editable field shows its display text from ControlValue and accepts
 *   input. A drag shows the same display text for its live value.
 * - A read-only field without choices shows its raw token in the read-only
 *   state, rounded to rawValueDecimals. The exact text keeps the full token.
 * - A field whose dependencies do not hold, or a field of a locked preset,
 *   gets the disabled state. Without choices, it shows its raw token.
 * - A missing field or an out-of-scope field gets the disabled state. The
 *   grid does not show it.
 * - A settable missing field shows "No value" and accepts input, so an edit
 *   adds the field. Its help tells the user to set a value.
 * - Error text gives the invalid state.
 * - The modulation span of the field goes to the model, so a Knob draws it.
 *
 * The model gets the help of the catalog topic with the same schema ID. The
 * help has the choice labels, or the display range with the effect at each
 * end when the range and the display formula are known. A field with no
 * display formula gets a labeled stored value and no range. The notices are
 * the owner notices of the field, then the reasons of the field: read-only,
 * missing, an inactive dependency with the setting that turns it on (not for a
 * locked preset, because the owner notices give that reason), and an
 * invalid entry with the values that the control accepts. An active
 * dependency gives a detail line with its setting. The Studio Player note is
 * a line of the summary. A field with no topic gets no help.
 *
 * The format function of the model points to the spec, so the spec must
 * outlive the model. Catalog specs are static. Any thread can call it.
 * Allocation can throw an exception.
 */
ControlModel makeControlModel(const ControlSpec& spec, const FieldValue& field);

/**
 * Returns the open view of the selector of a spec: FilterGrid for a filter
 * type, Waveforms for an LFO wave shape, and List for each other field. Any
 * thread can call it. It cannot fail.
 */
SelectorMenuStyle selectorMenuStyle(const ControlSpec& spec);

/**
 * Makes the value primitive for the kind of a catalog control: Knob, Toggle,
 * or Stepper. A Stepper spec with choices gets a ComboBox selector with the
 * generated choices in field order. Each choice sends its stored value. The
 * selector uses selectorMenuStyle, and a source type shows its closed text in
 * upper case. The component ID is the schema ID of the spec. The primitive
 * shows the model and sends each event through the callback.
 *
 * The caller owns the result. Call it on the JUCE message thread. It cannot
 * fail. Allocation can throw an exception.
 */
std::unique_ptr<juce::Component> makeControl(const ControlSpec& spec, ControlModel model, ControlEventCallback callback);

/**
 * Sends a new model to a Knob, Toggle, Stepper, ComboBox, or
 * SegmentedSelector. The primitive keeps its schema ID as the component ID.
 * Returns false and does nothing for another component. Call it on the JUCE
 * message thread.
 */
bool setControlModel(juce::Component& control, ControlModel model);

/**
 * Sets the context callback of a Knob, for example to open the modulation
 * pop-up of a destination. Returns false and does nothing for another
 * component. Call it on the JUCE message thread.
 */
bool setControlContextCallback(juce::Component& control, ControlContextCallback callback);

/**
 * Returns the model of a Knob, Toggle, Stepper, ComboBox, or
 * SegmentedSelector, or nullptr for another component. The pointer is valid
 * until the next model update or the destruction of the primitive. Call it on
 * the JUCE message thread.
 */
const ControlModel* controlModel(const juce::Component& control);

/**
 * Returns the preferred height of a Knob, Toggle, Stepper, ComboBox, or
 * SegmentedSelector, or 0 for another component. Call it on the JUCE message
 * thread. It cannot fail.
 */
int controlPreferredHeight(const juce::Component& control);
} // namespace solstice::ui
