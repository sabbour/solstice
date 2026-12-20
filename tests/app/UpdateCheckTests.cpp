#include "UpdateCheck.h"

#include <doctest/doctest.h>
#include <juce_core/juce_core.h>

#include <chrono>
#include <condition_variable>
#include <optional>
#include <stdexcept>
#include <thread>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace
{
using namespace solstice::app;

const std::string base { "0123456789abcdef0123456789abcdef01234567" };
const std::string next { "89abcdef0123456789abcdef0123456789abcdef" };
const std::string digestA { "sha256:" + std::string(64, 'a') };
const std::string digestB { "sha256:" + std::string(64, 'b') };

// Gives fixed responses by API path. A path with a list gives one response for each read, and the last one repeats.
class FakeApi final : public UpdateApi
{
public:
    std::map<std::string, std::deque<UpdateApiResponse>> responses;
    std::vector<std::string> paths;

    void set(const std::string& path, std::string body, int status = 200)
    {
        responses["/repos/sabbour/solstice" + path] = { { status, std::move(body), {} } };
    }

    void then(const std::string& path, std::string body)
    {
        responses["/repos/sabbour/solstice" + path].push_back({ 200, std::move(body), {} });
    }

    UpdateApiResponse get(const std::string& path) override
    {
        paths.push_back(path);
        auto found = responses.find(path);
        if (found == responses.end())
            return { 404, "{}", {} };
        auto response = found->second.front();
        if (found->second.size() > 1)
            found->second.pop_front();
        return response;
    }

    void cancel() noexcept override {}
};

std::string asset(const std::string& name, long long id, const std::string& digest, long long size = 1000)
{
    return "{\"name\":\"" + name + "\",\"id\":" + std::to_string(id) + ",\"size\":" + std::to_string(size)
        + ",\"state\":\"uploaded\",\"digest\":\"" + digest + "\"}";
}

std::string stableRelease(const std::string& version, const std::string& assets, bool prerelease = false)
{
    return "{\"id\":7,\"tag_name\":\"v" + version + "\",\"draft\":false,\"prerelease\":" + (prerelease ? "true" : "false")
        + ",\"assets\":[" + assets + "]}";
}

std::string stableAsset(const std::string& version, long long id = 11, const std::string& digest = digestA)
{
    return asset("Solstice-" + version + "-windows-x64-setup.exe", id, digest);
}

std::string record(const std::string& version, const std::string& commit, long long assetId, const std::string& digest,
                   const std::string& name = "Solstice-dev-windows-x64-setup.exe")
{
    return "{\"schema\":1,\"version\":\"" + version + "\",\"commit\":\"" + commit
        + "\",\"installer\":{\"name\":\"" + name + "\",\"assetId\":" + std::to_string(assetId)
        + ",\"size\":1000,\"digest\":\"" + digest + "\"}}";
}

// The JSON escapes the line breaks of the release body around the record.
std::string devRelease(const std::string& recordJson, const std::string& assets, const std::string& target)
{
    juce::String body = "Notes\n\n<!-- solstice-dev-record\n" + juce::String(recordJson) + "\n-->\n";
    return "{\"id\":9,\"tag_name\":\"dev\",\"draft\":false,\"prerelease\":true,\"target_commitish\":\"" + target
        + "\",\"body\":" + juce::JSON::toString(body).toStdString() + ",\"assets\":[" + assets + "]}";
}

std::string devAsset(long long id, const std::string& digest)
{
    return asset("Solstice-dev-windows-x64-setup.exe", id, digest);
}

std::string tagRef(const std::string& commit)
{
    return "{\"object\":{\"type\":\"commit\",\"sha\":\"" + commit + "\"}}";
}

std::string comparison(const std::string& status, const std::string& mergeBase, int ahead = 3)
{
    return "{\"status\":\"" + status + "\",\"ahead_by\":" + std::to_string(ahead) + ",\"merge_base_commit\":{\"sha\":\""
        + mergeBase + "\"}}";
}

// A Dev release at the next commit with asset 21 and digest A, a descendant of the base commit.
void publishDev(FakeApi& api, const std::string& version = "0.1.0")
{
    api.set("/releases/tags/dev", devRelease(record(version, next, 21, digestA), devAsset(21, digestA), next));
    api.set("/git/ref/tags/dev", tagRef(next));
    api.set("/compare/" + base + "..." + next, comparison("ahead", base));
}

InstalledBuild stable(const std::string& version)
{
    return { UpdateChannel::Stable, version, base };
}

InstalledBuild dev(const std::string& version = "0.1.0", const std::string& commit = base)
{
    return { UpdateChannel::Dev, version, commit };
}
} // namespace

TEST_CASE("Stable offers only a higher release version with its exact installer")
{
    FakeApi api;
    api.set("/releases/latest", stableRelease("0.3.10", stableAsset("0.3.10")));

    const auto result = checkForUpdate(stable("0.3.9"), api);
    REQUIRE(result.status == UpdateStatus::Available);
    CHECK(result.offer->tag == "v0.3.10");
    CHECK(result.offer->installer == "Solstice-0.3.10-windows-x64-setup.exe");
    CHECK(result.offer->assetId == 11);
    CHECK(result.offer->digest == digestA);
    CHECK(releasePageUrl(*result.offer) == "https://github.com/sabbour/solstice/releases/tag/v0.3.10");
    // Stable reads only the latest release, so a Dev prerelease cannot be an offer.
    CHECK(api.paths == std::vector<std::string> { "/repos/sabbour/solstice/releases/latest" });

    CHECK(checkForUpdate(stable("0.3.10-alpha.1"), api).status == UpdateStatus::Available);
    CHECK(checkForUpdate(stable("0.3.10"), api).status == UpdateStatus::UpToDate);
    CHECK(checkForUpdate(stable("0.4.0"), api).status == UpdateStatus::UpToDate);
}

TEST_CASE("Stable gives no offer for a mismatched or incomplete release")
{
    FakeApi api;
    const std::vector<std::string> bad {
        stableRelease("0.3.10", stableAsset("0.3.9")),
        stableRelease("0.3.10", stableAsset("0.3.10") + "," + stableAsset("0.3.10", 12)),
        stableRelease("0.3.10", stableAsset("0.3.10", 11, "sha256:abc")),
        stableRelease("0.3.10", stableAsset("0.3.10"), true),
        stableRelease("0.3.10-rc.1", stableAsset("0.3.10-rc.1")),
        stableRelease("00.3.10", stableAsset("00.3.10")),
    };
    for (const auto& release : bad)
    {
        CAPTURE(release);
        api.set("/releases/latest", release);
        const auto result = checkForUpdate(stable("0.3.9"), api);
        CHECK(result.status == UpdateStatus::Error);
        CHECK_FALSE(result.offer.has_value());
    }

    api.set("/releases/latest", "{}", 404);
    CHECK(checkForUpdate(stable("0.3.9"), api).status == UpdateStatus::UpToDate);
}

TEST_CASE("API failures give a check error and no offer")
{
    for (const auto& [status, body] : std::vector<std::pair<int, std::string>> {
             { 302, "" }, { 403, "{}" }, { 429, "{}" }, { 500, "{}" }, { 200, "not json" }, { 0, "" } })
    {
        CAPTURE(status);
        FakeApi api;
        api.set("/releases/latest", body, status);
        const auto result = checkForUpdate(stable("0.3.9"), api);
        CHECK(result.status == UpdateStatus::Error);
        CHECK_FALSE(result.error.empty());
    }
}

TEST_CASE("A local build reads nothing")
{
    FakeApi api;
    CHECK(checkForUpdate({ UpdateChannel::Local, "0.1.0", base }, api).status == UpdateStatus::UpToDate);
    CHECK(api.paths.empty());
    CHECK(updateChannel("Stable") == UpdateChannel::Stable);
    CHECK(updateChannel("Dev") == UpdateChannel::Dev);
    CHECK(updateChannel("stable") == UpdateChannel::Local);
}

TEST_CASE("Dev offers a newer descendant commit with the same app version")
{
    FakeApi api;
    publishDev(api);
    const auto result = checkForUpdate(dev(), api);
    REQUIRE(result.status == UpdateStatus::Available);
    CHECK(result.offer->commit == next);
    CHECK(result.offer->tag == "dev");
    CHECK(result.offer->assetId == 21);
    CHECK(result.offer->version == "0.1.0");
}

TEST_CASE("Dev refuses a reinstall or a downgrade by commit or version")
{
    SUBCASE("The same commit, also with a replaced installer")
    {
        FakeApi api;
        api.set("/releases/tags/dev", devRelease(record("0.1.0", base, 22, digestB), devAsset(22, digestB), base));
        api.set("/git/ref/tags/dev", tagRef(base));
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::UpToDate);
    }
    for (const auto& status : { "behind", "diverged", "identical" })
    {
        CAPTURE(status);
        FakeApi api;
        publishDev(api);
        api.set("/compare/" + base + "..." + next, comparison(status, base));
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::UpToDate);
    }
    SUBCASE("A merge base that is not the installed commit")
    {
        FakeApi api;
        publishDev(api);
        api.set("/compare/" + base + "..." + next, comparison("ahead", next));
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::UpToDate);
    }
    SUBCASE("An installed commit that GitHub does not know")
    {
        FakeApi api;
        publishDev(api);
        api.responses.erase("/repos/sabbour/solstice/compare/" + base + "..." + next);
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::UpToDate);
    }
    SUBCASE("A lower app version")
    {
        FakeApi api;
        publishDev(api, "0.0.9");
        CHECK(checkForUpdate(dev("0.1.0"), api).status == UpdateStatus::UpToDate);
    }
}

TEST_CASE("A partial Dev replacement gives no offer")
{
    SUBCASE("New assets with the old record")
    {
        FakeApi api;
        publishDev(api);
        api.set("/releases/tags/dev", devRelease(record("0.1.0", next, 21, digestA), devAsset(22, digestB), next));
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::Error);
    }

    SUBCASE("A moved tag with the old record")
    {
        FakeApi api;
        publishDev(api);
        api.set("/git/ref/tags/dev", tagRef(base));
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::Error);
    }
    SUBCASE("A legacy release with no record")
    {
        FakeApi api;
        publishDev(api);
        api.set("/releases/tags/dev",
                "{\"id\":9,\"tag_name\":\"dev\",\"draft\":false,\"prerelease\":true,\"target_commitish\":\"" + next
                    + "\",\"body\":\"Notes\",\"assets\":[" + devAsset(21, digestA) + "]}");
        CHECK(checkForUpdate(dev(), api).status == UpdateStatus::Error);
    }
    SUBCASE("A replacement during the check")
    {
        FakeApi api;
        publishDev(api);
        api.then("/releases/tags/dev", devRelease(record("0.1.0", next, 22, digestB), devAsset(22, digestB), next));
        const auto result = checkForUpdate(dev(), api);
        CHECK(result.status == UpdateStatus::Error);
        CHECK_FALSE(result.offer.has_value());
    }
}

TEST_CASE("Dev accepts a commit-qualified installer staged beside the live asset")
{
    const auto name = "Solstice-dev-windows-x64-setup-" + next + ".exe";
    FakeApi api;
    api.set("/releases/tags/dev",
            devRelease(record("0.1.0", next, 21, digestA, name),
                       devAsset(12, digestB) + "," + asset(name, 21, digestA), next));
    api.set("/git/ref/tags/dev", tagRef(next));
    api.set("/compare/" + base + "..." + next, comparison("ahead", base));

    const auto result = checkForUpdate(dev(), api);
    REQUIRE(result.status == UpdateStatus::Available);
    CHECK(result.offer->installer == name);
    CHECK(result.offer->assetId == 21);
}

TEST_CASE("Dev rejects a staged installer name from a different commit")
{
    FakeApi api;
    const auto name = "Solstice-dev-windows-x64-setup-" + base + ".exe";
    api.set("/releases/tags/dev",
            devRelease(record("0.1.0", next, 21, digestA, name), asset(name, 21, digestA), next));
    api.set("/git/ref/tags/dev", tagRef(next));

    CHECK(checkForUpdate(dev(), api).status == UpdateStatus::Error);
}

TEST_CASE("View Release opens the page only for the same fresh offer")
{
    std::vector<UpdateResult> results;
    std::vector<std::string> urls;
    std::vector<std::string> messages;
    int changes = 0;
    UpdateController controller({
        [&](UpdateWorker::Done done)
        {
            REQUIRE_FALSE(results.empty());
            const auto result = results.front();
            results.erase(results.begin());
            done(result);
            return true;
        },
        [&](const std::string& url) { urls.push_back(url); },
        [&](const std::string& message) { messages.push_back(message); },
        [&] { ++changes; } });

    FakeApi first;
    publishDev(first);
    const auto offer = checkForUpdate(dev(), first);
    REQUIRE(offer.status == UpdateStatus::Available);

    // The background check shows the offer in the menu without a message.
    results = { offer };
    controller.checkInBackground();
    CHECK(messages.empty());
    CHECK(controller.menu().release == "Dev 0.1.0");
    CHECK(controller.menu().detail.find(next) != std::string::npos);
    CHECK(controller.menu().detail.find(std::string(64, 'a')) != std::string::npos);
    CHECK(changes > 0);

    // The installer changed under the same name after the check. The old action opens nothing.
    auto replaced = offer;
    replaced.offer->assetId = 22;
    replaced.offer->digest = digestB;
    results = { replaced };
    controller.viewRelease();
    CHECK(urls.empty());
    REQUIRE(messages.size() == 1);
    CHECK(controller.menu().detail.find(std::string(64, 'b')) != std::string::npos);

    // A fresh check that gives the same offer opens the release page and names the digest.
    results = { replaced };
    controller.viewRelease();
    CHECK(urls == std::vector<std::string> { "https://github.com/sabbour/solstice/releases/tag/dev" });
    REQUIRE(messages.size() == 2);
    CHECK(messages.back().find(std::string(64, 'b')) != std::string::npos);

    // A fresh check error clears the offer and opens nothing.
    results = { UpdateResult { UpdateStatus::Error, std::nullopt, "GitHub sent HTTP status 500." } };
    controller.viewRelease();
    CHECK(urls.size() == 1);
    CHECK(controller.menu().release.empty());
}

TEST_CASE("Closing the window during a check cancels it and drops the result")
{
    struct Gate
    {
        std::mutex mutex;
        std::condition_variable wake;
        bool entered { false };
        bool cancelled { false };
    };
    auto gate = std::make_shared<Gate>();

    // The API waits until the worker cancels it, as a slow network does.
    class BlockingApi final : public UpdateApi
    {
    public:
        explicit BlockingApi(std::shared_ptr<Gate> gate) : gate_(std::move(gate)) {}
        UpdateApiResponse get(const std::string&) override
        {
            std::unique_lock lock(gate_->mutex);
            gate_->entered = true;
            gate_->wake.notify_all();
            gate_->wake.wait(lock, [this] { return gate_->cancelled; });
            return { 0, {}, "The update check stopped." };
        }
        void cancel() noexcept override
        {
            const std::lock_guard lock(gate_->mutex);
            gate_->cancelled = true;
            gate_->wake.notify_all();
        }

    private:
        std::shared_ptr<Gate> gate_;
    };

    std::vector<std::function<void()>> posted;
    std::mutex postedMutex;
    bool done = false;
    {
        UpdateWorker worker(
            stable("0.3.9"), [gate] { return std::make_unique<BlockingApi>(gate); },
            [&](std::function<void()> result)
            {
                const std::lock_guard lock(postedMutex);
                posted.push_back(std::move(result));
            });
        REQUIRE(worker.start([&](const UpdateResult&) { done = true; }));
        CHECK_FALSE(worker.start([](const UpdateResult&) {}));
        std::unique_lock lock(gate->mutex);
        gate->wake.wait(lock, [&] { return gate->entered; });
    }
    CHECK(gate->cancelled);
    for (auto& result : posted)
        result();
    CHECK_FALSE(done);
}

namespace
{
// A local TCP listener that accepts the connection and sends nothing, so an HTTPS request waits in the TLS handshake.
struct SilentServer
{
    SilentServer()
    {
        REQUIRE(listener.createListener(0, "127.0.0.1"));
        port = listener.getBoundPort();
        REQUIRE(port > 0);
    }

    // Waits until the client connects. The request is then in progress.
    void acceptOne()
    {
        REQUIRE(listener.waitUntilReady(true, 10000) == 1);
        clients.emplace_back(listener.waitForNextConnection());
        REQUIRE(clients.back() != nullptr);
    }

    juce::StreamingSocket listener;
    int port { 0 };
    std::vector<std::unique_ptr<juce::StreamingSocket>> clients;
};

using Clock = std::chrono::steady_clock;
} // namespace

TEST_CASE("Cancel stops a WinHTTP request in progress at once")
{
    SilentServer server;
    auto api = makeHttpsApiForTest("127.0.0.1", server.port, std::chrono::seconds(60));
    UpdateApiResponse response { -1, {}, {} };
    std::thread worker([&] { response = api->get("/repos/sabbour/solstice/releases/latest"); });
    server.acceptOne();

    const auto start = Clock::now();
    api->cancel();
    worker.join();
    CHECK(Clock::now() - start < std::chrono::seconds(5));
    CHECK(response.status == 0);
    CHECK(response.error == "The update check stopped.");
    // A later read after cancel starts no request.
    CHECK(api->get("/repos/sabbour/solstice/releases/latest").status == 0);
    api.reset();
}

TEST_CASE("The deadline ends a WinHTTP request that gets no response")
{
    SilentServer server;
    auto api = makeHttpsApiForTest("127.0.0.1", server.port, std::chrono::milliseconds(500));
    const auto start = Clock::now();
    std::thread accept([&] { server.acceptOne(); });
    const auto response = api->get("/repos/sabbour/solstice/releases/latest");
    const auto elapsed = Clock::now() - start;
    accept.join();
    CHECK(response.status == 0);
    CHECK(response.error == "The update check took too long.");
    CHECK(elapsed >= std::chrono::milliseconds(400));
    CHECK(elapsed < std::chrono::seconds(5));
}

TEST_CASE("Closing the window during a WinHTTP request cancels it and drops the result")
{
    SilentServer server;
    std::vector<std::function<void()>> posted;
    std::mutex postedMutex;
    bool done = false;
    Clock::time_point start;
    {
        UpdateWorker worker(
            stable("0.3.9"),
            [&server] { return makeHttpsApiForTest("127.0.0.1", server.port, std::chrono::seconds(60)); },
            [&](std::function<void()> result)
            {
                const std::lock_guard lock(postedMutex);
                posted.push_back(std::move(result));
            });
        REQUIRE(worker.start([&](const UpdateResult&) { done = true; }));
        server.acceptOne();
        start = Clock::now();
    }
    CHECK(Clock::now() - start < std::chrono::seconds(5));
    for (auto& result : posted)
        result();
    CHECK_FALSE(done);
}

TEST_CASE("An exception from the API gives a check error")
{
    class ThrowingApi final : public UpdateApi
    {
    public:
        UpdateApiResponse get(const std::string&) override { throw std::runtime_error("broken"); }
        void cancel() noexcept override {}
    };

    for (const auto makeThrows : { false, true })
    {
        CAPTURE(makeThrows);
        std::mutex mutex;
        std::condition_variable wake;
        std::vector<std::function<void()>> posted;
        std::optional<UpdateResult> result;
        UpdateWorker worker(
            stable("0.3.9"),
            [makeThrows]() -> std::unique_ptr<UpdateApi>
            {
                if (makeThrows)
                    throw std::runtime_error("no client");
                return std::make_unique<ThrowingApi>();
            },
            [&](std::function<void()> callback)
            {
                const std::lock_guard lock(mutex);
                posted.push_back(std::move(callback));
                wake.notify_all();
            });
        REQUIRE(worker.start([&](const UpdateResult& value) { result = value; }));
        {
            std::unique_lock lock(mutex);
            REQUIRE(wake.wait_for(lock, std::chrono::seconds(10), [&] { return !posted.empty(); }));
        }
        posted.front()();
        REQUIRE(result.has_value());
        CHECK(result->status == UpdateStatus::Error);
        CHECK_FALSE(result->offer.has_value());
        CHECK_FALSE(worker.running());
    }
}
