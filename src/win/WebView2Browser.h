#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace solstice::win {

struct WebView2BrowserState;

/** One browser cookie in UTF-8. A value type. Any thread can copy it. */
struct BrowserCookie {
    std::string domain;
    std::string path;
    std::string name;
    std::string value;
    bool secure = false;
    bool httpOnly = false;
    bool session = false;
    // Seconds since 1970 in UTC. A session cookie has no expiry.
    double expires = 0.0;
};

/**
 * Hosts one Microsoft Edge WebView2 view in a private container window.
 *
 * The owner creates, uses, and destroys the object on one thread that runs a
 * Windows message loop and has COM in single-threaded apartment mode, for
 * example the JUCE message thread. The view keeps its cookies and other data in
 * profile. The container starts as a hidden top-level window. The owner can
 * make it a child window and give it a position, and the view then fills it.
 * If the owner destroys the container window first, the destructor does not
 * destroy it again. ready reports once: true when the view is ready, and false
 * when the WebView2 runtime cannot start. Then the other functions do nothing.
 * The callbacks never run after destruction. If the container
 * window cannot be made, window() returns null and ready never reports.
 */
class WebView2Browser final {
public:
    struct Callbacks {
        std::function<void(bool started)> ready;
        std::function<void(bool succeeded)> navigationCompleted;
    };

    WebView2Browser(std::filesystem::path profile, Callbacks callbacks);
    ~WebView2Browser();

    WebView2Browser(const WebView2Browser&) = delete;
    WebView2Browser& operator=(const WebView2Browser&) = delete;

    /** The container window handle. It stays valid until the destructor or until the owner destroys it. */
    [[nodiscard]] void* window() const noexcept;
    /** Opens an http or https address in the view. Another address does nothing. */
    void navigate(const std::wstring& url);
    /**
     * Reads the cookies that the view would send to each address and calls done
     * once with them, without duplicates. A failure gives the cookies that it
     * could read.
     */
    void cookies(const std::vector<std::wstring>& urls, std::function<void(std::vector<BrowserCookie>)> done);
    /** Deletes all cookies of the profile. */
    void deleteAllCookies();

private:
    std::shared_ptr<WebView2BrowserState> state_;
};

} // namespace solstice::win
