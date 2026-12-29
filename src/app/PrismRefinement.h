#pragma once

#include "PrismMatch.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace solstice::app
{

/** One immutable clip and its identity. The caller owns the data through the call. */
struct PrismRefinementClip
{
    std::string id;
    PrismPairMatchClip clip;
};

/** An owned, selected initialization and one or two clips. No editor state is read. */
struct PrismRefinementRequest
{
    std::uint64_t revision = 0;
    std::shared_ptr<const preset::PresetDocument> document;
    std::vector<PrismRefinementClip> clips;
    /** Empty selects active continuous controls. Nonempty selects only these exact IDs. */
    std::vector<std::string> controls;
    std::vector<std::string> pinned;
    std::size_t generations = 150;
    std::size_t population = 0;
    std::uint64_t seed = 0;
};

/** A complete scored document and its exact, unaligned stereo renders and replay requests. */
struct PrismRefinementSnapshot
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::vector<std::string> clipIds;
    std::vector<PrismRenderRequest> requests;
    std::vector<PrismRenderAudio> audio;
    std::vector<PrismAudioScore> scores;
    PrismAudioScore combined;
};

/** The outcome owns its data. A failure after a complete evaluation retains the best snapshot. */
enum class PrismRefinementStatus
{
    InvalidInput,
    FieldInactive,
    EvaluationFailed,
    Cancelled,
    Stale,
    Completed
};

/** The best snapshot and counters are safe to read on any thread after the call. */
struct PrismRefinementResult
{
    PrismRefinementStatus status = PrismRefinementStatus::InvalidInput;
    std::string error;
    std::uint64_t revision = 0;
    std::vector<std::string> controls;
    PrismRefinementSnapshot initial;
    PrismRefinementSnapshot best;
    std::vector<PrismFieldChange> changes;
    std::size_t generations = 0;
    std::size_t population = 0;
    std::size_t evaluations = 0;
    std::size_t renders = 0;
    bool improved = false;
    /** True when no clip provides a usable release tail. The selected release stays unchanged. */
    bool releaseEstimate = false;
};

/**
 * Refines an already selected immutable document with native CMA-ES and full-clip scoring.
 * A worker calls this synchronously. An empty renderer uses renderPrismNotes. The inputs
 * and callbacks remain caller-owned. current is optional; when present it must stay true.
 * Cancelled or stale work retains complete snapshots. An invalid candidate, render, or
 * score stops the search and reports the cause. No UI or legacy match path is called.
 */
[[nodiscard]] PrismRefinementResult runPrismRefinement(
    const PrismRefinementRequest& request,
    const PrismCandidateRenderer& renderer = {},
    const std::function<bool()>& current = {},
    const std::function<bool()>& cancelled = {});

} // namespace solstice::app
