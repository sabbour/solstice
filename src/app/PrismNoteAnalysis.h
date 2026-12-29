#pragma once

#include "PrismCache.h"
#include "PrismModelCache.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

enum class PrismNoteAnalysisStatus
{
    Ready,
    InvalidManifest,
    InvalidInput,
    ModelUnavailable,
    ModelHashMismatch,
    RuntimeError,
    IoError,
    Cancelled
};

/** One timed Basic Pitch note. The confidence is the mean frame activation. */
struct PrismNote
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    int midiNote = 0;
    double frequencyHz = 0.0;
    float confidence = 0.0F;
};

/** The identity and range of one cached stem that PRISM will analyze. */
struct PrismNoteAnalysisInput
{
    std::filesystem::path stemPath;
    std::string stemId;
    std::uint64_t clipStartFrame = 0;
    std::uint64_t clipEndFrame = 0;
};

/**
 * The app owns the note result. Any thread can read copied values.
 *
 * fromCache is true when a matching completed analysis was already present.
 * inferenceMilliseconds is zero for a cache hit. provider names the ONNX
 * Runtime execution provider.
 */
struct PrismNoteAnalysisResult
{
    PrismNoteAnalysisStatus status = PrismNoteAnalysisStatus::IoError;
    std::string error;
    std::filesystem::path modelPath;
    std::filesystem::path cachePath;
    std::string stemSha256;
    std::string modelSha256;
    std::string provider;
    std::uint64_t inferenceMilliseconds = 0;
    bool fromCache = false;
    std::vector<PrismNote> notes;
};

/**
 * Analyzes at most four seconds of one selected cached stem with Basic Pitch.
 *
 * A worker can call this function. The cache must outlive the call. The model
 * and result are pinned by SHA-256. The stem must be a regular file below the
 * cache root. A completed entry is reused only for the exact stem hash, clip
 * range, model hash, and analysis version. Cancellation is checked between
 * windows and terminates an active ONNX call. Audio never leaves the process.
 * Manifest, input, model, runtime, cache, and cancellation failures return a
 * failed result. Refused download permits a verified local model and never opens a network connection.
 */
[[nodiscard]] PrismNoteAnalysisResult analyzePrismStem(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    std::string_view sourceId,
    const PrismNoteAnalysisInput& input,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed);

} // namespace solstice::app
