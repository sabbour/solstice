#pragma once

#include "PrismCache.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace solstice::app {

/** Values of one verified, manifest-pinned ONNX model. */
struct PrismModelPin
{
    std::string id;
    std::string version;
    std::string fileName;
    std::string url;
    std::string sha256;
    std::uint64_t sizeBytes = 0;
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
 * Downloads and verifies one pinned model below the PRISM cache.
 *
 * Worker code can call this function. The cache must outlive the call. A valid
 * cached model is reused. A new model is staged, size-checked, hashed, and
 * atomically published. Download, pin, hash, I/O, and cancellation failures
 * leave no newly activated model. A download error names the server and
 * explains DNS, TLS, timeout, connection, and HTTP failures. With download
 * Refused, a missing or invalid model returns Unavailable without a request.
 */
[[nodiscard]] PrismModelInstallResult ensurePrismModel(
    PrismCache& cache,
    const PrismModelPin& pin,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed);

} // namespace solstice::app
