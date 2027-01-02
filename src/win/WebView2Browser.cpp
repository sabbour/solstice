#include "WebView2Browser.h"

#ifdef _WIN32

#include <windows.h>
#include <wrl.h>

#include <WebView2.h>

#include <map>
#include <tuple>
#include <utility>

namespace solstice::win {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kWindowClass[] = L"SolsticeWebView2Container";
constexpr UINT kStartFailedMessage = WM_APP + 1;

std::string utf8(const wchar_t* text)
{
    if (text == nullptr || *text == L'\0')
        return {};
    const auto size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1)
        return {};
    std::string result(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    return result;
}

std::string takeText(LPWSTR text)
{
    auto result = utf8(text);
    CoTaskMemFree(text);
    return result;
}

bool webAddress(const std::wstring& url)
{
    return url.rfind(L"https://", 0) == 0 || url.rfind(L"http://", 0) == 0;
}

} // namespace

struct WebView2BrowserState {
    using Callbacks = WebView2Browser::Callbacks;
    HWND window = nullptr;
    Callbacks callbacks;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    bool closed = false;

    void fit() const
    {
        if (controller == nullptr || window == nullptr || ! IsWindow(window))
            return;
        RECT bounds {};
        GetClientRect(window, &bounds);
        controller->put_Bounds(bounds);
    }

    ComPtr<ICoreWebView2CookieManager> cookieManager() const
    {
        ComPtr<ICoreWebView2_2> view2;
        ComPtr<ICoreWebView2CookieManager> manager;
        if (view != nullptr && SUCCEEDED(view.As(&view2)))
            view2->get_CookieManager(&manager);
        return manager;
    }
};

namespace {

LRESULT CALLBACK containerProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<WebView2BrowserState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_SIZE) {
        if (state != nullptr)
            state->fit();
        return 0;
    }
    if (message == kStartFailedMessage) {
        if (state != nullptr && ! state->closed && state->callbacks.ready)
            state->callbacks.ready(false);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void registerContainerClass()
{
    WNDCLASSEXW windowClass {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = containerProcedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kWindowClass;
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    RegisterClassExW(&windowClass);
}

void readCookies(const std::shared_ptr<WebView2BrowserState>& state,
                 std::shared_ptr<std::vector<std::wstring>> urls,
                 std::size_t index,
                 std::shared_ptr<std::map<std::tuple<std::string, std::string, std::string>, BrowserCookie>> found,
                 std::function<void(std::vector<BrowserCookie>)> done)
{
    const auto finish = [found, done] {
        std::vector<BrowserCookie> result;
        result.reserve(found->size());
        for (auto& entry : *found)
            result.push_back(std::move(entry.second));
        if (done)
            done(std::move(result));
    };
    const auto manager = state->closed ? nullptr : state->cookieManager();
    if (manager == nullptr || index >= urls->size()) {
        finish();
        return;
    }
    const std::weak_ptr<WebView2BrowserState> weak = state;
    const auto result = manager->GetCookies(
        (*urls)[index].c_str(),
        Callback<ICoreWebView2GetCookiesCompletedHandler>(
            [weak, urls, index, found, done, finish](HRESULT error, ICoreWebView2CookieList* list) -> HRESULT {
                const auto alive = weak.lock();
                if (alive == nullptr || alive->closed)
                    return S_OK;
                UINT count = 0;
                if (SUCCEEDED(error) && list != nullptr)
                    list->get_Count(&count);
                for (UINT item = 0; item < count; ++item) {
                    ComPtr<ICoreWebView2Cookie> cookie;
                    if (FAILED(list->GetValueAtIndex(item, &cookie)) || cookie == nullptr)
                        continue;
                    BrowserCookie value;
                    LPWSTR text = nullptr;
                    if (SUCCEEDED(cookie->get_Domain(&text)))
                        value.domain = takeText(text);
                    text = nullptr;
                    if (SUCCEEDED(cookie->get_Path(&text)))
                        value.path = takeText(text);
                    text = nullptr;
                    if (SUCCEEDED(cookie->get_Name(&text)))
                        value.name = takeText(text);
                    text = nullptr;
                    if (SUCCEEDED(cookie->get_Value(&text)))
                        value.value = takeText(text);
                    BOOL flag = FALSE;
                    if (SUCCEEDED(cookie->get_IsSecure(&flag)))
                        value.secure = flag != FALSE;
                    if (SUCCEEDED(cookie->get_IsHttpOnly(&flag)))
                        value.httpOnly = flag != FALSE;
                    if (SUCCEEDED(cookie->get_IsSession(&flag)))
                        value.session = flag != FALSE;
                    cookie->get_Expires(&value.expires);
                    auto key = std::make_tuple(value.domain, value.path, value.name);
                    (*found)[std::move(key)] = std::move(value);
                }
                readCookies(alive, urls, index + 1, found, done);
                return S_OK;
            }).Get());
    if (FAILED(result))
        finish();
}

} // namespace

WebView2Browser::WebView2Browser(std::filesystem::path profile, Callbacks callbacks)
    : state_(std::make_shared<WebView2BrowserState>())
{
    state_->callbacks = std::move(callbacks);
    registerContainerClass();
    state_->window = CreateWindowExW(0, kWindowClass, L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (state_->window != nullptr)
        SetWindowLongPtrW(state_->window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state_.get()));

    const std::weak_ptr<WebView2BrowserState> weak = state_;
    const auto fail = [weak] {
        if (auto alive = weak.lock(); alive != nullptr && ! alive->closed && alive->callbacks.ready)
            alive->callbacks.ready(false);
    };
    std::error_code ignored;
    std::filesystem::create_directories(profile, ignored);
    const auto started = state_->window != nullptr
        && SUCCEEDED(CreateCoreWebView2EnvironmentWithOptions(
            nullptr, profile.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [weak, fail](HRESULT error, ICoreWebView2Environment* environment) -> HRESULT {
                    const auto alive = weak.lock();
                    if (alive == nullptr || alive->closed)
                        return S_OK;
                    if (FAILED(error) || environment == nullptr || ! IsWindow(alive->window)) {
                        fail();
                        return S_OK;
                    }
                    const auto created = environment->CreateCoreWebView2Controller(
                        alive->window,
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [weak, fail](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                                const auto owner = weak.lock();
                                if (owner == nullptr || owner->closed) {
                                    if (controller != nullptr)
                                        controller->Close();
                                    return S_OK;
                                }
                                if (FAILED(result) || controller == nullptr
                                    || FAILED(controller->get_CoreWebView2(&owner->view))) {
                                    fail();
                                    return S_OK;
                                }
                                owner->controller = controller;
                                ComPtr<ICoreWebView2Settings> settings;
                                if (SUCCEEDED(owner->view->get_Settings(&settings)))
                                    settings->put_IsStatusBarEnabled(FALSE);
                                EventRegistrationToken token {};
                                owner->view->add_NewWindowRequested(
                                    Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                        [weak](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                            args->put_Handled(TRUE);
                                            LPWSTR uri = nullptr;
                                            const auto alive = weak.lock();
                                            if (alive != nullptr && ! alive->closed && SUCCEEDED(args->get_Uri(&uri))) {
                                                const std::wstring target(uri != nullptr ? uri : L"");
                                                if (webAddress(target))
                                                    alive->view->Navigate(target.c_str());
                                            }
                                            CoTaskMemFree(uri);
                                            return S_OK;
                                        }).Get(),
                                    &token);
                                owner->view->add_NavigationCompleted(
                                    Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                        [weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                            const auto alive = weak.lock();
                                            BOOL success = FALSE;
                                            args->get_IsSuccess(&success);
                                            if (alive != nullptr && ! alive->closed && alive->callbacks.navigationCompleted)
                                                alive->callbacks.navigationCompleted(success != FALSE);
                                            return S_OK;
                                        }).Get(),
                                    &token);
                                owner->controller->put_IsVisible(TRUE);
                                owner->fit();
                                if (owner->callbacks.ready)
                                    owner->callbacks.ready(true);
                                return S_OK;
                            }).Get());
                    if (FAILED(created))
                        fail();
                    return S_OK;
                }).Get()));
    // The constructor does not call back into an owner that is not complete yet.
    if (! started && state_->window != nullptr)
        PostMessageW(state_->window, kStartFailedMessage, 0, 0);
}

WebView2Browser::~WebView2Browser()
{
    state_->closed = true;
    if (state_->controller != nullptr)
        state_->controller->Close();
    state_->controller.Reset();
    state_->view.Reset();
    if (state_->window != nullptr && IsWindow(state_->window)) {
        SetWindowLongPtrW(state_->window, GWLP_USERDATA, 0);
        DestroyWindow(state_->window);
    }
}

void* WebView2Browser::window() const noexcept
{
    return state_->window;
}

void WebView2Browser::navigate(const std::wstring& url)
{
    if (! state_->closed && state_->view != nullptr && webAddress(url))
        state_->view->Navigate(url.c_str());
}

void WebView2Browser::cookies(const std::vector<std::wstring>& urls,
                              std::function<void(std::vector<BrowserCookie>)> done)
{
    readCookies(state_, std::make_shared<std::vector<std::wstring>>(urls), 0,
                std::make_shared<std::map<std::tuple<std::string, std::string, std::string>, BrowserCookie>>(),
                std::move(done));
}

void WebView2Browser::deleteAllCookies()
{
    if (const auto manager = state_->closed ? nullptr : state_->cookieManager())
        manager->DeleteAllCookies();
}

} // namespace solstice::win

#else // !_WIN32

namespace solstice::win {

struct WebView2BrowserState {};

WebView2Browser::WebView2Browser(std::filesystem::path, Callbacks)
    : state_(std::make_shared<WebView2BrowserState>())
{
}

WebView2Browser::~WebView2Browser() = default;

void* WebView2Browser::window() const noexcept
{
    return nullptr;
}

void WebView2Browser::navigate(const std::wstring&) {}

void WebView2Browser::cookies(const std::vector<std::wstring>&,
                              std::function<void(std::vector<BrowserCookie>)> done)
{
    if (done)
        done({});
}

void WebView2Browser::deleteAllCookies() {}

} // namespace solstice::win

#endif // _WIN32
