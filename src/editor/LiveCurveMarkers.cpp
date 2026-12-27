#include "LiveCurveMarkers.h"

#include "Modulation.h"

#include <algorithm>
#include <string_view>

namespace solstice::editor
{
namespace
{
constexpr std::array<std::string_view, 5> prefixes { "STRIKE", "GLIDE", "SLIDE", "PRESS", "LIFT" };

const ExpressionChoice* firstChoice(const StructureChoices& choices, std::string_view prefix)
{
    const auto found = std::find_if(choices.expression.begin(), choices.expression.end(),
                                    [prefix](const ExpressionChoice& choice) { return choice.curve.rfind(prefix, 0) == 0; });
    return found != choices.expression.end() ? &*found : nullptr;
}
} // namespace

std::optional<double> curveOutput(const std::vector<ui::GraphPoint>& points, const std::vector<double>& bends, double x)
{
    if (points.size() < 2 || points.size() > synth::maxCurvePoints)
        return std::nullopt;
    std::array<synth::ModulationCurveInput, synth::maxCurvePoints> input {};
    for (std::size_t index = 0; index < points.size(); ++index)
        input[index] = { static_cast<float>(points[index].x), static_cast<float>(points[index].y),
                         index + 1 < points.size() && index < bends.size() ? static_cast<float>(bends[index]) : 0.0F };
    auto compiled = synth::compileModulationCurve(input.data(), points.size());
    if (compiled.error != synth::ModulationCurveError::None)
        return std::nullopt;
    compiled.curve.expression = true;
    return synth::evaluateModulationCurve(compiled.curve, static_cast<float>(x));
}

std::array<std::optional<double>, 5> expressionMarkers(const EngineFeedback& feedback, const StructureChoices& choices)
{
    const EngineFeedbackNote* latest = nullptr;
    for (std::size_t index = 0; index < std::min(feedback.noteCount, feedback.notes.size()); ++index)
        if (const auto& note = feedback.notes[index]; note.active && (latest == nullptr || note.voiceId > latest->voiceId))
            latest = &note;
    if (latest == nullptr)
        return {};

    std::array<std::optional<double>, 5> markers;
    for (std::size_t dimension = 0; dimension < prefixes.size(); ++dimension)
    {
        const auto* choice = firstChoice(choices, prefixes[dimension]);
        const auto minimum = choice != nullptr ? choice->minimum : 0.0;
        const auto maximum = choice != nullptr ? choice->maximum : 1.0;
        const auto bipolar = minimum < 0.0;
        double value = 0.0;
        switch (dimension)
        {
        case 0: value = latest->strikeVelocity / 127.0; break;
        case 1: value = (latest->pitchBend - 8192) / 8192.0; break;
        case 2: value = bipolar ? (latest->slide - 64) / 64.0 : latest->slide / 127.0; break;
        case 3: value = latest->pressure / 127.0; break;
        default: value = latest->liftVelocity / 127.0; break;
        }
        if (maximum > minimum)
            markers[dimension] = std::clamp((value - minimum) / (maximum - minimum), 0.0, 1.0);
    }
    return markers;
}

std::optional<double> routeMarker(const std::array<std::optional<double>, 5>& expression,
                                  const ui::ModulationModel& modulation, const ui::ModulationSourceId& source)
{
    if (source.kind != ui::ModulatorKind::Expression || source.index < 0
        || source.index >= static_cast<int>(prefixes.size()))
        return std::nullopt;
    const auto& input = expression[static_cast<std::size_t>(source.index)];
    if (!input)
        return std::nullopt;
    const auto id = "expression." + juce::String(std::string(prefixes[static_cast<std::size_t>(source.index)]))
                    + juce::String(source.lane.value_or(0));
    const auto curve = std::find_if(modulation.curves.begin(), modulation.curves.end(),
                                    [&id](const ui::DimensionCurveModel& item) { return item.id == id; });
    if (curve == modulation.curves.end())
        return std::nullopt;
    // A route reads the expression output in graph space: a bipolar source puts its rest value in the middle.
    const auto output = curveOutput(curve->points, curve->bends, *input);
    if (!output)
        return std::nullopt;
    return std::clamp(*output, 0.0, 1.0);
}

std::optional<double> liveRouteOffset(const std::vector<LiveRoute>& routes, const std::string& field,
                                      const synth::LiveDestinationValue& value) noexcept
{
    std::optional<double> offset;
    for (const auto& route : routes)
    {
        if (route.field != field)
            continue;
        if (route.input >= value.routeInputs.size() || !value.routeInputs[route.input])
            return std::nullopt;
        const auto input = *value.routeInputs[route.input];
        const auto output = value.routeInputBipolar[route.input]
            ? synth::evaluateBipolarModulationRoute(route.curve, 1.0F, input)
            : synth::evaluateModulationRoute(route.curve, 1.0F, input);
        offset = offset.value_or(0.0) + route.amount * static_cast<double>(output);
    }
    return offset;
}

std::optional<synth::LiveDestinationValue> LiveDestinationGate::value(
    const LiveDestinationFeedback& feedback, const double nowMs) noexcept
{
    const auto sequence = feedback.snapshot.sequence;
    if (sequence != sequence_)
    {
        sequence_ = sequence;
        advancedMs_ = nowMs;
    }
    if (restart_)
    {
        restart_ = false;
        floor_ = sequence;
        return std::nullopt;
    }
    if (sequence <= floor_ || nowMs - advancedMs_ > staleMs || !feedback.current
        || feedback.snapshot.stamp != *feedback.current)
        return std::nullopt;
    return feedback.snapshot.value;
}
} // namespace solstice::editor
