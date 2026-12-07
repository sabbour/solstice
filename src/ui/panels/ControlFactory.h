#pragma once

#include "components/ValueControl.h"
#include "schema/ControlCatalog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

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
    bool dependenciesHold { true }; // false: the control shows its raw token in the disabled state
    juce::String error;             // the last rejected entry. Text shows the invalid state.
};

/**
 * Returns true if the editor can offer an edit for a field: the spec is
 * editable, the field is present, and its dependencies hold. Graphs and
 * routing cells use the same check as the value controls. Any thread can call
 * it. It cannot fail.
 */
bool fieldEditable(const ControlSpec& spec, const FieldValue& field) noexcept;

/**
 * Makes the view model of a catalog control for a field. The model gets the
 * schema ID, the label, the range, and the fixture value as the default.
 *
 * - An editable field shows its display text from ControlValue and accepts
 *   input. A drag shows the same display text for its live value.
 * - A read-only field shows its raw token in the read-only state, rounded to
 *   rawValueDecimals. The exact text keeps the full token.
 * - A read-only field or a field with an inactive dependency shows its
 *   choice label when its stored value matches a known choice. A value that
 *   matches no choice shows the raw token.
 * - A field whose dependencies do not hold shows its raw token in the
 *   disabled state.
 * - A missing field or an out-of-scope field gets the disabled state. The
 *   grid does not show it.
 * - Error text gives the invalid state.
 *
 * The format function of the model points to the spec, so the spec must
 * outlive the model. Catalog specs are static. Any thread can call it.
 * Allocation can throw an exception.
 */
ControlModel makeControlModel(const ControlSpec& spec, const FieldValue& field);

/**
 * Makes the value primitive for the kind of a catalog control: Knob, Toggle,
 * or Stepper. The component ID is the schema ID of the spec. The primitive
 * shows the model and sends each event through the callback.
 *
 * The caller owns the result. Call it on the JUCE message thread. It cannot
 * fail. Allocation can throw an exception.
 */
std::unique_ptr<juce::Component> makeControl(const ControlSpec& spec, ControlModel model, ControlEventCallback callback);

/**
 * Sends a new model to a Knob, Toggle, or Stepper. The primitive keeps its
 * schema ID as the component ID. Returns false and does nothing for another
 * component. Call it on the JUCE message thread.
 */
bool setControlModel(juce::Component& control, ControlModel model);

/**
 * Returns the model of a Knob, Toggle, or Stepper, or nullptr for another
 * component. The pointer is valid until the next model update or the
 * destruction of the primitive. Call it on the JUCE message thread.
 */
const ControlModel* controlModel(const juce::Component& control);

/**
 * Returns the preferred height of a Knob, Toggle, or Stepper, or 0 for
 * another component. Call it on the JUCE message thread. It cannot fail.
 */
int controlPreferredHeight(const juce::Component& control);
} // namespace solstice::ui
