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
 * Makes the view model of a catalog control at a value. The model gets the
 * schema ID, the label, the rule range, and the fixture value as the default.
 * If the range is not known and a Knob shows the fixture value, the model
 * shows the raw fixture text, rounded to rawValueDecimals. The exact text is
 * the raw fixture text. Phase 2 controls change only fixture view state,
 * so the model accepts input for each editability. Issue #6 applies the
 * editability. Any thread can call it. It cannot fail.
 */
ControlModel makeControlModel(const ControlSpec& spec, double value);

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
