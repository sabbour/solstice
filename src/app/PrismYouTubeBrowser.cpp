#include "PrismYouTubeBrowser.h"

#include "PrismYouTubeAuth.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace solstice::app {
namespace {

constexpr int kSignInCheckMs = 1000;
constexpr int kRefreshTimeoutMs = 20000;

class WebView2Session final : public PrismBrowserSession, private juce::Timer
{
public:
    WebView2Session(const std::filesystem::path& profile, PrismBrowserMode mode, PrismBrowserCallbacks callbacks)
        : mode_(mode),
          callbacks_(std::move(callbacks))
    {
        const std::weak_ptr<bool> alive = alive_;
        browser_ = std::make_unique<win::WebView2Browser>(
            profile,
            win::WebView2Browser::Callbacks {
                [this, alive](bool started) {
                    if (! alive.expired())
                        ready(started);
                },
                [this, alive](bool) {
                    if (! alive.expired())
                        pageLoaded();
                } });
        if (browser_->window() == nullptr) {
            // The owner gets the failure after this constructor returns.
            juce::MessageManager::callAsync([this, alive] {
                if (! alive.expired())
                    finish(false);
            });
            return;
        }
#ifdef _WIN32
        if (mode_ == PrismBrowserMode::SignIn) {
            host_ = std::make_unique<juce::HWNDComponent>();
            host_->setHWND(browser_->window());
        }
#endif
    }

    ~WebView2Session() override
    {
        alive_.reset();
        stopTimer();
        // The browser closes its view first. Then the host releases the container window.
        browser_.reset();
#ifdef _WIN32
        if (host_ != nullptr)
            host_->setHWND(nullptr);
#endif
    }

    juce::Component* view() noexcept override
    {
#ifdef _WIN32
        return host_.get();
#else
        return nullptr;
#endif
    }

private:
    void ready(bool started)
    {
        if (! started) {
            finish(false);
            return;
        }
        switch (mode_) {
        case PrismBrowserMode::SignIn:
            browser_->navigate(std::wstring(prismYouTubeSignInUrl));
            startTimer(kSignInCheckMs);
            break;
        case PrismBrowserMode::Refresh:
            browser_->navigate(std::wstring(prismYouTubeHomeUrl));
            startTimer(kRefreshTimeoutMs);
            break;
        case PrismBrowserMode::Clear:
            browser_->deleteAllCookies();
            finish(true);
            break;
        }
    }

    void pageLoaded()
    {
        if (mode_ == PrismBrowserMode::Refresh)
            stopTimer();
        if (mode_ != PrismBrowserMode::Clear)
            readCookies();
    }

    void timerCallback() override
    {
        // A refresh reads the saved session also when YouTube does not finish loading in time.
        if (mode_ == PrismBrowserMode::Refresh)
            stopTimer();
        readCookies();
    }

    // One read at a time, as the session check gate of Mizan.
    void readCookies()
    {
        if (reading_ || done_)
            return;
        reading_ = true;
        const std::weak_ptr<bool> alive = alive_;
        browser_->cookies(prismYouTubeCookieUrls(), [this, alive](std::vector<win::BrowserCookie> cookies) {
            if (alive.expired())
                return;
            reading_ = false;
            if (mode_ == PrismBrowserMode::Refresh) {
                done_ = true;
                const auto callbacks = callbacks_;
                if (callbacks.cookies)
                    callbacks.cookies(std::move(cookies));
                if (! alive.expired() && callbacks.finished)
                    callbacks.finished(true);
                return;
            }
            const auto callback = callbacks_.cookies;
            if (callback)
                callback(std::move(cookies));
        });
    }

    void finish(bool succeeded)
    {
        if (done_)
            return;
        done_ = true;
        stopTimer();
        const auto callback = callbacks_.finished;
        if (callback)
            callback(succeeded);
    }

    PrismBrowserMode mode_;
    PrismBrowserCallbacks callbacks_;
    std::shared_ptr<bool> alive_ { std::make_shared<bool>(true) };
#ifdef _WIN32
    std::unique_ptr<juce::HWNDComponent> host_;
#endif
    std::unique_ptr<win::WebView2Browser> browser_;
    bool reading_ { false };
    bool done_ { false };
};

} // namespace

std::unique_ptr<PrismBrowserSession> openPrismWebView2Session(
    const std::filesystem::path& profile, PrismBrowserMode mode, PrismBrowserCallbacks callbacks)
{
    return std::make_unique<WebView2Session>(profile, mode, std::move(callbacks));
}

} // namespace solstice::app
