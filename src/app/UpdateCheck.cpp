#include "UpdateCheck.h"

#include <juce_core/juce_core.h>

#include <Windows.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <chrono>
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
    return static_cast<std::int64_t>(value);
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
    if (schema != 1 || !version || !parseVersion(*version, true) || !commit || !isCommit(*commit) || name != devInstaller
        || !assetId || !size || !digest || text(release["target_commitish"]) != *commit)
        return { std::nullopt, false, incomplete };

    // The tag must point at the commit of the record, so a moved tag with the old assets gives no offer.
    const auto tagRead = read(api, "/git/ref/tags/dev");
    if (!tagRead.json)
        return { std::nullopt, false, tagRead.missing ? incomplete : tagRead.error };
    const auto& object = (*tagRead.json)["object"];
    if (text(object["type"]) != std::string("commit") || text(object["sha"]) != *commit)
        return { std::nullopt, false, incomplete };

    auto offer = installerAsset(release, devInstaller);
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

std::wstring wide(const std::string& value)
{
    return juce::String::fromUTF8(value.c_str()).toWideCharPointer();
}

// The WinHTTP client of one check. cancel closes the open handles, which stops a call in progress on the worker.
class GitHubApi final : public UpdateApi
{
public:
    explicit GitHubApi(const std::string& userAgent)
        : agent_(wide(userAgent)), deadline_(std::chrono::steady_clock::now() + checkDeadline)
    {
    }

    ~GitHubApi() override
    {
        cancel();
    }

    UpdateApiResponse get(const std::string& path) override
    {
        HINTERNET request = nullptr;
        {
            const std::lock_guard lock(mutex_);
            if (cancelled_)
                return { 0, {}, "The update check stopped." };
            if (session_ == nullptr)
            {
                session_ = WinHttpOpen(agent_.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0);
                if (session_ == nullptr)
                    return { 0, {}, "Solstice could not start an HTTPS session." };
                DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
                WinHttpSetOption(session_, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
                connect_ = WinHttpConnect(session_, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
                if (connect_ == nullptr)
                    return { 0, {}, "Solstice could not connect to GitHub." };
            }
            request_ = WinHttpOpenRequest(connect_, L"GET", wide(path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
            request = request_;
        }
        auto response = send(request);
        const std::lock_guard lock(mutex_);
        if (request_ != nullptr)
        {
            WinHttpCloseHandle(request_);
            request_ = nullptr;
        }
        if (cancelled_)
            return { 0, {}, "The update check stopped." };
        return response;
    }

    void cancel() noexcept override
    {
        const std::lock_guard lock(mutex_);
        cancelled_ = true;
        for (auto* handle : { &request_, &connect_, &session_ })
        {
            if (*handle != nullptr)
                WinHttpCloseHandle(*handle);
            *handle = nullptr;
        }
    }

private:
    int remainingMilliseconds() const
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - std::chrono::steady_clock::now());
        return static_cast<int>(std::max<std::int64_t>(0, left.count()));
    }

    UpdateApiResponse send(HINTERNET request) const
    {
        const auto timeout = "The update check took too long.";
        if (request == nullptr)
            return { 0, {}, "Solstice could not connect to GitHub." };
        const auto left = remainingMilliseconds();
        if (left <= 0)
            return { 0, {}, timeout };
        DWORD features = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof(features));
        DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        WinHttpSetOption(request, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof(logon));
        WinHttpSetTimeouts(request, left, left, left, left);
        const wchar_t* headers = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
        if (!WinHttpSendRequest(request, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
            || !WinHttpReceiveResponse(request, nullptr))
            return { 0, {}, GetLastError() == ERROR_WINHTTP_TIMEOUT ? timeout : "Solstice could not connect to GitHub." };

        DWORD status = 0;
        DWORD length = sizeof(status);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status, &length, WINHTTP_NO_HEADER_INDEX))
            return { 0, {}, "GitHub sent no status." };

        UpdateApiResponse response { static_cast<int>(status), {}, {} };
        std::array<char, 65536> buffer {};
        while (true)
        {
            if (remainingMilliseconds() <= 0)
                return { 0, {}, timeout };
            DWORD read = 0;
            if (!WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), &read))
                return { 0, {}, GetLastError() == ERROR_WINHTTP_TIMEOUT ? timeout : "The GitHub response stopped." };
            if (read == 0)
                return response;
            if (response.body.size() + read > maximumBody)
                return { 0, {}, "The GitHub response is too large." };
            response.body.append(buffer.data(), read);
        }
    }

    std::wstring agent_;
    std::chrono::steady_clock::time_point deadline_;
    std::mutex mutex_;
    bool cancelled_ { false };
    HINTERNET session_ { nullptr };
    HINTERNET connect_ { nullptr };
    HINTERNET request_ { nullptr };
};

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
    return std::make_unique<GitHubApi>(userAgent);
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
    thread_ = std::thread([this, done = std::move(done), shared = shared_, alive = alive_]() mutable
    {
        UpdateResult result;
        try
        {
            auto api = makeApi_();
            {
                const std::lock_guard lock(shared->mutex);
                if (shared->stopped)
                    return;
                shared->api = api.get();
            }
            result = checkForUpdate(installed_, *api);
            const std::lock_guard lock(shared->mutex);
            shared->api = nullptr;
        }
        catch (const std::exception&)
        {
            const std::lock_guard lock(shared->mutex);
            shared->api = nullptr;
            result = failed("The update check did not complete.");
        }
        post_([this, alive, done = std::move(done), result = std::move(result)]
        {
            if (!*alive)
                return;
            running_ = false;
            done(result);
        });
    });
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
