#pragma once

#include "WebView2Browser.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace solstice::app {

/** What one browser session of the YouTube sign-in does. Any thread can read it. */
enum class PrismBrowserMode
{
    // Shows the Google sign-in page and reads the cookies after each page load and each second.
    SignIn,
    // Loads YouTube in a hidden view once, reads the cookies, then finishes. It keeps a saved sign-in fresh.
    Refresh,
    // Deletes all cookies of the profile in a hidden view, then finishes.
    Clear
};

/**
 * The callbacks of one browser session. The session calls them on the message
 * thread. cookies gets the cookies of the YouTube and Google addresses.
 * finished reports false when the browser cannot start. Refresh and Clear also
 * report true when they are done. The owner can destroy the session in each
 * callback.
 */
struct PrismBrowserCallbacks
{
    std::function<void(std::vector<win::BrowserCookie>)> cookies;
    std::function<void(bool)> finished;
};

/**
 * One running browser session. The owner destroys it to stop it. view is the
 * browser view of SignIn, which the sign-in page shows, and nullptr for the
 * hidden modes. Use it on the message thread.
 */
class PrismBrowserSession
{
public:
    virtual ~PrismBrowserSession() = default;
    virtual juce::Component* view() noexcept = 0;
};

/**
 * Opens one browser session with a profile folder. The controller calls it on
 * the message thread. The app gives openPrismWebView2Session. Tests give a
 * fake, so no browser starts. An empty function hides the sign-in.
 */
using PrismYouTubeBrowser = std::function<std::unique_ptr<PrismBrowserSession>(
    const std::filesystem::path& profile, PrismBrowserMode mode, PrismBrowserCallbacks callbacks)>;

/**
 * Opens a session in the Microsoft Edge WebView2 runtime of Windows, as the
 * sign-in window of Mizan does. The profile keeps the browser data between
 * sessions. Call it on the message thread. A refresh waits at most 20 seconds
 * for the page before it reads the cookies.
 */
[[nodiscard]] std::unique_ptr<PrismBrowserSession> openPrismWebView2Session(
    const std::filesystem::path& profile, PrismBrowserMode mode, PrismBrowserCallbacks callbacks);

} // namespace solstice::app
