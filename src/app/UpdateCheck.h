#pragma once

#include "EditorPlatform.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace solstice::app
{
/** The release channel of a build. Any thread can read it. It cannot fail. */
enum class UpdateChannel
{
    Local,
    Stable,
    Dev
};

/**
 * Returns the channel of a build stamp: "Stable", "Dev", or "Local". Other
 * text gives Local, so the build does not check GitHub. Any thread can call
 * it. It cannot fail.
 */
UpdateChannel updateChannel(std::string_view stamp) noexcept;

/** The installed build. A value type. Any thread can copy it. Copy can throw an allocation exception. */
struct InstalledBuild
{
    UpdateChannel channel { UpdateChannel::Local };
    std::string version;
    /** The full 40-character Git commit of the build. */
    std::string commit;
};

/**
 * One release that a check offers. The values come from the GitHub API and,
 * for Dev, from the final release record. commit is empty for Stable. digest
 * is "sha256:" and 64 lowercase hex digits. A value type. Any thread can copy
 * it. Copy can throw an allocation exception.
 */
struct UpdateOffer
{
    UpdateChannel channel { UpdateChannel::Stable };
    std::string tag;
    std::int64_t releaseId { 0 };
    std::string version;
    std::string commit;
    std::string installer;
    std::int64_t assetId { 0 };
    std::int64_t size { 0 };
    std::string digest;

    /** True when every field is the same. It cannot fail. */
    bool operator==(const UpdateOffer& other) const noexcept;
    bool operator!=(const UpdateOffer& other) const noexcept { return !(*this == other); }
};

/** The result kind of one check. Any thread can read it. It cannot fail. */
enum class UpdateStatus
{
    UpToDate,
    Available,
    Error
};

/**
 * The result of one check. Available has an offer. Error has the reason as a
 * sentence. A value type. Any thread can copy it. Copy can throw an
 * allocation exception.
 */
struct UpdateResult
{
    UpdateStatus status { UpdateStatus::Error };
    std::optional<UpdateOffer> offer;
    std::string error;
};

/**
 * One response of the GitHub API. status 0 means no HTTP response, and error
 * gives the reason. A value type. Any thread can copy it.
 */
struct UpdateApiResponse
{
    int status { 0 };
    std::string body;
    std::string error;
};

/**
 * Reads one path of the GitHub API on api.github.com, for example
 * "/repos/sabbour/solstice/releases/latest". The check calls get on its
 * worker thread. Any thread can call cancel, also during get. After cancel, a
 * get in progress and each later get return status 0. The owner deletes the
 * object after the last get returns.
 */
class UpdateApi
{
public:
    virtual ~UpdateApi() = default;
    virtual UpdateApiResponse get(const std::string& path) = 0;
    virtual void cancel() noexcept = 0;
};

/**
 * Makes the GitHub API client of one check. It uses anonymous asynchronous
 * WinHTTP over HTTPS to api.github.com with Windows certificate validation.
 * It sends no credentials or cookies and follows no redirect. If WinHTTP
 * does not accept one of these settings, the request does not start and get
 * gives status 0. A redirect gives a status of 3xx, which the check treats as
 * an error. All requests of the client share a deadline of 15 seconds, and
 * each response body stops at 8 MiB. get returns when the response ends, at
 * the deadline, or at cancel. It does not wait for WinHTTP to release the
 * request; WinHTTP owns a reference to the request state until it closes the
 * handle. Call it on any thread. Allocation can throw an exception.
 */
std::unique_ptr<UpdateApi> makeGitHubApi(const std::string& userAgent);

/**
 * Tests only: the same client for another HTTPS host, port, and deadline.
 * Allocation can throw an exception.
 */
std::unique_ptr<UpdateApi> makeHttpsApiForTest(const std::string& host, int port, std::chrono::milliseconds deadline);

/**
 * Runs one check for the channel of the installed build. Stable offers a
 * strictly higher vMAJOR.MINOR.PATCH release. Dev offers the final Dev
 * record when its commit is a descendant of the installed commit and its
 * version is not lower. The same commit, an older or divergent commit, and
 * an older version give UpToDate. Missing, mixed, or changed release data
 * gives Error, so no offer comes from it. Dev reads the release a second time
 * and gives Error if it changed during the check. Local gives UpToDate and
 * reads nothing.
 *
 * Call it on a worker thread. It waits for the API. It does not throw for API
 * or JSON failures. Allocation can throw an exception.
 */
UpdateResult checkForUpdate(const InstalledBuild& installed, UpdateApi& api);

/** Returns the GitHub release page of an offer. Any thread can call it. Allocation can throw an exception. */
std::string releasePageUrl(const UpdateOffer& offer);

/**
 * Runs one check at a time on its own thread. The app owns the worker. Call
 * start and the destructor on the message thread. post runs a function on
 * the message thread. The worker gives each result to post, and the result
 * runs only while the worker exists. The destructor cancels the API of a
 * running check and waits for its thread.
 */
class UpdateWorker final
{
public:
    using MakeApi = std::function<std::unique_ptr<UpdateApi>()>;
    using Post = std::function<void(std::function<void()>)>;
    using Done = std::function<void(const UpdateResult&)>;

    UpdateWorker(InstalledBuild installed, MakeApi makeApi, Post post);
    ~UpdateWorker();

    UpdateWorker(const UpdateWorker&) = delete;
    UpdateWorker& operator=(const UpdateWorker&) = delete;

    /**
     * Starts one check. While a check runs, it returns false and starts
     * nothing. If the system cannot start the thread, it returns false and
     * the worker stays free. An exception from the API or the check gives an
     * Error result.
     */
    bool start(Done done);
    /** True from start until the result runs. It cannot fail. */
    bool running() const noexcept { return running_; }

private:
    struct Shared
    {
        std::mutex mutex;
        UpdateApi* api { nullptr };
        bool stopped { false };
    };

    InstalledBuild installed_;
    MakeApi makeApi_;
    Post post_;
    std::shared_ptr<Shared> shared_ { std::make_shared<Shared>() };
    std::shared_ptr<bool> alive_ { std::make_shared<bool>(true) };
    bool running_ { false };
    std::thread thread_;
};

/**
 * The update state of the desktop app menu. It keeps at most one offer from
 * the last check. View Release runs a fresh check, and it opens the release
 * page only if the fresh offer is the same as the offer that the menu shows.
 * Otherwise it replaces or clears the offer and opens nothing.
 *
 * start begins one check and later calls its argument on the message thread.
 * It returns false while a check runs. openUrl opens a browser page. inform
 * shows a message. changed asks the menu to read menu() again. Each callback
 * runs on the message thread. The app owns the controller. Call each function
 * on the message thread. Allocation can throw an exception.
 */
class UpdateController final
{
public:
    struct Actions
    {
        std::function<bool(UpdateWorker::Done)> start;
        std::function<void(const std::string&)> openUrl;
        std::function<void(const std::string&)> inform;
        std::function<void()> changed;
    };

    explicit UpdateController(Actions actions);

    /** Starts a check that shows no message. It does nothing while a check runs. */
    void checkInBackground();
    /** Starts a check that shows its result. A running check shows its result when it ends. */
    void checkNow();
    /** Checks the offer again, then opens its page or tells why it did not. Without an offer, it checks now. */
    void viewRelease();
    /** Returns the menu state. It cannot fail except for allocation. */
    editor::UpdateMenu menu() const;

private:
    enum class Request
    {
        None,
        Background,
        Manual,
        View
    };

    void start(Request request);
    void finish(Request request, const UpdateResult& result);

    Actions actions_;
    Request request_ { Request::None };
    std::optional<UpdateOffer> offer_;
};
} // namespace solstice::app
