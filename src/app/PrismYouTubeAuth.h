#pragma once

#include "WebView2Browser.h"
#include "Win.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::app {

/** The page that the YouTube sign-in opens, as in Mizan. */
inline constexpr std::wstring_view prismYouTubeSignInUrl {
    L"https://accounts.google.com/ServiceLogin?service=youtube&continue=https://www.youtube.com/"
};

/** The page that a hidden refresh of a saved sign-in opens. */
inline constexpr std::wstring_view prismYouTubeHomeUrl { L"https://www.youtube.com/" };

/** The addresses whose cookies the sign-in reads. Any thread can call it. It cannot fail. */
[[nodiscard]] const std::vector<std::wstring>& prismYouTubeCookieUrls();

/**
 * Returns true when the cookies hold an active YouTube sign-in: a SAPISID or
 * __Secure-3PAPISID cookie of youtube.com with a value that is a session
 * cookie or expires after now. now is in seconds since 1970 in UTC. Any thread
 * can call it. It cannot fail.
 */
[[nodiscard]] bool prismYouTubeSessionReady(const std::vector<win::BrowserCookie>& cookies, std::int64_t now);

/**
 * Writes the youtube.com and google.com cookies as a Netscape cookie file for
 * yt-dlp. It skips cookies that the format cannot hold. Returns an empty
 * string when no cookie is left. Any thread can call it. Allocation can throw.
 */
[[nodiscard]] std::string formatPrismYouTubeCookies(const std::vector<win::BrowserCookie>& cookies);

/**
 * Checks a Netscape cookie file with the rules of Mizan. Each cookie line must
 * have seven fields. The file must have a youtube.com cookie and an active
 * YouTube sign-in cookie at now. Returns an empty string for a valid file and
 * the reason otherwise. The reason never holds cookie data. Any thread can call
 * it. Allocation can throw.
 */
[[nodiscard]] std::string validatePrismYouTubeCookies(std::string_view text, std::int64_t now);

/**
 * Returns true when yt-dlp error output tells that YouTube wants a sign-in,
 * for example "Sign in to confirm you're not a bot". Any thread can call it.
 * It cannot fail.
 */
[[nodiscard]] bool prismYouTubeAsksForSignIn(std::string_view errorOutput);

/** The saved sign-in state. A value type. Any thread can copy it. */
struct PrismYouTubeAccountStatus
{
    bool signedIn = false;
};

/**
 * Keeps the saved YouTube sign-in of PRISM below one folder.
 *
 * The cookie file stays encrypted with Windows DPAPI for the current user. A
 * job gets a separate plain copy in its private folder, and the job removes the
 * folder after use. No function writes cookie data to a log, an error text, or
 * the PRISM cache. The caller owns the object. A job worker calls each
 * function, because each one reads or writes files. Two calls at the same time
 * can see the old or the new file, never a partial file.
 */
class PrismYouTubeAccount final
{
public:
    explicit PrismYouTubeAccount(std::filesystem::path root);

    /** The folder of the WebView2 profile that the sign-in page uses. */
    [[nodiscard]] std::filesystem::path browserProfile() const;
    /** Reads and checks the saved sign-in. A missing, damaged, or expired file is not signed in. */
    [[nodiscard]] PrismYouTubeAccountStatus status() const;
    /** Saves the cookies when they hold an active sign-in. Otherwise it changes nothing and returns an error. */
    [[nodiscard]] win::WinResult save(const std::vector<win::BrowserCookie>& cookies) const;
    /** True when the saved sign-in came from the sign-in page, so a refresh can update it. */
    [[nodiscard]] bool savedFromBrowser() const;
    /** Deletes the saved sign-in. A missing file is not an error. */
    [[nodiscard]] win::WinResult signOut() const;
    /**
     * Writes a checked plain copy of the saved cookies to folder/cookies.txt
     * for one yt-dlp process and returns its path. Returns an empty path when
     * no valid sign-in is saved. The caller removes the copy.
     */
    [[nodiscard]] std::filesystem::path writeJobCopy(const std::filesystem::path& folder) const;

private:
    [[nodiscard]] std::string read() const;

    std::filesystem::path root_;
};

} // namespace solstice::app
