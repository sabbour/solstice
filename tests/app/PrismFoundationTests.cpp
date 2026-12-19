#include "PrismCache.h"
#include "PrismJobRunner.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "prism-foundation-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

template <typename Predicate>
void waitUntil(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (! predicate()) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

class WorkerJobState final
{
public:
    struct Snapshot {
        int active = 0;
        int activeHeavy = 0;
        int started = 0;
        int startedHeavy = 0;
    };

    void run(app::PrismJobClass kind,
             const app::PrismJobCancellation& cancellation)
    {
        {
            std::lock_guard lock(changedMutex_);
            ++snapshot_.active;
            ++snapshot_.started;
            if (kind == app::PrismJobClass::Heavy) {
                ++snapshot_.activeHeavy;
                ++snapshot_.startedHeavy;
            }
        }
        changed_.notify_all();

        while (! cancellation.requested())
            std::this_thread::sleep_for(std::chrono::milliseconds(1));

        std::lock_guard lock(changedMutex_);
        --snapshot_.active;
        if (kind == app::PrismJobClass::Heavy)
            --snapshot_.activeHeavy;
    }

    Snapshot waitForActive(int count)
    {
        std::unique_lock lock(changedMutex_);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        REQUIRE(changed_.wait_until(
            lock, deadline, [&] { return snapshot_.active == count; }));
        return snapshot_;
    }

private:
    std::mutex changedMutex_;
    std::condition_variable changed_;
    Snapshot snapshot_;
};

} // namespace

TEST_CASE("PRISM job runner bounds workers and heavy jobs")
{
    WorkerJobState jobs;
    app::PrismJobRunner runner(16);
    CHECK(runner.workerCount() == 4);

    std::vector<std::uint64_t> ids;
    const auto submit = [&](const app::PrismJobClass kind) {
        const auto id = runner.submit(
            kind,
            [&, kind](const app::PrismJobCancellation& cancellation) {
                jobs.run(kind, cancellation);
            });
        REQUIRE(id != 0);
        ids.push_back(id);
    };
    submit(app::PrismJobClass::Heavy);
    submit(app::PrismJobClass::Heavy);
    submit(app::PrismJobClass::Normal);
    submit(app::PrismJobClass::Normal);
    submit(app::PrismJobClass::Normal);

    const auto running = jobs.waitForActive(4);
    CHECK(running.started == 4);
    CHECK(running.active == 4);
    CHECK(running.activeHeavy == 1);
    CHECK(running.startedHeavy == 1);

    for (const auto id : ids)
        runner.cancel(id);

    std::vector<app::PrismJobUpdate> updates;
    waitUntil([&] {
        const auto batch = runner.drainUpdates(32);
        updates.insert(updates.end(), batch.begin(), batch.end());
        const auto cancelled = std::count_if(
            updates.begin(),
            updates.end(),
            [](const app::PrismJobUpdate& update) {
                return update.status == app::PrismJobStatus::Cancelled;
            });
        return static_cast<std::size_t>(cancelled) == ids.size();
    });

    const auto stopped = jobs.waitForActive(0);
    CHECK(stopped.activeHeavy == 0);
    CHECK(stopped.startedHeavy == 1);
}

TEST_CASE("PRISM cache publishes completed entries and removes staging files")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");

    const auto first = cache.publish("sources\\one\\audio.bin", "one");
    CHECK(first.state == app::PrismCacheWrite::Published);
    CHECK(cache.read("sources\\one\\audio.bin").found);

    const auto second = cache.publish("sources\\one\\audio.bin", "two");
    CHECK(second.state == app::PrismCacheWrite::Existing);
    const auto read = cache.read("sources\\one\\audio.bin");
    REQUIRE(read.found);
    CHECK(read.bytes.size() == 3);
    CHECK(std::string(
              reinterpret_cast<const char*>(read.bytes.data()), read.bytes.size()) == "one");

    const auto staging = cache.root() / ".solstice-interrupted.tmp";
    {
        std::ofstream stream(staging, std::ios::binary);
        stream << "partial";
    }
    CHECK(cache.removeStagingFiles() == 1);
    CHECK_FALSE(std::filesystem::exists(staging));
    CHECK(cache.publish("..\\outside.bin", "bad").state
          == app::PrismCacheWrite::InvalidPath);
}
