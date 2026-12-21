#pragma once

#include "PrismCache.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace solstice::app {

/**
 * The process that owns a PRISM job record. processId and started, the
 * process creation time as a Windows FILETIME value, identify one process
 * also when Windows gives its ID to a later process. Zero values mean that
 * the owner is not known. A value type. Any thread can copy it.
 */
struct PrismJobOwner
{
    std::uint32_t processId = 0;
    std::uint64_t started = 0;

    [[nodiscard]] bool known() const noexcept { return processId != 0 && started != 0; }
    [[nodiscard]] bool operator==(const PrismJobOwner& other) const noexcept
    {
        return processId == other.processId && started == other.started;
    }
    [[nodiscard]] bool operator!=(const PrismJobOwner& other) const noexcept { return !(*this == other); }
};

/**
 * Returns the owner identity of this process. Any thread can call it. If
 * Windows does not give the creation time, the result is not known.
 */
[[nodiscard]] PrismJobOwner currentPrismJobOwner();

enum class PrismJobOwnerState
{
    Running,
    Exited,
    Unknown
};

/**
 * Asks Windows if the owner process still runs. Any thread can call it.
 * Exited means that no process has the ID, that the process with the ID
 * started at another time, or that the process exited. Unknown means that
 * Windows refused the query or that the owner is not known.
 */
[[nodiscard]] PrismJobOwnerState prismJobOwnerState(const PrismJobOwner& owner);

/** One separation that stopped when its owner process exited. name is the record file name. */
struct PrismInterruptedJob
{
    std::string name;
};

/**
 * Keeps one record file for each PRISM clip separation below root/jobs, so a
 * restart can show a separation that stopped when its process closed.
 *
 * More than one Solstice process can use the same root. Each record file name
 * holds its owner identity and a process-wide number, so a process never
 * writes or removes a record of another live process. A record holds a fixed
 * job label and the owner identity. It holds no audio, preset, source name,
 * or search text.
 *
 * The PRISM controller owns the object and must destroy it after the job
 * runner. Construction starts one record thread when root is not empty.
 * reserveSeparation, clear, scan, and takeScan run on the message thread.
 * write runs on the separation worker. The record thread removes records and
 * reads the folder in the order of the calls. Destruction finishes each
 * queued removal and scan, then joins the thread. Failures leave the files as
 * they are and are not reported, because a missing record only hides an
 * Interrupted row.
 */
class PrismJobRecords final
{
public:
    /** The fixed label of a separation record and of its Interrupted row. */
    static constexpr std::string_view separationLabel { "Separating a clip" };

    /** Uses owner for the records of this object. With an empty root, every call does nothing. */
    PrismJobRecords(std::filesystem::path root, PrismJobOwner owner);
    ~PrismJobRecords();

    PrismJobRecords(const PrismJobRecords&) = delete;
    PrismJobRecords& operator=(const PrismJobRecords&) = delete;

    /** Returns a new record file name for one separation. It does no I/O. An unknown owner gives an empty name. */
    [[nodiscard]] std::string reserveSeparation();
    /**
     * Publishes the record with that name. A worker calls it before the
     * separation starts. It never replaces a file. It returns false when the
     * name is empty or the write fails.
     */
    bool write(const std::string& name);
    /** Queues the removal of one record file. An empty name or a missing file does nothing. */
    void clear(std::string name);
    /**
     * Queues one read of the folder. The read finds the newest separation
     * record whose owner has exited. It leaves each
     * record of a running owner, of an owner that Windows cannot check, and
     * each record that it cannot read.
     */
    void scan();
    /** Returns the result of the last scan once, or nothing while the scan runs. */
    [[nodiscard]] std::optional<std::optional<PrismInterruptedJob>> takeScan();

private:
    void post(std::function<void()> task);
    void run();
    std::optional<PrismInterruptedJob> findInterrupted() const;

    PrismCache cache_;
    PrismJobOwner owner_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    std::optional<std::optional<PrismInterruptedJob>> scanned_;
    bool stopping_ = false;
    std::thread thread_;
};

} // namespace solstice::app
