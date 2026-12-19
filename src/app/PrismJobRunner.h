#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::app {

/** A shared cancellation flag. The runner owns its lifetime. Workers can read it. */
class PrismJobCancellation final
{
public:
    /** Code on a job worker can call. Failure is impossible. */
    [[nodiscard]] bool requested() const noexcept;

private:
    friend class PrismJobRunner;
    struct State;
    explicit PrismJobCancellation(std::shared_ptr<State> state);

    std::shared_ptr<State> state_;
};

enum class PrismJobClass {
    Normal,
    Heavy
};

enum class PrismJobStatus {
    Queued,
    Running,
    Cancelling,
    Completed,
    Cancelled,
    Failed
};

/** The result owns copied status text. Any thread can read it. */
struct PrismJobUpdate {
    std::uint64_t id = 0;
    PrismJobStatus status = PrismJobStatus::Queued;
    std::string error;
};

/** A function runs on one pool thread. It must stop at its own safe points. */
using PrismJob = std::function<void(const PrismJobCancellation&)>;

/**
 * Runs bounded local PRISM jobs and posts terminal state.
 *
 * The app owns the runner. The app message thread submits, cancels, and drains
 * updates. Workers call the job. Destruction cancels work and waits for each
 * cooperative job. A callback that does not stop can delay destruction.
 */
class PrismJobRunner final
{
public:
    /** The constructor starts workers. A zero CPU count still starts one worker. */
    explicit PrismJobRunner(std::uint32_t logicalCpuCount);
    /** Cancels work and waits for cooperative callbacks. A stuck callback delays return. */
    ~PrismJobRunner();

    PrismJobRunner(const PrismJobRunner&) = delete;
    PrismJobRunner& operator=(const PrismJobRunner&) = delete;

    /** The app thread can submit. Zero means no job. A worker receives an owned callback. */
    [[nodiscard]] std::uint64_t submit(PrismJobClass kind, PrismJob job);
    /** The app thread can cancel. An unknown or completed ID changes nothing. */
    void cancel(std::uint64_t id);
    /** The app thread can drain at most limit updates. The caller owns the result. */
    [[nodiscard]] std::vector<PrismJobUpdate> drainUpdates(std::size_t limit);
    /** Code on any thread can read the fixed worker limit. */
    [[nodiscard]] std::size_t workerCount() const noexcept;

private:
    struct State;
    std::shared_ptr<State> state_;
};

} // namespace solstice::app
