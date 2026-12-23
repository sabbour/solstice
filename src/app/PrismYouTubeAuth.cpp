#include "PrismYouTubeAuth.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

namespace solstice::app {
namespace {

constexpr std::uintmax_t kMaximumCookieFileBytes = 10 * 1024 * 1024;
constexpr std::string_view kCookieFile = "youtube-cookies.dat";
constexpr std::string_view kSourceFile = "youtube-cookies-source.txt";
constexpr std::string_view kHttpOnlyPrefix = "#HttpOnly_";
// ERROR_INVALID_DATA of Windows.
constexpr unsigned long kInvalidData = 13;

std::string lower(std::string_view text)
{
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return result;
}

bool startsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool endsWith(std::string_view text, std::string_view suffix)
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string normalizedDomain(std::string_view domain)
{
    while (! domain.empty() && domain.front() == '.')
        domain.remove_prefix(1);
    return lower(domain);
}

bool youtubeDomain(std::string_view domain)
{
    const auto normalized = normalizedDomain(domain);
    return normalized == "youtube.com" || endsWith(normalized, ".youtube.com");
}

bool supportedDomain(std::string_view domain)
{
    const auto normalized = normalizedDomain(domain);
    return youtubeDomain(domain) || normalized == "google.com" || endsWith(normalized, ".google.com");
}

bool authName(std::string_view name)
{
    return name == "SAPISID" || name == "__Secure-3PAPISID";
}

bool flag(std::string_view value)
{
    const auto text = lower(value);
    return text == "true" || text == "false";
}

bool hasControl(std::string_view value)
{
    return value.find_first_of("\t\r\n") != std::string_view::npos;
}

// Python splitlines() splits at \n, \r\n, and \r. A cookie file uses only these breaks.
std::vector<std::string_view> lines(std::string_view text)
{
    std::vector<std::string_view> result;
    std::size_t start = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] != '\n' && text[index] != '\r')
            continue;
        result.push_back(text.substr(start, index - start));
        if (text[index] == '\r' && index + 1 < text.size() && text[index + 1] == '\n')
            ++index;
        start = index + 1;
    }
    if (start < text.size())
        result.push_back(text.substr(start));
    return result;
}

std::vector<std::string_view> fields(std::string_view line)
{
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (true) {
        const auto tab = line.find('\t', start);
        result.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
        if (tab == std::string_view::npos)
            return result;
        start = tab + 1;
    }
}

std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::vector<std::byte> bytes(std::string_view text)
{
    const auto* begin = reinterpret_cast<const std::byte*>(text.data());
    return { begin, begin + text.size() };
}

std::optional<std::vector<std::byte>> readFile(const std::filesystem::path& path, std::uintmax_t limit)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > limit)
        return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    if (! input)
        return std::nullopt;
    std::vector<std::byte> result(static_cast<std::size_t>(size));
    if (! input.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(result.size())))
        return std::nullopt;
    return result;
}

} // namespace

const std::vector<std::wstring>& prismYouTubeCookieUrls()
{
    static const std::vector<std::wstring> urls {
        L"https://www.youtube.com",
        L"https://youtube.com",
        L"https://accounts.google.com",
        L"https://google.com"
    };
    return urls;
}

bool prismYouTubeSessionReady(const std::vector<win::BrowserCookie>& cookies, std::int64_t now)
{
    return std::any_of(cookies.begin(), cookies.end(), [now](const win::BrowserCookie& cookie) {
        const auto value = std::string_view(cookie.value);
        return youtubeDomain(cookie.domain) && authName(cookie.name)
            && value.find_first_not_of(" \t\r\n") != std::string_view::npos
            && (cookie.session || cookie.expires > static_cast<double>(now));
    });
}

std::string formatPrismYouTubeCookies(const std::vector<win::BrowserCookie>& cookies)
{
    std::string result = "# Netscape HTTP Cookie File\n# Saved by Solstice. Keep this file private.\n";
    bool any = false;
    for (const auto& cookie : cookies) {
        const auto& domain = cookie.domain;
        if (! supportedDomain(domain) || domain.find_first_not_of(' ') == std::string::npos
            || cookie.name.find_first_not_of(' ') == std::string::npos || ! startsWith(cookie.path, "/")
            || hasControl(domain) || hasControl(cookie.path) || hasControl(cookie.name) || hasControl(cookie.value))
            continue;
        const auto expiry = cookie.session
            ? std::string("0")
            : std::to_string(std::max<std::int64_t>(0, static_cast<std::int64_t>(cookie.expires)));
        if (cookie.httpOnly)
            result += kHttpOnlyPrefix;
        result += domain + "\t" + (startsWith(domain, ".") ? "TRUE" : "FALSE") + "\t" + cookie.path + "\t"
            + (cookie.secure ? "TRUE" : "FALSE") + "\t" + expiry + "\t" + cookie.name + "\t" + cookie.value + "\n";
        any = true;
    }
    return any ? result : std::string();
}

std::string validatePrismYouTubeCookies(std::string_view text, std::int64_t now)
{
    if (startsWith(text, "\xEF\xBB\xBF"))
        text.remove_prefix(3);
    const auto all = lines(text);
    const auto header = std::any_of(all.begin(), all.end(), [](std::string_view line) {
        if (! startsWith(line, "#"))
            return false;
        while (! line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
            line.remove_suffix(1);
        while (! line.empty() && std::isspace(static_cast<unsigned char>(line.front())))
            line.remove_prefix(1);
        const auto value = lower(line);
        return value == "# netscape http cookie file" || value == "# http cookie file";
    });
    if (! header)
        return "Choose a Netscape cookies.txt file.";

    bool youtubeCookie = false;
    bool authCookie = false;
    for (std::size_t number = 0; number < all.size(); ++number) {
        const auto line = all[number];
        if (line.empty() || (startsWith(line, "#") && ! startsWith(line, kHttpOnlyPrefix)))
            continue;
        const auto invalid = "Cookie file line " + std::to_string(number + 1) + " is not in Netscape format.";
        const auto parts = fields(line);
        if (parts.size() != 7)
            return invalid;
        auto domain = parts[0];
        if (startsWith(domain, kHttpOnlyPrefix))
            domain.remove_prefix(kHttpOnlyPrefix.size());
        const auto expiry = parts[4];
        if (! expiry.empty() && ! std::all_of(expiry.begin(), expiry.end(), [](char value) { return value >= '0' && value <= '9'; }))
            return invalid;
        std::int64_t expirySeconds = 0;
        for (const auto digit : expiry) {
            if (expirySeconds > (INT64_MAX - 9) / 10) {
                expirySeconds = INT64_MAX;
                break;
            }
            expirySeconds = expirySeconds * 10 + (digit - '0');
        }
        const auto include = lower(parts[1]) == "true";
        if (domain.empty() || ! flag(parts[1]) || startsWith(domain, ".") != include || ! startsWith(parts[2], "/")
            || ! flag(parts[3]) || parts[5].empty() || hasControl(parts[6]))
            return invalid;
        if (youtubeDomain(domain)) {
            youtubeCookie = true;
            if (authName(parts[5]) && ! parts[6].empty() && (expirySeconds == 0 || expirySeconds > now))
                authCookie = true;
        }
    }
    if (! youtubeCookie)
        return "The cookies.txt file must contain at least one youtube.com cookie.";
    if (! authCookie)
        return "The cookies.txt file must contain an active YouTube sign-in session.";
    return {};
}

bool prismYouTubeAsksForSignIn(std::string_view errorOutput)
{
    const auto text = lower(errorOutput);
    static constexpr std::string_view phrases[] {
        "sign in to confirm", "confirm you're not a bot", "confirm you\xE2\x80\x99re not a bot",
        "confirm you are not a bot", "confirm this isn't a bot", "confirm this is not a bot",
        "sign in to confirm your age", "sign in to view this video"
    };
    return std::any_of(std::begin(phrases), std::end(phrases),
                       [&text](std::string_view phrase) { return text.find(phrase) != std::string::npos; });
}

PrismYouTubeAccount::PrismYouTubeAccount(std::filesystem::path root)
    : root_(std::move(root))
{
}

std::filesystem::path PrismYouTubeAccount::browserProfile() const
{
    return root_ / "youtube-signin-webview";
}

std::string PrismYouTubeAccount::read() const
{
    // DPAPI adds a small header to the encrypted bytes.
    const auto stored = readFile(root_ / std::string(kCookieFile), kMaximumCookieFileBytes + 64 * 1024);
    if (! stored)
        return {};
    auto plain = win::unprotectForUser(*stored);
    if (! plain.status.ok || plain.bytes.size() > kMaximumCookieFileBytes)
        return {};
    std::string text(reinterpret_cast<const char*>(plain.bytes.data()), plain.bytes.size());
    std::fill(plain.bytes.begin(), plain.bytes.end(), std::byte {});
    if (! validatePrismYouTubeCookies(text, nowSeconds()).empty())
        return {};
    return text;
}

PrismYouTubeAccountStatus PrismYouTubeAccount::status() const
{
    return { ! read().empty() };
}

win::WinResult PrismYouTubeAccount::save(const std::vector<win::BrowserCookie>& cookies) const
{
    const auto now = nowSeconds();
    const auto text = formatPrismYouTubeCookies(cookies);
    if (! prismYouTubeSessionReady(cookies, now) || text.size() > kMaximumCookieFileBytes
        || ! validatePrismYouTubeCookies(text, now).empty())
        return { false, kInvalidData, "YouTube did not give an active sign-in to save." };
    const auto protectedBytes = win::protectForUser(text);
    if (! protectedBytes.status.ok)
        return protectedBytes.status;
    std::error_code error;
    std::filesystem::create_directories(root_, error);
    if (error)
        return { false, static_cast<unsigned long>(error.value()), "The YouTube sign-in folder cannot be made." };
    const auto written = win::writeFileDurable(root_ / std::string(kCookieFile), protectedBytes.bytes);
    if (! written.ok)
        return written;
    return win::writeFileDurable(root_ / std::string(kSourceFile), bytes("app\n"));
}

bool PrismYouTubeAccount::savedFromBrowser() const
{
    const auto source = readFile(root_ / std::string(kSourceFile), 64);
    if (! source)
        return false;
    std::string text(reinterpret_cast<const char*>(source->data()), source->size());
    while (! text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.pop_back();
    return text == "app";
}

win::WinResult PrismYouTubeAccount::signOut() const
{
    for (const auto name : { kCookieFile, kSourceFile }) {
        std::error_code error;
        std::filesystem::remove(root_ / std::string(name), error);
        if (error)
            return { false, static_cast<unsigned long>(error.value()), "The saved YouTube sign-in cannot be deleted." };
    }
    return { true, 0, {} };
}

std::filesystem::path PrismYouTubeAccount::writeJobCopy(const std::filesystem::path& folder) const
{
    auto text = read();
    if (text.empty())
        return {};
    const auto path = folder / "cookies.txt";
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (! output) {
            output.close();
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            return {};
        }
    }
    std::fill(text.begin(), text.end(), '\0');
    return path;
}

} // namespace solstice::app
