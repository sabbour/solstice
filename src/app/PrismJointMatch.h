#pragma once

#include "PrismMatch.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace solstice::app
{

/** One local, verified matcher model and metadata. Any thread can own and read it. */
struct PrismJointModel
{
    std::filesystem::path onnx;
    std::filesystem::path labels;
    std::string error;
};

/** Diagnostic output from one native matcher input pass. */
struct PrismJointModelProbeResult
{
    std::vector<float> features;
    std::vector<float> classLogits;
};

/**
 * Extracts one matcher input and runs the exported ONNX model.
 *
 * The worker owns the files and audio for the call. It returns no result when
 * the labels, feature format, model, or inference fails.
 */
[[nodiscard]] std::optional<PrismJointModelProbeResult>
probePrismJointModel(
    const PrismJointModel& model,
    const PrismRenderAudio& audio);

/** Finds local matcher weights. It checks the explicit environment override first. */
[[nodiscard]] std::optional<PrismJointModel> findPrismJointModel(
    const std::filesystem::path& cacheRoot);

/**
 * Loads the bundled factory model and verifies its size, hash, and exact labels hash on every
 * call. The worker owns the manifest during the call. Errors are returned in
 * PrismJointModel::error and never select another matcher.
 */
[[nodiscard]] PrismJointModel ensurePrismJointModel(
    const std::filesystem::path& manifest,
    const std::function<bool()>& cancelled = {});

/**
 * Loads From scratch weights beside the app and verifies their pins, supported
 * schema, metadata, and actual ONNX tensor contract with the CPU runtime.
 * Any worker can call it; the path is borrowed. Missing or invalid files return
 * an error. This function never downloads or selects the Factory model.
 */
[[nodiscard]] PrismJointModel ensurePrismScratchModel(
    const std::filesystem::path& manifest,
    const std::function<bool()>& cancelled = {});

/** Actual CPU output tensors, in model order. The caller owns the values. */
struct PrismScratchPrediction
{
    std::vector<float> continuous;
    std::vector<float> categorical;
    std::vector<float> topology;
    std::vector<float> active;
};

/** A neutral scaffold with decoded fields. The caller owns the document and values. */
struct PrismScratchDecoded
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::vector<std::string> controls;
    std::string error;
};

/**
 * Extracts the 200-frame scratch model features from finite 48 kHz stereo audio.
 * Any worker can call it. The caller owns the input and result. Invalid audio returns
 * no values. The feature values use the training FP16 precision as float32 tensors.
 */
[[nodiscard]] std::vector<float> prismScratchFeatures(const PrismRenderAudio& audio);

/** Returns the scratch feature prefix count for a reference frame length. Any thread can call it; zero returns zero. */
[[nodiscard]] std::int64_t prismScratchValidFrames(std::size_t frames);

/**
 * Materializes actual model tensors in the supplied vocabulary order. The worker owns the
 * inputs through the call. It validates dependencies, pins and the native engine. Invalid
 * output returns an error and no document. The vocabulary must be the verified model metadata.
 */
[[nodiscard]] PrismScratchDecoded decodePrismScratchPrediction(
    const std::filesystem::path& vocabulary, const PrismScratchPrediction& prediction,
    const std::shared_ptr<const preset::PresetDocument>& pinsSource = {},
    const std::vector<std::string>& pinned = {});

/**
 * Runs From scratch CPU inference and native refinement without a Factory Library.
 * The worker owns all inputs and callbacks through the call. It never selects another
 * mode. An invalid model, candidate or render returns an error; cancellation retains the
 * best complete candidate. The progress callback must return promptly.
 */
[[nodiscard]] std::optional<PrismFieldMatchResult> runPrismScratchFieldMatch(
    const PrismFieldMatchRequest& request, const PrismJointModel& model,
    const PrismCandidateRenderer& renderer, const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {}, const PrismMatchProgress& progress = {});

/** The same From scratch path for two identified clips, with equal clip weights. */
[[nodiscard]] std::optional<PrismPairMatchResult> runPrismScratchPairMatch(
    const PrismPairMatchRequest& request, const PrismJointModel& model,
    const PrismCandidateRenderer& renderer, const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {}, const PrismMatchProgress& progress = {});

/**
 * Resolves an opaque model asset digest from local factory headers without exposing identities in model metadata.
 * Any worker can call it; root is borrowed during the scan. A missing or invalid asset returns no value.
 */
[[nodiscard]] std::optional<std::string> resolvePrismFactoryAsset(
    const std::filesystem::path& root, const std::string& kind, const std::string& digest);

/**
 * Indexes readable factory files by SHA-256 without using their names.
 *
 * A worker owns the returned paths. The caller keeps the input paths valid
 * during the call. Cancellation returns no index. Unreadable files are skipped.
 */
[[nodiscard]] std::optional<std::map<std::string, std::filesystem::path>>
indexPrismFactoryPresets(
    const std::vector<std::filesystem::path>& paths,
    const std::function<bool()>& cancelled = {});

/**
 * One complete proposal for joint render-and-score search.
 *
 * The proposal owns its document and change list. A worker calls the
 * search. classId joins each edited proposal to its original factory
 * proposal. A renderer or search failure leaves the proposal unchanged.
 */
struct PrismMatchProposal
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::vector<std::string> searchFields;
    std::vector<PrismFieldChange> changes;
    std::string source;
    int classId = -1;
    bool original = false;
};

/**
 * Runs a bounded joint search from complete proposals.
 *
 * It renders factory originals and proposals, chooses from complete audio,
 * then refines the selected document. The open document supplies pinned
 * values and is not a starting candidate. Each edit keeps pins and cannot
 * worsen a clip against its factory original. Native refinement reports each
 * complete improvement through progress. The caller owns the callback and
 * must not call back into the search. A rejected candidate does not stop other
 * candidates. If no candidate scores, render failures are returned.
 */
struct PrismProposalMatchRequest
{
    std::shared_ptr<const preset::PresetDocument> document;
    std::array<PrismPairMatchClip, 2> clips {};
    std::size_t clipCount = 1;
    std::vector<PrismMatchProposal> proposals;
    std::vector<std::string> pinned;
    std::size_t maximumRenders = 44;
    /** Zero keeps the legacy proposal search. A positive value runs native CMA-ES after initialization. */
    std::size_t refinementGenerations = 0;
    /** On an early stop, send the best fully scored proposal to the progress callback. */
    bool reportPartialProposal = false;
    PrismScoreProgress scored;
    PrismPreviewProgress preview;
    PrismRankedProgress ranked;
    prism::PrismSearchProgress search;
    PrismTrialProgress trial;
    PrismFactorySelection factorySelected;
};

/** The pair-shaped result of one local proposal search. */
[[nodiscard]] PrismPairMatchResult runPrismProposalMatch(
    const PrismProposalMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {},
    const PrismMatchProgress& progress = {});

/**
 * Runs the local ONNX proposal path and joint render search for one clip.
 *
 * The worker owns all files read during the call. It never downloads or
 * trains weights. Missing local weights return no optional result so the
 * controller can report a model or proposal error.
 */
[[nodiscard]] std::optional<PrismFieldMatchResult> runPrismJointFieldMatch(
    const PrismFieldMatchRequest& request,
    const std::vector<std::filesystem::path>& factoryPresets,
    const PrismJointModel& model,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {},
    const PrismMatchProgress& progress = {});

/**
 * Runs the local ONNX proposal path and joint render search for two clips.
 * The worker returns no result when the local model cannot supply a usable
 * proposal. It never treats model scores as a match result.
 */
[[nodiscard]] std::optional<PrismPairMatchResult> runPrismJointPairMatch(
    const PrismPairMatchRequest& request,
    const std::vector<std::filesystem::path>& factoryPresets,
    const PrismJointModel& model,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled = {},
    const PrismMatchProgress& progress = {});

} // namespace solstice::app
