#include "PrismCache.h"
#include "PrismJobRunner.h"
#include "PrismSeparationOutput.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;

class TestDirectory final
{
public:
    explicit TestDirectory(const std::filesystem::path& parent = std::filesystem::current_path())
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned int attempt = 0; ; ++attempt) {
            const auto path = parent / ("prism-foundation-tests-" + std::to_string(stamp)
                + "-" + std::to_string(attempt));
            std::error_code error;
            if (std::filesystem::create_directory(path, error)) {
                path_ = path;
                return;
            }
            if (error && error != std::errc::file_exists)
                throw std::filesystem::filesystem_error("create PRISM fixture directory", path, error);
        }
    }

    TestDirectory(const TestDirectory&) = delete;
    TestDirectory& operator=(const TestDirectory&) = delete;

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(solstice::win::extendedPath(path_, true), error);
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

TEST_CASE("PRISM foundation fixture cleanup preserves sibling data and never reuses a path")
{
    TestDirectory parent;
    const auto sentinel = parent.path() / "prism-foundation-tests";
    REQUIRE(std::filesystem::create_directory(sentinel));
    const auto marker = sentinel / "keep.txt";
    std::ofstream(marker) << "keep";

    std::filesystem::path firstPath;
    std::filesystem::path secondPath;
    {
        TestDirectory first(parent.path());
        firstPath = first.path();
        const auto firstMarker = firstPath / "owned.txt";
        std::ofstream(firstMarker) << "first";
        {
            TestDirectory second(parent.path());
            secondPath = second.path();
            CHECK(secondPath != firstPath);
            CHECK(std::filesystem::exists(firstMarker));
            const auto secondMarker = secondPath / "owned.txt";
            std::ofstream(secondMarker) << "second";
            CHECK(std::filesystem::exists(marker));
        }
        CHECK_FALSE(std::filesystem::exists(secondPath));
        CHECK(std::filesystem::exists(firstMarker));
        CHECK(std::filesystem::exists(marker));
    }

    CHECK_FALSE(std::filesystem::exists(firstPath));
    REQUIRE(std::filesystem::exists(marker));
    std::ifstream kept(marker);
    std::string value;
    kept >> value;
    CHECK(value == "keep");
}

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

TEST_CASE("PRISM cache publishes and reads production-shaped long LocalAppData paths")
{
    TestDirectory directory;
    auto root = directory.path();
    for (int index = 0; index < 3; ++index)
        root /= std::wstring(65, static_cast<wchar_t>(L'a' + index));
    root /= "Solstice";
    root /= "prism";
    const auto native = solstice::win::extendedPath(root);
    REQUIRE(std::filesystem::create_directories(native));
    app::PrismCache cache(root);
    const auto sourceId = std::string(64, 'A');
    const auto folder = std::filesystem::path("sources") / sourceId / "clips" / "0-44100-123456789abc-v1";
    const auto sentinel = root / "sources" / "sibling";
    REQUIRE(std::filesystem::create_directories(solstice::win::extendedPath(sentinel, true)));
    const auto sentinelMarker = sentinel / "keep.txt";
    {
        std::ofstream stream(solstice::win::extendedPath(sentinelMarker, true));
        stream << "keep";
    }
    const std::vector<std::filesystem::path> stems {
        folder / "drums.wav", folder / "bass.wav", folder / "other.wav",
        folder / "vocals.wav", folder / "guitar.wav", folder / "piano.wav"
    };
    const auto marker = folder / "complete.json";
    REQUIRE((root / stems.front()).native().size() > 260);
    const auto published = app::publishPrismSeparationOutput(cache, stems, marker, "complete",
        [](std::size_t index) { return "stem-" + std::to_string(index); });
    INFO(published.error);
    REQUIRE(published.status == app::PrismSeparationOutputStatus::Ready);
    for (std::size_t index = 0; index < stems.size(); ++index) {
        const auto data = cache.read(stems[index]);
        REQUIRE(data.found);
        CHECK_FALSE(data.error);
        CHECK(std::string(reinterpret_cast<const char*>(data.bytes.data()), data.bytes.size())
              == "stem-" + std::to_string(index));
        CHECK(std::filesystem::is_regular_file(cache.root() / stems[index]));
    }
    CHECK(cache.read(marker).found);
    CHECK(cache.publish(stems.front(), "changed").state == app::PrismCacheWrite::Existing);
    const auto kept = cache.read(stems.front());
    REQUIRE(kept.found);
    CHECK(std::string(reinterpret_cast<const char*>(kept.bytes.data()), kept.bytes.size()) == "stem-0");
    const auto missing = cache.read(folder / "missing.wav");
    CHECK_FALSE(missing.found);
    CHECK_FALSE(missing.error);
    CHECK(cache.removeStagingFiles() == 0);
    CHECK(cache.removeSource(sourceId) == app::PrismCacheRemove::Removed);
    CHECK_FALSE(cache.read(marker).found);
    REQUIRE(std::filesystem::exists(solstice::win::extendedPath(sentinelMarker, true)));
    std::ifstream sentinelStream(solstice::win::extendedPath(sentinelMarker, true));
    std::string value;
    sentinelStream >> value;
    CHECK(value == "keep");
}

TEST_CASE("PRISM publishes a stem in a 248-character directory below the file path limit")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path());
    const auto clip = std::filesystem::path("clips") / "0-8-AAAAAAAAAAAA-v1";
    const auto baseLength = (directory.path() / clip).native().size();
    REQUIRE(baseLength + 1 < 248);
    const auto folder = std::filesystem::path(std::wstring(248 - baseLength - 1, L's')) / clip;
    const auto stem = folder / "other.wav";
    REQUIRE((directory.path() / stem).native().size() == 258);
    const auto result = cache.publish(stem, "stem");
    REQUIRE_MESSAGE(result.state == app::PrismCacheWrite::Published, result.error);
    CHECK(cache.read(stem).found);
    CHECK(cache.removeStagingFiles() == 0);
}

TEST_CASE("PRISM cache publication failures preserve the native operation, error, and paths")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path());
    const auto blocked = directory.path() / "blocked";
    std::ofstream(blocked) << "file";

    const auto directoryFailure = cache.publish(std::filesystem::path("blocked") / "stem.wav", "stem");
    CHECK(directoryFailure.state == app::PrismCacheWrite::IoError);
    CHECK(directoryFailure.nativeError != 0);
    CHECK(directoryFailure.error.find("create_directories failed (native ") != std::string::npos);
    CHECK(directoryFailure.error.find(blocked.u8string()) != std::string::npos);
    CHECK(directoryFailure.error.find("Path (" + std::to_string(blocked.native().size()) + ")") != std::string::npos);
    MESSAGE(directoryFailure.error);

    const std::filesystem::path tooLong = std::string(300, 's') + ".wav";
    const auto target = cache.path(tooLong);
    const auto moveFailure = cache.publish(tooLong, "stem");
    CHECK(moveFailure.state == app::PrismCacheWrite::IoError);
    CHECK(moveFailure.nativeError != 0);
    CHECK(moveFailure.error.find("MoveFileExW failed (native ") != std::string::npos);
    CHECK(moveFailure.error.find(target.u8string()) != std::string::npos);
    CHECK(moveFailure.error.find("Path (" + std::to_string(target.native().size()) + ")") != std::string::npos);
    CHECK(moveFailure.error.find("Staged (") != std::string::npos);
    MESSAGE(moveFailure.error);
    CHECK(cache.removeStagingFiles() == 0);

    const auto output = app::publishPrismSeparationOutput(cache, { "stem.wav" },
        std::filesystem::path("blocked") / "complete.json", "{}", [](std::size_t) { return "stem"; });
    INFO(output.error);
    CHECK(output.status == app::PrismSeparationOutputStatus::IoError);
    CHECK(output.error.find("create_directories failed (native ") != std::string::npos);
    CHECK(output.error.find(blocked.u8string()) != std::string::npos);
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