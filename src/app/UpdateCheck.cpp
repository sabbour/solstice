#include "UpdateCheck.h"

#include <juce_core/juce_core.h>

#ifdef _WIN32
#include <Windows.h>
#include <winhttp.h>
#else
#include <cctype>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>
#include <vector>

namespace solstice::app
{
namespace
{
const std::string repositoryPath { "/repos/sabbour/solstice" };
const std::string devInstaller { "Solstice-dev-windows-x64-setup.exe" };
const std::string recordStart { "<!-- solstice-dev-record" };
constexpr std::size_t maximumBody { 8u * 1024u * 1024u };
constexpr auto checkDeadline = std::chrono::seconds(15);

bool isDigit(char value) noexcept
{
    return value >= '0' && value <= '9';
}

bool isLowerHex(std::string_view text, std::size_t length) noexcept
{
    return text.size() == length
        && std::all_of(text.begin(), text.end(), [](char value) { return isDigit(value) || (value >= 'a' && value <= 'f'); });
}

bool isCommit(std::string_view text) noexcept
{
    return isLowerHex(text, 40);
}

bool isDigest(std::string_view text) noexcept
{
    return text.size() == 71 && text.substr(0, 7) == "sha256:" && isLowerHex(text.substr(7), 64);
}

// A SemVer 2.0 version. Build metadata does not change the precedence, so the parser drops it.
struct Version
{
    std::array<std::string, 3> core;
    std::vector<std::string> prerelease;
};

bool isNumber(std::string_view text) noexcept
{
    return !text.empty() && std::all_of(text.begin(), text.end(), isDigit) && (text.size() == 1 || text.front() != '0');
}

std::vector<std::string> split(std::string_view text, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true)
    {
        const auto end = text.find(separator, start);
        parts.emplace_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos)
            return parts;
        start = end + 1;
    }
}

std::optional<Version> parseVersion(std::string_view text, bool allowPrerelease)
{
    if (const auto plus = text.find('+'); plus != std::string_view::npos)
        text = text.substr(0, plus);
    const auto dash = text.find('-');
    const auto core = split(text.substr(0, dash), '.');
    if (core.size() != 3 || !std::all_of(core.begin(), core.end(), [](const std::string& part) { return isNumber(part); }))
        return std::nullopt;
    Version version { { core[0], core[1], core[2] }, {} };
    if (dash == std::string_view::npos)
        return version;
    if (!allowPrerelease)
        return std::nullopt;
    version.prerelease = split(text.substr(dash + 1), '.');
    for (const auto& part : version.prerelease)
    {
        const auto valid = !part.empty() && std::all_of(part.begin(), part.end(), [](char value)
        {
            return isDigit(value) || (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || value == '-';
        });
        const auto numeric = std::all_of(part.begin(), part.end(), isDigit);
        if (!valid || (numeric && !isNumber(part)))
            return std::nullopt;
    }
    return version;
}

int compareNumbers(const std::string& left, const std::string& right) noexcept
{
    if (left.size() != right.size())
        return left.size() < right.size() ? -1 : 1;
    return left < right ? -1 : (left == right ? 0 : 1);
}

int compareVersions(const Version& left, const Version& right)
{
    for (std::size_t index = 0; index < 3; ++index)
        if (const auto result = compareNumbers(left.core[index], right.core[index]); result != 0)
            return result;
    if (left.prerelease.empty() || right.prerelease.empty())
        return left.prerelease.empty() == right.prerelease.empty() ? 0 : (left.prerelease.empty() ? 1 : -1);
    for (std::size_t index = 0; index < std::min(left.prerelease.size(), right.prerelease.size()); ++index)
    {
        const auto& a = left.prerelease[index];
        const auto& b = right.prerelease[index];
        const auto aNumber = std::all_of(a.begin(), a.end(), isDigit);
        const auto bNumber = std::all_of(b.begin(), b.end(), isDigit);
        if (aNumber != bNumber)
            return aNumber ? -1 : 1;
        const auto result = aNumber ? compareNumbers(a, b) : (a < b ? -1 : (a == b ? 0 : 1));
        if (result != 0)
            return result;
    }
    if (left.prerelease.size() == right.prerelease.size())
        return 0;
    return left.prerelease.size() < right.prerelease.size() ? -1 : 1;
}

std::optional<std::string> text(const juce::var& value)
{
    if (!value.isString())
        return std::nullopt;
    return value.toString().toStdString();
}

std::optional<std::int64_t> integer(const juce::var& value)
{
    if (!value.isInt() && !value.isInt64())
        return std::nullopt;
    return static_cast<std::int64_t>(static_cast<juce::int64>(value));
}

std::optional<bool> flag(const juce::var& value)
{
    if (!value.isBool())
        return std::nullopt;
    return static_cast<bool>(value);
}

UpdateResult upToDate()
{
    return { UpdateStatus::UpToDate, std::nullopt, {} };
}

UpdateResult failed(std::string reason)
{
    return { UpdateStatus::Error, std::nullopt, std::move(reason) };
}

const std::string incomplete { "The release on GitHub is not complete. Try again later." };

// A read gives the parsed JSON, a missing resource (404), or a check error.
struct Read
{
    std::optional<juce::var> json;
    bool missing { false };
    std::string error;
};

Read read(UpdateApi& api, const std::string& path)
{
    const auto response = api.get(repositoryPath + path);
    if (response.status == 404)
        return { std::nullopt, true, {} };
    if (response.status == 0)
        return { std::nullopt, false, response.error.empty() ? "Solstice could not connect to GitHub." : response.error };
    if (response.status >= 300 && response.status < 400)
        return { std::nullopt, false, "GitHub sent a redirect. Solstice does not follow redirects." };
    if (response.status == 403 || response.status == 429)
        return { std::nullopt, false, "GitHub limited the update checks. Try again later." };
    if (response.status != 200)
        return { std::nullopt, false, "GitHub sent HTTP status " + std::to_string(response.status) + "." };
    juce::var json;
    if (juce::JSON::parse(juce::String::fromUTF8(response.body.data(), static_cast<int>(response.body.size())), json).failed()
        || !json.isObject())
        return { std::nullopt, false, "GitHub sent data that Solstice cannot read." };
    return { std::move(json), false, {} };
}

// Finds the one uploaded installer with the exact name. A duplicate, a bad ID, an empty file, or a bad digest gives
// nothing.
std::optional<UpdateOffer> installerAsset(const juce::var& release, const std::string& name)
{
    const auto* assets = release["assets"].getArray();
    if (assets == nullptr)
        return std::nullopt;
    std::optional<UpdateOffer> found;
    for (const auto& asset : *assets)
    {
        if (text(asset["name"]) != name)
            continue;
        if (found)
            return std::nullopt;
        const auto id = integer(asset["id"]);
        const auto size = integer(asset["size"]);
        const auto digest = text(asset["digest"]);
        if (!id || *id <= 0 || !size || *size <= 0 || !digest || !isDigest(*digest)
            || text(asset["state"]) != std::string("uploaded"))
            return std::nullopt;
        found = UpdateOffer {};
        found->installer = name;
        found->assetId = *id;
        found->size = *size;
        found->digest = *digest;
    }
    return found;
}

UpdateResult checkStable(const InstalledBuild& installed, UpdateApi& api)
{
    const auto current = parseVersion(installed.version, true);
    if (!current)
        return failed("This build has no valid version.");

    const auto latest = read(api, "/releases/latest");
    if (latest.missing)
        return upToDate();
    if (!latest.json)
        return failed(latest.error);
    const auto& release = *latest.json;
    const auto tag = text(release["tag_name"]);
    const auto id = integer(release["id"]);
    if (!tag || tag->size() < 2 || tag->front() != 'v' || !id || *id <= 0 || flag(release["draft"]) != false
        || flag(release["prerelease"]) != false)
        return failed(incomplete);
    const auto version = parseVersion(std::string_view(*tag).substr(1), false);
    if (!version)
        return failed(incomplete);
    if (compareVersions(*version, *current) <= 0)
        return upToDate();

    const auto versionText = tag->substr(1);
    auto offer = installerAsset(release, "Solstice-" + versionText + "-windows-x64-setup.exe");
    if (!offer)
        return failed(incomplete);
    offer->channel = UpdateChannel::Stable;
    offer->tag = *tag;
    offer->releaseId = *id;
    offer->version = versionText;
    return { UpdateStatus::Available, std::move(offer), {} };
}

// The final record that publish-dev.ps1 writes after the upload. A release with no record, or with two, gives nothing.
std::optional<juce::var> devRecord(const std::string& body)
{
    const auto start = body.find(recordStart);
    if (start == std::string::npos || body.find(recordStart, start + 1) != std::string::npos)
        return std::nullopt;
    const auto from = start + recordStart.size();
    const auto end = body.find("-->", from);
    if (end == std::string::npos)
        return std::nullopt;
    juce::var record;
    if (juce::JSON::parse(juce::String::fromUTF8(body.data() + from, static_cast<int>(end - from)), record).failed()
        || !record.isObject())
        return std::nullopt;
    return record;
}

// Reads the Dev tag and release, and returns the offer that the tag, the record, and the uploaded asset agree on.
struct DevRead
{
    std::optional<UpdateOffer> offer;
    bool missing { false };
    std::string error;
};

DevRead readDev(UpdateApi& api)
{
    const auto releaseRead = read(api, "/releases/tags/dev");
    if (releaseRead.missing)
        return { std::nullopt, true, {} };
    if (!releaseRead.json)
        return { std::nullopt, false, releaseRead.error };
    const auto& release = *releaseRead.json;
    const auto id = integer(release["id"]);
    const auto body = text(release["body"]);
    if (text(release["tag_name"]) != std::string("dev") || !id || *id <= 0 || flag(release["draft"]) != false
        || flag(release["prerelease"]) != true || !body)
        return { std::nullopt, false, incomplete };
    const auto record = devRecord(*body);
    if (!record)
        return { std::nullopt, false, incomplete };

    const auto& installer = (*record)["installer"];
    const auto schema = integer((*record)["schema"]);
    const auto version = text((*record)["version"]);
    const auto commit = text((*record)["commit"]);
    const auto name = text(installer["name"]);
    const auto assetId = integer(installer["assetId"]);
    const auto size = integer(installer["size"]);
    const auto digest = text(installer["digest"]);
    if (schema != 1 || !version || !parseVersion(*version, true) || !commit || !isCommit(*commit)
        || !assetId || !size || !digest || text(release["target_commitish"]) != *commit)
        return { std::nullopt, false, incomplete };
    const auto commitInstaller = "Solstice-dev-windows-x64-setup-" + *commit + ".exe";
    if (name != devInstaller && name != commitInstaller)
        return { std::nullopt, false, incomplete };

    // The tag must point at the commit of the record, so a moved tag with the old assets gives no offer.
    const auto tagRead = read(api, "/git/ref/tags/dev");
    if (!tagRead.json)
        return { std::nullopt, false, tagRead.missing ? incomplete : tagRead.error };
    const auto& object = (*tagRead.json)["object"];
    if (text(object["type"]) != std::string("commit") || text(object["sha"]) != *commit)
        return { std::nullopt, false, incomplete };

    auto offer = installerAsset(release, *name);
    if (!offer || offer->assetId != *assetId || offer->size != *size || offer->digest != *digest)
        return { std::nullopt, false, incomplete };
    offer->channel = UpdateChannel::Dev;
    offer->tag = "dev";
    offer->releaseId = *id;
    offer->version = *version;
    offer->commit = *commit;
    return { std::move(offer), false, {} };
}

UpdateResult checkDev(const InstalledBuild& installed, UpdateApi& api)
{
    const auto current = parseVersion(installed.version, true);
    if (!current || !isCommit(installed.commit))
        return failed("This build has no valid version and commit.");

    const auto first = readDev(api);
    if (first.missing)
        return upToDate();
    if (!first.offer)
        return failed(first.error);
    const auto& offer = *first.offer;
    // The same commit is the installed build, also if the installer asset changed.
    if (offer.commit == installed.commit)
        return upToDate();
    if (compareVersions(*parseVersion(offer.version, true), *current) < 0)
        return upToDate();

    const auto compare = read(api, "/compare/" + installed.commit + "..." + offer.commit);
    if (compare.missing)
        return upToDate();
    if (!compare.json)
        return failed(compare.error);
    const auto& comparison = *compare.json;
    const auto ahead = integer(comparison["ahead_by"]);
    if (text(comparison["status"]) != std::string("ahead") || !ahead || *ahead <= 0
        || text(comparison["merge_base_commit"]["sha"]) != installed.commit)
        return upToDate();

    // A publication in progress can change the release during the check. The second read must give the same offer.
    const auto second = readDev(api);
    if (!second.offer || *second.offer != offer)
        return failed("The Dev release changed during the check. Try again later.");
    return { UpdateStatus::Available, offer, {} };
}

#ifdef _WIN32
std::wstring wide(const std::string& value)
{
    return juce::String::fromUTF8(value.c_str()).toWideCharPointer();
}

// One asynchronous WinHTTP request. WinHTTP keeps a shared_ptr to it as the context value of the request handle, and
// the callback deletes that reference at HANDLE_CLOSING. So the state lives until WinHTTP sends the last callback,
// also after the worker stops waiting. The recursive mutex allows a callback on the thread that made the WinHTTP call.
struct AsyncRequest
{
    std::recursive_mutex mutex;
    std::condition_variable_any changed;
    HINTERNET handle { nullptr };
    bool closed { false };
    bool finished { false };
    UpdateApiResponse response;
    std::array<char, 65536> buffer {};

    // Closes the handle one time. Async WinHTTP allows the close on any thread, also while an operation is pending.
    void close()
    {
        const std::lock_guard lock(mutex);
        if (!closed && handle != nullptr)
            WinHttpCloseHandle(handle);
        closed = true;
        changed.notify_all();
    }

    void finish(std::string error = {})
    {
        if (!error.empty())
            response = { 0, {}, std::move(error) };
        finished = true;
        changed.notify_all();
    }
};

using RequestReference = std::shared_ptr<AsyncRequest>;

const std::string connectError { "Solstice could not connect to GitHub." };
const std::string timeoutError { "The update check took too long." };
const std::string stoppedError { "The update check stopped." };

void CALLBACK requestCallback(HINTERNET, DWORD_PTR context, DWORD status, LPVOID information, DWORD length)
{
    // The session and connection handles have no context.
    if (context == 0)
        return;
    auto* reference = reinterpret_cast<RequestReference*>(context);
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)
    {
        delete reference;
        return;
    }

    auto& request = **reference;
    const std::lock_guard lock(request.mutex);
    if (request.closed || request.finished)
        return;
    const auto queryData = [&request]
    {
        if (!WinHttpQueryDataAvailable(request.handle, nullptr))
            request.finish("The GitHub response stopped.");
    };
    switch (status)
    {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            if (!WinHttpReceiveResponse(request.handle, nullptr))
                request.finish(connectError);
            return;
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        {
            DWORD code = 0;
            DWORD size = sizeof(code);
            if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                     WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
            {
                request.finish("GitHub sent no status.");
                return;
            }
            request.response.status = static_cast<int>(code);
            queryData();
            return;
        }
        case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE:
        {
            const auto available = information != nullptr ? *static_cast<DWORD*>(information) : 0;
            if (available == 0)
                request.finish();
            else if (request.response.body.size() + available > maximumBody)
                request.finish("The GitHub response is too large.");
            else if (!WinHttpReadData(request.handle, request.buffer.data(),
                                      std::min<DWORD>(available, static_cast<DWORD>(request.buffer.size())), nullptr))
                request.finish("The GitHub response stopped.");
            return;
        }
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            if (length == 0)
            {
                request.finish();
                return;
            }
            if (request.response.body.size() + length > maximumBody)
            {
                request.finish("The GitHub response is too large.");
                return;
            }
            request.response.body.append(request.buffer.data(), length);
            queryData();
            return;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        {
            const auto* result = static_cast<WINHTTP_ASYNC_RESULT*>(information);
            request.finish(result != nullptr && result->dwError == ERROR_WINHTTP_TIMEOUT ? timeoutError : connectError);
            return;
        }
        default:
            return;
    }
}

bool setOption(HINTERNET handle, DWORD option, DWORD value)
{
    return WinHttpSetOption(handle, option, &value, sizeof(value)) != FALSE;
}

// The asynchronous WinHTTP client of one check. get waits on the worker until the request ends, the deadline passes,
// or cancel runs. It does not wait for WinHTTP to release the request, so cancel and the deadline return at once.
class GitHubApi final : public UpdateApi
{
public:
    GitHubApi(const std::string& userAgent, std::wstring host, INTERNET_PORT port, std::chrono::milliseconds deadline)
        : host_(std::move(host)), port_(port), deadline_(std::chrono::steady_clock::now() + deadline)
    {
        session_ = WinHttpOpen(wide(userAgent).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
        if (session_ == nullptr)
            return;
        // The status callback must be set before WinHTTP makes the child handles, so they inherit it.
        const auto callback = WinHttpSetStatusCallback(
            session_, requestCallback, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
        if (callback == WINHTTP_INVALID_STATUS_CALLBACK
            || !setOption(session_, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER))
            return;
        connect_ = WinHttpConnect(session_, host_.c_str(), port_, 0);
    }

    ~GitHubApi() override
    {
        cancel();
        // Async handles close without a wait. The request state stays alive until its HANDLE_CLOSING callback.
        if (connect_ != nullptr)
            WinHttpCloseHandle(connect_);
        if (session_ != nullptr)
            WinHttpCloseHandle(session_);
    }

    UpdateApiResponse get(const std::string& path) override
    {
        auto request = std::make_shared<AsyncRequest>();
        {
            const std::lock_guard lock(mutex_);
            if (cancelled_)
                return { 0, {}, stoppedError };
            if (connect_ == nullptr)
                return { 0, {}, connectError };
            if (std::chrono::steady_clock::now() >= deadline_)
                return { 0, {}, timeoutError };
            if (!open(request, path))
                return { 0, {}, connectError };
            current_ = request;
        }

        {
            std::unique_lock lock(request->mutex);
            if (!request->closed
                && !WinHttpSendRequest(request->handle,
                                       L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n",
                                       static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
                request->finish(connectError);
            request->changed.wait_until(lock, deadline_, [&request] { return request->finished || request->closed; });
        }
        request->close();

        const std::lock_guard lock(mutex_);
        current_.reset();
        const std::lock_guard requestLock(request->mutex);
        if (cancelled_)
            return { 0, {}, stoppedError };
        if (!request->finished)
            return { 0, {}, timeoutError };
        return request->response;
    }

    void cancel() noexcept override
    {
        std::shared_ptr<AsyncRequest> request;
        {
            const std::lock_guard lock(mutex_);
            cancelled_ = true;
            request = current_;
        }
        if (request != nullptr)
            request->close();
    }

private:
    // Opens the request handle and binds its state. Each security option must apply, or the request does not start.
    bool open(const std::shared_ptr<AsyncRequest>& request, const std::string& path)
    {
        auto handle = WinHttpOpenRequest(connect_, L"GET", wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (handle == nullptr)
            return false;
        auto* reference = new RequestReference(request);
        auto context = reinterpret_cast<DWORD_PTR>(reference);
        if (!WinHttpSetOption(handle, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)))
        {
            delete reference;
            WinHttpCloseHandle(handle);
            return false;
        }
        // From here, HANDLE_CLOSING deletes the reference.
        request->handle = handle;
        const auto left = std::max(1, static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - std::chrono::steady_clock::now()).count()));
        if (!setOption(handle, WINHTTP_OPTION_DISABLE_FEATURE,
                       WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION)
            || !setOption(handle, WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH)
            || !WinHttpSetTimeouts(handle, left, left, left, left))
        {
            request->close();
            return false;
        }
        return true;
    }

    std::wstring host_;
    INTERNET_PORT port_;
    std::chrono::steady_clock::time_point deadline_;
    HINTERNET session_ { nullptr };
    HINTERNET connect_ { nullptr };
    std::mutex mutex_;
    bool cancelled_ { false };
    std::shared_ptr<AsyncRequest> current_;
};
#else
const std::string connectError { "Solstice could not connect to GitHub." };
const std::string timeoutError { "The update check took too long." };
const std::string stoppedError { "The update check stopped." };

class GitHubApi final : public UpdateApi
{
public:
    GitHubApi(std::string userAgent, std::string host, int port, std::chrono::milliseconds deadline)
        : userAgent_(std::move(userAgent)),
          host_(std::move(host)),
          port_(port),
          deadline_(std::chrono::steady_clock::now() + deadline)
    {
    }

    ~GitHubApi() override
    {
        cancel();
    }

    UpdateApiResponse get(const std::string& path) override
    {
        {
            const std::lock_guard lock(mutex_);
            if (cancelled_)
                return { 0, {}, stoppedError };
            if (std::chrono::steady_clock::now() >= deadline_)
                return { 0, {}, timeoutError };
        }
        const std::string url = "https://" + host_ + (port_ == 443 ? "" : ":" + std::to_string(port_)) + path;
        int pipefd[2] { -1, -1 };
        if (::pipe(pipefd) != 0)
            return { 0, {}, connectError };
        ::fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
        const pid_t pid = ::fork();
        if (pid < 0) {
            ::close(pipefd[0]);
            ::close(pipefd[1]);
            return { 0, {}, connectError };
        }
        if (pid == 0) {
            ::setpgid(0, 0);
            const int devnull = ::open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                ::dup2(devnull, STDIN_FILENO);
                ::dup2(devnull, STDERR_FILENO);
                if (devnull > STDERR_FILENO)
                    ::close(devnull);
            }
            ::dup2(pipefd[1], STDOUT_FILENO);
            ::close(pipefd[0]);
            ::close(pipefd[1]);
            char* const argv[] = {
                const_cast<char*>("curl"),
                const_cast<char*>("-sS"),
                const_cast<char*>("-i"),
                const_cast<char*>("--http1.1"),
                const_cast<char*>("--max-redirs"), const_cast<char*>("0"),
                const_cast<char*>("--proto"), const_cast<char*>("=https"),
                const_cast<char*>("-H"), const_cast<char*>("Accept: application/vnd.github+json"),
                const_cast<char*>("-H"), const_cast<char*>("X-GitHub-Api-Version: 2022-11-28"),
                const_cast<char*>("--user-agent"), const_cast<char*>(userAgent_.c_str()),
                const_cast<char*>("--"),
                const_cast<char*>(url.c_str()),
                nullptr
            };
            ::execv("/usr/bin/curl", argv);
            ::_exit(127);
        }
        ::close(pipefd[1]);
        ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
        {
            const std::lock_guard lock(mutex_);
            if (cancelled_) {
                ::kill(-pid, SIGKILL);
                ::waitpid(pid, nullptr, 0);
                ::close(pipefd[0]);
                return { 0, {}, stoppedError };
            }
            activePid_ = pid;
        }
        std::string raw;
        std::array<char, 65536> buf {};
        std::string error;
        for (;;) {
            {
                const std::lock_guard lock(mutex_);
                if (cancelled_) {
                    error = stoppedError;
                    break;
                }
            }
            if (std::chrono::steady_clock::now() >= deadline_) {
                error = timeoutError;
                break;
            }
            struct pollfd pfd { pipefd[0], POLLIN, 0 };
            const int ready = ::poll(&pfd, 1, 50);
            if (ready < 0) {
                if (errno == EINTR)
                    continue;
                error = connectError;
                break;
            }
            if (ready == 0)
                continue;
            const ssize_t n = ::read(pipefd[0], buf.data(), buf.size());
            if (n > 0) {
                if (raw.size() + static_cast<std::size_t>(n) > maximumBody + 65536) {
                    error = "The GitHub response is too large.";
                    break;
                }
                raw.append(buf.data(), static_cast<std::size_t>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                error = connectError;
                break;
            }
        }
        ::close(pipefd[0]);
        {
            const std::lock_guard lock(mutex_);
            if (!error.empty())
                ::kill(-pid, SIGKILL);
            ::waitpid(pid, nullptr, 0);
            activePid_ = -1;
        }
        if (!error.empty())
            return { 0, {}, std::move(error) };
        const auto sep = raw.find("\r\n\r\n");
        if (sep == std::string::npos)
            return { 0, {}, connectError };
        const auto headerBlock = raw.substr(0, sep);
        const auto firstEnd = headerBlock.find("\r\n");
        const auto statusLine = headerBlock.substr(0, firstEnd);
        int code = 0;
        const auto sp = statusLine.find(' ');
        if (sp != std::string::npos) {
            try {
                code = std::stoi(statusLine.substr(sp + 1));
            } catch (...) {
                code = 0;
            }
        }
        if (code == 0)
            return { 0, {}, "GitHub sent no status." };
        auto body = raw.substr(sep + 4);
        if (body.size() > maximumBody)
            return { 0, {}, "The GitHub response is too large." };
        return { code, std::move(body), {} };
    }

    void cancel() noexcept override
    {
        const std::lock_guard lock(mutex_);
        cancelled_ = true;
        if (activePid_ > 0)
            ::kill(-activePid_, SIGKILL);
    }

private:
    std::string userAgent_;
    std::string host_;
    int port_;
    std::chrono::steady_clock::time_point deadline_;
    std::mutex mutex_;
    bool cancelled_ { false };
    pid_t activePid_ { -1 };
};
#endif

std::string offerLabel(const UpdateOffer& offer)
{
    return offer.channel == UpdateChannel::Dev ? "Dev " + offer.version : offer.version;
}

std::string offerDetail(const UpdateOffer& offer)
{
    auto detail = (offer.channel == UpdateChannel::Dev ? "Dev " : "Stable ") + offer.version;
    if (offer.channel == UpdateChannel::Dev)
        detail += ", build " + offer.commit;
    return detail + ". Installer " + offer.installer + ", SHA-256 " + offer.digest.substr(7) + ".";
}

std::string handoffText(const UpdateOffer& offer)
{
    return "The release page of Solstice " + offerLabel(offer) + " is open in the browser.\n\n"
        + (offer.channel == UpdateChannel::Dev ? "Build: " + offer.commit + "\n" : std::string())
        + "Installer: " + offer.installer + "\nSHA-256: " + offer.digest.substr(7) + "\n\n"
        + "Before you run the installer, compare its hash with this SHA-256 value. "
          "In PowerShell, use Get-FileHash -Algorithm SHA256. If the values are different, do not run the file.\n\n"
          "Solstice does not download or run the installer. Save your work and close Solstice before you run it.";
}
} // namespace

UpdateChannel updateChannel(std::string_view stamp) noexcept
{
    if (stamp == "Stable")
        return UpdateChannel::Stable;
    if (stamp == "Dev")
        return UpdateChannel::Dev;
    return UpdateChannel::Local;
}

bool UpdateOffer::operator==(const UpdateOffer& other) const noexcept
{
    return channel == other.channel && tag == other.tag && releaseId == other.releaseId && version == other.version
        && commit == other.commit && installer == other.installer && assetId == other.assetId && size == other.size
        && digest == other.digest;
}

std::unique_ptr<UpdateApi> makeGitHubApi(const std::string& userAgent)
{
#ifdef _WIN32
    return std::make_unique<GitHubApi>(userAgent, L"api.github.com", static_cast<INTERNET_PORT>(INTERNET_DEFAULT_HTTPS_PORT),
                                       std::chrono::duration_cast<std::chrono::milliseconds>(checkDeadline));
#else
    return std::make_unique<GitHubApi>(userAgent, "api.github.com", 443,
                                       std::chrono::duration_cast<std::chrono::milliseconds>(checkDeadline));
#endif
}

std::unique_ptr<UpdateApi> makeHttpsApiForTest(const std::string& host, int port, std::chrono::milliseconds deadline)
{
#ifdef _WIN32
    return std::make_unique<GitHubApi>("Solstice-test", wide(host), static_cast<INTERNET_PORT>(port), deadline);
#else
    return std::make_unique<GitHubApi>("Solstice-test", host, port, deadline);
#endif
}

UpdateResult checkForUpdate(const InstalledBuild& installed, UpdateApi& api)
{
    switch (installed.channel)
    {
        case UpdateChannel::Stable:
            return checkStable(installed, api);
        case UpdateChannel::Dev:
            return checkDev(installed, api);
        case UpdateChannel::Local:
            break;
    }
    return upToDate();
}

std::string releasePageUrl(const UpdateOffer& offer)
{
    return "https://github.com/sabbour/solstice/releases/tag/" + offer.tag;
}

UpdateWorker::UpdateWorker(InstalledBuild installed, MakeApi makeApi, Post post)
    : installed_(std::move(installed)), makeApi_(std::move(makeApi)), post_(std::move(post))
{
}

UpdateWorker::~UpdateWorker()
{
    *alive_ = false;
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->stopped = true;
        if (shared_->api != nullptr)
            shared_->api->cancel();
    }
    if (thread_.joinable())
        thread_.join();
}

bool UpdateWorker::start(Done done)
{
    if (running_)
        return false;
    if (thread_.joinable())
        thread_.join();
    running_ = true;
    try
    {
        thread_ = std::thread([this, done = std::move(done), shared = shared_, alive = alive_]() mutable
        {
            UpdateResult result = failed("The update check did not complete.");
            std::unique_ptr<UpdateApi> api;
            try
            {
                api = makeApi_();
            }
            catch (...)
            {
            }
            if (api != nullptr)
            {
                {
                    const std::lock_guard lock(shared->mutex);
                    if (shared->stopped)
                        return;
                    shared->api = api.get();
                }
                try
                {
                    result = checkForUpdate(installed_, *api);
                }
                catch (...)
                {
                    result = failed("The update check did not complete.");
                }
                // The destructor can call cancel until this point, so the API stays alive until the pointer clears.
                const std::lock_guard lock(shared->mutex);
                shared->api = nullptr;
            }
            api.reset();
            try
            {
                post_([this, alive, done = std::move(done), result = std::move(result)]
                {
                    if (!*alive)
                        return;
                    running_ = false;
                    done(result);
                });
            }
            catch (...)
            {
            }
        });
    }
    catch (...)
    {
        running_ = false;
        return false;
    }
    return true;
}

UpdateController::UpdateController(Actions actions) : actions_(std::move(actions))
{
}

void UpdateController::checkInBackground()
{
    start(Request::Background);
}

void UpdateController::checkNow()
{
    // A running background check reports its result as a manual check.
    if (request_ == Request::Background)
        request_ = Request::Manual;
    else
        start(Request::Manual);
}

void UpdateController::viewRelease()
{
    start(offer_ ? Request::View : Request::Manual);
}

editor::UpdateMenu UpdateController::menu() const
{
    editor::UpdateMenu menu;
    menu.checking = request_ != Request::None;
    if (offer_)
    {
        menu.release = offerLabel(*offer_);
        menu.detail = offerDetail(*offer_);
    }
    return menu;
}

void UpdateController::start(Request request)
{
    if (request_ != Request::None || !actions_.start)
        return;
    request_ = request;
    if (!actions_.start([this](const UpdateResult& result)
        {
            const auto finished = request_;
            request_ = Request::None;
            finish(finished, result);
        }))
    {
        request_ = Request::None;
        if (request != Request::Background && actions_.inform)
            actions_.inform("Solstice could not start the update check. Try again later.");
        return;
    }
    if (actions_.changed)
        actions_.changed();
}

void UpdateController::finish(Request request, const UpdateResult& result)
{
    const auto previous = offer_;
    // A new check always replaces the offer, so a failed check removes an offer that it cannot confirm.
    offer_ = result.status == UpdateStatus::Available ? result.offer : std::nullopt;
    if (actions_.changed)
        actions_.changed();

    const auto inform = [this](const std::string& message)
    {
        if (actions_.inform)
            actions_.inform(message);
    };
    if (request == Request::View)
    {
        if (offer_ && previous && *offer_ == *previous)
        {
            if (actions_.openUrl)
                actions_.openUrl(releasePageUrl(*offer_));
            inform(handoffText(*offer_));
        }
        else if (offer_)
            inform("The release changed after the last check, so Solstice did not open the release page. "
                   "The app menu now shows Solstice " + offerLabel(*offer_) + ".");
        else if (result.status == UpdateStatus::Error)
            inform("Solstice could not confirm the release, so it did not open the release page. " + result.error);
        else
            inform("The release is not available now, so Solstice did not open the release page.");
        return;
    }
    if (request != Request::Manual)
        return;
    if (result.status == UpdateStatus::Error)
        inform("Solstice could not check for updates. " + result.error);
    else if (offer_)
        inform("Solstice " + offerLabel(*offer_) + " is available. Open the app menu and select View Release.");
    else
        inform("Solstice is up to date.");
}
} // namespace solstice::app
