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
    std::string assetName;
    std::string archiveEntry;
    std::string assetSha256;
    std::string checksumUrl;
    std::string license;
    std::string licenseUrl;
    std::string sourceUrl;
    std::string buildSourceUrl;
};

/** The caller owns all three pins. The importer never downloads or replaces them. */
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
    IoError
};

/** The caller owns the result. Worker code can inspect it on any thread. */
struct PrismYouTubeToolProvisionResult {
    PrismYouTubeToolProvisionStatus status =
        PrismYouTubeToolProvisionStatus::IoError;
    std::string error;
    PrismYouTubeToolPins tools;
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
