#include "HostService.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace
{
namespace app = solstice::app;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "host-service-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

class TestSettings final
{
public:
    TestSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolsticeHostServiceTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

void waitUntil(const std::atomic<bool>& condition)
{
    for (int wait = 0; wait < 200 && ! condition.load(); ++wait)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    REQUIRE(condition.load());
}

void pumpMessages(const int milliseconds = 100)
{
    const auto end = std::chrono::steady_clock::now()
                     + std::chrono::milliseconds(milliseconds);
    while (std::chrono::steady_clock::now() < end)
    {
        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
} // namespace

TEST_CASE("plugin path prefers the setting before the setup target")
{
    const std::filesystem::path target =
        "C:\\Program Files\\Common Files\\VST3\\"
        "ROLI Studio Player.vst3\\Contents\\x86_64-win\\"
        "ROLI Studio Player.vst3";

    CHECK(app::resolvePluginPath(
              std::filesystem::path("D:\\Custom.vst3"), target)
          == std::filesystem::path("D:\\Custom.vst3"));
    CHECK(app::resolvePluginPath({}, target)
          == std::filesystem::path(
              "C:\\Program Files\\Common Files\\VST3\\"
              "ROLI Studio Player.vst3"));
}

TEST_CASE("plugin selection maps the inner binary to its bundle")
{
    const std::filesystem::path bundle =
        "C:\\Program Files\\Common Files\\VST3\\ROLI Studio Player.vst3";
    const auto binary =
        bundle / "Contents" / "x86_64-win" / "ROLI Studio Player.vst3";

    CHECK(app::pluginBundleFromSelection(bundle) == bundle);
    CHECK(app::pluginBundleFromSelection(binary) == bundle);
}

TEST_CASE("wrong bundle hash reports an error")
{
    TestDirectory directory;
    const auto bundle = directory.path() / L"音源" / "Test Plugin.vst3";
    std::filesystem::create_directories(
        bundle / "Contents" / "x86_64-win");
    std::ofstream(app::bundleBinary(bundle),
                  std::ios::binary).write("not patched", 11);

    std::string error;
    CHECK_NOTHROW(error = app::checkPatchedBundle(bundle));
    CHECK(error == "This VST3 is not the patched ROLI Studio Player.");
}

TEST_CASE("unpatched selection reports an error and keeps the setting")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto* properties = testSettings.get().getUserSettings();
    properties->setValue("host.pluginPath",
                         juce::String(L"C:\\Old Plugin.vst3"));
    std::vector<solstice::ui::HostStatusModel> statuses;
    int loadCount = 0;

    app::HostService service(
        testSettings.get(),
        [](const std::filesystem::path&)
        { return "This VST3 is not the patched ROLI Studio Player."; },
        [&loadCount](std::uint64_t,
                     const std::filesystem::path&, bool)
        { ++loadCount; });
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });

    service.loadBundle(std::filesystem::path(L"C:\\New Plugin.vst3"), true);
    pumpMessages();

    REQUIRE(statuses.size() == 2);
    CHECK(statuses[0].state == solstice::ui::HostState::Loading);
    CHECK(statuses[1].state == solstice::ui::HostState::Error);
    CHECK(loadCount == 0);
    CHECK(properties->getValue("host.pluginPath")
          == juce::String(L"C:\\Old Plugin.vst3"));
}

TEST_CASE("a stale hash result changes no service state")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::atomic<bool> firstStarted { false };
    std::atomic<bool> releaseFirst { false };
    std::atomic<bool> secondStarted { false };
    std::atomic<bool> releaseSecond { false };
    std::atomic<int> hashCount { 0 };
    int loadCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;

    app::HostService service(
        testSettings.get(),
        [&](const std::filesystem::path&)
        {
            if (++hashCount == 1)
            {
                firstStarted = true;
                while (! releaseFirst.load())
                    std::this_thread::yield();
                return std::string("first hash failed");
            }

            secondStarted = true;
            while (! releaseSecond.load())
                std::this_thread::yield();
            return std::string("second hash failed");
        },
        [&loadCount](std::uint64_t,
                     const std::filesystem::path&, bool)
        { ++loadCount; });
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });

    service.loadBundle("C:\\First.vst3", true);
    waitUntil(firstStarted);
    service.loadBundle("C:\\Second.vst3", true);
    REQUIRE(statuses.size() == 2);

    releaseFirst = true;
    waitUntil(secondStarted);
    pumpMessages();

    CHECK(statuses.size() == 2);
    CHECK(loadCount == 0);
    CHECK(statuses[1].state == solstice::ui::HostState::Loading);

    releaseSecond = true;
    pumpMessages();
    REQUIRE(statuses.size() == 3);
    CHECK(statuses[2].state == solstice::ui::HostState::Error);
}
