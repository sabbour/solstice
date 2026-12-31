#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace solstice::win {

/**
 * The caller owns the launch data. A process reads a copy of each argument.
 *
 * Each environment pair replaces or adds one variable in the copy of the parent
 * environment that the child gets. The match on the name ignores case.
 */
struct ProcessRequest {
    std::filesystem::path executable;
    std::vector<std::wstring> arguments;
    std::vector<std::pair<std::wstring, std::wstring>> environment;
    std::chrono::milliseconds timeout { std::chrono::seconds(30) };
    std::size_t maximumOutputBytes = 256 * 1024;
    // Starts the process at below-normal priority, so long CPU work leaves time for live audio and the UI.
    bool belowNormalPriority = false;
    // A nonzero value limits the committed memory of each process in the tree. Windows stops an allocation above it.
    std::uint64_t memoryLimitBytes = 0;
    // Optional worker callback for complete lines from either pipe. Borrow the line for this call. Do not throw.
    std::function<void(std::string_view)> onLine;
};

/** The caller owns the value. Code on any worker thread can inspect it. */
enum class ProcessStatus {
    Completed,
    LaunchError,
    TimedOut,
    Cancelled,
    OutputLimit,
    IoError
};

/**
 * The caller owns the bounded output copy.
 *
 * Worker code can call runProcess. Launch and wait errors return LaunchError or
 * IoError. A nonzero child exit code returns Completed with that exit code.
 */
struct ProcessResult {
    ProcessStatus status = ProcessStatus::IoError;
    std::uint32_t exitCode = 0;
    std::string output;
    std::string errorOutput;
    std::string error;
};

/**
 * Starts one executable without a shell and waits for its process tree.
 *
 * The caller owns request and cancellation. Worker code can call this
 * function. Timeout, cancellation, or output limits kill the process tree.
 * Child output stays within the request limit for each stream.
 */
[[nodiscard]] ProcessResult runProcess(
    const ProcessRequest& request,
    const std::function<bool()>& cancellation = {});

/**
 * Completes a process status after the last pipe drain.
 *
 * Code on any worker thread can call this function. It cannot fail. Output
 * overflow changes Completed to OutputLimit. Other terminal states stay intact.
 */
[[nodiscard]] ProcessStatus completeProcessStatus(
    ProcessStatus status,
    bool outputLimit,
    bool errorLimit) noexcept;

} // namespace solstice::win
