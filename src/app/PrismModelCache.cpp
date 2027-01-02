#include "PrismModelCache.h"

#include "Win.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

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

constexpr std::size_t maximumPackageIndexBytes = 8 * 1024 * 1024;

bool cancelled(const std::function<bool()>& cancellation)
{
    return cancellation && cancellation();
}

bool validLeaf(std::string_view value)
{
    return ! value.empty() && value != "." && value != ".."
        && value.find('/') == std::string_view::npos
        && value.find('\\') == std::string_view::npos
        && value.find(':') == std::string_view::npos;
}

bool validDigest(std::string_view value)
{
    return value.size() == 64
        && std::all_of(value.begin(), value.end(), [](const char part) {
            return (part >= '0' && part <= '9')
                || (part >= 'A' && part <= 'F')
                || (part >= 'a' && part <= 'f');
        });
}

bool hasUrlCredentials(std::string_view url)
{
    const auto separator = url.find_first_of("/?#", 8);
    const auto end = separator == std::string_view::npos ? url.size() : separator;
    const auto at = url.find('@', 8);
    return at != std::string_view::npos && at < end;
}

std::string withoutFragment(std::string value)
{
    // WinHTTP otherwise includes the fragment in the request path.
    const auto fragment = value.find('#');
    if (fragment != std::string::npos)
        value.resize(fragment);
    return value;
}

bool validPin(const PrismModelPin& pin)
{
    return validLeaf(pin.id) && validLeaf(pin.version) && validLeaf(pin.fileName)
        && validDigest(pin.sha256) && pin.sizeBytes > 0
        && pin.url.rfind("https://", 0) == 0
        && ! hasUrlCredentials(pin.url);
}

std::string upperDigest(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) {
                       return static_cast<char>(std::toupper(part));
                   });
    return value;
}

std::filesystem::path modelPath(
    const PrismCache& cache, const PrismModelPin& pin)
{
    return cache.path(std::filesystem::path("models") / pin.id / pin.version / pin.fileName);
}

std::filesystem::path temporaryPath(const std::filesystem::path& target)
{
    return target.parent_path()
        / (target.filename().u8string() + ".partial");
}

bool verifiedModel(
    const PrismModelPin& pin, const std::filesystem::path& path)
{
    std::error_code error;
    if (! std::filesystem::is_regular_file(path, error)
        || error
        || std::filesystem::file_size(path, error) != pin.sizeBytes
        || error)
        return false;
    const auto digest = win::sha256File(path);
    return digest.status.ok && digest.sha256 == upperDigest(pin.sha256);
}

PrismModelInstallResult failure(
    PrismModelInstallStatus status, std::string error = {})
{
    return { status, std::move(error), {} };
}

#ifdef _WIN32
std::string requestError(const std::string& host, DWORD code)
{
    switch (code) {
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        return "A secure connection to " + host + " could not be established.";
    case ERROR_WINHTTP_SECURE_FAILURE:
        return host + " refused the secure connection. A network filter or a firewall can block this server.";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        return host + " cannot be found.";
    case ERROR_WINHTTP_TIMEOUT:
        return host + " did not answer before the request timed out.";
    case ERROR_WINHTTP_CANNOT_CONNECT:
        return host + " did not accept the connection.";
    case ERROR_WINHTTP_CONNECTION_ERROR:
        return "The connection to " + host + " failed.";
    default:
        return "The request to " + host + " failed (" + std::to_string(code) + ").";
    }
}

std::string hostNameFromUrl(
    std::string_view url, std::string_view fallback)
{
    const juce::String urlText(url.data(), static_cast<int>(url.size()));
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    std::array<wchar_t, 256> host {};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    if (! WinHttpCrackUrl(urlText.toWideCharPointer(), 0, 0, &parts)
        || parts.dwHostNameLength == 0)
        return std::string(fallback);
    return juce::String(parts.lpszHostName, parts.dwHostNameLength)
        .toStdString();
}

std::string requestUrl(
    HINTERNET request,
    const std::string& fallback,
    const PrismModelDownloadTestHooks& test)
{
    if (test.requestUrl)
        return withoutFragment(test.requestUrl());
    std::array<wchar_t, 8192> url {};
    DWORD bytes = static_cast<DWORD>(url.size() * sizeof(wchar_t));
    if (request == nullptr
        || ! WinHttpQueryOption(
            request, WINHTTP_OPTION_URL, url.data(), &bytes))
        return fallback;
    const juce::String urlText(url.data(), static_cast<int>(bytes / sizeof(wchar_t)));
    return withoutFragment(urlText.toStdString());
}

std::string requestHost(
    HINTERNET request,
    const std::string& fallback,
    const PrismModelDownloadTestHooks& test)
{
    return hostNameFromUrl(requestUrl(request, fallback, test), fallback);
}
#else
std::string hostNameFromUrl(
    std::string_view url, std::string_view fallback)
{
    const auto schemeEnd = url.find("://");
    if (schemeEnd == std::string_view::npos)
        return std::string(fallback);
    const auto start = schemeEnd + 3;
    const auto end = url.find_first_of("/?#", start);
    auto authority = url.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
    const auto at = authority.rfind('@');
    if (at != std::string_view::npos)
        authority.remove_prefix(at + 1);
    const auto colon = authority.rfind(':');
    if (colon != std::string_view::npos && authority.find(']') == std::string_view::npos)
        authority = authority.substr(0, colon);
    return authority.empty() ? std::string(fallback) : std::string(authority);
}
#endif

bool transfer(
    const std::string& url,
    const std::function<bool()>& cancellation,
    const std::function<bool(std::string_view)>& sink,
    std::string& errorText,
    std::string& responseHost,
    std::string& responseUrl,
    const PrismModelDownloadTestHooks& test);

bool download(
    const PrismModelPin& pin,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    std::string& errorText,
    const PrismModelDownloadTestHooks& test,
    const PrismProgress& progress, const std::string& item)
{
    std::ofstream output;
    std::uint64_t written = 0;
    std::error_code error;
    std::string responseHost, responseUrl;
    const auto stage = "Downloading " + item;
    if (progress)
        progress({ stage, -1.0, PrismTransfer { 0, pin.sizeBytes } });
    const auto sink = [&](std::string_view bytes) {
        if (cancelled(cancellation))
            return false;
        if (written + bytes.size() > pin.sizeBytes) {
            errorText = responseHost + " sent more data than the pinned size.";
            return false;
        }
        if (! output.is_open()) {
            std::filesystem::create_directories(target.parent_path(), error);
            if (error) {
                errorText = "The PRISM model cache directory cannot be created: " + error.message();
                return false;
            }
            std::filesystem::remove(target, error);
            output.open(target, std::ios::binary | std::ios::trunc);
            if (! output) {
                errorText = "The staged PRISM model file cannot be created.";
                return false;
            }
        }
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (! output) {
            errorText = "The staged PRISM model file cannot be written.";
            return false;
        }
        written += bytes.size();
        if (progress)
            progress({ stage, -1.0, PrismTransfer { written, pin.sizeBytes } });
        return true;
    };
    if (! transfer(pin.url, cancellation, sink, errorText, responseHost, responseUrl, test))
        return false;
    output.close();
    if (! output.good() || written != pin.sizeBytes) {
        errorText = "The download from " + responseHost + " is incomplete.";
        return false;
    }
    return true;
}

bool transfer(
    const std::string& url,
    const std::function<bool()>& cancellation,
    const std::function<bool(std::string_view)>& sink,
    std::string& errorText,
    std::string& responseHost,
    std::string& responseUrl,
    const PrismModelDownloadTestHooks& test)
{
    responseHost = hostNameFromUrl(url, "The server");
    responseUrl = withoutFragment(url);
    if (cancelled(cancellation))
        return false;
    if (test.transfer)
        return test.transfer(withoutFragment(url), sink, errorText);
#ifdef _WIN32
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    std::array<wchar_t, 256> host {};
    std::array<wchar_t, 8192> path {};
    std::array<wchar_t, 256> user {};
    std::array<wchar_t, 256> password {};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    parts.lpszUserName = user.data();
    parts.dwUserNameLength = static_cast<DWORD>(user.size());
    parts.lpszPassword = password.data();
    parts.dwPasswordLength = static_cast<DWORD>(password.size());
    const juce::String urlText(withoutFragment(url));
    if (! WinHttpCrackUrl(urlText.toWideCharPointer(), 0, 0, &parts)
        || parts.nScheme != INTERNET_SCHEME_HTTPS
        || parts.dwUserNameLength != 0 || parts.dwPasswordLength != 0) {
        errorText = "The PRISM model URL is invalid.";
        return false;
    }
    const auto hostName =
        juce::String(parts.lpszHostName, parts.dwHostNameLength).toStdString();

    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> session(
            WinHttpOpen(L"Solstice PRISM", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
            &WinHttpCloseHandle);
    if (! session) {
        errorText = "The PRISM model HTTPS session cannot start ("
            + std::to_string(GetLastError()) + ").";
        return false;
    }
    WinHttpSetTimeouts(session.get(), 30000, 30000, 30000, 30000);
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> connection(
            WinHttpConnect(session.get(), parts.lpszHostName, parts.nPort, 0),
            &WinHttpCloseHandle);
    if (! connection) {
        errorText = requestError(hostName, GetLastError());
        return false;
    }
    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> request(
            WinHttpOpenRequest(
                connection.get(), L"GET", parts.lpszUrlPath, nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                WINHTTP_FLAG_SECURE),
            &WinHttpCloseHandle);
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (! request
        || ! WinHttpSetOption(
            request.get(), WINHTTP_OPTION_REDIRECT_POLICY,
            &redirectPolicy, sizeof(redirectPolicy))
        || ! WinHttpSendRequest(
            request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || ! WinHttpReceiveResponse(request.get(), nullptr)) {
        const auto code = GetLastError();
        errorText = requestError(
            requestHost(request.get(), hostName, test), code);
        return false;
    }
    responseHost = requestHost(request.get(), hostName, test);
    responseUrl = requestUrl(request.get(), responseUrl, test);

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (! WinHttpQueryHeaders(
            request.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
            WINHTTP_NO_HEADER_INDEX)
        || status != 200) {
        errorText = status == 0
            ? responseHost + " did not return a readable HTTP status."
            : responseHost + " returned HTTP " + std::to_string(status) + ".";
        return false;
    }

    std::array<std::byte, 256 * 1024> buffer {};
    for (;;) {
        if (cancelled(cancellation))
            return false;
        DWORD available = 0;
        if (! WinHttpQueryDataAvailable(request.get(), &available)) {
            const auto code = GetLastError();
            errorText = requestError(
                requestHost(request.get(), responseHost, test), code);
            return false;
        }
        if (available == 0)
            break;
        DWORD read = 0;
        if (! WinHttpReadData(
                request.get(), buffer.data(),
                static_cast<DWORD>(std::min<std::size_t>(
                    available, buffer.size())), &read)
            || read == 0) {
            const auto code = GetLastError();
            errorText = requestError(
                requestHost(request.get(), responseHost, test), code);
            return false;
        }
        if (! sink(std::string_view(reinterpret_cast<const char*>(buffer.data()), read)))
            return false;
    }
    return true;
#else
    const auto cleanUrl = withoutFragment(url);
    if (cleanUrl.rfind("https://", 0) != 0) {
        errorText = "The PRISM model URL is invalid.";
        return false;
    }
    int pipefd[2] { -1, -1 };
    if (::pipe(pipefd) != 0) {
        errorText = "The PRISM model download pipe cannot start.";
        return false;
    }
    ::fcntl(pipefd[0], F_SETFD, FD_CLOEXEC);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        errorText = "The PRISM model download process cannot start.";
        return false;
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
            const_cast<char*>("-fsSL"),
            const_cast<char*>("--proto"), const_cast<char*>("=https"),
            const_cast<char*>("--proto-redir"), const_cast<char*>("=https"),
            const_cast<char*>("--connect-timeout"), const_cast<char*>("30"),
            const_cast<char*>("--user-agent"), const_cast<char*>("Solstice PRISM"),
            const_cast<char*>("--"),
            const_cast<char*>(cleanUrl.c_str()),
            nullptr
        };
        ::execv("/usr/bin/curl", argv);
        ::_exit(127);
    }
    ::close(pipefd[1]);
    ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
    std::array<char, 256 * 1024> buffer {};
    bool sinkFailed = false;
    bool eof = false;
    while (!eof) {
        if (cancelled(cancellation)) {
            ::kill(-pid, SIGKILL);
            ::waitpid(pid, nullptr, 0);
            ::close(pipefd[0]);
            return false;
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
        if (n > 0) {
            if (!sink(std::string_view(buffer.data(), static_cast<std::size_t>(n)))) {
                sinkFailed = true;
                break;
            }
        } else if (n == 0) {
            eof = true;
        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            break;
        }
    }
    ::close(pipefd[0]);
    int wstatus = 0;
    if (sinkFailed) {
        ::kill(-pid, SIGKILL);
        ::waitpid(pid, &wstatus, 0);
        return false;
    }
    ::waitpid(pid, &wstatus, 0);
    if (!WIFEXITED(wstatus) || WEXITSTATUS(wstatus) != 0) {
        if (errorText.empty())
            errorText = "The request to " + responseHost + " failed.";
        return false;
    }
    return true;
#endif
}

std::string trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](const unsigned char part) { return static_cast<char>(std::tolower(part)); });
    return value;
}

std::string configuredIndex(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    if (! stream)
        return {};
    std::string line, section, index;
    while (std::getline(stream, line)) {
        if (line.rfind("\xEF\xBB\xBF", 0) == 0)
            line.erase(0, 3);
        line = trim(std::move(line));
        if (line.empty() || line.front() == '#' || line.front() == ';')
            continue;
        if (line.front() == '[' && line.back() == ']') {
            section = lower(trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const auto equals = line.find('=');
        if (section != "global" || equals == std::string::npos)
            continue;
        const auto key = lower(trim(line.substr(0, equals)));
        if (key != "index-url" && key != "index_url")
            continue;
        auto value = trim(line.substr(equals + 1));
        if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"')
                                  || (value.front() == '\'' && value.back() == '\'')))
            value = value.substr(1, value.size() - 2);
        index = std::move(value);
    }
    return index;
}

std::string packageIndex()
{
    if (const auto* value = std::getenv("PIP_INDEX_URL"); value && *value)
        return value;
#ifdef _WIN32
    if (const auto* value = _wgetenv(L"PIP_CONFIG_FILE"); value && *value)
        return configuredIndex(value);
    if (const auto* value = _wgetenv(L"APPDATA"); value && *value) {
        const auto index = configuredIndex(std::filesystem::path(value) / "pip" / "pip.ini");
        if (! index.empty())
            return index;
    }
#else
    if (const auto* value = std::getenv("PIP_CONFIG_FILE"); value && *value)
        return configuredIndex(value);
#endif
    const auto program = win::knownFolder(win::KnownFolder::ProgramData);
    if (program.status.ok)
        return configuredIndex(program.path / "pip" / "pip.ini");
    return {};
}

std::string packageName(std::string value)
{
    std::string name;
    bool separator = false;
    for (const auto part : value) {
        if (part == '-' || part == '_' || part == '.') {
            separator = true;
            continue;
        }
        if (separator && ! name.empty())
            name += '-';
        separator = false;
        if (! std::isalnum(static_cast<unsigned char>(part)))
            return {};
        name += static_cast<char>(std::tolower(static_cast<unsigned char>(part)));
    }
    return name;
}

std::string decodePath(std::string_view value)
{
    std::string decoded;
    const auto hex = [](char part) -> int {
        if (part >= '0' && part <= '9') return part - '0';
        if (part >= 'a' && part <= 'f') return part - 'a' + 10;
        if (part >= 'A' && part <= 'F') return part - 'A' + 10;
        return -1;
    };
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] == '%' && index + 2 < value.size()) {
            const auto high = hex(value[index + 1]);
            const auto low = hex(value[index + 2]);
            if (high >= 0 && low >= 0) {
                decoded += static_cast<char>(high * 16 + low);
                index += 2;
                continue;
            }
        }
        decoded += value[index];
    }
    return decoded;
}

std::string normalizePath(std::string url)
{
    const auto slash = url.find('/', 8);
    if (slash == std::string::npos)
        return url;
    const auto query = url.find('?', slash);
    const auto end = query == std::string::npos ? url.size() : query;
    std::vector<std::string> parts;
    for (std::size_t pos = slash + 1; pos < end;) {
        const auto next = url.find('/', pos);
        const auto stop = next == std::string::npos || next > end ? end : next;
        const auto part = url.substr(pos, stop - pos);
        if (part == "..") {
            if (! parts.empty())
                parts.pop_back();
        } else if (part != ".")
            parts.push_back(part);
        pos = stop + 1;
    }
    std::string path = url.substr(0, slash);
    for (const auto& part : parts)
        path += "/" + part;
    if (end > slash && url[end - 1] == '/' && (parts.empty() || ! parts.back().empty()))
        path += '/';
    if (query != std::string::npos)
        path += url.substr(query);
    return path;
}

std::string resolveLink(const std::string& base, std::string href)
{
    if (href.empty())
        return {};
    for (auto pos = href.find("&amp;"); pos != std::string::npos; pos = href.find("&amp;"))
        href.replace(pos, 5, "&");
    const auto scheme = href.find(':');
    if (scheme != std::string::npos && (href.find('/') == std::string::npos || scheme < href.find('/'))
        && href.rfind("https://", 0) != 0)
        return {};
    std::string url;
    if (href.rfind("https://", 0) == 0)
        url = href;
    else if (href.rfind("//", 0) == 0)
        url = "https:" + href;
    else if (href.front() == '/') {
        const auto slash = base.find('/', 8);
        url = (slash == std::string::npos ? base : base.substr(0, slash)) + href;
    } else
        url = base + href;
    if (hasUrlCredentials(url))
        return {};
    return normalizePath(withoutFragment(std::move(url)));
}

std::string wheelLink(const std::string& base, std::string_view html, const std::string& fileName)
{
    const auto whitespace = [](char part) { return std::isspace(static_cast<unsigned char>(part)); };
    const auto text = lower(std::string(html));
    for (std::size_t pos = 0; (pos = text.find("<a", pos)) != std::string::npos; ++pos) {
        if (pos + 2 >= html.size() || ! whitespace(html[pos + 2]))
            continue;
        auto end = pos + 2;
        char quote = 0;
        for (; end < html.size(); ++end) {
            if (quote) {
                if (html[end] == quote)
                    quote = 0;
            } else if (html[end] == '\'' || html[end] == '"')
                quote = html[end];
            else if (html[end] == '>')
                break;
        }
        const auto tag = std::string_view(text).substr(pos, end - pos);
        auto href = tag.find("href");
        if (href == std::string::npos || href == 0 || ! whitespace(tag[href - 1]))
            continue;
        href += 4;
        while (href < tag.size() && whitespace(tag[href]))
            ++href;
        if (href == tag.size() || tag[href++] != '=')
            continue;
        while (href < tag.size() && whitespace(tag[href]))
            ++href;
        if (href == tag.size())
            continue;
        const char delimiter = tag[href] == '\'' || tag[href] == '"' ? tag[href++] : 0;
        auto valueEnd = href;
        while (valueEnd < tag.size() && (delimiter ? tag[valueEnd] != delimiter : ! whitespace(tag[valueEnd])))
            ++valueEnd;
        const auto url = resolveLink(base, std::string(html.substr(pos + href, valueEnd - href)));
        const auto suffix = url.find_first_of("?#");
        const auto path = std::string_view(url).substr(0, suffix);
        const auto slash = path.find_last_of('/');
        if (decodePath(path.substr(slash == std::string_view::npos ? 0 : slash + 1)) == fileName)
            return url;
        pos = end;
    }
    return {};
}

std::string packageWheelUrl(
    const PrismModelPin& pin, const std::function<bool()>& cancellation,
    std::string& error, const PrismModelDownloadTestHooks& test)
{
    auto index = test.packageIndex ? test.packageIndex()
        : ! test.packageConfig.empty() ? configuredIndex(test.packageConfig) : packageIndex();
    index = withoutFragment(trim(std::move(index)));
    const auto name = packageName(pin.packageName);
    if (index.empty() || name.empty())
        return {};
    if (index.rfind("https://", 0) != 0 || hasUrlCredentials(index)
        || index.find_first_of("?#") != std::string::npos) {
        error = "The configured Python package index is invalid.";
        return {};
    }
    if (index.back() != '/')
        index += '/';
    const auto url = index + name + "/";
    std::string html;
    const auto sink = [&](std::string_view bytes) {
        if (bytes.size() > maximumPackageIndexBytes - html.size()) {
            error = hostNameFromUrl(url, "The package index") + " sent too much package index data.";
            return false;
        }
        html.append(bytes);
        return true;
    };
    std::string host, responseUrl;
    if (! transfer(url, cancellation, sink, error, host, responseUrl, test))
        return {};
    const auto wheel = wheelLink(responseUrl, html, pin.fileName);
    if (wheel.empty())
        error = host + " does not list " + pin.fileName + ".";
    return wheel;
}

} // namespace

PrismModelInstallResult ensurePrismModel(
    PrismCache& cache,
    const PrismModelPin& pin,
    const std::function<bool()>& cancellation,
    PrismModelDownload network,
    const PrismModelDownloadTestHooks& test,
    const PrismProgress& progress, std::string item)
{
    if (cancelled(cancellation))
        return failure(PrismModelInstallStatus::Cancelled);
    if (cache.root().empty() || ! validPin(pin))
        return failure(
            PrismModelInstallStatus::InvalidPin,
            "The PRISM model pin is invalid.");

    const auto target = modelPath(cache, pin);
    if (item.empty())
        item = pin.fileName;
    if (progress)
        progress({ "Checking " + item });
    if (verifiedModel(pin, target))
        return { PrismModelInstallStatus::Ready, {}, target };
    if (network == PrismModelDownload::Refused)
        return failure(
            PrismModelInstallStatus::Unavailable,
            "The PRISM model is not in the cache, and the download is refused.");

    const auto staged = temporaryPath(target);
    std::error_code error;
    std::filesystem::remove(target, error);
    std::string downloadError;
    bool downloaded = download(pin, staged, cancellation, downloadError, test, progress, item);
    if (! downloaded) {
        if (! pin.packageName.empty() && ! cancelled(cancellation)) {
            std::string feedError;
            if (progress)
                progress({ "Checking the package index for " + item });
            const auto wheel = packageWheelUrl(pin, cancellation, feedError, test);
            if (! wheel.empty()) {
                auto mirror = pin;
                mirror.url = wheel;
                downloaded = download(mirror, staged, cancellation, feedError, test, progress, item);
                if (downloaded) {
                    downloadError.clear();
                } else if (! feedError.empty()) {
                    downloadError += " The package feed: " + feedError;
                }
            } else if (! feedError.empty()) {
                downloadError += " The package feed: " + feedError;
            }
        }
        if (! downloaded) {
            error.clear();
            std::filesystem::remove(staged, error);
            return failure(
                cancelled(cancellation)
                    ? PrismModelInstallStatus::Cancelled
                    : PrismModelInstallStatus::Unavailable,
                cancelled(cancellation) ? std::string {} : downloadError);
        }
    }
    if (cancelled(cancellation)) {
        error.clear();
        std::filesystem::remove(staged, error);
        return failure(PrismModelInstallStatus::Cancelled);
    }
    if (progress)
        progress({ "Verifying " + item });
    if (! verifiedModel(pin, staged)) {
        std::filesystem::remove(staged, error);
        return failure(
            PrismModelInstallStatus::HashMismatch,
            "The PRISM model checksum does not match the manifest.");
    }
    std::filesystem::create_directories(target.parent_path(), error);
    if (error)
        return failure(PrismModelInstallStatus::IoError, error.message());
    std::filesystem::rename(staged, target, error);
    if (error) {
        if (error == std::errc::file_exists && verifiedModel(pin, target)) {
            std::filesystem::remove(staged, error);
            return { PrismModelInstallStatus::Ready, {}, target };
        }
        return failure(
            PrismModelInstallStatus::IoError,
            "The verified PRISM model cannot be activated.");
    }
    return { PrismModelInstallStatus::Ready, {}, target };
}

} // namespace solstice::app
