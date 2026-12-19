#pragma once

#include "PrismCache.h"
#include "PrismLocalImport.h"
#include "PrismYouTubeSearch.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace solstice::app {

/** A caller-owned pin for one installed Windows x64 tool. */
struct PrismYouTubeToolPin {
    std::filesystem::path executable;
    std::string version;
    std::string architecture;
    std::string sha256;
    std::string downloadUrl;
    std::string license;
    std::string sourceUrl;
};

/** The caller owns all three pins. The importer never downloads or replaces them. */
struct PrismYouTubeToolPins {
    PrismYouTubeToolPin ytDlp;
    PrismYouTubeToolPin deno;
    PrismYouTubeToolPin ffmpeg;
};

/** The caller owns the selected media and gives explicit user authorization. */
struct PrismYouTubeImportRequest {
    std::string videoId;
    std::string displayName;
    bool userAuthorized = false;
};

/** The worker owns one terminal result and any imported source data. */
enum class PrismYouTubeImportStatus {
    Ready,
    InvalidRequest,
    ToolsUnverified,
    Cancelled,
    ProcessError,
    InvalidOutput,
    IoError
};

/** The caller owns the result. Worker code can inspect it on any thread. */
struct PrismYouTubeImportResult {
    PrismYouTubeImportStatus status = PrismYouTubeImportStatus::IoError;
    std::string error;
    std::unique_ptr<PrismLocalSource> source;
};

/**
 * Downloads one authorized video as WAV and imports it into the PRISM cache.
 *
 * Worker code calls this function with a private staging root. The cache must
 * outlive the call. All tools must have complete pins and matching SHA-256
 * digests before the process starts. The function uses fixed arguments, no
 * shell, no cookies, and no browser data. Cancellation stops the process tree.
 * Temporary files are removed on every terminal path.
 */
[[nodiscard]] PrismYouTubeImportResult importPrismYouTubeWav(
    PrismCache& cache,
    const std::filesystem::path& privateStagingRoot,
    const PrismYouTubeImportRequest& request,
    const PrismYouTubeToolPins& tools,
    const std::function<bool()>& cancellation = {},
    PrismProcessRunner processRunner = {});

} // namespace solstice::app
