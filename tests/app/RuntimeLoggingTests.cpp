#include "HostService.h"
#include "HostTestState.h"
#include "PresetLibrary.h"
#include "PresetSession.h"
#include "RuntimeLog.h"

#include <doctest/doctest.h>
#include <Windows.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

namespace
{
namespace app = solstice::app;

std::filesystem::path testDirectory(const char* name)
{
    const auto path = std::filesystem::current_path()
        / ("app-runtime-log-" + std::string(name) + "-"
           + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    return path;
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

class TestSettings
{
public:
    TestSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolsticeRuntimeLogTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

void dispatchPendingMessages()
{
    MSG message {};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

template <typename Predicate>
void waitFor(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!predicate())
    {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        dispatchPendingMessages();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

} // namespace

TEST_CASE("preset file operations record private basename and access values")
{
    const auto directory = testDirectory("preset");
    const auto source = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset";
    const auto saved = directory / "Saved Copy.equatorpreset";
    {
        solstice::win::RuntimeLog log(directory);
        app::PresetSession session(std::filesystem::path {}, &log);
        REQUIRE(session.open(source).ok);
        REQUIRE(session.saveAs(saved, false).ok);
    }
    const auto logs = std::filesystem::directory_iterator(directory);
    const auto file = *std::find_if(
        logs, std::filesystem::directory_iterator(),
        [](const auto& entry) { return entry.path().extension() == ".log"; });
    const auto text = readFile(file.path());
    CHECK(text.find("\"event\":\"preset_open\"") != std::string::npos);
    CHECK(text.find("\"event\":\"preset_save_as\"") != std::string::npos);
    CHECK(text.find("init-mpe.equatorpreset") != std::string::npos);
    CHECK(text.find("Saved Copy.equatorpreset") != std::string::npos);
    CHECK(text.find("\"version\":\"2.0.11\"") != std::string::npos);
    CHECK(text.find(source.parent_path().u8string()) == std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("host reload logs ordered state calls without plugin errors")
{
    const auto directory = testDirectory("host");
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings settings;
    std::atomic<int> loadCount {0};
    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = [&loadCount](std::uint64_t, const std::filesystem::path&, bool) {
        ++loadCount;
    };
    hooks.parameterList = [] { return app::test::performanceParameterList(); };
    hooks.state = [] { return app::test::playerState(); };
    hooks.setState = [](const solstice::host::PluginStateBlob&) {
        return solstice::host::HostResult {
            "C:\\private\\plugin state leaked this error"
        };
    };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    {
        solstice::win::RuntimeLog log(directory);
        app::HostService service(settings.get(), std::move(hooks));
        service.setRuntimeLog(&log);
        service.setPresetContext({
            "Chosen Preset.equatorpreset", "2.0.11", "editable"
        });
        service.loadBundle("C:\\Secret\\ROLI Studio Player.vst3", false);
        waitFor([&loadCount] { return loadCount.load() == 1; });
    }
    const auto file = *std::find_if(
        std::filesystem::directory_iterator(directory),
        std::filesystem::directory_iterator(),
        [](const auto& entry) { return entry.path().extension() == ".log"; });
    const auto text = readFile(file.path());
    const auto before = text.find("\"step\":\"state_write\"");
    REQUIRE(before != std::string::npos);
    CHECK(text.find("\"outcome\":\"before\"", before) != std::string::npos);
    CHECK(text.find("\"outcome\":\"after-error\"", before) != std::string::npos);
    CHECK(text.find("Chosen Preset.equatorpreset") != std::string::npos);
    CHECK(text.find("C:\\private") == std::string::npos);
    CHECK(text.find("C:\\Secret") == std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("preset library logs scan generation and safe counts")
{
    const auto directory = testDirectory("library");
    std::mutex callbackMutex;
    std::optional<std::function<void()>> callback;
    std::atomic<bool> completed {false};
    {
        solstice::win::RuntimeLog log(directory);
        app::PresetLibrary library({
            [&callback, &callbackMutex](std::function<void()> work) {
                std::scoped_lock lock(callbackMutex);
                callback = std::move(work);
            },
            [](const std::filesystem::path&,
               const std::filesystem::path&,
               const std::atomic<bool>&) {
                app::LibraryScan scan;
                scan.status.fileCount = 3;
                scan.status.readableCount = 2;
                scan.status.unreadableCount = 1;
                scan.rows.resize(3);
                scan.rows[0].location = solstice::ui::PresetLocation::Factory;
                scan.rows[1].location = solstice::ui::PresetLocation::User;
                scan.rows[2].location = solstice::ui::PresetLocation::User;
                return scan;
            },
            [&completed] { completed = true; },
            &log
        });
        library.scan("C:\\secret-factory", "C:\\secret-user");
        waitFor([&callback, &callbackMutex] {
            std::scoped_lock lock(callbackMutex);
            return callback.has_value();
        });
        std::function<void()> apply;
        {
            std::scoped_lock lock(callbackMutex);
            apply = std::move(*callback);
            callback.reset();
        }
        apply();
        CHECK(completed.load());
    }
    const auto file = *std::find_if(
        std::filesystem::directory_iterator(directory),
        std::filesystem::directory_iterator(),
        [](const auto& entry) { return entry.path().extension() == ".log"; });
    const auto text = readFile(file.path());
    CHECK(text.find("\"event\":\"library_scan\"") != std::string::npos);
    CHECK(text.find("\"factory_count\":\"1\"") != std::string::npos);
    CHECK(text.find("\"user_count\":\"2\"") != std::string::npos);
    CHECK(text.find("\"unreadable_count\":\"1\"") != std::string::npos);
    CHECK(text.find("secret") == std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("JUCE message dispatch records an unhandled exception")
{
    const auto directory = testDirectory("juce-exception");
    std::wstring command = L"\"";
    command += SOLSTICE_JUCE_EXCEPTION_PROBE;
    command += L"\" \"";
    command += directory.wstring();
    command += L"\"";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup {};
    PROCESS_INFORMATION process {};
    startup.cb = sizeof(startup);
    REQUIRE(CreateProcessW(
        SOLSTICE_JUCE_EXCEPTION_PROBE, mutableCommand.data(),
        nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, nullptr, &startup, &process));
    CloseHandle(process.hThread);
    REQUIRE(WaitForSingleObject(process.hProcess, 15000) == WAIT_OBJECT_0);
    CloseHandle(process.hProcess);

    const auto file = *std::find_if(
        std::filesystem::directory_iterator(directory),
        std::filesystem::directory_iterator(),
        [](const auto& entry) { return entry.path().extension() == ".log"; });
    const auto text = readFile(file.path());
    CHECK(text.find("\"event\":\"juce_exception\"") != std::string::npos);
    CHECK(text.find("\"source\":\"") != std::string::npos);
    CHECK(text.find("private preset data") == std::string::npos);
    std::filesystem::remove_all(directory);
}
