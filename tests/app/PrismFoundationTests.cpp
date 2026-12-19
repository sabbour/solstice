#include "PrismCache.h"
#include "PrismJobRunner.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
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

} // namespace

TEST_CASE("PRISM job runner bounds workers and heavy jobs")
{
    app::PrismJobRunner runner(16);
    CHECK(runner.workerCount() == 4);

    std::atomic<int> active { 0 };
    std::atomic<int> peak { 0 };
    std::atomic<int> heavy { 0 };
    std::atomic<int> peakHeavy { 0 };
    std::vector<std::uint64_t> ids;
    for (int index = 0; index < 8; ++index) {
        const auto kind = index < 4
            ? app::PrismJobClass::Heavy
            : app::PrismJobClass::Normal;
        const auto id = runner.submit(kind, [&](const app::PrismJobCancellation& cancellation) {
            const auto now = active.fetch_add(1) + 1;
            peak.store(std::max(peak.load(), now));
            if (kind == app::PrismJobClass::Heavy) {
                const auto current = heavy.fetch_add(1) + 1;
                peakHeavy.store(std::max(peakHeavy.load(), current));
            }
            while (! cancellation.requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            active.fetch_sub(1);
            if (kind == app::PrismJobClass::Heavy)
                heavy.fetch_sub(1);
        });
        REQUIRE(id != 0);
        ids.push_back(id);
    }
    waitUntil([&] { return active.load() >= 1; });
    for (const auto id : ids)
        runner.cancel(id);
    waitUntil([&] { return active.load() == 0; });

    CHECK(peak.load() <= 4);
    CHECK(peakHeavy.load() == 1);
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
