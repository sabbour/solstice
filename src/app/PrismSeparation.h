#pragma once

#include "PrismCache.h"
#include "PrismSeparationInput.h"

#include <array>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace solstice::app {

enum class PrismSeparationStatus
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

/** The app owns the result. Worker code can read the paths on any thread. */
struct PrismSeparationResult
{
    PrismSeparationStatus status = PrismSeparationStatus::IoError;
    std::string error;
    std::filesystem::path modelPath;
    // The order is Drums, Bass, Other, Vocals, Guitar, and Piano, as in prismStemNames.
    std::array<std::filesystem::path, 6> stems;
};

/** The display names of the six stems in result order. Any thread can read them. */
inline constexpr std::array<std::string_view, 6> prismStemNames {
    "Drums", "Bass", "Other", "Vocals", "Guitar", "Piano"
};

/**
 * Downloads and verifies the pinned HTDemucs model below the PRISM cache.
 *
 * Worker code can call this function. The cache must outlive the call. A valid
 * cached model is reused. The function stages, hashes, then atomically publishes
 * a new model. Download, manifest, hash, and cancellation failures return an
 * error without activating an invalid file.
 */
[[nodiscard]] PrismSeparationResult ensurePrismSeparationModel(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation = {});

/**
 * Runs pinned CPU HTDemucs separation and publishes six aligned WAV files.
 *
 * Worker code can call this function. The cache must outlive the call. The
 * input is prepared at 44.1 kHz and limited to one model window. Each output
 * uses the marked clip rate, channel count, and frame count. A completed
 * cache entry is reused. The cancellation is also polled on a helper thread
 * during the inference call, so it must be safe to call from any thread.
 * ONNX Runtime then stops that call. A job that is
 * cancelled before its completion marker returns Cancelled. The output step
 * checks the cancellation before each stem and before the marker, so readers
 * ignore the clip, and an earlier complete entry stays unchanged. Model,
 * runtime, cancellation, and publication errors return a result without six
 * output files marked as complete.
 */
[[nodiscard]] PrismSeparationResult separatePrismClip(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation = {});

} // namespace solstice::app
