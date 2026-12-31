#pragma once

#include "PrismCache.h"
#include "PrismLocalImport.h"
#include "PrismProgress.h"
#include "PrismYouTubeAuth.h"
#include "PrismYouTubeSearch.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

/** A caller-owned pin for one installed Windows x64 tool. */
struct PrismYouTubeToolPin {
    std::filesystem::path executable;
    std::string version;
    std::string architecture;
    std::string sha256;
    std::string downloadUrl;
    std::string assetName;
    std::string archiveEntry;
    std::string assetSha256;
    std::string checksumUrl;
    std::string license;
    std::string licenseUrl;
    std::string sourceUrl;
    std::string buildSourceUrl;
};

/** The caller owns all three copied pins. Worker code can inspect them on any thread. */
struct PrismYouTubeToolPins {
    PrismYouTubeToolPin ytDlp;
    PrismYouTubeToolPin deno;
    PrismYouTubeToolPin ffmpeg;
};

/** The caller owns the terminal manifest result and its copied pins. */
enum class PrismYouTubeToolManifestStatus {
    Ready,
    InvalidManifest,
    ToolsUnverified
};

/** The caller owns the result. Worker code can inspect it on any thread. */
struct PrismYouTubeToolManifestResult {
    PrismYouTubeToolManifestStatus status =
        PrismYouTubeToolManifestStatus::InvalidManifest;
    std::string error;
    PrismYouTubeToolPins tools;
};

/** The caller owns the explicit local-bundle request. */
struct PrismYouTubeToolProvisionRequest {
    std::filesystem::path localBundleRoot;
    bool userAuthorized = false;
};

/** The caller owns the terminal provisioning result and its copied pins. */
enum class PrismYouTubeToolProvisionStatus {
    Ready,
    InvalidRequest,
    InvalidManifest,
    InvalidBundle,
    Cancelled,
    TimedOut,
    DownloadError,
    IoError
};

/** The caller owns the result. Worker code can inspect it on any thread. */
struct PrismYouTubeToolProvisionResult {
    PrismYouTubeToolProvisionStatus status =
        PrismYouTubeToolProvisionStatus::IoError;
    std::string error;
    PrismYouTubeToolPins tools;
};

/** The caller owns one bounded HTTPS download request. */
struct PrismYouTubeHttpsRequest {
    std::string url;
    std::uintmax_t maximumBytes = 0;
    std::chrono::steady_clock::time_point deadline;
    // The transport calls this on its worker before the first body bytes if the response gives a length.
    std::function<void(std::uint64_t)> contentLength;
};

/** The caller owns one terminal HTTPS transport result. */
enum class PrismYouTubeHttpsStatus {
    Ready,
    Redirect,
    Cancelled,
    TimedOut,
    SizeLimit,
    InvalidUrl,
    NetworkError
};

/** The caller owns the response metadata. Response bytes arrive in the sink. */
struct PrismYouTubeHttpsResult {
    PrismYouTubeHttpsStatus status =
        PrismYouTubeHttpsStatus::NetworkError;
    unsigned int httpStatus = 0;
    std::string redirectUrl;
    std::string error;
};

/**
 * Tests own the transport. Production code uses streaming WinHTTP.
 *
 * Worker code calls the transport synchronously. It must stream each body byte
 * to the sink, stop on a false sink result, and poll cancellation and deadline.
 */
using PrismYouTubeHttpsTransport = std::function<PrismYouTubeHttpsResult(
    const PrismYouTubeHttpsRequest&,
    const std::function<bool(std::string_view)>&,
    const std::function<bool()>&)>;

/**
 * The caller owns one deduplicated search result and its source flags.
 * YouTube Music can omit the channel and duration. Then channel is empty and
 * durationSeconds is zero.
 */
struct PrismYouTubeCombinedSearchItem {
    std::string videoId;
    std::string title;
    std::string channel;
    double durationSeconds = 0.0;
    bool youtube = false;
    bool youtubeMusic = false;
    // An https://i.ytimg.com/vi/ JPEG URL from yt-dlp, or the hqdefault URL of the video ID.
    std::string thumbnailUrl;
};

/** The caller owns the terminal combined search result and copied items. */
struct PrismYouTubeCombinedSearchResult {
    PrismYouTubeSearchStatus status =
        PrismYouTubeSearchStatus::ProcessError;
    std::vector<PrismYouTubeCombinedSearchItem> items;
    std::string error;
};

/** The caller owns one terminal thumbnail download and its bytes. */
struct PrismYouTubeThumbnailResult {
    PrismYouTubeHttpsStatus status = PrismYouTubeHttpsStatus::NetworkError;
    std::string bytes;
    std::string error;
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
    IoError,
    // YouTube asked for a sign-in, for example as a bot check.
    SignInRequired
};

/** The caller owns the result. Worker code can inspect it on any thread. */
struct PrismYouTubeImportResult {
    PrismYouTubeImportStatus status = PrismYouTubeImportStatus::IoError;
    std::string error;
    std::unique_ptr<PrismLocalSource> source;
};

/**
 * Loads and verifies three explicitly installed PRISM tools.
 *
 * Worker code can call this function. The caller owns the manifest and tool
 * folder. The function performs no download or extraction and writes no file.
 * It rejects incomplete metadata, missing files, and SHA-256 mismatches.
 */
[[nodiscard]] PrismYouTubeToolManifestResult loadPrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& installedToolsRoot);

/**
 * Reads the release metadata of the three tools for the setup instructions.
 *
 * Worker code can call this function. The caller owns the manifest. Ready
 * means that the manifest is complete. Each pin then has an empty executable
 * path, because the function checks no installed file and writes no file.
 */
[[nodiscard]] PrismYouTubeToolManifestResult describePrismYouTubeToolBundle(
    const std::filesystem::path& manifestPath);

/**
 * Loads the active provisioned generation below one private tools root.
 *
 * Worker code can call this function. The caller owns the manifest and tools
 * root. Failure does not change the active generation.
 */
[[nodiscard]] PrismYouTubeToolManifestResult
loadActivePrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot);

/**
 * Atomically activates one verified local tool bundle after explicit authorization.
 *
 * Worker code can call this function. The caller owns the tracked manifest,
 * bundle, and private tools root. The function checks exact release-asset
 * hashes, reads only exact ZIP entries, and checks extracted hashes. A failure
 * leaves the previous active generation intact. A matching active generation
 * is reused without writes. No network request occurs.
 */
[[nodiscard]] PrismYouTubeToolProvisionResult
provisionPrismYouTubeToolsFromLocalBundle(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot,
    const PrismYouTubeToolProvisionRequest& request,
    const std::function<bool()>& cancellation = {});

/**
 * Downloads and atomically activates the pinned PRISM YouTube tools.
 *
 * Worker code can call this function. The caller owns the manifest and private
 * root. A verified active generation is reused. Downloads use bounded HTTPS,
 * trusted redirects, archive hashes, and extracted executable hashes. Failure
 * leaves an earlier active generation intact. The default transport uses
 * WinHTTP without credentials, cookies, or automatic redirects.
 */
[[nodiscard]] PrismYouTubeToolProvisionResult
provisionPrismYouTubeToolsFromNetwork(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot,
    const std::function<bool()>& cancellation = {},
    PrismYouTubeHttpsTransport transport = {},
    const PrismProgress& progress = {});

/**
 * Searches YouTube and YouTube Music, then returns at most six unique videos.
 *
 * Worker code can call this function. The caller owns the verified tools and
 * runner. It starts two bounded no-cookie processes and performs no download.
 * Cancellation stops the active process. Output that is not a JSON entry list
 * returns no items. The function skips entries that are not videos. A video
 * without a channel or duration keeps an empty channel or a zero duration. Each
 * yt-dlp process gets a private TEMP folder beside the pinned yt-dlp file.
 */
[[nodiscard]] PrismYouTubeCombinedSearchResult
searchPrismYouTubeAndMusic(
    const PrismYouTubeToolPins& tools,
    std::string_view query,
    const std::function<bool()>& cancellation = {},
    PrismProcessRunner processRunner = {});

/**
 * Returns a validated video ID from a clean supported YouTube URL.
 *
 * Worker code can call this function. Unsupported hosts, ports, schemes,
 * paths, and invalid video IDs return an empty string.
 */
[[nodiscard]] std::string parsePrismYouTubeUrl(std::string_view text);

/**
 * Returns https://i.ytimg.com/vi/<id>/hqdefault.jpg for a valid video ID.
 *
 * Any thread can call this function. An invalid ID returns an empty string.
 */
[[nodiscard]] std::string prismYouTubeThumbnailUrl(std::string_view videoId);

/**
 * Downloads one search result thumbnail into memory.
 *
 * Worker code calls this function synchronously. Only an HTTPS URL of a .jpg
 * or .jpeg file below /vi/ on i.ytimg.com is accepted. The download allows no redirect, sends
 * no credentials or cookies, stops at 512 KiB or after 10 seconds, and stops
 * on cancellation. It writes no file. Only Ready returns bytes. The caller
 * decodes them.
 */
[[nodiscard]] PrismYouTubeThumbnailResult fetchPrismYouTubeThumbnail(
    std::string_view url,
    const std::function<bool()>& cancellation = {},
    PrismYouTubeHttpsTransport transport = {});

/**
 * Downloads one authorized video as WAV and imports it into the PRISM cache.
 *
 * Worker code calls this function with a private staging root. The cache must
 * outlive the call. All tools must have complete pins and matching SHA-256
 * digests before the process starts. The function uses fixed arguments, no
 * shell, and no browser data. With a saved sign-in in account, yt-dlp gets a
 * checked copy of its cookies in the private temp folder of the process, and
 * the folder is removed when the process stops. Without one, it sends no
 * cookies. When YouTube asks for a sign-in, the result is SignInRequired.
 * Cancellation stops the process tree. Temporary files are removed on every
 * terminal path.
 */
[[nodiscard]] PrismYouTubeImportResult importPrismYouTubeWav(
    PrismCache& cache,
    const std::filesystem::path& privateStagingRoot,
    const PrismYouTubeImportRequest& request,
    const PrismYouTubeToolPins& tools,
    const std::function<bool()>& cancellation = {},
    PrismProcessRunner processRunner = {},
    const PrismYouTubeAccount* account = nullptr,
    const PrismProgress& progress = {});

} // namespace solstice::app
