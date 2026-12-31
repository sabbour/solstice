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

/** The Settings menu uses this order. Workers receive a copy for each clip. */
enum class PrismNoteModel { Small, Medium, Large };

/** Returns the fixed Hugging Face terms URL by value. Any thread can call it. Invalid sizes select Large. */
[[nodiscard]] std::string prismNoteTerms(PrismNoteModel model);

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

/** MuScriptor gives no confidence score. PRISM assigns 0.4 to each pitched note. */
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
    PrismNoteModel model = PrismNoteModel::Large;
    PrismProgress progress;
};

/**
 * The app owns the note result. Any thread can read copied values.
 *
 * fromCache is true when a matching completed analysis was already present.
 * inferenceMilliseconds is zero for a cache hit. provider names the CPU.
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
 * Analyzes at most four seconds of a cached mix or stem with the selected MuScriptor model.
 *
 * A worker can call this function. The cache must outlive the call. The model
 * and result are pinned by SHA-256. The stem must be a regular file below the
 * cache root. A completed entry is reused only for the exact stem hash, clip
 * range, model hash, and analysis version. Cancel stops the local CPU worker.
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

/** The store owns the credential name, not the token. Windows Credential
 * Manager owns the saved value. Settings calls these on the message thread.
 * Save borrows the value for this call. Each operation returns false on
 * error. Removing an absent credential succeeds. The worker and the message
 * thread can call needed with a borrowed cache. It treats an unreadable
 * checkpoint or credential as absent. */
struct PrismTokenStore
{
    std::wstring target = L"Solstice.PRISM.HuggingFace";
    [[nodiscard]] bool present() const;
    [[nodiscard]] bool save(std::string_view token) const;
    [[nodiscard]] bool remove() const;
    [[nodiscard]] bool needed(const PrismCache& cache, PrismNoteModel model = PrismNoteModel::Large) const;
};

} // namespace solstice::app
