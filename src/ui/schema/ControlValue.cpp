#include "schema/ControlValue.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace solstice::ui
{
namespace
{
constexpr double comparisonTolerance = 1e-12;

double gainCurve(double raw, double exponent)
{
    const double minimumGain = std::pow(10.0, -exponent);
    return (std::pow(10.0, -exponent * (1.0 - raw)) - minimumGain)
        / (1.0 - minimumGain);
}

double sampledGain(double raw)
{
    constexpr std::size_t sampleCount = 128;
    static const std::array<double, sampleCount> table = []
    {
        std::array<double, sampleCount> result {};
        for (std::size_t index = 0; index < sampleCount; ++index)
            result[index] = gainCurve(
                static_cast<double>(index) / static_cast<double>(sampleCount - 1),
                0.6);
        return result;
    }();
    const double position = std::clamp(raw, 0.0, 1.0)
        * static_cast<double>(sampleCount - 1);
    const auto lower = static_cast<std::size_t>(position);
    const auto upper = std::min(lower + 1, sampleCount - 1);
    const double fraction = position - static_cast<double>(lower);
    return table[lower] + (table[upper] - table[lower]) * fraction;
}

double inverseSampledGain(double target, double exponent)
{
    constexpr std::size_t sampleCount = 128;
    std::array<double, sampleCount> table {};
    for (std::size_t index = 0; index < sampleCount; ++index)
        table[index] = gainCurve(
            static_cast<double>(index) / static_cast<double>(sampleCount - 1),
            exponent);
    const auto upper = std::lower_bound(table.begin(), table.end(), target);
    if (upper == table.begin())
        return 0.0;
    if (upper == table.end())
        return 1.0;
    const auto lower = upper - 1;
    const double fraction = (*upper - *lower) == 0.0
        ? 0.0
        : (target - *lower) / (*upper - *lower);
    const double lowerRaw = static_cast<double>(lower - table.begin())
        / static_cast<double>(sampleCount - 1);
    return lowerRaw + fraction / static_cast<double>(sampleCount - 1);
}

std::string number(double value, int precision)
{
    std::ostringstream output;
    output << std::fixed << std::setprecision(precision) << value;
    return output.str();
}

bool endsWith(std::string_view text, std::string_view suffix) noexcept
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string timeText(double seconds)
{
    return seconds > 0.0 && seconds < 0.05
        ? number(std::round(seconds * 1000.0), 0) + " ms"
        : number(seconds, 2) + " s";
}

bool matches(double left, double right)
{
    return std::abs(left - right)
        <= comparisonTolerance * std::max({1.0, std::abs(left), std::abs(right)});
}

} // namespace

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

bool dependenciesHold(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec)
{
    for (const auto& dependency : spec.dependencies)
    {
        const auto found = std::find_if(
            document.parameters().begin(),
            document.parameters().end(),
            [&dependency](const auto& parameter) {
                return parameter.id == dependency.fieldId;
            });
        if (found == document.parameters().end()
            || found->value.value != dependency.raw)
            return false;
    }
    return true;
}

namespace
{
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
            const double linear = sampledGain(raw)
                * transform.gainMultiplier;
            if (linear <= 0.0)
                return -std::numeric_limits<double>::infinity();
            return std::max(-100.0, 20.0 * std::log10(linear));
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
        {
            if (transform.scale == 0.0)
                return std::nullopt;
            const double raw = (display - transform.offset) / transform.scale;
            return std::isfinite(raw) ? std::optional<double>(raw) : std::nullopt;
        }
        case DisplayFormula::Cubic:
        {
            if (transform.scale == 0.0)
                return std::nullopt;
            const double raw = std::cbrt(display / transform.scale);
            return std::isfinite(raw) ? std::optional<double>(raw) : std::nullopt;
        }
        case DisplayFormula::Exponential:
        {
            if (transform.scale <= 0.0 || display / transform.scale <= 0.0
                || transform.base <= 0.0 || transform.base == 1.0)
                return std::nullopt;
            const double raw = std::log(display / transform.scale)
                / std::log(transform.base);
            return std::isfinite(raw) ? std::optional<double>(raw) : std::nullopt;
        }
        case DisplayFormula::Square:
        {
            const double squared = (display - transform.offset) / transform.scale;
            if (squared < 0.0)
                return std::nullopt;
            const double raw = std::sqrt(squared);
            return std::isfinite(raw) ? std::optional<double>(raw) : std::nullopt;
        }
        case DisplayFormula::GainDb:
        {
            if (transform.gainMultiplier <= 0.0)
                return std::nullopt;
            const double linear = std::pow(10.0, display / 20.0)
                / transform.gainMultiplier;
            const double raw = inverseSampledGain(linear, transform.scale);
            return std::isfinite(raw) ? std::optional<double>(raw) : std::nullopt;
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
        buffer.data(), buffer.data() + buffer.size(), raw, std::chars_format::fixed);
    if (result.ec != std::errc())
        return {};
    std::string token(buffer.data(), result.ptr);
    if (token.find_first_of(".eE") == std::string::npos)
        token += ".0";
    return token;
}

std::optional<double> stepControlRawValue(
    const ControlSpec& spec,
    const double raw,
    const int direction)
{
    if (!spec.choices.empty() || spec.step <= 0.0 || direction == 0)
        return std::nullopt;
    const double next = std::clamp(
        raw + std::copysign(spec.step, static_cast<double>(direction)),
        spec.minimum,
        spec.maximum);
    return matches(next, raw) ? std::optional<double>(raw)
                             : std::optional<double>(next);
}

double snapControlRawValue(const ControlSpec& spec, const double raw)
{
    if (!spec.choices.empty() || spec.step <= 0.0 || !std::isfinite(raw))
        return raw;
    const double snapped = spec.minimum
        + std::round((raw - spec.minimum) / spec.step) * spec.step;
    // Fifteen significant digits remove the binary error of the sum, so 145 steps of 0.01 from -1 give 0.45.
    std::array<char, 32> buffer {};
    std::snprintf(buffer.data(), buffer.size(), "%.15g", snapped);
    return std::strtod(buffer.data(), nullptr);
}

std::string formatDisplayValue(const ControlSpec& spec, double raw)
{
    if (spec.kind == ControlKind::Toggle)
        return raw < 0.5 ? "Off" : "On";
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
        return timeText(display);
    if ((formula == DisplayFormula::Linear
         || formula == DisplayFormula::Cubic)
        && spec.unit == "s")
        return timeText(display);
    if (formula == DisplayFormula::Linear && spec.unit == "Hz")
    {
        int precision = 2;
        if (display < 0.01)
            precision = display < 0.001 ? 4 : 3;
        return number(display, precision) + " Hz";
    }
    if (formula == DisplayFormula::Linear && spec.unit == "%")
        return std::to_string(static_cast<long long>(std::round(display))) + "%";
    // Equator2 writes a grain size as a multiple, for example x8.00.
    if (formula == DisplayFormula::Linear && spec.unit == "x")
        return "x" + number(display, 2);
    if (formula == DisplayFormula::Linear && spec.unit == "st")
        return number(display, 2) + " st";
    if (formula == DisplayFormula::Linear && endsWith(spec.schemaId, "Granular Scan Rate"))
        return (display > 0.0 ? "+" : "") + number(display, 2);
    // Equator2 writes a grain direction as the reverse to forward ratio, for example 25:75.
    if (formula == DisplayFormula::Linear && endsWith(spec.schemaId, "Granular Grain Direction"))
    {
        const auto forward = static_cast<long long>(std::round(std::clamp(display, 0.0, 100.0)));
        return std::to_string(100 - forward) + ":" + std::to_string(forward);
    }
    if (formula == DisplayFormula::Linear && spec.unit == "steps")
        return std::to_string(
            static_cast<long long>(std::round(display))) + " steps";
    if (formula == DisplayFormula::Square && spec.unit == "steps")
        return std::to_string(
            static_cast<long long>(std::floor(display))) + " steps";
    if (formula == DisplayFormula::Linear
        && spec.schemaId.size() >= 16
        && spec.schemaId.substr(
               spec.schemaId.size() - 16) == "Wavetable Unison")
        return std::to_string(
            static_cast<long long>(std::round(display)));
    if (formula == DisplayFormula::ClampedLinear)
        return std::to_string(static_cast<long long>(std::round(display)));
    if (formula == DisplayFormula::Cubic)
        return number(display, 1);
    if (formula == DisplayFormula::Raw && spec.unit == "Voices")
        return std::to_string(static_cast<long long>(std::round(display)))
            + " Voices";
    if (formula == DisplayFormula::Raw && spec.unit == "Oct")
        return (display > 0.0 ? "+" : "")
            + std::to_string(static_cast<long long>(std::round(display)))
            + " Oct";
    if (formula == DisplayFormula::Raw
        && (spec.schemaId == "Transpose" || spec.schemaId == "Fine Tune"))
        return std::to_string(static_cast<long long>(std::round(display)));
    return formatRawToken(spec, display);
}

std::string formatDisplayValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw)
{
    return dependenciesHold(document, spec)
        ? formatDisplayValue(spec, raw)
        : formatRawToken(spec, raw);
}

bool canAddControlField(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec)
{
    const std::string_view id = spec.schemaId;
    const auto& parameters = document.parameters();
    const auto stored = [&parameters](std::string_view wanted) {
        return std::find_if(parameters.begin(), parameters.end(),
            [wanted](const auto& parameter) { return parameter.id == wanted; });
    };
    if (stored(id) != parameters.end())
        return false;
    constexpr std::string_view prefix { "Source " };
    if (id.size() < prefix.size() + 2 || id.substr(0, prefix.size()) != prefix
        || id[prefix.size()] < '1' || id[prefix.size()] > '6' || id[prefix.size() + 1] != ' ')
        return true;
    // The Source N Type indexes: 0 Wavetable, 1 Sampler, 2 Noise, 3 Granular. The FM and Ring Mod fields go with Wavetable.
    constexpr std::pair<std::string_view, long> types[] {
        { "Wavetable ", 0 }, { "FM ", 0 }, { "Ring Mod ", 0 }, { "Sampler ", 1 }, { "Noise ", 2 }, { "Granular ", 3 },
    };
    const auto suffix = id.substr(prefix.size() + 2);
    for (const auto& [name, index] : types)
        if (suffix.substr(0, name.size()) == name)
        {
            const auto type = stored(std::string(id.substr(0, prefix.size() + 2)) + "Type");
            return type != parameters.end()
                && std::lround(std::strtod(type->value.value.c_str(), nullptr)) == index;
        }
    return true;
}

namespace
{
// The value checks and the edit plan that the evidence-checked and the stored-only edits share.
// A field that the document does not store gets a new PARAM record.
solstice::preset::PlanResult planCheckedRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw)
{
    if (!dependenciesHold(document, spec))
        return planningError("dependency", "A control dependency is not active.");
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
    {
        if (!canAddControlField(document, spec))
            return planningError("missing-field", "The source type of this field does not store it.");
        return solstice::preset::planParamAdd(
            document, std::string(spec.schemaId), formatRawToken(spec, raw));
    }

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
} // namespace

solstice::preset::PlanResult planControlRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw)
{
    if (spec.editability != Editability::Editable)
        return planningError("read-only", "The control is read-only.");
    if (spec.evidence.empty())
        return planningError("missing-evidence", "The editable control has no evidence.");
    return planCheckedRawValue(document, spec, raw);
}

solstice::preset::PlanResult planStoredControlRawValue(
    const solstice::preset::PresetDocument& document,
    const ControlSpec& spec,
    double raw)
{
    if (spec.editability != Editability::Editable)
        return planningError("read-only", "The control is read-only.");
    return planCheckedRawValue(document, spec, raw);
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
