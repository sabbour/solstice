#include "PrismModelCache.h"

#include "Win.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>
#include <system_error>
#include <type_traits>

#include <windows.h>
#include <winhttp.h>

namespace solstice::app {
namespace {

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

bool validPin(const PrismModelPin& pin)
{
    return validLeaf(pin.id) && validLeaf(pin.version) && validLeaf(pin.fileName)
        && validDigest(pin.sha256) && pin.sizeBytes > 0
        && pin.url.rfind("https://", 0) == 0;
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

std::string requestError(const std::string& host, DWORD code)
{
    switch (code) {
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

std::string requestHost(
    HINTERNET request,
    const std::string& fallback,
    const PrismModelDownloadTestHooks& test)
{
    if (test.requestUrl)
        return hostNameFromUrl(test.requestUrl(), fallback);
    std::array<wchar_t, 8192> url {};
    DWORD bytes = static_cast<DWORD>(url.size() * sizeof(wchar_t));
    if (request == nullptr
        || ! WinHttpQueryOption(
            request, WINHTTP_OPTION_URL, url.data(), &bytes))
        return fallback;
    const juce::String urlText(url.data(), static_cast<int>(bytes / sizeof(wchar_t)));
    return hostNameFromUrl(urlText.toStdString(), fallback);
}

bool download(
    const PrismModelPin& pin,
    const std::filesystem::path& target,
    const std::function<bool()>& cancellation,
    std::string& errorText,
    const PrismModelDownloadTestHooks& test)
{
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    std::array<wchar_t, 256> host {};
    std::array<wchar_t, 8192> path {};
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = static_cast<DWORD>(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = static_cast<DWORD>(path.size());
    const juce::String urlText(pin.url);
    if (! WinHttpCrackUrl(urlText.toWideCharPointer(), 0, 0, &parts)
        || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        errorText = "The PRISM model URL is invalid.";
        return false;
    }
    const auto hostName =
        juce::String(parts.lpszHostName, parts.dwHostNameLength).toStdString();

    const std::unique_ptr<
        std::remove_pointer_t<HINTERNET>,
        decltype(&WinHttpCloseHandle)> session(
            WinHttpOpen(
                L"Solstice PRISM", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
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
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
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
    const auto responseHost =
        requestHost(request.get(), hostName, test);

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

    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) {
        errorText = "The PRISM model cache directory cannot be created: "
            + error.message();
        return false;
    }
    std::filesystem::remove(target, error);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (! output) {
        errorText = "The staged PRISM model file cannot be created.";
        return false;
    }

    std::array<std::byte, 256 * 1024> buffer {};
    std::uint64_t written = 0;
    for (;;) {
        if (cancelled(cancellation)) {
            output.close();
            std::filesystem::remove(target, error);
            return false;
        }
        DWORD available = 0;
        if (! WinHttpQueryDataAvailable(request.get(), &available)) {
            const auto code = GetLastError();
            errorText = requestError(
                requestHost(request.get(), responseHost, test), code);
            return false;
        }
        if (available == 0)
            break;
        if (written + available > pin.sizeBytes) {
            errorText = responseHost + " sent more data than the pinned size.";
            return false;
        }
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
        output.write(
            reinterpret_cast<const char*>(buffer.data()),
            static_cast<std::streamsize>(read));
        if (! output) {
            errorText = "The staged PRISM model file cannot be written.";
            return false;
        }
        written += read;
    }
    output.close();
    if (! output.good() || written != pin.sizeBytes) {
        errorText = "The download from " + responseHost + " is incomplete.";
        return false;
    }
    return true;
}

} // namespace

PrismModelInstallResult ensurePrismModel(
    PrismCache& cache,
    const PrismModelPin& pin,
    const std::function<bool()>& cancellation,
    PrismModelDownload network,
    const PrismModelDownloadTestHooks& test)
{
    if (cancelled(cancellation))
        return failure(PrismModelInstallStatus::Cancelled);
    if (cache.root().empty() || ! validPin(pin))
        return failure(
            PrismModelInstallStatus::InvalidPin,
            "The PRISM model pin is invalid.");

    const auto target = modelPath(cache, pin);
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
    if (! download(pin, staged, cancellation, downloadError, test)) {
        error.clear();
        std::filesystem::remove(staged, error);
        return failure(
            cancelled(cancellation)
                ? PrismModelInstallStatus::Cancelled
                : PrismModelInstallStatus::Unavailable,
            cancelled(cancellation) ? std::string {} : downloadError);
    }
    if (cancelled(cancellation)) {
        error.clear();
        std::filesystem::remove(staged, error);
        return failure(PrismModelInstallStatus::Cancelled);
    }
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
