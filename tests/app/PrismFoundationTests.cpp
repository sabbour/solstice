#include "PrismCache.h"
#include "PrismJobRunner.h"
#include "PrismSeparationOutput.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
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

TEST_CASE("PRISM separation output stops at a cancel between stems and before the completion marker")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path());
    std::vector<std::filesystem::path> stems = std::vector<std::filesystem::path>(6);
    for (std::size_t index = 0; index < stems.size(); ++index)
        stems[index] = std::filesystem::path("clip") / ("stem" + std::to_string(index) + ".wav");
    const auto marker = std::filesystem::path("clip") / "complete.json";
    std::size_t encoded = 0;
    const auto encode = [&encoded](std::size_t index) {
        ++encoded;
        return "stem " + std::to_string(index);
    };

    // A cancel after the second stem publishes no more stems and no marker.
    auto result = app::publishPrismSeparationOutput(cache, stems, marker, "{}", encode, [&encoded] { return encoded >= 2; });
    CHECK(result.status == app::PrismSeparationOutputStatus::Cancelled);
    CHECK(encoded == 2);
    CHECK(cache.read(stems[1]).found);
    CHECK_FALSE(cache.read(stems[2]).found);
    CHECK_FALSE(cache.read(marker).found);

    // A cancel after the last stem still publishes no marker.
    encoded = 0;
    result = app::publishPrismSeparationOutput(cache, stems, marker, "{}", encode, [&encoded] { return encoded >= 6; });
    CHECK(result.status == app::PrismSeparationOutputStatus::Cancelled);
    CHECK(cache.read(stems[5]).found);
    CHECK_FALSE(cache.read(marker).found);

    // A retry reuses the stems that exist and completes the clip.
    result = app::publishPrismSeparationOutput(cache, stems, marker, "{\"done\":1}", encode);
    CHECK(result.status == app::PrismSeparationOutputStatus::Ready);
    REQUIRE(cache.read(marker).found);

    // A later cancelled run leaves the complete entry unchanged.
    encoded = 0;
    result = app::publishPrismSeparationOutput(cache, stems, marker, "{}", encode, [] { return true; });
    CHECK(result.status == app::PrismSeparationOutputStatus::Cancelled);
    CHECK(encoded == 0);
    const auto kept = cache.read(marker);
    CHECK(std::string(reinterpret_cast<const char*>(kept.bytes.data()), kept.bytes.size()) == "{\"done\":1}");
    CHECK(cache.read(stems[0]).found);
}