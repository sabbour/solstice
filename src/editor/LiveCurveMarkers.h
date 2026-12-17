#pragma once

#include "EditorEngine.h"
#include "StructureProjection.h"

#include <array>
#include <optional>
#include <vector>

namespace solstice::editor
{
/**
 * Returns the output of an Expression curve in graph space at input x. bends gives the
 * bend of the segment after each point. The synth curve evaluator gives the
 * value, so it matches the sound. Points that the engine cannot compile give
 * no value. Pure function. Any thread except the audio thread can call it.
 * It cannot fail.
 */
[[nodiscard]] std::optional<double> curveOutput(const std::vector<ui::GraphPoint>& points,
                                                const std::vector<double>& bends, double x);

/**
 * Returns the graph input of the live marker on each expression curve, in the
 * order Strike, Glide, Slide, Press, Lift. The value comes from the active
 * note with the highest voice ID: strike velocity, per-note pitch bend, slide,
 * pressure, and lift velocity. choices gives the stored range of each curve,
 * so a bipolar Glide or a relative Slide puts the rest value in the middle.
 * No active note gives no values. Pure function. Call it on the message
 * thread. It cannot fail.
 */
[[nodiscard]] std::array<std::optional<double>, 5> expressionMarkers(const EngineFeedback& feedback,
                                                                     const StructureChoices& choices);

/**
 * Returns the graph input of the live marker on a route curve from an
 * Expression source. The input is the output of the expression curve of
 * the source lane at its live marker, in graph space. A source of another
 * kind, a missing curve, or no live value gives no value. The engine has no
 * live value for the other sources. Pure function. Call it on the message
 * thread. Allocation can throw an exception.
 */
[[nodiscard]] std::optional<double> routeMarker(const std::array<std::optional<double>, 5>& expression,
                                                const ui::ModulationModel& modulation,
                                                const ui::ModulationSourceId& source);
} // namespace solstice::editor
