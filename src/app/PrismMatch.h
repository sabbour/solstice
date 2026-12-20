#pragma once

#include "PrismCache.h"
#include "PrismNoteAnalysis.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::preset {
class PresetDocument;
}

namespace solstice::app {

/** Interleaved audio from one offline render. The renderer owns all data. */
struct PrismRenderAudio {
    std::uint32_t sampleRate = 0;
    std::size_t channels = 0;
    std::size_t frames = 0;
    std::vector<float> samples;
    std::string error;

    [[nodiscard]] bool ok() const noexcept {
        return error.empty() && sampleRate != 0 && channels != 0 && frames != 0
            && samples.size() % channels == 0
            && samples.size() / channels == frames;
    }
};

/** A bounded loss and score. Any thread can read the owned values. */
struct PrismAudioScore {
    bool valid = false;
    double loss = 0.0;
    double score = 0.0;
};

/**
 * Compares complete offline renders with normalized sample and 512-frame RMS
 * envelope error. Any thread can call. Invalid metadata or non-finite audio
 * returns an invalid score.
 */
[[nodiscard]] PrismAudioScore scorePrismAudio(
    const PrismRenderAudio& reference,
    const PrismRenderAudio& candidate);

enum class PrismMatchStepStatus {
    Ready,
    NoImprovement,
    InvalidInput,
    RenderFailed,
    CacheFailed,
    Cancelled,
    Stale
};

/**
 * Inputs for one bounded edit. The caller owns all values through the call.
 * cachePath must identify the starting bytes, notes, seed, field bounds,
 * candidate value, renderer identity, and score version.
 */
struct PrismMatchStepRequest {
    std::uint64_t revision = 0;
    std::shared_ptr<const preset::PresetDocument> document;
    PrismRenderAudio reference;
    std::vector<PrismNote> notes;
    std::string fieldId;
    double candidateValue = 0.0;
    double minimumValue = 0.0;
    double maximumValue = 1.0;
    double beforeLoss = 0.0;
    std::uint32_t seed = 0;
    std::size_t tailFrames = 24000;
    std::size_t maximumFrames = 96000;
    std::filesystem::path cachePath;
};

/** The inputs that turn detected notes into one timed offline render. */
struct PrismRenderRequest {
    std::vector<PrismNote> notes;
    std::uint32_t seed = 0;
    std::uint32_t sampleRate = 48000;
    std::size_t frames = 0;
};

/**
 * Renders one owned candidate in an offline process or native offline engine.
 * The job worker calls it. It must stop at its own safe points and report
 * cancellation through the returned error.
 */
using PrismCandidateRenderer = std::function<PrismRenderAudio(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled)>;

/**
 * One completed or rejected search step. A Ready result owns the candidate
 * document. No stale or cancelled result owns a candidate.
 */
struct PrismMatchStepResult {
    PrismMatchStepStatus status = PrismMatchStepStatus::InvalidInput;
    std::string error;
    double candidateValue = 0.0;
    PrismAudioScore before;
    PrismAudioScore after;
    std::shared_ptr<const preset::PresetDocument> candidateDocument;
    std::filesystem::path cachePath;
    bool fromCache = false;
};

/**
 * Applies one bounded field step, renders the detected notes, scores the full
 * audio, and commits only a current improvement. A job worker can call this
 * function. The cache must outlive the call. Cancellation, stale revisions,
 * render failures, invalid edits, score failures, and cache failures return no
 * candidate.
 */
[[nodiscard]] PrismMatchStepResult runPrismMatchStep(
    PrismCache& cache,
    const PrismMatchStepRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {});

} // namespace solstice::app
