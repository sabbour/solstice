#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace solstice::prism
{

/** Owned coordinates on fixed principal axes, each from zero to one.
 * Samples and the best point include mean loss and normalized control values.
 * Generations start at one and draws start at zero. The baseline is generation zero.
 */
struct PrismSearchPoint
{
    double x = 0.0;
    double y = 0.0;
    double loss = 0.0;
    std::size_t generation = 0, draw = 0;
    std::vector<double> values;
};

/** One completed generation. The first population sets the axes for the run.
 * The ellipse shows one standard deviation of the search before boundary reflection.
 * The major axis angle increases counterclockwise from positive X, with Y up.
 * Samples and previous each hold at most 64 draws. The best point includes the baseline.
 */
struct PrismSearchGeneration
{
    std::size_t generation = 0;
    std::string xLabel, yLabel;
    std::vector<PrismSearchPoint> samples, previous;
    PrismSearchPoint best, center;
    double majorRadius = 0.0;
    double minorRadius = 0.0;
    double angleRadians = 0.0;
    /** Fraction of current sample variance on both axes, before display scaling. */
    double explained = 0.0;
    /** Sampling centers through this generation. */
    std::vector<PrismSearchPoint> trail;
    std::vector<std::string> controls;
    /** Normalized values of this generation's lowest mean loss draw in controls order. */
    std::vector<double> winner;
};

/** The calling thread lends one snapshot after each complete generation with
 * two or more controls. Return promptly without throwing. Empty disables reports.
 */
using PrismSearchProgress = std::function<void(const PrismSearchGeneration&)>;

/** One active, unpinned continuous control. The caller owns its ID and values. */
struct PrismCmaEsControl
{
    std::string id;
    double minimum = 0.0;
    double maximum = 1.0;
    double initial = 0.0;
    /** A positive raw step. Zero uses one quarter of the range. */
    double step = 0.0;
};

/**
 * An owned search request. The caller supplies only active, unpinned controls
 * in stable order. An optional initial score skips the baseline evaluation.
 * The supplied score and every objective result have one loss per clip.
 */
struct PrismCmaEsRequest
{
    std::vector<PrismCmaEsControl> controls;
    std::vector<double> initialLosses;
    std::size_t generations = 150;
    /** Zero selects 4 + floor(3 * log(number of controls)). */
    std::size_t population = 0;
    std::uint64_t seed = 0;
    PrismSearchProgress search;
    /** Optional raw coordinates by zero-based generation and draw.
     * Invalid slots, wrong lengths and out-of-range values fail validation.
     */
    std::map<std::pair<std::size_t, std::size_t>, std::vector<double>> proposals;
    /** Raw upper limits for a comparison with the best point from earlier generations.
     * Each entry replaces the first draw of the zero-based generation. Invalid limits
     * or a proposal in the same slot fail validation.
     */
    std::map<std::size_t, std::vector<double>> bestLimits;
};

/** Completed, cancelled, and failed searches own their best completed candidate. */
enum class PrismCmaEsStatus
{
    InvalidInput,
    EvaluationFailed,
    Cancelled,
    Completed
};

/**
 * All values are owned. Evaluations include a baseline only if it was
 * evaluated. Generations count only full populations that updated the
 * distribution.
 */
struct PrismCmaEsResult
{
    PrismCmaEsStatus status = PrismCmaEsStatus::InvalidInput;
    std::vector<double> bestValues;
    std::vector<double> bestLosses;
    std::vector<double> initialLosses;
    std::size_t generations = 0;
    std::size_t population = 0;
    std::size_t evaluations = 0;
};

/**
 * The objective receives raw, bounded coordinates in control order. It returns
 * finite losses in stable clip order, or an empty vector to fail the search.
 * Cancellation is checked before and after each evaluation and before a
 * generation updates. The callbacks may be empty only for cancellation.
 */
using PrismCmaEsObjective = std::function<std::vector<double>(const std::vector<double>&)>;
using PrismCmaEsCancellation = std::function<bool()>;

/**
 * Returns losses for a draw already sent for evaluation. The search calls this
 * on the calling thread in draw order. It skips an unaccepted result on stop.
 * Return empty losses for a failed draw.
 */
using PrismCmaEsPending = std::function<std::vector<double>()>;

/**
 * Starts two draws from one generation on the calling thread. The inputs are
 * borrowed until the two result callbacks are destroyed. Their destruction
 * must join work even if the search skips a callback. Empty disables paired work.
 */
using PrismCmaEsPairObjective = std::function<std::array<PrismCmaEsPending, 2>(
    const std::vector<double>&, const std::vector<double>&)>;

/**
 * Runs full-covariance CMA-ES synchronously on the calling thread, including
 * a worker thread. The request and callbacks remain caller-owned. It never
 * renders, edits presets, or uses fallback. Invalid input returns InvalidInput.
 * An empty, non-finite, inconsistent, or throwing objective returns EvaluationFailed.
 * Cancellation preserves the best completed candidate and never updates a
 * partial population. A 150–300 generation request is required. The best
 * candidate improves mean loss and does not worsen any clip relative to the
 * previous best. Cancellation observed during the last evaluation still
 * returns Cancelled. That generation is not counted if it did not update.
 * The baseline and an unpaired draw always use objective. The search never
 * starts threads itself. A failing paired objective returns EvaluationFailed.
 */
[[nodiscard]] PrismCmaEsResult runPrismCmaEs(
    const PrismCmaEsRequest& request,
    const PrismCmaEsObjective& objective,
    const PrismCmaEsCancellation& cancelled = {},
    const PrismCmaEsPairObjective& pairObjective = {});

} // namespace solstice::prism
