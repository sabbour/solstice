#pragma once

#include "schema/ControlCatalog.h"

#include "Preset.h"

#include <optional>
#include <string>

namespace solstice::ui
{
/**
 * Returns the display value for raw. The spec owns the static formula. Any
 * thread can call it. Invalid raw values produce a non-finite result when the
 * formula cannot represent them.
 */
double rawToDisplay(const ControlSpec& spec, double raw);

/**
 * Returns raw for a display value. The spec owns the static formula. Any
 * thread can call it. It returns no value for a value outside the inverse
 * domain.
 */
std::optional<double> displayToRaw(const ControlSpec& spec, double display);

/**
 * Returns the enum choice whose raw token has the value raw. The result
 * points into the static spec. Any thread can call it. It returns nullptr
 * for a spec without choices and for a value that matches no choice.
 */
const EnumChoice* findChoice(const ControlSpec& spec, double raw);

/**
 * Formats one raw token as an Equator2 decimal. The returned string owns its
 * bytes. Any thread can call it. Allocation can throw an exception.
 */
std::string formatRawToken(const ControlSpec& spec, double raw);

/**
 * Returns one raw step from raw. The spec owns the static step.
 * Any thread can call it. The function returns no value without a positive step.
 */
std::optional<double> stepControlRawValue(
    const ControlSpec& spec,
    double raw,
    int direction);

/**
 * Returns raw moved to the nearest value on the step grid of the spec.
 * A spec without a positive step, a choice spec, and a non-finite value return raw unchanged.
 * The function does not clamp to the range. Any thread can call it.
 */
double snapControlRawValue(const ControlSpec& spec, double raw);

/**
 * Formats a raw value with the confirmed display rules. The returned string
 * owns its bytes. Any thread can call it. Allocation can throw an exception.
 */
std::string formatDisplayValue(const ControlSpec& spec, double raw);

/**
 * Returns true if each dependency field of the spec is in the document with
 * its required raw token. A spec with no dependencies gives true. The
 * function reads the document on the caller thread and does not retain it.
 * It cannot fail.
 */
bool dependenciesHold(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec);

/**
 * Formats a raw value with document-dependent display rules. It shows the raw
 * token if a display dependency fails. The function reads the document and
 * does not retain it. Allocation can throw an exception.
 */
std::string formatDisplayValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw);

/**
 * Plans one scalar edit from a raw value. The function uses planParamValue.
 * It returns a diagnostic for a read-only field, missing evidence, an invalid
 * enum, a step mismatch, an unmet dependency, or an out-of-range value. It
 * reads the document on the caller thread and does not retain it.
 */
solstice::preset::PlanResult planControlRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw);

/**
 * Plans one scalar edit of a value that the document already stores. It
 * applies the value checks of planControlRawValue, but it does not require
 * export evidence. It returns a diagnostic for a read-only spec and for a
 * field that the document does not store, so it never adds a record. Use it
 * only for a spec from findSourceControl that storedSourceControl accepts. It
 * reads the document on the caller thread and does not retain it.
 */
solstice::preset::PlanResult planStoredControlRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw);

/**
 * Plans one scalar edit from a display value. It converts display to raw and
 * then applies the contract of planControlRawValue. It reads the document on
 * the caller thread and does not retain it.
 */
solstice::preset::PlanResult planControlDisplayValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double display);
} // namespace solstice::ui
