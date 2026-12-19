#include "PrismJobRunner.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <iterator>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>

namespace solstice::app {
namespace {

std::size_t boundedWorkerCount(std::uint32_t logicalCpuCount)
{
    const auto available = logicalCpuCount > 2 ? logicalCpuCount - 2 : 1;
    return static_cast<std::size_t>(available > 4 ? 4 : available);
}

} // namespace

struct PrismJobCancellation::State {
    std::atomic<bool> requested { false };
};

PrismJobCancellation::PrismJobCancellation(std::shared_ptr<State> state)
    : state_(std::move(state))
{
}

bool PrismJobCancellation::requested() const noexcept
{
    return state_->requested.load(std::memory_order_relaxed);
}

struct PrismJobRunner::State {
    struct PendingJob {
        std::uint64_t id = 0;
        PrismJobClass kind = PrismJobClass::Normal;
        PrismJob work;
        std::shared_ptr<PrismJobCancellation::State> cancellation;
    };

    explicit State(std::uint32_t logicalCpuCount)
        : workersLimit(boundedWorkerCount(logicalCpuCount))
    {
    }

    void stop()
    {
        std::call_once(stopOnce, [&] {
            {
                std::lock_guard<std::mutex> lock(mutex);
                stopping = true;
                for (auto& [id, cancellation] : active)
                    cancellation->requested.store(true, std::memory_order_relaxed);
            }
            wake.notify_all();
            for (auto& worker : workers)
                if (worker.joinable())
                    worker.join();
        });
    }

    ~State() { stop(); }

    void workerLoop()
    {
        while (true) {
            PendingJob job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] {
                    if (stopping)
                        return true;
                    for (const auto& candidate : queue)
                        if (candidate.kind == PrismJobClass::Normal || heavyRunning == 0)
                            return true;
                    return false;
                });
                if (stopping)
                    return;

                auto selected = queue.begin();
                while (selected->kind == PrismJobClass::Heavy && heavyRunning != 0)
                    ++selected;
                job = std::move(*selected);
                queue.erase(selected);
                if (job.kind == PrismJobClass::Heavy)
                    ++heavyRunning;
                updates.push_back({ job.id, PrismJobStatus::Running, {} });
            }

            std::string error;
            bool cancelled = job.cancellation->requested.load(std::memory_order_relaxed);
            if (! cancelled) {
                try {
                    job.work(PrismJobCancellation(job.cancellation));
                } catch (const std::exception& exception) {
                    error = exception.what();
                } catch (...) {
                    error = "The PRISM job stopped with an unknown error.";
                }
            }
            cancelled = cancelled ||
                        job.cancellation->requested.load(std::memory_order_relaxed);

            {
                std::lock_guard<std::mutex> lock(mutex);
                if (job.kind == PrismJobClass::Heavy)
                    --heavyRunning;
                active.erase(job.id);
                updates.push_back(cancelled
                    ? PrismJobUpdate { job.id, PrismJobStatus::Cancelled, {} }
                    : error.empty()
                        ? PrismJobUpdate { job.id, PrismJobStatus::Completed, {} }
                        : PrismJobUpdate { job.id, PrismJobStatus::Failed, std::move(error) });
            }
            wake.notify_all();
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<PendingJob> queue;
    std::vector<PrismJobUpdate> updates;
    std::unordered_map<std::uint64_t,
                       std::shared_ptr<PrismJobCancellation::State>> active;
    std::vector<std::thread> workers;
    std::once_flag stopOnce;
    std::size_t workersLimit;
    std::size_t heavyRunning = 0;
    std::uint64_t nextId = 1;
    bool stopping = false;
};

PrismJobRunner::PrismJobRunner(std::uint32_t logicalCpuCount)
    : state_(std::make_shared<State>(logicalCpuCount))
{
    try {
        state_->workers.reserve(state_->workersLimit);
        for (std::size_t index = 0; index < state_->workersLimit; ++index)
            state_->workers.emplace_back([state = state_] { state->workerLoop(); });
    } catch (...) {
        state_->stop();
        throw;
    }
}

PrismJobRunner::~PrismJobRunner()
{
    state_->stop();
}

std::uint64_t PrismJobRunner::submit(PrismJobClass kind, PrismJob job)
{
    if (! job)
        return 0;

    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->stopping)
        return 0;

    const auto id = state_->nextId++;
    auto cancellation = std::make_shared<PrismJobCancellation::State>();
    state_->active.emplace(id, cancellation);
    state_->queue.push_back({ id, kind, std::move(job), std::move(cancellation) });
    state_->updates.push_back({ id, PrismJobStatus::Queued, {} });
    state_->wake.notify_one();
    return id;
}

void PrismJobRunner::cancel(std::uint64_t id)
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    const auto found = state_->active.find(id);
    if (found == state_->active.end())
        return;
    auto& requested = found->second->requested;
    if (! requested.exchange(true, std::memory_order_relaxed))
        state_->updates.push_back({ id, PrismJobStatus::Cancelling, {} });
}

std::vector<PrismJobUpdate> PrismJobRunner::drainUpdates(std::size_t limit)
{
    std::lock_guard<std::mutex> lock(state_->mutex);
    const auto count = std::min(limit, state_->updates.size());
    std::vector<PrismJobUpdate> result;
    result.reserve(count);
    result.insert(result.end(),
                  std::make_move_iterator(state_->updates.begin()),
                  std::make_move_iterator(state_->updates.begin() + count));
    state_->updates.erase(state_->updates.begin(), state_->updates.begin() + count);
    return result;
}

std::size_t PrismJobRunner::workerCount() const noexcept
{
    return state_->workersLimit;
}

} // namespace solstice::app
