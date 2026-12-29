#pragma once

#include "LaunchArguments.h"
#include "PrismController.h"
#include "Win.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace solstice::app
{
/** The application owns these callbacks; a worker calls them for one command. Empty callbacks fail the command. */
struct PrismHeadlessServices
{
    PrismSeparator separate;
    PrismNoteAnalyzer analyze;
    PrismStemChooser choose;
    PrismJointMatchers match;
    std::function<PrismJointModel(const std::function<bool()>&)> model;
    std::function<std::vector<std::filesystem::path>(const std::filesystem::path&)> factory;
    std::function<PrismJointModel(const std::function<bool()>&)> scratchModel;
    std::function<std::optional<PrismFieldMatchResult>(const PrismFieldMatchRequest&, const PrismJointModel&,
        const PrismCandidateRenderer&, const std::function<bool()>&, const std::function<bool()>&,
        const PrismMatchProgress&)> scratch;
};

/** One owned command result. Any thread can read it. The code is the process exit code. */
struct PrismHeadlessResult
{
    int code = 1;
    std::string json;
};

/** Reads the help text. Any thread can call it; it cannot fail. */
[[nodiscard]] std::string prismHeadlessHelp();

/** Returns true when an output would replace an input or cache content. Any thread can call it. */
[[nodiscard]] bool prismHeadlessOutputConflicts(
    const PrismLaunchArguments& command, const std::filesystem::path& cacheRoot = {});

/** Scans the production factory preset library on a worker. The caller owns the paths; missing roots return no paths. */
[[nodiscard]] std::vector<std::filesystem::path> prismHeadlessFactory(const std::filesystem::path& root);

/**
 * Runs the production PRISM operations without UI. A worker calls it once, with a cache that outlives the call.
 * The command owns its inputs and result. Cancellation is cooperative. Errors return a result and never throw
 * for workflow failures. The command never writes a factory preset or an existing candidate. The optional steady
 * clock lets tests advance match time without sleeping; it must not go backwards.
 */
[[nodiscard]] PrismHeadlessResult runPrismHeadless(
    const PrismLaunchArguments& command, PrismCache& cache, const PrismHeadlessServices& services,
    const std::function<bool()>& cancelled = {},
    const std::function<std::chrono::steady_clock::time_point()>& clock = std::chrono::steady_clock::now);

/**
 * Writes the owned JSON to stdout and, if supplied, to the output file. The message thread can call it.
 * A failed output write returns 1; a cache target returns 2 and writes only to stdout. It never replaces an existing file.
 */
[[nodiscard]] int publishPrismHeadless(const PrismHeadlessResult& result, const std::filesystem::path& output,
                                       const std::filesystem::path& cacheRoot = {});

/**
 * Creates a new output file atomically. The caller owns the bytes and path. Any thread can call it.
 * The optional hook runs after staging and before publication, so tests can create a competing destination.
 * An existing destination is never replaced. Failures remove this call's staged file and return the native error.
 */
[[nodiscard]] win::WinResult publishPrismHeadlessOutput(
    const std::filesystem::path& output, std::string_view bytes,
    const std::function<void()>& beforePublish = {});
} // namespace solstice::app
