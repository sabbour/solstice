#pragma once

#include "PrismCache.h"
#include "PrismSeparationInput.h"

#include <array>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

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
    // The stems in model order. Each file name without its extension is the stem ID. HTDemucs gives the six stems of
    // prismStemNames.
    std::vector<std::filesystem::path> stems;
};

/** The display names of the six HTDemucs stems in result order. Any thread can read them. */
inline constexpr std::array<std::string_view, 6> prismStemNames {
    "Drums", "Bass", "Other", "Vocals", "Guitar", "Piano"
};

/**
 * Returns the display name of a stem ID, for example "Acoustic guitar" for
 * "ac_guitar". An unknown ID returns the ID with its first letter in upper
 * case. Any thread can call it.
 */
[[nodiscard]] std::string prismStemDisplayName(std::string_view id);

/**
 * The version of the clip cache folder and completion marker that
 * separatePrismClip writes. A job record keeps it, so a retry can refuse
 * stems of another layout. Any thread can read it.
 */
inline constexpr std::string_view prismSeparationRecipe { "v1" };

/**
 * Returns the SHA-256 of the pinned HTDemucs model in lowercase hex. It reads
 * only the manifest and never the model. Worker code can call it. An invalid
 * manifest returns an empty string.
 */
[[nodiscard]] std::string prismSeparationModelId(const std::filesystem::path& manifestPath);

/** Controls model download after the local model check. Any thread can read it. */
enum class PrismModelDownload
{
    Allowed,
    Refused
};

/**
 * Downloads and verifies the pinned HTDemucs model below the PRISM cache.
 *
 * Worker code can call this function. The cache must outlive the call. A valid
 * cached model is reused. The function stages, hashes, then atomically publishes
 * a new model. Download, manifest, hash, and cancellation failures return an
 * error without activating an invalid file. With download Refused, a missing
 * or invalid model returns ModelUnavailable and the function opens no network
 * connection. Tests use Refused, so a fault never starts a download.
 */
[[nodiscard]] PrismSeparationResult ensurePrismSeparationModel(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed);

/**
 * Runs pinned CPU HTDemucs separation and publishes six aligned WAV files.
 *
 * Worker code can call this function. The cache must outlive the call. The
 * input is prepared at 44.1 kHz and limited to one model window. Each output
 * uses the marked clip rate, two channels, and frame count. The function
 * checks the cache before the model. A completion marker with the exact
 * metadata of this pin and clip, and six stems whose WAV headers give the
 * clip rate, two channels, and frame count as 32-bit float, return Ready
 * before the model is hashed, loaded, or downloaded. modelPath then stays
 * empty. The check reads only the stem headers. Another marker, or a stem
 * that is missing or does not match, returns InvalidInput with no inference
 * and no write, because the cache never replaces a file. download goes to
 * ensurePrismSeparationModel. The cancellation is also polled on a helper thread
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
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed);

/**
 * Receives the progress of a separation job: the completed fraction from 0 to 1
 * and the stage, for example "Downloading DeFormer". A negative fraction means
 * that the stage gives no fraction. The job worker calls it, so it must be safe
 * to call from any thread.
 */
using PrismProgress = std::function<void(double fraction, std::string_view stage)>;

/**
 * Makes a separation model ready and returns its path in modelPath. A job
 * worker calls it only when the clip has no complete cache entry. It must
 * return Cancelled soon after the cancellation turns true.
 */
using PrismModelPreparation = std::function<PrismSeparationResult(const std::function<bool()>& cancellation)>;

/**
 * Runs one model on a prepared clip. A job worker calls it after the
 * preparation. model is the modelPath of the preparation. The function fills
 * one stereo buffer for each stem ID of separatePrismClipWith, in that order,
 * each with the frame count of input.audio at 44.1 kHz, and returns Ready. Any other status stops the
 * separation and publishes nothing. It must return Cancelled soon after the
 * cancellation turns true.
 */
using PrismClipInference = std::function<PrismSeparationResult(
    const std::filesystem::path& model, const PrismSeparationInput& input,
    std::vector<juce::AudioBuffer<float>>& stems, const std::function<bool()>& cancellation)>;

/**
 * Separates one clip with any model and publishes six aligned WAV files.
 *
 * Worker code can call this function. The cache must outlive the call.
 * modelSha256 is the hash of the model in hex. The clip folder uses its first
 * 12 digits, and the completion marker records it, so two models never share
 * stems. stemIds names the stems in model order. Each stem file has its ID as
 * its name. The function prepares the input, then checks the cache as
 * separatePrismClip does. A complete entry returns Ready without prepare or
 * infer. Otherwise it calls prepare, then infer, then restores the clip rate,
 * trims the context, and publishes the stems and the marker. An invalid hash
 * or an empty function returns InvalidManifest. Errors and cancellation from
 * prepare and infer return unchanged and publish nothing.
 */
[[nodiscard]] PrismSeparationResult separatePrismClipWith(
    PrismCache& cache,
    std::string_view modelSha256,
    const std::vector<std::string>& stemIds,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const PrismModelPreparation& prepare,
    const PrismClipInference& infer,
    const std::function<bool()>& cancellation = {});

} // namespace solstice::app
