#pragma once

#include "PrismCache.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

enum class PrismSeparationOutputStatus
{
    Ready,
    EncodeError,
    IoError,
    Cancelled
};

/** The caller owns the result. Any thread can read it. */
struct PrismSeparationOutputResult
{
    PrismSeparationOutputStatus status = PrismSeparationOutputStatus::IoError;
    std::string error;
};

/**
 * Encodes and publishes the stems of one clip, then the completion marker.
 *
 * Worker code can call this function. The cache must outlive the call. encode
 * returns the WAV bytes of one stem index, or an empty string on failure. The
 * function checks the cancellation before each stem and before the marker. A
 * cancel before the marker returns Cancelled and does not publish the marker,
 * so readers ignore the clip. The cache never replaces an existing file, so a
 * cancel leaves an earlier complete entry unchanged. A stem that exists from an
 * earlier run counts as published.
 */
[[nodiscard]] PrismSeparationOutputResult publishPrismSeparationOutput(
    PrismCache& cache,
    const std::vector<std::filesystem::path>& stems,
    const std::filesystem::path& completed,
    std::string_view metadata,
    const std::function<std::string(std::size_t)>& encode,
    const std::function<bool()>& cancellation = {});

} // namespace solstice::app
