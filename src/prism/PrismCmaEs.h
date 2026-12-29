#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace solstice::prism
{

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
 * Runs full-covariance CMA-ES synchronously on the calling thread, including
 * a worker thread. The request and callbacks remain caller-owned. It never
 * renders, edits presets, or uses fallback. Invalid input returns InvalidInput.
 * An empty, non-finite, inconsistent, or throwing objective returns EvaluationFailed.
 * Cancellation preserves the best completed candidate and never updates a
 * partial population. A 150–300 generation request is required. The best
 * candidate improves mean loss and does not worsen any clip relative to the
 * previous best. Cancellation observed during the last evaluation still
 * returns Cancelled. That generation is not counted if it did not update.
 */
[[nodiscard]] PrismCmaEsResult runPrismCmaEs(
    const PrismCmaEsRequest& request,
    const PrismCmaEsObjective& objective,
    const PrismCmaEsCancellation& cancelled = {});

} // namespace solstice::prism
