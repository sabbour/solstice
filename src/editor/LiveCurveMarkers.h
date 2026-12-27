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

/**
 * Returns the live marker offset of the knob with schema ID field, in knob
 * travel from its base. It adds the curve output times the amount of each
 * route of the knob at the live value of its source lane, with the polarity
 * that the engine reports. A knob without a route, or a route whose lane has
 * no value, gives no value. Pure function. Call it on the message thread. It
 * cannot fail.
 */
[[nodiscard]] std::optional<double> liveRouteOffset(const std::vector<LiveRoute>& routes,
                                                    const std::string& field,
                                                    const synth::LiveDestinationValue& value) noexcept;

/**
 * Decides on each editor tick if the live destination values can show. Values show
 * only when their snapshot has the current engine stamp, its
 * sequence advanced in the last staleMs, and it is newer than the snapshot
 * at the latest restart. restart starts with no value, for example when the
 * editor enters SYNTH or EFFECTS, or attaches. The editor owns one
 * gate. Only the message thread uses it. It cannot fail.
 */
class LiveDestinationGate
{
public:
    /** A sequence that does not advance for this time counts as missing. */
    static constexpr double staleMs = 150.0;

    /**
     * Returns the absolute destination positions, or no value. nowMs is
     * a steady clock in milliseconds.
     */
    [[nodiscard]] std::optional<synth::LiveDestinationValue> value(
        const LiveDestinationFeedback& feedback, double nowMs) noexcept;
    /** Shows no value until a snapshot newer than the next one arrives. */
    void restart() noexcept { restart_ = true; }

private:
    bool restart_ { true };
    std::uint64_t floor_ { 0 };
    std::uint64_t sequence_ { 0 };
    double advancedMs_ { 0.0 };
};
} // namespace solstice::editor
