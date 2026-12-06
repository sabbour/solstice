#include "schema/ControlValue.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace solstice::ui
{
namespace
{
constexpr double comparisonTolerance = 1e-12;

double gain(double raw, double exponent)
{
    const double minimumGain = std::pow(10.0, -exponent);
    return (std::pow(10.0, -exponent * (1.0 - raw)) - minimumGain)
        / (1.0 - minimumGain);
}

std::string number(double value, int precision)
{
    std::ostringstream output;
    output << std::fixed << std::setprecision(precision) << value;
    return output.str();
}

bool matches(double left, double right)
{
    return std::abs(left - right)
        <= comparisonTolerance * std::max({1.0, std::abs(left), std::abs(right)});
}

const EnumChoice* findChoice(const ControlSpec& spec, double raw)
{
    for (const auto& choice : spec.choices)
    {
        char* end = nullptr;
        const double value = std::strtod(choice.raw.data(), &end);
        if (end == choice.raw.data() + choice.raw.size() && matches(value, raw))
            return &choice;
    }
    return nullptr;
}

solstice::preset::PlanResult planningError(std::string code, std::string message)
{
    return {{}, {{std::move(code), std::move(message), 0}}};
}
} // namespace

double rawToDisplay(const ControlSpec& spec, double raw)
{
    const auto& transform = spec.displayTransform;
    switch (transform.formula)
    {
        case DisplayFormula::None:
        case DisplayFormula::Raw:
        case DisplayFormula::Choice:
            return raw;
        case DisplayFormula::Linear:
            return transform.offset + transform.scale * raw;
        case DisplayFormula::ClampedLinear:
            return std::clamp(
                transform.offset + transform.scale * raw,
                transform.minimum,
                transform.maximum);
        case DisplayFormula::Cubic:
            return transform.scale * raw * raw * raw;
        case DisplayFormula::Exponential:
            return transform.scale * std::pow(transform.base, raw);
        case DisplayFormula::Square:
            return transform.offset + transform.scale * raw * raw;
        case DisplayFormula::GainDb:
        {
            const double linear = gain(raw, transform.scale) * transform.gainMultiplier;
            return linear > 0.0
                ? 20.0 * std::log10(linear)
                : -std::numeric_limits<double>::infinity();
        }
    }
    return raw;
}

std::optional<double> displayToRaw(const ControlSpec& spec, double display)
{
    const auto& transform = spec.displayTransform;
    if (!std::isfinite(display))
    {
        if (transform.formula == DisplayFormula::GainDb
            && display == -std::numeric_limits<double>::infinity())
            return 0.0;
        return std::nullopt;
    }
    switch (transform.formula)
    {
        case DisplayFormula::None:
        case DisplayFormula::Raw:
        case DisplayFormula::Choice:
            return display;
        case DisplayFormula::Linear:
        case DisplayFormula::ClampedLinear:
            return (display - transform.offset) / transform.scale;
        case DisplayFormula::Cubic:
            return std::cbrt(display / transform.scale);
        case DisplayFormula::Exponential:
            return std::log(display / transform.scale) / std::log(transform.base);
        case DisplayFormula::Square:
        {
            const double squared = (display - transform.offset) / transform.scale;
            if (squared < 0.0)
                return std::nullopt;
            return std::sqrt(squared);
        }
        case DisplayFormula::GainDb:
        {
            const double minimumGain = std::pow(10.0, -transform.scale);
            const double linear = std::pow(10.0, display / 20.0)
                / transform.gainMultiplier;
            return 1.0 + std::log10(minimumGain + linear * (1.0 - minimumGain))
                / transform.scale;
        }
    }
    return std::nullopt;
}

std::string formatRawToken(const ControlSpec& spec, double raw)
{
    if (const auto* choice = findChoice(spec, raw))
        return std::string(choice->raw);
    if (matches(raw, spec.minimum) && !spec.minimumText.empty())
        return std::string(spec.minimumText);
    if (matches(raw, spec.maximum) && !spec.maximumText.empty())
        return std::string(spec.maximumText);

    std::array<char, 64> buffer {};
    const auto result = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), raw, std::chars_format::general);
    if (result.ec != std::errc())
        return {};
    std::string token(buffer.data(), result.ptr);
    if (token.find_first_of(".eE") == std::string::npos)
        token += ".0";
    return token;
}

std::string formatDisplayValue(const ControlSpec& spec, double raw)
{
    if (const auto* choice = findChoice(spec, raw))
        return std::string(choice->label);

    const double display = rawToDisplay(spec, raw);
    const auto formula = spec.displayTransform.formula;
    if (formula == DisplayFormula::GainDb)
    {
        if (!std::isfinite(display))
            return "-INF dB";
        return number(display, 1) + " dB";
    }
    if (formula == DisplayFormula::Exponential && spec.unit == "Hz")
    {
        return display < 1000.0
            ? number(display, 0) + " Hz"
            : number(display / 1000.0, 1) + " kHz";
    }
    if (formula == DisplayFormula::Square && spec.unit == "s")
    {
        return display > 0.0 && display < 0.05
            ? number(std::round(display * 1000.0), 0) + " ms"
            : number(display, 2) + " s";
    }
    if (formula == DisplayFormula::Linear && spec.unit == "Hz")
    {
        int precision = 2;
        if (display < 0.01)
            precision = display < 0.001 ? 4 : 3;
        return number(display, precision) + " Hz";
    }
    if (formula == DisplayFormula::Linear && spec.unit == "%")
        return number(std::round(display), 0) + "%";
    if (formula == DisplayFormula::ClampedLinear)
        return number(std::round(display), 0);
    if (formula == DisplayFormula::Cubic)
        return number(display, 1);
    return formatRawToken(spec, display);
}

solstice::preset::PlanResult planControlRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw)
{
    if (spec.editability != Editability::Editable)
        return planningError("read-only", "The control is read-only.");
    if (spec.evidence.empty())
        return planningError("missing-evidence", "The editable control has no evidence.");
    if (!std::isfinite(raw))
        return planningError("invalid-value", "The raw value must be finite.");
    if (!spec.choices.empty() && !findChoice(spec, raw))
        return planningError("invalid-enum", "The raw value is not an enum choice.");
    if (raw < spec.minimum - comparisonTolerance
        || raw > spec.maximum + comparisonTolerance)
        return planningError("out-of-range", "The raw value is outside the confirmed range.");
    if (spec.step > 0.0)
    {
        const double steps = (raw - spec.minimum) / spec.step;
        if (std::abs(steps - std::round(steps)) > 1e-5)
            return planningError("step-mismatch", "The raw value does not match the confirmed step.");
    }

    const auto found = std::find_if(
        document.parameters().begin(),
        document.parameters().end(),
        [&spec](const auto& parameter) { return parameter.id == spec.schemaId; });
    if (found == document.parameters().end())
        return solstice::preset::planParamValue(
            document, std::string(spec.schemaId), formatRawToken(spec, raw));

    const double current = std::strtod(found->value.value.c_str(), nullptr);
    const std::string token = matches(current, raw)
        ? found->value.value
        : formatRawToken(spec, raw);
    if (token.empty())
        return planningError("invalid-value", "The raw value cannot produce a decimal token.");
    // Equal values keep the parsed token, so a no-op never changes decimal spelling.
    return solstice::preset::planParamValue(
        document, std::string(spec.schemaId), token);
}

solstice::preset::PlanResult planControlDisplayValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double display)
{
    const auto raw = displayToRaw(spec, display);
    if (!raw)
        return planningError("invalid-display", "The display value cannot convert to raw.");
    return planControlRawValue(document, spec, *raw);
}
} // namespace solstice::ui
