#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace solstice::win
{

class RuntimeLog;

/**
 * Starts the external crash helper and installs process fault handlers.
 *
 * The app owns one value. Construct and stop it on the message thread before
 * plugin load and after all workers stop. Application operations continue
 * when the helper fails.
 */
class CrashMonitor final
{
public:
    CrashMonitor(const std::filesystem::path& helper,
                 const std::filesystem::path& logDirectory,
                 const RuntimeLog& log);
    ~CrashMonitor();

    CrashMonitor(const CrashMonitor&) = delete;
    CrashMonitor& operator=(const CrashMonitor&) = delete;

    /** Stops the helper and restores the previous fatal handlers. */
    void stop();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * Sets the active plugin operation for the current host thread.
 *
 * The message thread calls the two functions immediately before and after a
 * plugin state call. They do no allocation, locking, or I/O.
 */
void setHostCrashContext(std::uint64_t operationId, std::string_view step);

/** Clears the active plugin operation on the current host thread. */
void clearHostCrashContext();

} // namespace solstice::win
