#include "PrismYouTubeImport.h"

#include "SafeProcess.h"
#include "Win.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace solstice::app {
namespace {

constexpr std::size_t kMaximumDisplayName = 256;
constexpr std::size_t kMaximumProcessOutputBytes = 256 * 1024;
constexpr std::uintmax_t kMaximumManifestBytes = 64 * 1024;
constexpr std::uintmax_t kMaximumToolAssetBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t kMaximumWavBytes = 1024ULL * 1024ULL * 1024ULL;
constexpr auto kProcessTimeout = std::chrono::minutes(10);
constexpr auto kProvisionTimeout = std::chrono::minutes(15);
constexpr auto kHttpsTimeout = std::chrono::seconds(30);
constexpr std::size_t kMaximumRedirects = 5;
constexpr std::size_t kMaximumSearchResults = 6;
constexpr std::size_t kMaximumThumbnailUrl = 2048;
constexpr std::size_t kMaximumThumbnailBytes = 512 * 1024;
constexpr auto kThumbnailTimeout = std::chrono::seconds(10);
constexpr std::string_view kActiveToolsFile = "youtube-active.json";
constexpr std::string_view kToolGenerationsDirectory = "youtube-versions";
std::atomic<std::uint64_t> nextStageNumber { 0 };
std::atomic<std::uint64_t> nextToolGeneration { 0 };

bool cancelled(const std::function<bool()>& cancellation);

class PrivateStage final
{
public:
    explicit PrivateStage(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~PrivateStage()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

class ToolGeneration final
{
public:
    explicit ToolGeneration(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~ToolGeneration()
    {
        if (! path_.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(path_, ignored);
        }
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

    void activate() noexcept
    {
        path_.clear();
    }

private:
    std::filesystem::path path_;
};

enum class StageToolStatus {
    Ready,
    InvalidBundle,
    Cancelled,
    TimedOut,
    DownloadError,
    IoError
};

bool validDigest(std::string_view digest)
{
    if (digest.size() != 64)
        return false;
    return std::all_of(digest.begin(), digest.end(), [](const char value) {
        return (value >= '0' && value <= '9')
            || (value >= 'A' && value <= 'F')
            || (value >= 'a' && value <= 'f');
    });
}

std::string upperDigest(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) {
                       return static_cast<char>(std::toupper(part));
                   });
    return value;
}

bool completePin(const PrismYouTubeToolPin& pin)
{
    if (pin.executable.empty() || pin.version.empty()
        || pin.architecture != "windows-x64"
        || ! validDigest(pin.sha256)
        || pin.downloadUrl.empty() || pin.license.empty()
        || pin.assetName.empty() || ! validDigest(pin.assetSha256)
        || pin.checksumUrl.empty() || pin.licenseUrl.empty()
        || pin.sourceUrl.empty() || pin.buildSourceUrl.empty())
        return false;

    std::error_code error;
    if (! std::filesystem::is_regular_file(pin.executable, error) || error)
        return false;
    const auto digest = win::sha256File(pin.executable);
    return digest.status.ok && digest.sha256 == upperDigest(pin.sha256);
}

bool verifiedTools(const PrismYouTubeToolPins& tools)
{
    return completePin(tools.ytDlp)
        && completePin(tools.deno)
        && completePin(tools.ffmpeg);
}

std::optional<std::string> readManifest(
    const std::filesystem::path& path)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaximumManifestBytes)
        return std::nullopt;

    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (! stream)
        return std::nullopt;
    return bytes;
}

bool httpsUrl(std::string_view value)
{
    return value.rfind("https://", 0) == 0 && value.size() > 8;
}

#ifdef _WIN32
struct ParsedHttpsUrl {
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring path;
};

std::optional<ParsedHttpsUrl> parseHttpsUrl(std::string_view value)
{
    const juce::String wideValue = juce::String::fromUTF8(
        value.data(), static_cast<int>(value.size()));
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    std::array<wchar_t, 256> host {};
    std::array<wchar_t, 8192> path {};
    std::array<wchar_t, 8192> extra {};
    std::array<wchar_t, 256> user {};
    std::array<wchar_t, 256> password {};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    parts.lpszExtraInfo = extra.data();
    parts.dwExtraInfoLength = static_cast<DWORD>(extra.size());
    parts.lpszUserName = user.data();
    parts.dwUserNameLength = static_cast<DWORD>(user.size());
    parts.lpszPassword = password.data();
    parts.dwPasswordLength = static_cast<DWORD>(password.size());
    if (! WinHttpCrackUrl(
            wideValue.toWideCharPointer(), 0, 0, &parts)
        || parts.nScheme != INTERNET_SCHEME_HTTPS
        || parts.nPort != INTERNET_DEFAULT_HTTPS_PORT
        || parts.dwUserNameLength != 0
        || parts.dwPasswordLength != 0
        || parts.dwHostNameLength == 0) {
        return std::nullopt;
    }

    std::wstring requestPath(parts.lpszUrlPath, parts.dwUrlPathLength);
    requestPath.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    std::transform(
        host.begin(), host.begin() + static_cast<std::ptrdiff_t>(
            parts.dwHostNameLength),
        host.begin(), [](const wchar_t part) {
            return static_cast<wchar_t>(std::towlower(part));
        });
    return ParsedHttpsUrl {
        std::wstring(parts.lpszHostName, parts.dwHostNameLength),
        parts.nPort,
        requestPath
    };
}

bool trustedHttpsUrl(std::string_view value)
{
    const auto parsed = parseHttpsUrl(value);
    if (! parsed)
        return false;
    return parsed->host == L"github.com"
        || parsed->host == L"objects.githubusercontent.com"
        || parsed->host == L"release-assets.githubusercontent.com";
}
#else
std::optional<std::string> parseHttpsHost(std::string_view value)
{
    if (value.rfind("https://", 0) != 0)
        return std::nullopt;
    const auto rest = value.substr(8);
    const auto end = rest.find_first_of("/?#");
    const auto authority = rest.substr(0, end);
    if (authority.empty() || authority.find('@') != std::string_view::npos)
        return std::nullopt;
    const auto colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        if (authority.substr(colon + 1) != "443")
            return std::nullopt;
        auto host = std::string(authority.substr(0, colon));
        std::transform(host.begin(), host.end(), host.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return host.empty() ? std::nullopt : std::optional<std::string>(std::move(host));
    }
    auto host = std::string(authority);
    std::transform(host.begin(), host.end(), host.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return host.empty() ? std::nullopt : std::optional<std::string>(std::move(host));
}

bool trustedHttpsUrl(std::string_view value)
{
    const auto host = parseHttpsHost(value);
    if (! host)
        return false;
    return *host == "github.com"
        || *host == "objects.githubusercontent.com"
        || *host == "release-assets.githubusercontent.com";
}
#endif

#ifdef _WIN32
std::string winHttpHeader(
    HINTERNET request,
    DWORD header,
    bool& success)
{
    DWORD length = 0;
    if (! WinHttpQueryHeaders(
            request, header, WINHTTP_HEADER_NAME_BY_INDEX,
            WINHTTP_NO_OUTPUT_BUFFER, &length, WINHTTP_NO_HEADER_INDEX)
        && GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        success = false;
        return {};
    }
    if (length == 0)
        return {};
    std::wstring value(length / sizeof(wchar_t) + 1, L'\0');
    length = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    if (! WinHttpQueryHeaders(
            request, header, WINHTTP_HEADER_NAME_BY_INDEX,
            value.data(), &length, WINHTTP_NO_HEADER_INDEX)) {
        success = false;
        return {};
    }
    value.resize(length / sizeof(wchar_t));
    return juce::String(value.data(), static_cast<int>(value.size()))
        .toStdString();
}

PrismYouTubeHttpsResult winHttpDownload(
    const PrismYouTubeHttpsRequest& request,
    const std::function<bool(std::string_view)>& sink,
    const std::function<bool()>& cancellation)
{
    const auto parsed = parseHttpsUrl(request.url);
    if (! parsed || request.maximumBytes == 0)
        return { PrismYouTubeHttpsStatus::InvalidUrl, 0, {},
                 "The PRISM tool download URL is invalid." };
    if (cancelled(cancellation))
        return { PrismYouTubeHttpsStatus::Cancelled, 0, {}, {} };
    const auto now = std::chrono::steady_clock::now();
    if (now >= request.deadline)
        return { PrismYouTubeHttpsStatus::TimedOut, 0, {}, {} };

    const auto remaining = request.deadline - now;
    const auto remainingMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
    const auto timeoutMs = std::clamp(
        remainingMs,
        std::chrono::milliseconds(1),
        std::chrono::milliseconds(
            std::numeric_limits<int>::max() / 4));
    const auto streamTimeout = static_cast<int>(std::min(
        std::chrono::milliseconds(kHttpsTimeout), timeoutMs).count());

    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> session(
            WinHttpOpen(
                L"Solstice PRISM", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
            &WinHttpCloseHandle);
    if (! session)
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM HTTPS session cannot start." };
    WinHttpSetTimeouts(
        session.get(), streamTimeout, streamTimeout,
        streamTimeout, streamTimeout);
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> connection(
            WinHttpConnect(
                session.get(), parsed->host.c_str(), parsed->port, 0),
            &WinHttpCloseHandle);
    if (! connection)
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM tool host cannot be reached." };
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> httpRequest(
            WinHttpOpenRequest(
                connection.get(), L"GET", parsed->path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                WINHTTP_FLAG_SECURE),
            &WinHttpCloseHandle);
    if (! httpRequest)
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM HTTPS request cannot start." };

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD disabled =
        WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (! WinHttpSetOption(
            httpRequest.get(), WINHTTP_OPTION_REDIRECT_POLICY,
            &redirectPolicy, sizeof(redirectPolicy))
        || ! WinHttpSetOption(
            httpRequest.get(), WINHTTP_OPTION_DISABLE_FEATURE,
            &disabled, sizeof(disabled))
        || ! WinHttpSendRequest(
            httpRequest.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || ! WinHttpReceiveResponse(httpRequest.get(), nullptr)) {
        const auto timedOut =
            std::chrono::steady_clock::now() >= request.deadline
            || GetLastError() == ERROR_WINHTTP_TIMEOUT;
        return { timedOut
                     ? PrismYouTubeHttpsStatus::TimedOut
                     : PrismYouTubeHttpsStatus::NetworkError,
                 0, {}, "The PRISM HTTPS request cannot complete." };
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (! WinHttpQueryHeaders(
            httpRequest.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
            WINHTTP_NO_HEADER_INDEX))
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM HTTPS status cannot be read." };
    if (status >= 300 && status < 400) {
        bool headerOk = true;
        const auto location = winHttpHeader(
            httpRequest.get(), WINHTTP_QUERY_LOCATION, headerOk);
        if (! headerOk || location.empty())
            return { PrismYouTubeHttpsStatus::NetworkError,
                     static_cast<unsigned int>(status), {},
                     "The PRISM HTTPS redirect has no location." };
        return { PrismYouTubeHttpsStatus::Redirect,
                 static_cast<unsigned int>(status), location, {} };
    }
    if (status != 200)
        return { PrismYouTubeHttpsStatus::Ready,
                 static_cast<unsigned int>(status), {}, {} };

    bool lengthOk = true;
    const auto lengthText = winHttpHeader(
        httpRequest.get(), WINHTTP_QUERY_CONTENT_LENGTH, lengthOk);
    if (lengthOk && ! lengthText.empty()) {
        try {
            const auto length = std::stoull(lengthText);
            if (length > request.maximumBytes)
                return { PrismYouTubeHttpsStatus::SizeLimit,
                         static_cast<unsigned int>(status), {}, {} };
            if (request.contentLength)
                request.contentLength(length);
        }
        catch (...) {
            return { PrismYouTubeHttpsStatus::NetworkError,
                     static_cast<unsigned int>(status), {},
                     "The PRISM HTTPS content length is invalid." };
        }
    }

    std::array<char, 256 * 1024> buffer {};
    std::uintmax_t total = 0;
    for (;;) {
        if (cancelled(cancellation))
            return { PrismYouTubeHttpsStatus::Cancelled,
                     static_cast<unsigned int>(status), {}, {} };
        if (std::chrono::steady_clock::now() >= request.deadline)
            return { PrismYouTubeHttpsStatus::TimedOut,
                     static_cast<unsigned int>(status), {}, {} };
        DWORD available = 0;
        if (! WinHttpQueryDataAvailable(httpRequest.get(), &available))
            return { PrismYouTubeHttpsStatus::NetworkError,
                     static_cast<unsigned int>(status), {},
                     "The PRISM HTTPS response cannot be read." };
        if (available == 0)
            break;
        if (available > request.maximumBytes - total)
            return { PrismYouTubeHttpsStatus::SizeLimit,
                     static_cast<unsigned int>(status), {}, {} };
        DWORD read = 0;
        if (! WinHttpReadData(
                httpRequest.get(), buffer.data(),
                static_cast<DWORD>(std::min<std::size_t>(
                    available, buffer.size())), &read)
            || read == 0)
            return { PrismYouTubeHttpsStatus::NetworkError,
                     static_cast<unsigned int>(status), {},
                     "A PRISM HTTPS download block cannot be read." };
        if (! sink(std::string_view(buffer.data(), read))) {
            auto sinkStatus = PrismYouTubeHttpsStatus::SizeLimit;
            if (cancelled(cancellation))
                sinkStatus = PrismYouTubeHttpsStatus::Cancelled;
            else if (std::chrono::steady_clock::now() >= request.deadline)
                sinkStatus = PrismYouTubeHttpsStatus::TimedOut;
            return { sinkStatus, static_cast<unsigned int>(status), {}, {} };
        }
        total += read;
    }
    return { PrismYouTubeHttpsStatus::Ready,
             static_cast<unsigned int>(status), {}, {} };
}
#else
PrismYouTubeHttpsResult winHttpDownload(
    const PrismYouTubeHttpsRequest& request,
    const std::function<bool(std::string_view)>& sink,
    const std::function<bool()>& cancellation)
{
    if (! parseHttpsHost(request.url) || request.maximumBytes == 0)
        return { PrismYouTubeHttpsStatus::InvalidUrl, 0, {},
                 "The PRISM tool download URL is invalid." };
    if (cancelled(cancellation))
        return { PrismYouTubeHttpsStatus::Cancelled, 0, {}, {} };
    if (std::chrono::steady_clock::now() >= request.deadline)
        return { PrismYouTubeHttpsStatus::TimedOut, 0, {}, {} };

    int pipefd[2] { -1, -1 };
    if (::pipe(pipefd) != 0)
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM HTTPS pipe cannot start." };
    ::fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {},
                 "The PRISM HTTPS request cannot start." };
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
            const_cast<char*>("--connect-timeout"), const_cast<char*>("30"),
            const_cast<char*>("--user-agent"), const_cast<char*>("Solstice PRISM"),
            const_cast<char*>("--"),
            const_cast<char*>(request.url.c_str()),
            nullptr
        };
        ::execv("/usr/bin/curl", argv);
        ::_exit(127);
    }
    ::close(pipefd[1]);
    ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);

    auto cleanup = [&] {
        ::kill(-pid, SIGKILL);
        ::waitpid(pid, nullptr, 0);
        ::close(pipefd[0]);
    };

    std::string headerBuf;
    bool headersDone = false;
    unsigned int status = 0;
    std::string location;
    std::uintmax_t total = 0;
    std::array<char, 64 * 1024> buffer {};
    auto emitBody = [&](std::string_view chunk) -> std::optional<PrismYouTubeHttpsResult> {
        if (chunk.empty())
            return std::nullopt;
        if (chunk.size() > request.maximumBytes - total) {
            cleanup();
            return PrismYouTubeHttpsResult { PrismYouTubeHttpsStatus::SizeLimit, status, {}, {} };
        }
        if (! sink(chunk)) {
            cleanup();
            auto s = PrismYouTubeHttpsStatus::SizeLimit;
            if (cancelled(cancellation))
                s = PrismYouTubeHttpsStatus::Cancelled;
            else if (std::chrono::steady_clock::now() >= request.deadline)
                s = PrismYouTubeHttpsStatus::TimedOut;
            return PrismYouTubeHttpsResult { s, status, {}, {} };
        }
        total += chunk.size();
        return std::nullopt;
    };

    for (;;) {
        if (cancelled(cancellation)) {
            cleanup();
            return { PrismYouTubeHttpsStatus::Cancelled, status, {}, {} };
        }
        if (std::chrono::steady_clock::now() >= request.deadline) {
            cleanup();
            return { PrismYouTubeHttpsStatus::TimedOut, status, {}, {} };
        }
        struct pollfd pfd { pipefd[0], POLLIN, 0 };
        const int ready = ::poll(&pfd, 1, 50);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (ready == 0)
            continue;
        const ssize_t n = ::read(pipefd[0], buffer.data(), buffer.size());
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        std::string_view chunk(buffer.data(), static_cast<std::size_t>(n));
        if (! headersDone) {
            headerBuf.append(chunk);
            if (headerBuf.size() > 64 * 1024) {
                cleanup();
                return { PrismYouTubeHttpsStatus::NetworkError, 0, {}, "The PRISM HTTPS headers are too large." };
            }
            const auto sep = headerBuf.find("\r\n\r\n");
            if (sep == std::string::npos)
                continue;
            headersDone = true;
            const auto headerBlock = headerBuf.substr(0, sep);
            const auto bodyStart = headerBuf.substr(sep + 4);
            const auto firstEnd = headerBlock.find("\r\n");
            const auto statusLine = headerBlock.substr(0, firstEnd);
            const auto sp = statusLine.find(' ');
            if (sp != std::string::npos) {
                try {
                    status = static_cast<unsigned int>(std::stoul(statusLine.substr(sp + 1)));
                } catch (...) {
                    status = 0;
                }
            }
            if (status == 0) {
                cleanup();
                return { PrismYouTubeHttpsStatus::NetworkError, 0, {}, "The PRISM HTTPS status cannot be read." };
            }
            std::size_t pos = firstEnd == std::string::npos ? headerBlock.size() : firstEnd + 2;
            std::string contentLength;
            while (pos < headerBlock.size()) {
                const auto eol = headerBlock.find("\r\n", pos);
                const auto line = headerBlock.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
                pos = eol == std::string::npos ? headerBlock.size() : eol + 2;
                const auto colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                auto key = line.substr(0, colon);
                std::transform(key.begin(), key.end(), key.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                auto val = line.substr(colon + 1);
                const auto trimStart = val.find_first_not_of(" \t");
                if (trimStart != std::string::npos)
                    val.erase(0, trimStart);
                if (key == "location")
                    location = std::move(val);
                else if (key == "content-length")
                    contentLength = std::move(val);
            }
            if (status >= 300 && status < 400) {
                cleanup();
                if (location.empty())
                    return { PrismYouTubeHttpsStatus::NetworkError, status, {},
                             "The PRISM HTTPS redirect has no location." };
                return { PrismYouTubeHttpsStatus::Redirect, status, std::move(location), {} };
            }
            if (status != 200) {
                cleanup();
                return { PrismYouTubeHttpsStatus::Ready, status, {}, {} };
            }
            if (! contentLength.empty()) {
                try {
                    const auto length = std::stoull(contentLength);
                    if (length > request.maximumBytes) {
                        cleanup();
                        return { PrismYouTubeHttpsStatus::SizeLimit, status, {}, {} };
                    }
                    if (request.contentLength)
                        request.contentLength(length);
                } catch (...) {
                    cleanup();
                    return { PrismYouTubeHttpsStatus::NetworkError, status, {},
                             "The PRISM HTTPS content length is invalid." };
                }
            }
            if (auto err = emitBody(bodyStart))
                return *err;
        } else {
            if (auto err = emitBody(chunk))
                return *err;
        }
    }
    ::close(pipefd[0]);
    int wstatus = 0;
    ::waitpid(pid, &wstatus, 0);
    if (! headersDone)
        return { PrismYouTubeHttpsStatus::NetworkError, 0, {}, "The PRISM HTTPS request cannot complete." };
    return { PrismYouTubeHttpsStatus::Ready, status, {}, {} };
}
#endif

bool safeLeaf(std::string_view value)
{
    return ! value.empty() && value != "." && value != ".."
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos
        && value.find(':') == std::string_view::npos;
}

bool safeArchiveEntry(std::string_view value, std::string_view fileName)
{
    if (value.empty() || value.front() == '/' || value.front() == '\\')
        return false;
    std::filesystem::path path(value);
    if (path.empty() || path.is_absolute() || path.has_root_name()
        || path.filename().generic_string() != fileName)
        return false;
    return std::all_of(path.begin(), path.end(), [](const auto& part) {
        return part != L"." && part != L".." && ! part.empty();
    });
}

std::string textProperty(const juce::var& value, const char* name)
{
    const auto property = value[name];
    if (! property.isString())
        return {};
    return property.toString().toStdString();
}

std::optional<PrismYouTubeToolPin> parseToolPin(
    const juce::var& tools,
    const char* property,
    std::string_view fileName,
    const std::filesystem::path& installedToolsRoot)
{
    const auto value = tools[property];
    if (value.getDynamicObject() == nullptr)
        return std::nullopt;

    const auto actualFileName = textProperty(value, "fileName");
    PrismYouTubeToolPin pin {
        installedToolsRoot / actualFileName,
        textProperty(value, "version"),
        textProperty(value, "architecture"),
        textProperty(value, "sha256"),
        textProperty(value, "downloadUrl"),
        textProperty(value, "assetName"),
        textProperty(value, "archiveEntry"),
        textProperty(value, "assetSha256"),
        textProperty(value, "checksumUrl"),
        textProperty(value, "license"),
        textProperty(value, "licenseUrl"),
        textProperty(value, "sourceUrl"),
        textProperty(value, "buildSourceUrl")
    };
    if (actualFileName != fileName || pin.version.empty()
        || pin.architecture != "windows-x64"
        || ! validDigest(pin.sha256)
        || ! httpsUrl(pin.downloadUrl)
        || ! safeLeaf(pin.assetName) || ! validDigest(pin.assetSha256)
        || ((pin.assetName == actualFileName) != pin.archiveEntry.empty())
        || ! httpsUrl(pin.checksumUrl)
        || pin.license.empty() || ! httpsUrl(pin.licenseUrl)
        || ! httpsUrl(pin.sourceUrl)
        || ! httpsUrl(pin.buildSourceUrl))
        return std::nullopt;
    return pin;
}

struct ParsedManifest {
    PrismYouTubeToolManifestStatus status =
        PrismYouTubeToolManifestStatus::InvalidManifest;
    std::string error;
    PrismYouTubeToolPins tools;
};

ParsedManifest parseManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& installedToolsRoot)
{
    if (manifestPath.empty() || installedToolsRoot.empty())
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest path is invalid.", {} };
    const auto text = readManifest(manifestPath);
    if (! text)
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest cannot be read.", {} };

    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(text->data(), static_cast<int>(text->size())));
    if (parsed.getDynamicObject() == nullptr
        || ! parsed["schemaVersion"].isInt()
        || static_cast<int>(parsed["schemaVersion"]) != 1
        || parsed["tools"].getDynamicObject() == nullptr)
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest format is invalid.", {} };

    const auto& toolsObject = parsed["tools"];
    const auto ytDlp = parseToolPin(
        toolsObject, "ytDlp", "yt-dlp.exe", installedToolsRoot);
    const auto deno = parseToolPin(
        toolsObject, "deno", "deno.exe", installedToolsRoot);
    const auto ffmpeg = parseToolPin(
        toolsObject, "ffmpeg", "ffmpeg.exe", installedToolsRoot);
    if (! ytDlp || ! deno || ! ffmpeg
        || (! deno->archiveEntry.empty()
            && ! safeArchiveEntry(deno->archiveEntry, "deno.exe"))
        || (! ffmpeg->archiveEntry.empty()
            && ! safeArchiveEntry(ffmpeg->archiveEntry, "ffmpeg.exe"))
        || (! ytDlp->archiveEntry.empty()
            && ! safeArchiveEntry(ytDlp->archiveEntry, "yt-dlp.exe")))
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tool manifest is incomplete.", {} };

    return { PrismYouTubeToolManifestStatus::Ready, {},
             { *ytDlp, *deno, *ffmpeg } };
}

std::optional<std::string> readSmallFile(
    const std::filesystem::path& path,
    std::uintmax_t maximumBytes)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > maximumBytes)
        return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return std::nullopt;
    std::string result(static_cast<std::size_t>(size), '\0');
    stream.read(result.data(), static_cast<std::streamsize>(result.size()));
    if (! stream)
        return std::nullopt;
    return result;
}

bool validDisplayName(const std::string& value)
{
    return ! value.empty() && value.size() <= kMaximumDisplayName
        && std::all_of(value.begin(), value.end(), [](const unsigned char part) {
            return part >= 0x20 && part != 0x7F;
        });
}

bool cancelled(const std::function<bool()>& cancellation);

bool provisioningStopped(
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    return cancelled(cancellation)
        || std::chrono::steady_clock::now() >= deadline;
}

std::filesystem::path generationPath(
    const std::filesystem::path& privateToolsRoot,
    const std::chrono::steady_clock::time_point now)
{
    const auto tick = static_cast<std::uint64_t>(
        now.time_since_epoch().count());
    const auto number = nextToolGeneration.fetch_add(1);
    return privateToolsRoot / std::string(kToolGenerationsDirectory)
        / ("generation-" + std::to_string(tick)
           + "-" + std::to_string(number));
}

bool regularPrivateFile(const std::filesystem::path& path)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    return ! error && status.type() == std::filesystem::file_type::regular;
}

bool boundedFile(const std::filesystem::path& path, std::uintmax_t maximum)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    return ! error && size > 0 && size <= maximum;
}

StageToolStatus copyBounded(
    const std::filesystem::path& source,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    std::ifstream input(source, std::ios::binary);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (! input || ! output)
        return StageToolStatus::IoError;

    std::array<char, 64 * 1024> buffer {};
    std::uintmax_t total = 0;
    while (input) {
        if (provisioningStopped(cancellation, deadline))
            return cancelled(cancellation)
                ? StageToolStatus::Cancelled
                : StageToolStatus::TimedOut;
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = input.gcount();
        if (count <= 0)
            break;
        total += static_cast<std::uintmax_t>(count);
        if (total > kMaximumToolAssetBytes)
            return StageToolStatus::InvalidBundle;
        output.write(buffer.data(), count);
        if (! output)
            return StageToolStatus::IoError;
    }
    output.flush();
    if (! input.eof() || ! output)
        return StageToolStatus::IoError;
    output.close();
    return StageToolStatus::Ready;
}

StageToolStatus extractExactZipEntry(
    const std::filesystem::path& archive,
    const std::filesystem::path& target,
    std::string_view entryName,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    juce::ZipFile zip(juce::File(archive.wstring().c_str()));
    int exactIndex = -1;
    int exactCount = 0;
    const auto expected = juce::String::fromUTF8(
        entryName.data(), static_cast<int>(entryName.size()));
    for (int index = 0; index < zip.getNumEntries(); ++index) {
        const auto* entry = zip.getEntry(index);
        if (entry == nullptr)
            return StageToolStatus::InvalidBundle;
        if (entry->filename != expected)
            continue;
        ++exactCount;
        exactIndex = index;
        if (entry->isSymbolicLink || entry->uncompressedSize <= 0
            || entry->uncompressedSize
                > static_cast<std::int64_t>(kMaximumToolAssetBytes))
            return StageToolStatus::InvalidBundle;
    }
    if (exactCount != 1)
        return StageToolStatus::InvalidBundle;

    std::unique_ptr<juce::InputStream> input(
        zip.createStreamForEntry(exactIndex));
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (input == nullptr || ! output)
        return StageToolStatus::InvalidBundle;
    std::array<char, 64 * 1024> buffer {};
    std::uintmax_t total = 0;
    while (! input->isExhausted()) {
        if (provisioningStopped(cancellation, deadline))
            return cancelled(cancellation)
                ? StageToolStatus::Cancelled
                : StageToolStatus::TimedOut;
        const auto count = input->read(
            buffer.data(), static_cast<int>(buffer.size()));
        if (count <= 0)
            return StageToolStatus::InvalidBundle;
        total += static_cast<std::uintmax_t>(count);
        if (total > kMaximumToolAssetBytes)
            return StageToolStatus::InvalidBundle;
        output.write(buffer.data(), count);
        if (! output)
            return StageToolStatus::IoError;
    }
    output.flush();
    if (! output)
        return StageToolStatus::IoError;
    output.close();
    if (static_cast<std::int64_t>(total)
        != zip.getEntry(exactIndex)->uncompressedSize)
        return StageToolStatus::InvalidBundle;
    return StageToolStatus::Ready;
}

StageToolStatus stageTool(
    const PrismYouTubeToolPin& pin,
    const std::filesystem::path& bundleRoot,
    const std::filesystem::path& generationRoot,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline)
{
    const auto source = bundleRoot / pin.assetName;
    if (! regularPrivateFile(source)
        || ! boundedFile(source, kMaximumToolAssetBytes))
        return StageToolStatus::InvalidBundle;
    if (provisioningStopped(cancellation, deadline))
        return cancelled(cancellation)
            ? StageToolStatus::Cancelled
            : StageToolStatus::TimedOut;

    const auto assetHash = win::sha256File(source);
    if (! assetHash.status.ok
        || assetHash.sha256 != upperDigest(pin.assetSha256))
        return StageToolStatus::InvalidBundle;

    std::error_code error;
    const auto intermediate =
        generationRoot / (pin.executable.filename().u8string() + ".bundle.tmp");
    StageToolStatus prepared;
    if (pin.archiveEntry.empty())
        prepared = copyBounded(
            source, intermediate, cancellation, deadline);
    else
        prepared = extractExactZipEntry(
            source, intermediate, pin.archiveEntry, cancellation, deadline);
    if (prepared != StageToolStatus::Ready) {
        std::filesystem::remove(intermediate, error);
        return prepared;
    }

    const auto executableHash = win::sha256File(intermediate);
    if (! executableHash.status.ok
        || executableHash.sha256 != upperDigest(pin.sha256)) {
        std::filesystem::remove(intermediate, error);
        return StageToolStatus::InvalidBundle;
    }

    auto staged = win::copyFileToTemp(intermediate, pin.executable);
    std::filesystem::remove(intermediate, error);
    if (! staged.status.ok)
        return StageToolStatus::IoError;
    const auto stagedHash = win::sha256File(staged.path);
    if (! stagedHash.status.ok
        || stagedHash.sha256 != upperDigest(pin.sha256)) {
        win::removeCreatedTemp(staged.path);
        return StageToolStatus::InvalidBundle;
    }
    const auto published = win::publishNewFile(staged.path, pin.executable);
    if (! published.ok) {
        win::removeCreatedTemp(staged.path);
        return StageToolStatus::IoError;
    }
    return StageToolStatus::Ready;
}

std::vector<std::byte> textBytes(std::string_view value)
{
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const auto part : value)
        result.push_back(
            static_cast<std::byte>(static_cast<unsigned char>(part)));
    return result;
}

PrismYouTubeToolProvisionResult provisionFailure(
    PrismYouTubeToolProvisionStatus status,
    std::string error = {})
{
    return { status, std::move(error), {} };
}

StageToolStatus downloadToolAsset(
    const PrismYouTubeToolPin& pin,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    const std::chrono::steady_clock::time_point deadline,
    const PrismYouTubeHttpsTransport& transport,
    const PrismProgress& progress, const std::string& item)
{
    std::string url = pin.downloadUrl;
    std::size_t redirects = 0;
    for (;;) {
        if (cancelled(cancellation))
            return StageToolStatus::Cancelled;
        if (std::chrono::steady_clock::now() >= deadline)
            return StageToolStatus::TimedOut;
        if (! trustedHttpsUrl(url))
            return StageToolStatus::DownloadError;

        std::ofstream output(target, std::ios::binary | std::ios::trunc);
        if (! output)
            return StageToolStatus::IoError;
        std::uintmax_t written = 0;
        std::uint64_t total = 0;
        const auto report = [&] {
            if (progress)
                progress({ "Downloading " + item, -1.0, PrismTransfer { written, written <= total ? total : 0 } });
        };
        report();
        bool ioFailed = false;
        bool tooLarge = false;
        const auto result = transport(
            { url, kMaximumToolAssetBytes, deadline, [&](std::uint64_t length) {
                total = length;
                report();
            } },
            [&](std::string_view bytes) {
                if (cancelled(cancellation)
                    || std::chrono::steady_clock::now() >= deadline)
                    return false;
                if (bytes.size()
                    > kMaximumToolAssetBytes - written) {
                    tooLarge = true;
                    return false;
                }
                output.write(bytes.data(),
                             static_cast<std::streamsize>(bytes.size()));
                if (! output) {
                    ioFailed = true;
                    return false;
                }
                written += bytes.size();
                report();
                return true;
            },
            cancellation);
        output.close();

        if (result.status == PrismYouTubeHttpsStatus::Redirect) {
            std::error_code ignored;
            std::filesystem::remove(target, ignored);
            if (redirects >= kMaximumRedirects
                || result.redirectUrl.empty()
                || ! trustedHttpsUrl(result.redirectUrl))
                return StageToolStatus::DownloadError;
            ++redirects;
            url = result.redirectUrl;
            continue;
        }
        if (ioFailed)
            return StageToolStatus::IoError;
        if (tooLarge
            || result.status == PrismYouTubeHttpsStatus::SizeLimit)
            return StageToolStatus::InvalidBundle;
        if (result.status == PrismYouTubeHttpsStatus::Cancelled)
            return StageToolStatus::Cancelled;
        if (result.status == PrismYouTubeHttpsStatus::TimedOut)
            return StageToolStatus::TimedOut;
        if (result.status != PrismYouTubeHttpsStatus::Ready
            || result.httpStatus != 200
            || written == 0
            || ! output)
            return StageToolStatus::DownloadError;
        if (progress)
            progress({ "Verifying " + item });
        return StageToolStatus::Ready;
    }
}

std::filesystem::path activeToolsPath(
    const std::filesystem::path& privateToolsRoot)
{
    return privateToolsRoot / std::string(kActiveToolsFile);
}

std::filesystem::path createStagePath(
    const std::filesystem::path& root,
    std::string_view videoId)
{
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error)
        return {};

    const auto tick = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    for (std::uint32_t attempt = 0; attempt < 100; ++attempt) {
        const auto number = nextStageNumber.fetch_add(1);
        auto path = root / (
            "youtube-" + std::string(videoId) + "-"
            + std::to_string(tick) + "-" + std::to_string(number));
        error.clear();
        if (std::filesystem::create_directory(path, error))
            return path;
        if (error && error != std::errc::file_exists)
            return {};
    }
    return {};
}

// A process folder that is older than the longest yt-dlp run belongs to a process that stopped
// without cleanup, for example in a crash. It can hold a cookie copy, so the next run removes it.
constexpr auto kStaleProcessFolderAge = std::chrono::minutes(15);

void removeStaleProcessFolders(const std::filesystem::path& root)
{
    std::error_code error;
    const auto now = std::filesystem::file_time_type::clock::now();
    for (std::filesystem::directory_iterator entry(root, error), end; ! error && entry != end; entry.increment(error)) {
        std::error_code ignored;
        const auto changed = entry->last_write_time(ignored);
        if (! ignored && now - changed > kStaleProcessFolderAge)
            std::filesystem::remove_all(entry->path(), ignored);
    }
}

// yt-dlp is a one-file Python build. Each start unpacks its Python DLL into TEMP, and Windows
// App Control can block a DLL in the user temp folder. A private folder beside the pinned tools
// keeps the unpacked files with the tools, and the folder is removed after the process stops.
// A saved sign-in goes to the process as a copy in the same folder, before the address argument.
win::ProcessResult runYtDlp(
    const PrismProcessRunner& runner,
    win::ProcessRequest request,
    const PrismYouTubeToolPins& tools,
    const std::function<bool()>& cancellation,
    const PrismYouTubeAccount* account = nullptr,
    bool* sentCookies = nullptr)
{
    const auto root = tools.ytDlp.executable.parent_path() / "temp";
    removeStaleProcessFolders(root);
    const auto tempPath = createStagePath(root, "yt-dlp");
    if (tempPath.empty())
        return { win::ProcessStatus::LaunchError, 0, {}, {},
                 "The private yt-dlp temp folder cannot be created." };
    PrivateStage temp(tempPath);
    request.environment = {
        { L"TEMP", tempPath.wstring() },
        { L"TMP", tempPath.wstring() }
    };
    const auto cookies = account != nullptr ? account->writeJobCopy(tempPath) : std::filesystem::path();
    if (! cookies.empty() && ! request.arguments.empty())
        request.arguments.insert(request.arguments.end() - 1, { L"--cookies", cookies.wstring() });
    if (sentCookies != nullptr)
        *sentCookies = ! cookies.empty();
    return runner(request, cancellation);
}

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

PrismYouTubeImportResult processFailure(win::ProcessStatus status)
{
    if (status == win::ProcessStatus::Cancelled)
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    return { PrismYouTubeImportStatus::ProcessError,
             "The YouTube WAV conversion process failed.", {} };
}

bool validCombinedQuery(std::string_view query)
{
    return ! query.empty() && query.size() <= 200
        && std::all_of(
            query.begin(), query.end(),
            [](const unsigned char part) {
                return part >= 0x20 && part != 0x7F;
            });
}

bool validCombinedVideoId(std::string_view value)
{
    return value.size() == 11
        && std::all_of(value.begin(), value.end(), [](const char part) {
            return (part >= 'a' && part <= 'z')
                || (part >= 'A' && part <= 'Z')
                || (part >= '0' && part <= '9')
                || part == '-' || part == '_';
        });
}

// Only JPEG stills on the YouTube image host. Other files there can be WebP, which JUCE cannot decode.
bool allowedThumbnailUrl(std::string_view value)
{
    if (value.size() > kMaximumThumbnailUrl
        || std::any_of(value.begin(), value.end(), [](const unsigned char part) {
               return part <= 0x20 || part >= 0x7F;
           }))
        return false;
#ifdef _WIN32
    const auto parsed = parseHttpsUrl(value);
    if (! parsed || parsed->host != L"i.ytimg.com"
        || parsed->path.rfind(L"/vi/", 0) != 0)
        return false;
    auto file = parsed->path.substr(0, parsed->path.find_first_of(L"?#"));
    std::transform(file.begin(), file.end(), file.begin(), [](const wchar_t part) {
        return static_cast<wchar_t>(std::towlower(part));
    });
    const auto endsWith = [&file](std::wstring_view suffix) {
        return file.size() > suffix.size()
            && file.compare(file.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    return endsWith(L".jpg") || endsWith(L".jpeg");
#else
    const auto host = parseHttpsHost(value);
    if (! host || *host != "i.ytimg.com")
        return false;
    const auto pathStart = value.find('/', 8);
    if (pathStart == std::string_view::npos)
        return false;
    const auto path = value.substr(pathStart);
    if (path.rfind("/vi/", 0) != 0)
        return false;
    auto file = std::string(path.substr(0, path.find_first_of("?#")));
    std::transform(file.begin(), file.end(), file.begin(), [](unsigned char part) {
        return static_cast<char>(std::tolower(part));
    });
    const auto endsWith = [&file](std::string_view suffix) {
        return file.size() > suffix.size()
            && file.compare(file.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    return endsWith(".jpg") || endsWith(".jpeg");
#endif
}

// Picks the largest allowed yt-dlp thumbnail. yt-dlp lists them from small to large.
std::string entryThumbnailUrl(const juce::var& entry, const std::string& videoId)
{
    if (const auto* thumbnails = entry["thumbnails"].getArray()) {
        for (auto index = thumbnails->size() - 1; index >= 0; --index) {
            const auto url = (*thumbnails)[index]["url"].toString().toStdString();
            if (allowedThumbnailUrl(url))
                return url;
        }
    }
    const auto single = entry["thumbnail"].toString().toStdString();
    return allowedThumbnailUrl(single) ? single : prismYouTubeThumbnailUrl(videoId);
}

std::string percentEncode(std::string_view value)
{
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(value.size() * 3);
    for (const unsigned char part : value) {
        if ((part >= 'a' && part <= 'z')
            || (part >= 'A' && part <= 'Z')
            || (part >= '0' && part <= '9')
            || part == '-' || part == '_' || part == '.'
            || part == '~') {
            result.push_back(static_cast<char>(part));
            continue;
        }
        result.push_back('%');
        result.push_back(hex[part >> 4]);
        result.push_back(hex[part & 0x0F]);
    }
    return result;
}

std::optional<std::vector<PrismYouTubeCombinedSearchItem>>
parseCombinedSearchItems(
    const std::string& output,
    bool youtube,
    bool youtubeMusic)
{
    if (output.empty() || output.size() > kMaximumProcessOutputBytes)
        return std::nullopt;
    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(
            output.data(), static_cast<int>(output.size())));
    const auto* entries = parsed["entries"].getArray();
    if (entries == nullptr
        || entries->size() > static_cast<int>(kMaximumSearchResults))
        return std::nullopt;

    std::vector<PrismYouTubeCombinedSearchItem> items;
    items.reserve(static_cast<std::size_t>(entries->size()));
    for (const auto& entry : *entries) {
        // YouTube Music also lists artists and albums, and its flat song entries give only the
        // ID and title. Skip entries that are not videos, and keep songs without a channel or
        // duration.
        if (entry.getDynamicObject() == nullptr)
            continue;
        const auto videoId = textProperty(entry, "id");
        const auto title = textProperty(entry, "title");
        if (! validCombinedVideoId(videoId) || title.empty())
            continue;
        auto channel = textProperty(entry, "channel");
        if (channel.empty())
            channel = textProperty(entry, "uploader");
        const auto durationValue = entry["duration"];
        auto duration =
            durationValue.isDouble() || durationValue.isInt()
            || durationValue.isInt64()
                ? static_cast<double>(durationValue)
                : 0.0;
        if (! std::isfinite(duration) || duration < 0.0)
            duration = 0.0;
        items.push_back({
            videoId, title, channel, duration, youtube, youtubeMusic,
            entryThumbnailUrl(entry, videoId)
        });
    }
    return items;
}

PrismYouTubeCombinedSearchResult runCombinedSearch(
    const PrismYouTubeToolPins& tools,
    const std::string& target,
    bool youtube,
    bool youtubeMusic,
    const std::function<bool()>& cancellation,
    const PrismProcessRunner& runner,
    std::vector<PrismYouTubeCombinedSearchItem>& items)
{
    if (cancelled(cancellation))
        return { PrismYouTubeSearchStatus::Cancelled, {}, {} };
    win::ProcessRequest request;
    request.executable = tools.ytDlp.executable;
    request.arguments = {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--flat-playlist",
        L"--skip-download",
        L"--no-cache-dir",
        L"--no-progress",
        L"--dump-single-json",
        L"--playlist-end",
        L"6",
        L"--js-runtimes",
        L"deno:" + tools.deno.executable.wstring(),
        juce::String(target).toWideCharPointer()
    };
    request.timeout = std::chrono::seconds(30);
    request.maximumOutputBytes = kMaximumProcessOutputBytes;
    const auto process = runYtDlp(runner, request, tools, cancellation);
    if (process.status == win::ProcessStatus::Cancelled)
        return { PrismYouTubeSearchStatus::Cancelled, {}, {} };
    if (process.status != win::ProcessStatus::Completed
        || process.exitCode != 0)
        return { PrismYouTubeSearchStatus::ProcessError, {},
                 "The PRISM YouTube search process failed." };
    const auto parsed = parseCombinedSearchItems(
        process.output, youtube, youtubeMusic);
    if (! parsed)
        return { PrismYouTubeSearchStatus::InvalidOutput, {},
                 "The PRISM YouTube search output is invalid." };
    items = std::move(*parsed);
    return { PrismYouTubeSearchStatus::Ready, {}, {} };
}

} // namespace

PrismYouTubeToolManifestResult loadPrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& installedToolsRoot)
{
    const auto parsed = parseManifest(manifestPath, installedToolsRoot);
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return { parsed.status, parsed.error, {} };
    if (! verifiedTools(parsed.tools))
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The installed PRISM YouTube tools do not match the manifest.",
                 {} };
    return { PrismYouTubeToolManifestStatus::Ready, {},
             parsed.tools };
}

PrismYouTubeToolManifestResult describePrismYouTubeToolBundle(
    const std::filesystem::path& manifestPath)
{
    auto parsed = parseManifest(manifestPath, manifestPath.parent_path());
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return { parsed.status, parsed.error, {} };
    for (auto* pin : { &parsed.tools.ytDlp, &parsed.tools.deno, &parsed.tools.ffmpeg })
        pin->executable.clear();
    return { PrismYouTubeToolManifestStatus::Ready, {}, parsed.tools };
}

PrismYouTubeToolManifestResult loadActivePrismYouTubeToolManifest(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot)
{
    if (manifestPath.empty() || privateToolsRoot.empty())
        return { PrismYouTubeToolManifestStatus::InvalidManifest,
                 "The PRISM YouTube tools path is invalid.", {} };
    const auto marker = readSmallFile(activeToolsPath(privateToolsRoot), 1024);
    if (! marker)
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The PRISM YouTube tools are not installed.", {} };
    const auto parsed = juce::JSON::parse(
        juce::String::fromUTF8(
            marker->data(), static_cast<int>(marker->size())));
    const auto generation = textProperty(parsed, "generation");
    if (! parsed["schemaVersion"].isInt()
        || static_cast<int>(parsed["schemaVersion"]) != 1
        || ! safeLeaf(generation)
        || generation.rfind("generation-", 0) != 0)
        return { PrismYouTubeToolManifestStatus::ToolsUnverified,
                 "The active PRISM YouTube tool generation is invalid.", {} };
    return loadPrismYouTubeToolManifest(
        manifestPath,
        privateToolsRoot / std::string(kToolGenerationsDirectory)
            / generation);
}

PrismYouTubeToolProvisionResult
provisionPrismYouTubeToolsFromLocalBundle(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot,
    const PrismYouTubeToolProvisionRequest& request,
    const std::function<bool()>& cancellation)
{
    if (! request.userAuthorized || manifestPath.empty()
        || privateToolsRoot.empty() || request.localBundleRoot.empty())
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidRequest,
            "An authorized PRISM YouTube tool bundle is required.");
    if (cancelled(cancellation))
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::Cancelled);

    const auto rootCheck = win::hasReparsePoint(privateToolsRoot);
    if (! rootCheck.status.ok || rootCheck.present)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools path is invalid.");
    const auto activeTools =
        loadActivePrismYouTubeToolManifest(manifestPath, privateToolsRoot);
    if (activeTools.status == PrismYouTubeToolManifestStatus::Ready)
        return { PrismYouTubeToolProvisionStatus::Ready, {},
                 activeTools.tools };

    const auto bundleCheck =
        win::hasReparsePoint(request.localBundleRoot);
    if (! bundleCheck.status.ok || bundleCheck.present)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidBundle,
            "The PRISM YouTube tool bundle path is invalid.");

    const auto started = std::chrono::steady_clock::now();
    const auto deadline = started + kProvisionTimeout;
    const auto generationRoot =
        generationPath(privateToolsRoot, started);
    const auto parsed = parseManifest(manifestPath, generationRoot);
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidManifest,
            parsed.error);

    std::error_code error;
    std::filesystem::create_directories(generationRoot, error);
    if (error)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools directory cannot be created.");
    ToolGeneration generation(generationRoot);
    const std::array<const PrismYouTubeToolPin*, 3> pins {
        &parsed.tools.ytDlp,
        &parsed.tools.deno,
        &parsed.tools.ffmpeg
    };
    for (const auto* pin : pins) {
        const auto status = stageTool(
            *pin, request.localBundleRoot, generationRoot,
            cancellation, deadline);
        if (status == StageToolStatus::Cancelled)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::Cancelled);
        if (status == StageToolStatus::InvalidBundle)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::InvalidBundle,
                "The PRISM YouTube tool bundle does not match the manifest.");
        if (status != StageToolStatus::Ready)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::IoError,
                "The PRISM YouTube tools cannot be staged.");
    }

    if (! verifiedTools(parsed.tools)) {
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidBundle,
            "The staged PRISM YouTube tools do not match the manifest.");
    }
    if (provisioningStopped(cancellation, deadline))
        return provisionFailure(
            cancelled(cancellation)
                ? PrismYouTubeToolProvisionStatus::Cancelled
                : PrismYouTubeToolProvisionStatus::TimedOut);

    const auto marker = "{\"schemaVersion\":1,\"generation\":\""
        + generationRoot.filename().generic_u8string() + "\"}";
    const auto active = win::writeFileDurable(
        activeToolsPath(privateToolsRoot), textBytes(marker));
    if (! active.ok)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The PRISM YouTube tools cannot be activated.");

    generation.activate();
    return { PrismYouTubeToolProvisionStatus::Ready, {},
             parsed.tools };
}

PrismYouTubeToolProvisionResult
provisionPrismYouTubeToolsFromNetwork(
    const std::filesystem::path& manifestPath,
    const std::filesystem::path& privateToolsRoot,
    const std::function<bool()>& cancellation,
    PrismYouTubeHttpsTransport transport, const PrismProgress& progress)
{
    if (manifestPath.empty() || privateToolsRoot.empty())
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidRequest,
            "The PRISM YouTube tools path is invalid.");
    if (cancelled(cancellation))
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::Cancelled);

    const auto rootCheck = win::hasReparsePoint(privateToolsRoot);
    if (! rootCheck.status.ok || rootCheck.present)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools path is invalid.");
    const auto activeTools =
        loadActivePrismYouTubeToolManifest(manifestPath, privateToolsRoot);
    if (activeTools.status == PrismYouTubeToolManifestStatus::Ready)
        return { PrismYouTubeToolProvisionStatus::Ready, {},
                 activeTools.tools };

    const auto started = std::chrono::steady_clock::now();
    const auto deadline = started + kProvisionTimeout;
    const auto generationRoot =
        generationPath(privateToolsRoot, started);
    const auto parsed = parseManifest(manifestPath, generationRoot);
    if (parsed.status != PrismYouTubeToolManifestStatus::Ready)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidManifest,
            parsed.error);

    std::error_code error;
    std::filesystem::create_directories(generationRoot, error);
    if (error)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The private PRISM YouTube tools directory cannot be created.");
    ToolGeneration generation(generationRoot);
    const auto assetRoot = generationRoot / "download";
    std::filesystem::create_directories(assetRoot, error);
    if (error)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The PRISM YouTube download directory cannot be created.");
    if (! transport)
        transport = winHttpDownload;

    const std::array<const PrismYouTubeToolPin*, 3> pins {
        &parsed.tools.ytDlp,
        &parsed.tools.deno,
        &parsed.tools.ffmpeg
    };
    for (const auto* pin : pins) {
        auto downloaded = downloadToolAsset(
            *pin, assetRoot / pin->assetName,
            cancellation, deadline, transport, progress,
            pin == &parsed.tools.ytDlp ? "yt-dlp" : pin == &parsed.tools.deno ? "Deno" : "FFmpeg");
        if (downloaded == StageToolStatus::Ready)
            downloaded = stageTool(
                *pin, assetRoot, generationRoot,
                cancellation, deadline);
        if (downloaded == StageToolStatus::Cancelled)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::Cancelled);
        if (downloaded == StageToolStatus::TimedOut)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::TimedOut,
                "The PRISM YouTube tool download timed out.");
        if (downloaded == StageToolStatus::DownloadError)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::DownloadError,
                "A PRISM YouTube tool download failed.");
        if (downloaded == StageToolStatus::InvalidBundle)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::InvalidBundle,
                "A PRISM YouTube tool asset does not match the manifest.");
        if (downloaded != StageToolStatus::Ready)
            return provisionFailure(
                PrismYouTubeToolProvisionStatus::IoError,
                "The PRISM YouTube tools cannot be staged.");
    }

    std::filesystem::remove_all(assetRoot, error);
    if (error)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The PRISM YouTube download files cannot be removed.");
    if (! verifiedTools(parsed.tools))
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::InvalidBundle,
            "The staged PRISM YouTube tools do not match the manifest.");
    if (provisioningStopped(cancellation, deadline))
        return provisionFailure(
            cancelled(cancellation)
                ? PrismYouTubeToolProvisionStatus::Cancelled
                : PrismYouTubeToolProvisionStatus::TimedOut,
            "The PRISM YouTube tool provisioning deadline expired.");

    const auto marker = "{\"schemaVersion\":1,\"generation\":\""
        + generationRoot.filename().generic_u8string() + "\"}";
    const auto active = win::writeFileDurable(
        activeToolsPath(privateToolsRoot), textBytes(marker));
    if (! active.ok)
        return provisionFailure(
            PrismYouTubeToolProvisionStatus::IoError,
            "The PRISM YouTube tools cannot be activated.");

    generation.activate();
    return { PrismYouTubeToolProvisionStatus::Ready, {},
             parsed.tools };
}

PrismYouTubeCombinedSearchResult searchPrismYouTubeAndMusic(
    const PrismYouTubeToolPins& tools,
    std::string_view query,
    const std::function<bool()>& cancellation,
    PrismProcessRunner processRunner)
{
    if (! validCombinedQuery(query))
        return { PrismYouTubeSearchStatus::InvalidQuery, {},
                 "The YouTube search text is invalid." };
    if (! verifiedTools(tools))
        return { PrismYouTubeSearchStatus::ProcessError, {},
                 "The PRISM YouTube tools are unavailable." };
    if (cancelled(cancellation))
        return { PrismYouTubeSearchStatus::Cancelled, {}, {} };
    if (! processRunner)
        processRunner = [](const win::ProcessRequest& request,
                            const std::function<bool()>& cancel) {
            return win::runProcess(request, cancel);
        };

    std::vector<PrismYouTubeCombinedSearchItem> youtubeItems;
    const auto youtubeResult = runCombinedSearch(
        tools, "ytsearch6:" + std::string(query),
        true, false, cancellation, processRunner, youtubeItems);
    if (youtubeResult.status != PrismYouTubeSearchStatus::Ready)
        return youtubeResult;

    std::vector<PrismYouTubeCombinedSearchItem> musicItems;
    const auto musicResult = runCombinedSearch(
        tools,
        "https://music.youtube.com/search?q=" + percentEncode(query),
        false, true, cancellation, processRunner, musicItems);
    if (musicResult.status != PrismYouTubeSearchStatus::Ready)
        return musicResult;

    std::vector<PrismYouTubeCombinedSearchItem> merged;
    std::array<std::size_t, 2> positions { 0, 0 };
    const std::array<const std::vector<
        PrismYouTubeCombinedSearchItem>*, 2> sources {
        &youtubeItems, &musicItems
    };
    std::size_t sourceIndex = 0;
    while (positions[0] < youtubeItems.size()
           || positions[1] < musicItems.size()) {
        const auto other = (sourceIndex + 1) % sources.size();
        if (positions[sourceIndex] >= sources[sourceIndex]->size())
            sourceIndex = other;

        const auto& item =
            (*sources[sourceIndex])[positions[sourceIndex]++];
        const auto found = std::find_if(
            merged.begin(), merged.end(),
            [&](const PrismYouTubeCombinedSearchItem& existing) {
                return existing.videoId == item.videoId;
            });
        if (found != merged.end()) {
            found->youtube |= item.youtube;
            found->youtubeMusic |= item.youtubeMusic;
            if (found->channel.empty())
                found->channel = item.channel;
            if (found->durationSeconds <= 0.0)
                found->durationSeconds = item.durationSeconds;
            continue;
        }
        merged.push_back(item);
        sourceIndex = other;
    }
    if (merged.size() > kMaximumSearchResults)
        merged.resize(kMaximumSearchResults);
    return { PrismYouTubeSearchStatus::Ready,
             std::move(merged), {} };
}

std::string parsePrismYouTubeUrl(std::string_view text)
{
    while (! text.empty()
           && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
    while (! text.empty()
           && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
    constexpr std::string_view prefix = "https://";
    if (text.size() <= prefix.size()
        || text.substr(0, prefix.size()) != prefix
        || text.find('#') != std::string_view::npos)
        return {};

    const auto authorityEnd = text.find('/', prefix.size());
    if (authorityEnd == std::string_view::npos)
        return {};
    std::string host(text.substr(prefix.size(),
                                authorityEnd - prefix.size()));
    std::transform(
        host.begin(), host.end(), host.begin(),
        [](const unsigned char part) {
            return static_cast<char>(std::tolower(part));
        });
    if (host != "youtube.com"
        && host != "www.youtube.com"
        && host != "music.youtube.com"
        && host != "youtu.be")
        return {};

    const auto tail = text.substr(authorityEnd);
    const auto queryStart = tail.find('?');
    const auto path = tail.substr(0, queryStart);
    auto query = queryStart == std::string_view::npos
        ? std::string_view {}
        : tail.substr(queryStart + 1);
    std::string_view videoId;
    if (host == "youtu.be") {
        if (path.size() < 2 || path.front() != '/'
            || path.substr(1).find('/') != std::string_view::npos)
            return {};
        videoId = path.substr(1);
    } else if (path == "/watch") {
        for (;;) {
            const auto separator = query.find('&');
            const auto parameter = query.substr(0, separator);
            if (parameter.rfind("v=", 0) == 0) {
                videoId = parameter.substr(2);
                break;
            }
            if (separator == std::string_view::npos)
                break;
            query = query.substr(separator + 1);
        }
    } else if (path.rfind("/shorts/", 0) == 0) {
        videoId = path.substr(std::string_view("/shorts/").size());
        if (videoId.empty()
            || videoId.find('/') != std::string_view::npos)
            return {};
    }
    return validCombinedVideoId(videoId)
        ? std::string(videoId)
        : std::string {};
}

std::string prismYouTubeThumbnailUrl(std::string_view videoId)
{
    return validCombinedVideoId(videoId)
        ? "https://i.ytimg.com/vi/" + std::string(videoId) + "/hqdefault.jpg"
        : std::string {};
}

PrismYouTubeThumbnailResult fetchPrismYouTubeThumbnail(
    std::string_view url,
    const std::function<bool()>& cancellation,
    PrismYouTubeHttpsTransport transport)
{
    if (! allowedThumbnailUrl(url))
        return { PrismYouTubeHttpsStatus::InvalidUrl, {},
                 "The thumbnail URL is not a YouTube image URL." };
    if (cancelled(cancellation))
        return { PrismYouTubeHttpsStatus::Cancelled, {}, {} };
    if (! transport)
        transport = winHttpDownload;

    const auto deadline = std::chrono::steady_clock::now() + kThumbnailTimeout;
    std::string bytes;
    bool tooLarge = false;
    const auto result = transport(
        { std::string(url), kMaximumThumbnailBytes, deadline },
        [&](std::string_view part) {
            if (cancelled(cancellation)
                || std::chrono::steady_clock::now() >= deadline)
                return false;
            if (part.size() > kMaximumThumbnailBytes - bytes.size()) {
                tooLarge = true;
                return false;
            }
            bytes.append(part);
            return true;
        },
        cancellation);
    if (tooLarge || result.status == PrismYouTubeHttpsStatus::SizeLimit)
        return { PrismYouTubeHttpsStatus::SizeLimit, {},
                 "The thumbnail is too large." };
    if (result.status == PrismYouTubeHttpsStatus::Cancelled
        || cancelled(cancellation))
        return { PrismYouTubeHttpsStatus::Cancelled, {}, {} };
    if (result.status == PrismYouTubeHttpsStatus::TimedOut
        || std::chrono::steady_clock::now() >= deadline)
        return { PrismYouTubeHttpsStatus::TimedOut, {},
                 "The thumbnail download timed out." };
    // A thumbnail never follows a redirect, so it cannot leave the image host.
    if (result.status != PrismYouTubeHttpsStatus::Ready
        || result.httpStatus != 200 || bytes.empty())
        return { PrismYouTubeHttpsStatus::NetworkError, {},
                 "The thumbnail did not download." };
    return { PrismYouTubeHttpsStatus::Ready, std::move(bytes), {} };
}

PrismYouTubeImportResult importPrismYouTubeWav(
    PrismCache& cache,
    const std::filesystem::path& privateStagingRoot,
    const PrismYouTubeImportRequest& request,
    const PrismYouTubeToolPins& tools,
    const std::function<bool()>& cancellation,
    PrismProcessRunner processRunner,
    const PrismYouTubeAccount* account, const PrismProgress& progress)
{
    const auto watchUrl = PrismYouTubeSearch::watchUrl(request.videoId);
    if (! request.userAuthorized || watchUrl.empty()
        || ! validDisplayName(request.displayName)
        || privateStagingRoot.empty())
        return { PrismYouTubeImportStatus::InvalidRequest,
                 "The authorized YouTube source is invalid.", {} };
    if (cancelled(cancellation))
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    if (! verifiedTools(tools))
        return { PrismYouTubeImportStatus::ToolsUnverified,
                 "The PRISM YouTube tool pins are unavailable or unverified.", {} };

    const auto stagePath = createStagePath(privateStagingRoot, request.videoId);
    if (stagePath.empty())
        return { PrismYouTubeImportStatus::IoError,
                 "The private YouTube staging directory cannot be created.", {} };
    PrivateStage stage(stagePath);
    const auto outputPath = stage.path() / "source.wav";
    const auto outputTemplate = stage.path() / "source.%(ext)s";

    if (! processRunner)
        processRunner = [](const win::ProcessRequest& process,
                           const std::function<bool()>& cancel) {
            return win::runProcess(process, cancel);
        };

    win::ProcessRequest process;
    process.executable = tools.ytDlp.executable;
    process.arguments = {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--no-cache-dir",
        L"--newline",
        L"--progress-delta", L"0.5",
        L"--progress-template", L"download:PRISM %(progress.status)s %(progress.downloaded_bytes)s %(progress.total_bytes)s",
        L"--no-warnings",
        L"--no-overwrites",
        L"--max-filesize",
        L"1G",
        L"--match-filter",
        L"duration <= 600",
        L"--max-downloads",
        L"1",
        L"--retries",
        L"1",
        L"--fragment-retries",
        L"1",
        L"--concurrent-fragments",
        L"1",
        L"--socket-timeout",
        L"30",
        L"--format",
        L"bestaudio/best",
        L"--extract-audio",
        L"--audio-format",
        L"wav",
        L"--audio-quality",
        L"0",
        L"--ffmpeg-location",
        tools.ffmpeg.executable.wstring(),
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_i:-xerror",
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_o:-fs 1073741824 -t 600",
        L"--js-runtimes",
        L"deno:" + tools.deno.executable.wstring(),
        L"--output",
        outputTemplate.wstring(),
        std::wstring(watchUrl.begin(), watchUrl.end())
    };
    process.timeout = kProcessTimeout;
    process.maximumOutputBytes = kMaximumProcessOutputBytes;
    if (progress) {
        const auto item = "Downloading " + request.displayName;
        progress({ item, -1.0, PrismTransfer {} });
        process.onLine = [progress, item](std::string_view line) {
            if (line.substr(0, 15) == "PRISM finished ")
                progress({ "Converting YouTube audio to WAV" });
            else if (const auto bytes = prismTransferLine(line))
                progress({ item, -1.0, bytes });
        };
    }
    bool sentCookies = false;
    const auto completed = runYtDlp(processRunner, process, tools, cancellation, account, &sentCookies);
    if (completed.status == win::ProcessStatus::Completed && completed.exitCode != 0
        && prismYouTubeAsksForSignIn(completed.errorOutput))
        return { PrismYouTubeImportStatus::SignInRequired,
                 sentCookies ? "YouTube did not accept the saved sign-in. Sign in to YouTube again, then import again."
                             : "YouTube asks for a sign-in. Sign in to YouTube, then import again.",
                 {} };
    // yt-dlp exits with 101 when --max-downloads stops it after the one download.
    if (completed.status != win::ProcessStatus::Completed
        || (completed.exitCode != 0 && completed.exitCode != 101))
        return processFailure(completed.status);
    if (completed.output.size() > kMaximumProcessOutputBytes
        || completed.errorOutput.size() > kMaximumProcessOutputBytes
        || cancelled(cancellation))
        return cancelled(cancellation)
            ? PrismYouTubeImportResult {
                  PrismYouTubeImportStatus::Cancelled, {}, {} }
            : PrismYouTubeImportResult {
                  PrismYouTubeImportStatus::InvalidOutput,
                  "The YouTube conversion output is invalid.", {} };

    std::error_code error;
    if (! std::filesystem::is_regular_file(outputPath, error) || error)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The YouTube conversion did not produce one WAV file.", {} };
    const auto size = std::filesystem::file_size(outputPath, error);
    if (error || size == 0 || size >= kMaximumWavBytes)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The converted WAV file exceeds the PRISM size limits.", {} };
    if (cancelled(cancellation))
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };

    if (progress)
        progress({ "Importing YouTube audio" });
    auto imported = importPrismWavFile(
        cache, outputPath, request.displayName, cancellation);
    if (imported.status == PrismLocalImportStatus::Cancelled)
        return { PrismYouTubeImportStatus::Cancelled, {}, {} };
    if (imported.status == PrismLocalImportStatus::InvalidInput)
        return { PrismYouTubeImportStatus::InvalidOutput,
                 "The converted file is not a valid WAV file.",
                 {} };
    if (imported.status != PrismLocalImportStatus::Ready)
        return { PrismYouTubeImportStatus::IoError, imported.error, {} };
    return { PrismYouTubeImportStatus::Ready,
             {}, std::move(imported.source) };
}

} // namespace solstice::app
