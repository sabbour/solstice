#pragma once

#include "PrismCache.h"
#include "PrismJobRunner.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

enum class PrismLocalImportStatus {
    Ready,
    InvalidInput,
    IoError,
    Cancelled
};

/** The caller owns one waveform bucket. Code on any thread can read the values. */
struct PrismWaveformPoint {
    float minimum = 0.0F;
    float maximum = 0.0F;
};

/** The caller owns the source data. The cache owns files that outlive this value. */
struct PrismLocalSource {
    std::string sourceId;
    std::string displayName;
    std::filesystem::path audioPath;
    double sampleRate = 0.0;
    std::uint32_t channels = 0;
    std::uint64_t frameCount = 0;
    std::vector<PrismWaveformPoint> waveform;
};

/** The caller owns one import result. Workers publish results for the app thread. */
struct PrismLocalImportResult {
    std::uint64_t jobId = 0;
    PrismLocalImportStatus status = PrismLocalImportStatus::IoError;
    std::string error;
    std::unique_ptr<PrismLocalSource> source;
};

/**
 * Imports one WAV file into the PRISM cache.
 *
 * A worker can call this function with owned paths and a cooperative
 * cancellation function. The cache must outlive the call. Decode and I/O errors
 * return a result. The function never publishes a job update.
 */
[[nodiscard]] PrismLocalImportResult importPrismWavFile(
    PrismCache& cache,
    const std::filesystem::path& source,
    std::string displayName,
    const std::function<bool()>& cancellation = {});

/**
 * Reads one completed source record from the PRISM cache.
 *
 * A worker can call this function with a cooperative cancellation function.
 * The cache must outlive the call. The caller owns the result. Missing or
 * invalid records return a failed result.
 */
[[nodiscard]] PrismLocalImportResult readPrismCachedSource(
    PrismCache& cache,
    std::string_view sourceId,
    const std::function<bool()>& cancellation = {});

/**
 * Imports local WAV files and reopens completed cache records.
 *
 * The app owns the importer, cache, and runner. The runner and cache must
 * outlive the importer. The app thread submits, cancels, and drains results.
 * Workers read bounded audio blocks and never call the UI. Decode and I/O errors
 * return a result. Destruction cancels pending work and waits for active work.
 */
class PrismLocalImporter final
{
public:
    /** Construction performs no I/O and cannot fail. Both references stay valid. */
    PrismLocalImporter(PrismCache& cache, PrismJobRunner& runner);
    /** Cancellation is cooperative. An unresponsive job can delay destruction. */
    ~PrismLocalImporter();

    PrismLocalImporter(const PrismLocalImporter&) = delete;
    PrismLocalImporter& operator=(const PrismLocalImporter&) = delete;

    /** Submits one local WAV. The app thread receives a nonzero job ID. */
    [[nodiscard]] std::uint64_t import(const std::filesystem::path& source);
    /** Submits a cache reopen. The app thread receives a nonzero job ID. */
    [[nodiscard]] std::uint64_t reopen(std::string_view sourceId);
    /** The app thread cancels one submitted job. A completed ID changes nothing. */
    void cancel(std::uint64_t jobId);
    /** The app thread drains at most limit owned results. */
    [[nodiscard]] std::vector<PrismLocalImportResult> drainResults(std::size_t limit);

private:
    struct State;
    std::shared_ptr<State> state_;
};

} // namespace solstice::app
