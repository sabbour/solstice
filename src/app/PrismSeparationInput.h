#pragma once

#include "PrismCache.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace solstice::app {

enum class PrismSeparationInputStatus
{
    Ready,
    InvalidInput,
    IoError,
    Cancelled
};

/** The caller owns a half-open clip range at the cached source sample rate. */
struct PrismSeparationClip
{
    std::uint64_t startFrame = 0;
    std::uint64_t endFrame = 0;
};

/**
 * Owns one bounded 44.1 kHz stereo separation input.
 *
 * A worker can read the buffer and mapping until this value is destroyed.
 * Source ranges use source frames. Converted clip ranges are half-open.
 * Conversion rounds the start down and the end up, then bounds both values to
 * the output buffer. A positive source clip remains positive after conversion.
 */
struct PrismSeparationInput
{
    juce::AudioBuffer<float> audio;
    double sourceSampleRate = 0.0;
    std::uint32_t sourceChannelCount = 0;
    std::uint64_t sourceFrameCount = 0;
    std::uint64_t sourceReadStartFrame = 0;
    std::uint64_t sourceReadEndFrame = 0;
    std::uint64_t sourceClipStartFrame = 0;
    std::uint64_t sourceClipEndFrame = 0;
    std::uint64_t clipStartFrame = 0;
    std::uint64_t clipEndFrame = 0;
};

/** The caller owns the result. A failed result contains no input. */
struct PrismSeparationInputResult
{
    PrismSeparationInputStatus status = PrismSeparationInputStatus::IoError;
    std::string error;
    std::unique_ptr<PrismSeparationInput> input;
};

/**
 * Reads a marked clip and available edge context from a cached PRISM WAV.
 *
 * A worker can call this function with the cooperative cancellation owned by
 * its job. The cache must outlive the call. Clips longer than four seconds,
 * unsupported WAV formats, decode failures, and resource limits return an
 * error. The function performs no inference and does not publish cache entries.
 */
[[nodiscard]] PrismSeparationInputResult preparePrismSeparationInput(
    PrismCache& cache,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation = {});

} // namespace solstice::app
