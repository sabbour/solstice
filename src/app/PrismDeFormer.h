#pragma once

#include "PrismCache.h"
#include "PrismSeparation.h"
#include "PrismYouTubeSearch.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

/** Installs the private Python runtime for note analysis. The worker borrows
 * the cache and cancellation callback until return. On success modelPath
 * gives the runtime folder. Missing files, failed checks and cancellation
 * return an error status without activating an incomplete runtime. */
[[nodiscard]] PrismSeparationResult ensurePrismNoteRuntime(
    PrismCache& cache, const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation, PrismModelDownload download, const PrismProgress& progress = {});

/** The display name of the DeFormer separator. Any thread can read it. */
inline constexpr std::string_view prismDeFormerName { "DeFormer" };

/** The frames of one DeFormer window at 44.1 kHz. Any thread can read it. */
inline constexpr std::uint64_t prismDeFormerWindowFrames = 176400;

/** The IDs of the 12 DeFormer stems in model order. Any thread can read them. */
inline constexpr std::array<std::string_view, 12> prismDeFormerStemIds {
    "drums", "bass", "vocals", "piano", "ac_guitar", "e_guitar",
    "wind", "pitched_perc", "keys", "sitar", "sfx", "strings"
};

/**
 * Returns the SHA-256 of the pinned DeFormer checkpoint in lowercase hex. It
 * reads only the runtime manifest. Any thread can call it. An invalid manifest
 * returns an empty string.
 */
[[nodiscard]] std::string prismDeFormerModelId(const std::filesystem::path& manifestPath);

/**
 * Returns the first frame of the DeFormer window in a prepared input of
 * frames frames. The window has prismDeFormerWindowFrames frames and has its
 * center at the center of the half-open clip, within the input. A shorter
 * input starts at 0. Any thread can call it. It cannot fail.
 */
[[nodiscard]] std::uint64_t prismDeFormerWindowStart(
    std::uint64_t frames, std::uint64_t clipStart, std::uint64_t clipEnd) noexcept;

/**
 * Copies the 12 DeFormer stems of one window into 12 stem buffers.
 *
 * Any thread can call it. stems holds 12 stems in DeFormer order, each with
 * two channels of windowFrames samples. Each output has two channels and
 * frames samples. The window goes to the output at windowStart, and the other
 * samples are zero. It returns false if the sizes do not fit or a sample is
 * not finite.
 */
[[nodiscard]] bool placePrismDeFormerStems(
    const float* stems, std::uint64_t windowFrames, std::uint64_t windowStart, std::uint64_t frames,
    std::vector<juce::AudioBuffer<float>>& output);

/**
 * Downloads and installs the pinned DeFormer runtime below the PRISM cache.
 *
 * Worker code can call this function. The cache must outlive the call. A
 * runtime whose active.json marker matches the manifest returns Ready with no
 * network request. Wheel URL changes alone keep it ready. Otherwise each
 * pinned file downloads with ensurePrismModel, Python and the wheels unpack in
 * a staging folder, and a smoke start of the private Python must pass before
 * the folder becomes active. The marker goes last.
 * modelPath of a Ready result is the runtime folder. With download Refused, a
 * missing runtime returns ModelUnavailable. Download, hash, unpack, and smoke
 * failures leave no active runtime and return an error. A download error names
 * the pinned file and the server. Files that downloaded stay in the cache, so a
 * later call gets only the missing files. progress gets the
 * downloaded fraction of the pinned bytes after each file. Tests can give a
 * runner, so no process starts.
 */
[[nodiscard]] PrismSeparationResult ensurePrismDeFormerRuntime(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed,
    PrismProcessRunner runner = {},
    const PrismProgress& progress = {});

/**
 * Separates one clip with DeFormer-S in a worker process and publishes 12 stems.
 *
 * Worker code can call this function. The cache must outlive the call. The
 * function uses separatePrismClipWith with the checkpoint hash and
 * prismDeFormerStemIds, so a complete entry returns at once. progress gets the
 * download and then the fraction of the model that the worker completed. Otherwise it makes the runtime ready, checks for 18
 * GiB of available memory, and runs workerScript with the private Python at
 * below-normal priority, with all logical CPUs except two and a 24 GiB memory
 * limit. Cancellation stops the process tree. A process error, a time-out of
 * two hours, or output of a wrong size returns RuntimeError with the reason.
 * Tests can give a runner, so no process starts.
 */
[[nodiscard]] PrismSeparationResult separatePrismClipWithDeFormer(
    PrismCache& cache,
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& workerScript,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation = {},
    PrismModelDownload download = PrismModelDownload::Allowed,
    PrismProcessRunner runner = {},
    const PrismProgress& progress = {});

} // namespace solstice::app
