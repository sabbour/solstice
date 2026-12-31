#pragma once

#include "PrismMatch.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::app
{

/** A quiet interval in the reference, with or without a matching gap in the original notes. */
enum class PrismRest { None, DetectedGap, ShortenedNote };

/** One immutable clip and its identity. The caller owns the data through the call. */
struct PrismRefinementClip
{
    std::string id;
    PrismPairMatchClip clip;
    PrismRest rest = PrismRest::None;
};

struct PrismRefinementSnapshot;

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
    /** Optional exact stereo renders of document for the clips, in order. They replace the baseline render. */
    std::vector<PrismRenderAudio> initialAudio;
    /** Opt in a custom renderer that is safe to call on two workers at once. */
    bool rendererSupportsConcurrentCalls = false;
    PrismScoreProgress scored;
    prism::PrismSearchProgress search;
    /** The calling thread lends each complete draw, its render count and edits
     * in draw order. Return promptly without throwing. Empty disables reports.
     */
    std::function<void(const PrismRefinementSnapshot&, std::size_t,
                       const std::vector<PrismFieldChange>&)> evaluated;
    /** From scratch can compare cleaner mixes and unsynced note shapes in place of random draws. */
    bool tryCleanMix = false;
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
    /** Complete evaluations accepted in draw order. A supplied baseline is not counted. */
    std::size_t evaluations = 0;
    /** Renders started, including interrupted renders. Progress counts in draw order. */
    std::size_t renders = 0;
    bool improved = false;
    /** True when no clip provides a usable final or internal release. The selected release stays unchanged. */
    bool releaseEstimate = false;
};

/** Any thread can score borrowed audio and optional prepared notes. Invalid audio returns an invalid score.
 * The full clip uses bounded alignment. Note attacks use the original timing. No inputs change.
 */
[[nodiscard]] PrismAudioScore scorePrismRefinementAudio(
    const PrismRenderAudio& reference, const PrismRenderAudio& candidate,
    const std::vector<PrismNote>& notes = {});

/**
 * Refines an already selected immutable document with native CMA-ES and full-clip scoring.
 * A worker calls this synchronously. An empty renderer uses renderPrismNotes. The inputs
 * and callbacks remain caller-owned. current is optional; when present it must stay true.
 * A silent render for a reference with sound counts as a trial but cannot win.
 * If no trial qualifies, best stays empty. Cancelled or stale work retains the best eligible snapshot.
 * An invalid candidate, render, or score stops the search and reports the cause.
 * progress receives each complete improvement synchronously. It must return promptly
 * and not call back into the search. Invalid supplied
 * baseline audio returns InvalidInput. Native renderers and opted-in custom renderers
 * can run on two evaluation workers. All workers join before return. The search calls
 * current, cancelled, and progress only on the calling thread. A worker renderer gets
 * a thread-safe stop callback for its call. It must not retain the inputs or callback.
 * No UI is called.
 */
[[nodiscard]] PrismRefinementResult runPrismRefinement(
    const PrismRefinementRequest& request,
    const PrismCandidateRenderer& renderer = {},
    const std::function<bool()>& current = {},
    const std::function<bool()>& cancelled = {},
    const std::function<void(const PrismRefinementResult&)>& progress = {});

} // namespace solstice::app
