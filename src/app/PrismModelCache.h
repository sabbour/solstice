#pragma once

#include "PrismCache.h"
#include "PrismProgress.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace solstice::app {

/** The caller owns the values of one verified model or runtime file. */
struct PrismModelPin
{
    std::string id;
    std::string version;
    std::string fileName;
    std::string url;
    std::string sha256;
    std::uint64_t sizeBytes = 0;
    std::string packageName; // Empty for files outside a Python package index.
};

enum class PrismModelInstallStatus
{
    Ready,
    InvalidPin,
    Unavailable,
    HashMismatch,
    IoError,
    Cancelled
};

/** The caller owns the installed model path and error. Any thread can read it. */
struct PrismModelInstallResult
{
    PrismModelInstallStatus status = PrismModelInstallStatus::IoError;
    std::string error;
    std::filesystem::path path;
};

enum class PrismModelDownload
{
    Allowed,
    Refused
};

/**
 * Optional worker-thread test hooks. Production leaves them empty. A test can
 * supply the URL that a redirect selected, a package index or config path, or
 * an HTTPS transfer. The transfer calls its sink with response bytes and
 * returns false with a reason on failure.
 */
struct PrismModelDownloadTestHooks
{
    std::function<std::string()> requestUrl;
    std::function<std::string()> packageIndex;
    std::function<bool(const std::string&, const std::function<bool(std::string_view)>&, std::string&)> transfer;
    std::filesystem::path packageConfig;
};

/**
 * Downloads and verifies one pinned model below the PRISM cache.
 *
 * Worker code can call this function. The cache must outlive the call. A valid
 * cached model is reused. A new model is staged, size-checked, hashed, and
 * atomically published. Download, pin, hash, I/O, and cancellation failures
 * leave no newly activated model. A download error names the server and
 * explains DNS, TLS, timeout, connection, and HTTP failures. A wheel with a
 * package name can use the configured Python package index when its pinned
 * source fails. It keeps the same filename, size, hash, and cache path.
 * With download Refused, a missing or invalid model returns Unavailable without
 * a request.
 */
[[nodiscard]] PrismModelInstallResult ensurePrismModel(
    PrismCache& cache,
    const PrismModelPin& pin,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed,
    const PrismModelDownloadTestHooks& test = {},
    const PrismProgress& progress = {},
    std::string item = {});

} // namespace solstice::app
