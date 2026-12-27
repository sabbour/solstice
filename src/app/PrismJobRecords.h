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

/**
 * The inputs of one clip separation that a retry needs. sourceId is the
 * cached source ID, 64 uppercase hex characters. start and end are the clip
 * range in source frames, with start less than end. model is the SHA-256 of
 * the pinned model, 64 lowercase hex characters. recipe is
 * prismSeparationRecipe, 1 to 16 lowercase letters and digits. The record
 * holds no path, file name, audio, or preset. A value type. Any thread can
 * copy it.
 */
struct PrismSeparationRetry
{
    std::string sourceId;
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::string model;
    std::string recipe;

    /** Returns true when each field has the form above. It does no I/O. */
    [[nodiscard]] bool valid() const;
};

/** One separation that stopped when its owner process exited. name is the record file name. */
struct PrismInterruptedJob
{
    std::string name;
    // The inputs of a version 2 record. A version 1 record has none, so its row shows without Retry.
    std::optional<PrismSeparationRetry> retry;
};

/**
 * Keeps one record file for each PRISM clip separation below root/jobs, so a
 * restart can show a separation that stopped when its process closed.
 *
 * More than one Solstice process can use the same root. Each record file name
 * holds its owner identity and a process-wide number, so a process never
 * writes or removes a record of another live process. A version 1 record
 * holds a fixed job label and the owner identity. A version 2 record holds
 * the fixed label and a PrismSeparationRetry, and its owner is the identity
 * in its file name, so a rename gives the record to a new owner. No record
 * holds audio, a preset, a path, a source name, or search text.
 *
 * The PRISM controller owns the object and must destroy it after the job
 * runner. Construction starts one record thread when root is not empty.
 * reserveSeparation, clear, scan, and takeScan run on the message thread.
 * write and claim run on the separation worker. The record thread removes
 * records and reads the folder in the order of the calls. Destruction
 * finishes each queued removal and scan, then joins the thread. Failures
 * leave the files as they are and are not reported, because a missing record
 * only hides an Interrupted row.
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
     * separation starts. With a valid retry, it writes a version 2 record.
     * Otherwise it writes a version 1 record. It never replaces a file. It
     * returns false when the name is empty or the write fails.
     */
    bool write(const std::string& name, const std::optional<PrismSeparationRetry>& retry = std::nullopt);
    /**
     * Renames the record from to the record name to in the same folder. It
     * opens the record without sharing and renames it through that handle.
     * The rename is atomic and never replaces a file, so when two processes
     * claim one record, only one call returns true. A worker calls it before a
     * retry starts. It returns false when a name is not a record name or
     * Windows refuses the open or the rename, for example because another
     * process claimed the record first.
     */
    [[nodiscard]] bool claim(const std::string& from, const std::string& to) const;
    /** Queues the removal of one record file. An empty name or a missing file does nothing. */
    void clear(std::string name);
    /**
     * Queues the removal of each version 2 record of the source sourceId whose
     * owner has exited. The PRISM controller calls it on the message thread
     * when the user removes a source and its jobs have stopped. It reads and
     * removes only exact records. It leaves version 1 records, which have no
     * source, and each record of a running owner or of an owner that Windows
     * cannot check. An invalid source ID does nothing.
     */
    void clearSource(std::string sourceId);
    /**
     * Queues one read of the folder. The read finds the newest separation
     * record whose owner has exited. It reads only files with the exact
     * ASCII record name and at most 320 bytes of the exact text of record
     * version 1 or 2. It leaves each other file, each record of a running
     * owner, and each record of an owner that Windows cannot check, and it
     * changes no file.
     */
    void scan();
    /** Returns the result of the last scan once, or nothing while the scan runs. */
    [[nodiscard]] std::optional<std::optional<PrismInterruptedJob>> takeScan();

private:
    void post(std::function<void()> task);
    void run();
    std::optional<PrismInterruptedJob> findInterrupted() const;
    void removeSourceRecords(const std::string& sourceId) const;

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
