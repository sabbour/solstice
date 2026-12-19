#pragma once

#include "SafeProcess.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

/** The caller owns the value. Code on any worker thread can inspect it. */
enum class PrismYouTubeSearchStatus {
    Ready,
    InvalidQuery,
    Cancelled,
    ProcessError,
    InvalidOutput
};

/** The caller owns one validated search result. */
struct PrismYouTubeSearchItem {
    std::string videoId;
    std::string title;
    std::string channel;
    double durationSeconds = 0.0;
};

/** The caller owns the result and its copied text. */
struct PrismYouTubeSearchResult {
    PrismYouTubeSearchStatus status = PrismYouTubeSearchStatus::ProcessError;
    std::vector<PrismYouTubeSearchItem> items;
    std::string error;
};

/** Tests own the runner. Worker code calls it with copied request data. */
using PrismProcessRunner = std::function<
    win::ProcessResult(const win::ProcessRequest&, const std::function<bool()>&)>;

/**
 * Runs one bounded official yt-dlp search with a pinned Deno runtime.
 *
 * The owner provides trusted tool paths. Worker code calls search and owns the
 * result. The class starts no background work and performs no downloads.
 * Cancellation interrupts the child process tree. Invalid or unbounded output
 * returns no results. No cookie or account arguments enter the process.
 */
class PrismYouTubeSearch final
{
public:
    /**
     * The caller owns the tool paths and runner.
     *
     * Construction performs no I/O. The default runner uses the safe Windows
     * process wrapper. Tests can inject a process without a network call.
     */
    PrismYouTubeSearch(
        std::filesystem::path ytDlpPath,
        std::filesystem::path denoPath,
        PrismProcessRunner runner = {});
    /** Worker code calls this function with a bounded search query. */
    [[nodiscard]] PrismYouTubeSearchResult search(
        std::string_view query,
        const std::function<bool()>& cancellation = {}) const;

    /**
     * Returns a watch URL for one validated ID.
     *
     * Worker code can call. An invalid ID returns an empty string.
     */
    [[nodiscard]] static std::string watchUrl(std::string_view videoId);

private:
    std::filesystem::path ytDlpPath_;
    std::filesystem::path denoPath_;
    PrismProcessRunner runner_;
};

} // namespace solstice::app
