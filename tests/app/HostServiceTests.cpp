#include "HostService.h"
#include "HostTestState.h"
#include "PresetSession.h"
#include "RuntimeLog.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>

namespace
{
namespace app = solstice::app;
namespace preset = solstice::preset;
using solstice::app::test::performanceParameterList;
using solstice::app::test::playerState;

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

// A busy machine can delay the hash worker and the message thread for
// seconds. Tests wait for the event, and this deadline only stops a hang.
constexpr auto eventDeadline = std::chrono::seconds(30);

void dispatchPendingMessages()
{
    MSG message {};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

template <typename Condition>
void pumpUntil(Condition condition, const char* event)
{
    const auto deadline = std::chrono::steady_clock::now() + eventDeadline;
    while (! condition())
    {
        if (std::chrono::steady_clock::now() >= deadline)
            FAIL("No " << event << " after 30 seconds.");
        dispatchPendingMessages();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void waitUntil(const std::atomic<bool>& condition, const char* event)
{
    pumpUntil([&condition] { return condition.load(); }, event);
}

// Runs all messages that are queued now. The JUCE queue is first in, first
// out, so the marker runs after them.
void drainMessages()
{
    const auto drained = std::make_shared<bool>(false);
    juce::MessageManager::callAsync([drained] { *drained = true; });
    pumpUntil([&drained] { return *drained; }, "drained message queue");
}

app::HostService::LoadStep countLoads(int& count)
{
    return [&count](std::uint64_t, const std::filesystem::path&, bool)
    { ++count; };
}

class TestAudioEngine final : public solstice::host::LiveAudioEngine
{
public:
    void prepare(double, int) override {}
    void processBlock(juce::AudioBuffer<float>& buffer,
                      juce::MidiBuffer& midi) noexcept override
    {
        buffer.clear();
        midi.clear();
    }
    void reset() noexcept override {}
    void release() override {}
};

// The load hook runs on the message thread in the same message as the hash
// result. When the count changes, the service has handled all of that result.
void pumpUntilLoaded(const int& loadCount, const int expected)
{
    pumpUntil([&loadCount, expected] { return loadCount == expected; },
              "hash result on the message thread");
}

std::shared_ptr<const solstice::preset::PresetDocument> playOnlyDocument()
{
    std::ifstream stream(
        std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset",
        std::ios::binary);
    std::string bytes {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
    const auto version = bytes.find("2.0.11");
    REQUIRE(version != std::string::npos);
    bytes.replace(version, 6, "2.0.9");
    const auto description = bytes.find(" description=\"\"");
    REQUIRE(description != std::string::npos);
    bytes.erase(description, std::string(" description=\"\"").size());
    const auto block = bytes.find("  <MacroValues/>\r\n");
    REQUIRE(block != std::string::npos);
    bytes.erase(block, std::string("  <MacroValues/>\r\n").size());
    const auto parsed = solstice::preset::parse(std::move(bytes));
    REQUIRE(solstice::preset::playable(*parsed.document));
    return parsed.document;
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
    pumpUntil([&statuses] { return statuses.size() >= 2; },
              "hash error status");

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
    waitUntil(firstStarted, "start of the first hash");
    service.loadBundle("C:\\Second.vst3", true);
    REQUIRE(statuses.size() == 2);

    releaseFirst = true;
    // The one worker posts the first result before it starts the second hash.
    waitUntil(secondStarted, "start of the second hash");
    drainMessages();

    CHECK(statuses.size() == 2);
    CHECK(loadCount == 0);
    CHECK(statuses[1].state == solstice::ui::HostState::Loading);

    releaseSecond = true;
    pumpUntil([&statuses] { return statuses.size() >= 3; },
              "second hash error status");
    REQUIRE(statuses.size() == 3);
    CHECK(statuses[2].state == solstice::ui::HostState::Error);
}

TEST_CASE("host service keeps discovered performance parameters")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::vector<solstice::ui::HostStatusModel> statuses;
    int loadCount = 0;
    int listCount = 0;
    int setStateCount = 0;
    int openAudioCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [&listCount]
    {
        ++listCount;
        return performanceParameterList();
    };
    hooks.state = [] { return playerState(); };
    hooks.setState = [&setStateCount](const solstice::host::PluginStateBlob&)
    {
        ++setStateCount;
        return solstice::host::HostResult {};
    };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });

    service.loadBundle("C:\\Current.vst3", true);
    pumpUntilLoaded(loadCount, 1);

    REQUIRE(statuses.size() == 1);
    CHECK(statuses[0].state == solstice::ui::HostState::Loading);
    CHECK(listCount == 1);
    CHECK(setStateCount == 1);
    CHECK(openAudioCount == 0);
    REQUIRE(service.performanceParameters().has_value());
    CHECK(service.performanceParameters()->macro1.id == 659925057);
    CHECK(service.performanceParameters()->level.id == 1335647034);
}

TEST_CASE("host service reloads original play-only preset bytes")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    const auto document = playOnlyDocument();
    int setStateCount = 0;
    std::vector<solstice::host::PluginStateBlob> writes;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&](const solstice::host::PluginStateBlob& state)
        {
            ++setStateCount;
            writes.push_back(state);
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.readParameter =
        [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(setStateCount == 1);

    const auto expected = solstice::host::PresetStateAdapter::build(
        *document, currentState);
    REQUIRE(expected.ok());
    REQUIRE(service.reloadDocument(document).ok());
    REQUIRE(setStateCount == 2);
    CHECK(writes.back().bytes == expected.bytes);
}

TEST_CASE("plugin load uses a play-only document selected while loading")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    const auto document = playOnlyDocument();
    std::atomic<bool> hashStarted = false;
    std::atomic<bool> releaseHash = false;
    int setStateCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [&](const std::filesystem::path&)
    {
        hashStarted = true;
        while (! releaseHash.load())
            std::this_thread::yield();
        return std::string();
    };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&](const solstice::host::PluginStateBlob& state)
        {
            ++setStateCount;
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.loadBundle("C:\\Current.vst3", false);
    waitUntil(hashStarted, "start of the hash");
    REQUIRE(service.setDocument(document).ok());
    releaseHash = true;
    pumpUntilLoaded(loadCount, 1);

    REQUIRE(setStateCount == 1);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid(currentState)
          == document->uuid().value);
}

TEST_CASE("host service stops when parameter discovery fails")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto* properties = testSettings.get().getUserSettings();
    properties->setValue("host.pluginPath",
                         juce::String(L"C:\\Old Plugin.vst3"));
    std::vector<solstice::ui::HostStatusModel> statuses;
    int loadCount = 0;
    int stateCount = 0;
    int setStateCount = 0;
    int openAudioCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = []
    {
        auto result = performanceParameterList();
        result.parameters.pop_back();
        return result;
    };
    hooks.state = [&stateCount]
    {
        ++stateCount;
        return playerState();
    };
    hooks.setState = [&setStateCount](const solstice::host::PluginStateBlob&)
    {
        ++setStateCount;
        return solstice::host::HostResult {};
    };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });

    service.loadBundle("C:\\New Plugin.vst3", true);
    pumpUntilLoaded(loadCount, 1);

    REQUIRE(statuses.size() == 2);
    CHECK(statuses[1].state == solstice::ui::HostState::Error);
    CHECK(statuses[1].detail
          == juce::String("VST3 parameter is missing: Volume."));
    CHECK_FALSE(service.performanceParameters().has_value());
    CHECK(stateCount == 0);
    CHECK(setStateCount == 0);
    CHECK(openAudioCount == 0);
    CHECK(properties->getValue("host.pluginPath")
          == juce::String(L"C:\\Old Plugin.vst3"));
}

TEST_CASE("revision one timer and reload actions have no effect")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto* properties = testSettings.get().getUserSettings();
    properties->setValue("host.pluginPath",
                         juce::String(L"C:\\Old Plugin.vst3"));
    std::vector<solstice::ui::HostStatusModel> statuses;
    int loadCount = 0;
    int stateCount = 0;
    int setStateCount = 0;
    int openAudioCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = [&loadCount](
                     std::uint64_t,
                     const std::filesystem::path&,
                     bool)
    { ++loadCount; };
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&stateCount]
    {
        ++stateCount;
        return playerState();
    };
    hooks.setState = [&setStateCount](const solstice::host::PluginStateBlob&)
    {
        ++setStateCount;
        return solstice::host::HostResult {};
    };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });

    service.loadBundle("C:\\First.vst3", true);
    pumpUntilLoaded(loadCount, 1);
    REQUIRE(loadCount == 1);
    REQUIRE(setStateCount == 1);

    service.loadBundle("C:\\Second.vst3", true);
    pumpUntilLoaded(loadCount, 2);
    REQUIRE(loadCount == 2);
    REQUIRE(setStateCount == 2);
    REQUIRE(stateCount == 2);
    REQUIRE(statuses.size() == 2);

    service.timerStepForTesting(1);
    solstice::host::PresetReloadAction staleDone;
    staleDone.kind = solstice::host::PresetReloadAction::Kind::Done;
    staleDone.revision = 1;
    service.reloadActionForTesting(1, staleDone);

    CHECK(statuses.size() == 2);
    CHECK(loadCount == 2);
    CHECK(stateCount == 2);
    CHECK(setStateCount == 2);
    CHECK(openAudioCount == 0);
    CHECK(properties->getValue("host.pluginPath")
          == juce::String(L"C:\\Old Plugin.vst3"));
}

TEST_CASE("active reload keeps one pending snapshot with all later edits")
{
    TestDirectory directory;
    const auto logDirectory = directory.path() / "logs";
    solstice::win::RuntimeLog log(logDirectory);
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int setStateCount = 0;
    int openAudioCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;

    app::PresetSession session;
    const auto firstValue = preset::planParamValue(
        *session.document(), "Source 1 Level", "0.5000000000000000");
    REQUIRE(session.applyEdit(session.revision(), firstValue).ok);
    const auto first = session.document();
    const auto secondValue = preset::planParamValue(
        *session.document(), "Amp Envelope Attack", "0.5");
    REQUIRE(session.applyEdit(session.revision(), secondValue).ok);
    const auto second = session.document();
    const auto thirdValue = preset::planParamValue(
        *session.document(), "Amp Envelope Decay", "0.4");
    REQUIRE(session.applyEdit(session.revision(), thirdValue).ok);
    const auto third = session.document();

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&](const solstice::host::PluginStateBlob& state)
        {
            ++setStateCount;
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.readParameter =
        [](const solstice::host::PerformanceParameter&)
        {
            return solstice::host::ParameterValueResult {
                {}, 0.25F
            };
        };
    hooks.setParameter =
        [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setRuntimeLog(&log);
    service.setPresetContext({ "First.equatorpreset", "2.0.11", "editable" });
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });
    REQUIRE(service.setDocument(first).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    REQUIRE(setStateCount == 1);

    const auto generation = service.generation();
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(openAudioCount == 1);
    REQUIRE(statuses.back().state
            == solstice::ui::HostState::Ready);

    REQUIRE(service.reloadDocument(
        first,
        {{ "PARAM.Source 1 Level.value",
           "0.5000000000000000" }},
        true).ok());
    pumpUntil([&setStateCount] { return setStateCount == 2; },
              "debounced first reload");
    service.setPresetContext({ "Second.equatorpreset", "2.0.11", "editable" });
    REQUIRE(service.reloadDocument(
        second,
        {{ "PARAM.Amp Envelope Attack.value", "0.5" }},
        true).ok());
    service.setPresetContext({ "Third.equatorpreset", "2.0.11", "editable" });
    REQUIRE(service.reloadDocument(
        third,
        {{ "PARAM.Amp Envelope Decay.value", "0.4" }},
        true).ok());
    CHECK(setStateCount == 2);

    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    pumpUntil([&setStateCount] { return setStateCount == 3; },
              "debounced pending reload");
    CHECK(setStateCount == 3);
    const auto loaded =
        solstice::host::PresetStateAdapter::readLoadedPreset(
            currentState);
    REQUIRE(loaded.error.empty());
    CHECK(loaded.values.at("PARAM.Source 1 Level.value")
          == "0.5000000000000000");
    CHECK(loaded.values.at("PARAM.Amp Envelope Attack.value")
          == "0.5");
    CHECK(loaded.values.at("PARAM.Amp Envelope Decay.value")
          == "0.4");

    std::ifstream input(log.path(), std::ios::binary);
    const std::string text {
        std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()
    };
    const auto firstLog = text.find("First.equatorpreset");
    const auto thirdLog = text.find("Third.equatorpreset");
    REQUIRE(firstLog != std::string::npos);
    REQUIRE(thirdLog != std::string::npos);
    CHECK(firstLog < thirdLog);
}

TEST_CASE("failed reload leaves the edited document available to save")
{
    TestDirectory directory;
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    bool failReload = false;
    int openAudioCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&](const solstice::host::PluginStateBlob& state)
        {
            if (failReload)
                return solstice::host::HostResult {
                    "Synthetic reload failure."
                };
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.readParameter =
        [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });
    app::PresetSession session;
    REQUIRE(service.setDocument(session.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    const auto generation = service.generation();
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(statuses.back().state
            == solstice::ui::HostState::Ready);

    const auto edited = preset::planParamValue(
        *session.document(),
        "Source 1 Level",
        "0.5000000000000000");
    REQUIRE(session.applyEdit(
        session.revision(), edited).ok);
    failReload = true;
    REQUIRE(service.reloadDocument(
        session.document(),
        {{ "PARAM.Source 1 Level.value",
           "0.5000000000000000" }},
        true).ok());
    pumpUntil([&statuses]
              {
                  return ! statuses.empty()
                         && statuses.back().state
                                == solstice::ui::HostState::Error;
              },
              "debounced reload error");
    REQUIRE(statuses.back().state
            == solstice::ui::HostState::Error);

    const auto saved = directory.path() / "failed-reload.equatorpreset";
    CHECK(session.save(saved, false).ok);
    CHECK_FALSE(std::filesystem::file_size(saved) == 0);
    CHECK(openAudioCount == 1);
    CHECK(service.pianoReady());
}

TEST_CASE("a pending reload failure keeps its error")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;
    int setStateCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&](const solstice::host::PluginStateBlob& state)
        {
            if (++setStateCount == 3)
                return solstice::host::HostResult {
                    "Pending reload failed."
                };
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.readParameter =
        [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::PresetSession session;
    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });
    REQUIRE(service.setDocument(session.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    const auto revision = service.generation();
    service.reloadActionForTesting(
        revision,
        { solstice::host::PresetReloadAction::Kind::Done,
          revision, currentState, {} });
    REQUIRE(service.pianoReady());

    REQUIRE(service.reloadDocument(
        session.document(), {}, true).ok());
    REQUIRE(service.reloadDocument(
        session.document(), {}, true).ok());
    CHECK(setStateCount == 2);
    service.reloadActionForTesting(
        revision,
        { solstice::host::PresetReloadAction::Kind::Done,
          revision, currentState, {} });

    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().state
          == solstice::ui::HostState::Error);
    CHECK(statuses.back().detail
          == juce::String("Pending reload failed."));
    CHECK(statuses.back().presetBlocked);
    CHECK_FALSE(service.pianoReady());
}

TEST_CASE("UI piano gestures map to one local MPE voice")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    std::vector<solstice::host::HostMidiCommand> commands;
    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState =
        [&currentState](
            const solstice::host::PluginStateBlob& state)
        {
            currentState = state;
            return solstice::host::HostResult {};
        };
    hooks.readParameter =
        [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    hooks.midi =
        [&commands](const solstice::host::HostMidiCommand& command)
        {
            if (command.kind
                    == solstice::host::HostMidiCommand::Kind::NoteStart
                && command.note == 61)
                return solstice::host::HostMidiCommandResult {
                    {}, false, "All member channels are busy."
                };
            commands.push_back(command);
            return solstice::host::HostMidiCommandResult {
                {}, true, {}
            };
        };
    app::HostService service(testSettings.get(), std::move(hooks));

    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        0, 60, 100, 0, 0.0, 64, 64
    }).accepted);
    CHECK(commands.empty());

    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.pianoReady());
    REQUIRE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        0, 60, 100, 20, 12.0, 100, 64
    }).accepted);
    REQUIRE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::End,
        0, 60, 100, 20, 12.0, 100, 55
    }).accepted);
    // The start group carries Press, Glide, and Slide, so the synth reads the first Slide as the origin.
    REQUIRE(commands.size() == 2);
    CHECK(commands[0].kind
          == solstice::host::HostMidiCommand::Kind::NoteStart);
    CHECK(commands[0].startPressure == 20);
    CHECK(commands[0].startPitchBend == 10240);
    CHECK(commands[0].startSlide == 100);
    CHECK(commands[1].kind
          == solstice::host::HostMidiCommand::Kind::NoteEnd);
    for (const auto& command : commands)
        CHECK(command.voiceId == commands.front().voiceId);

    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Update,
        0, 60, 100, 127, 24.0, 127, 64
    }).accepted);
    CHECK(commands.size() == 2);

    REQUIRE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        2, 62, 100, 0, 0.0, 64, 64
    }).accepted);
    const auto afterReloadStart = service.pianoReady();
    CHECK(afterReloadStart);
    app::PresetSession session;
    REQUIRE(service.reloadDocument(
        session.document(), {}, true).ok());
    CHECK_FALSE(service.pianoReady());
    CHECK(commands.size() == 3);
    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Update,
        2, 62, 100, 127, 24.0, 127, 64
    }).accepted);
    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::End,
        2, 62, 100, 127, 24.0, 127, 64
    }).accepted);
    CHECK(commands.size() == 3);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.pianoReady());
    CHECK(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        3, 64, 100, 0, 0.0, 64, 64
    }).accepted);
    CHECK(commands.size() == 4);

    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        1, 61, 100, 0, 0.0, 64, 64
    }).accepted);
    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Update,
        1, 61, 100, 127, 24.0, 127, 64
    }).accepted);
    CHECK_FALSE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::End,
        1, 61, 100, 127, 24.0, 127, 64
    }).accepted);
    CHECK(commands.size() == 4);

    REQUIRE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Start,
        3, 67, 100, 0, 0.0, 64, 64
    }).accepted);
    REQUIRE(service.pianoGesture({
        "Keytracking Piano",
        solstice::ui::PianoGesturePhase::Update,
        3, 67, 100, 0, 0.0, 64, 64
    }).accepted);
    REQUIRE(commands.size() == 8);
    CHECK(commands[5].kind
          == solstice::host::HostMidiCommand::Kind::Pressure);
    CHECK(commands[6].kind
          == solstice::host::HostMidiCommand::Kind::PitchBend);
    CHECK(commands[6].value == 8192);
    CHECK(commands[7].kind
          == solstice::host::HostMidiCommand::Kind::Slide);
    CHECK(commands[7].value == 64);
}

TEST_CASE("the output level text comes from the plugin Volume parameter")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::vector<float> asked;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = [](std::uint64_t, const std::filesystem::path&, bool) {};
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [] { return playerState(); };
    hooks.setState = [](const solstice::host::PluginStateBlob&) { return solstice::host::HostResult {}; };
    hooks.parameterText = [&asked](const solstice::host::PerformanceParameter& parameter, float value)
    {
        asked.push_back(value);
        // The fake plugin knows the text of the Volume parameter only.
        return parameter.id == 1335647034 ? solstice::host::ParameterTextResult { {}, "-6.0 dB" }
                                          : solstice::host::ParameterTextResult { { "No text." }, {} };
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    const auto format = service.outputLevelFormat();
    // Before a load, the text is empty, so the top bar shows a percent.
    CHECK(format(0.5).isEmpty());

    service.loadBundle("C:\\Current.vst3", true);
    pumpUntil([&service] { return service.performanceParameters().has_value(); },
              "performance parameter discovery");
    REQUIRE(service.performanceParameters().has_value());

    CHECK(format(0.5) == "-6.0 dB");
    REQUIRE_FALSE(asked.empty());
    CHECK(asked.back() == doctest::Approx(0.5f));
    CHECK(format(1.5).isEmpty());
}

TEST_CASE("the MPE layout is stored and written to the plugin MPE parameters")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::vector<std::pair<std::int64_t, float>> writes;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = [](std::uint64_t, const std::filesystem::path&, bool) {};
    hooks.parameterList = []
    {
        auto list = performanceParameterList();
        list.parameters.push_back({ 66, 2062236232, "MPE Zone Type", 0.0F });
        list.parameters.push_back({ 67, 1338910258, "MPE Number of Channels", 1.0F });
        list.parameters.push_back({ 68, 630827508, "MIDI First Channel", 0.0F });
        list.parameters.push_back({ 69, 959611820, "MIDI Last Channel", 0.0F });
        list.parameters.push_back({ 70, 1616155071, "MPE Enabled", 1.0F });
        return list;
    };
    hooks.state = [] { return playerState(); };
    hooks.setState = [](const solstice::host::PluginStateBlob&) { return solstice::host::HostResult {}; };
    hooks.setParameter = [&writes](const solstice::host::PerformanceParameter& parameter, float value)
    {
        writes.emplace_back(parameter.id, value);
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    // The default is the Studio Player default.
    const auto initial = service.mpeLayout();
    CHECK(initial.enabled);
    CHECK_FALSE(initial.upperZone);
    CHECK(initial.memberChannels == 15);

    service.loadBundle("C:\\Current.vst3", true);
    pumpUntil([&service] { return service.performanceParameters().has_value(); },
              "performance parameter discovery");
    REQUIRE(service.performanceParameters().has_value());

    writes.clear();
    REQUIRE(service.setMpeLayout({ true, true, 8, {16, 3, 36, 24} }).ok());
    const auto stored = service.mpeLayout();
    CHECK(stored.upperZone);
    CHECK(stored.memberChannels == 8);
    CHECK(stored.notes.standardChannel == 16);
    CHECK(stored.notes.standardBend == 3);
    CHECK(stored.notes.memberBend == 36);
    CHECK(stored.notes.globalBend == 24);

    const auto value = [&writes](std::int64_t id)
    {
        const auto found = std::find_if(writes.begin(), writes.end(), [id](const auto& write) { return write.first == id; });
        REQUIRE(found != writes.end());
        return found->second;
    };
    CHECK(value(1616155071) == doctest::Approx(1.0f));
    CHECK(value(2062236232) == doctest::Approx(1.0f));
    CHECK(value(1338910258) == doctest::Approx(7.0f / 14.0f));
    CHECK(value(630827508) == doctest::Approx(0.0f));
    CHECK(value(959611820) == doctest::Approx(0.0f));

    // With MPE off, the plugin takes every channel from 1 to 16.
    writes.clear();
    REQUIRE(service.setMpeLayout({ false, false, 15 }).ok());
    CHECK(value(1616155071) == doctest::Approx(0.0f));
    CHECK(value(959611820) == doctest::Approx(1.0f));
}

TEST_CASE("single-field edit keeps piano ready and logs reload mismatches without closing")
{
    const auto directory = std::filesystem::current_path()
        / ("host-service-mismatch-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);

    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::atomic<int> loadCount { 0 };
    int setStateCount = 0;
    int refreshCount = 0;
    const auto currentState = playerState();
    std::vector<solstice::ui::HostStatusModel> statuses;

    {
        solstice::win::RuntimeLog log(directory);
        app::HostService::TestHooks hooks;
        hooks.hash = [](const std::filesystem::path&) { return std::string(); };
        hooks.load = [&loadCount](std::uint64_t, const std::filesystem::path&, bool) { ++loadCount; };
        hooks.parameterList = [] { return performanceParameterList(); };
        hooks.state = [currentState] { return currentState; };
        hooks.setState = [&setStateCount](const solstice::host::PluginStateBlob&) {
            ++setStateCount;
            return solstice::host::HostResult {};
        };
        hooks.readParameter = [](const solstice::host::PerformanceParameter&) {
            return solstice::host::ParameterValueResult { {}, 0.0F };
        };
        hooks.setParameter = [](const solstice::host::PerformanceParameter&, float) {
            return solstice::host::HostResult {};
        };
        hooks.openAudio = [] { return solstice::host::HostResult {}; };
        hooks.refreshAudio = [&refreshCount] {
            ++refreshCount;
            return solstice::host::HostResult {};
        };

        app::HostService service(testSettings.get(), std::move(hooks));
        service.setRuntimeLog(&log);
        service.setStatusCallback([&statuses](const solstice::ui::HostStatusModel& status) {
            statuses.push_back(status);
        });
        service.loadBundle("C:\\Current.vst3", false);
        pumpUntil([&loadCount] { return loadCount.load() == 1; }, "plugin load");
        service.reloadActionForTesting(
            service.generation(),
            { solstice::host::PresetReloadAction::Kind::Done,
              service.generation(), currentState, {} });
        REQUIRE(service.pianoReady());

        app::PresetSession session;
        REQUIRE(service.reloadDocument(
            session.document(),
            { { "PARAM.Preset Level.value", "0.2" } },
            true).ok());
        CHECK(service.pianoReady());
        CHECK(refreshCount == 0);
        pumpUntil([&setStateCount] { return setStateCount == 2; }, "debounced single-field reload");

        service.reloadActionForTesting(
            service.generation(),
            { solstice::host::PresetReloadAction::Kind::Done,
              service.generation(),
              currentState,
              {},
              { { "PARAM.Preset Level.value", "0.2", "0.8" } } });
        CHECK(service.pianoReady());
        CHECK(refreshCount == 1);
        REQUIRE_FALSE(statuses.empty());
        CHECK(statuses.back().state == solstice::ui::HostState::Ready);
        CHECK(statuses.back().detail.contains("PARAM.Preset Level.value"));

        REQUIRE(service.reloadDocument(
            session.document(),
            { { "PARAM.Preset Level.value", "0.3" } },
            true).ok());
        CHECK(service.pianoReady());
        CHECK(refreshCount == 1);
        REQUIRE(service.reloadDocument(
            session.document(), {}, false).ok());
        CHECK_FALSE(service.pianoReady());
        service.reloadActionForTesting(
            service.generation(),
            { solstice::host::PresetReloadAction::Kind::Done,
              service.generation(), currentState, {} });
        CHECK(service.pianoReady());
        CHECK(refreshCount == 2);
    }

    const auto file = *std::find_if(
        std::filesystem::directory_iterator(directory),
        std::filesystem::directory_iterator(),
        [](const auto& entry) { return entry.path().extension() == ".log"; });
    std::ifstream input(file.path(), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>()};
    input.close();
    CHECK(text.find("\"step\":\"reload_mismatch\"") != std::string::npos);
    CHECK(text.find("\"field\":\"PARAM.Preset Level.value\"") != std::string::npos);
    CHECK(text.find("\"expected\":\"0.2\"") != std::string::npos);
    CHECK(text.find("\"readback\":\"0.8\"") != std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("rapid single-field edits coalesce into one debounced reload")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int setStateCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;

    app::PresetSession session;
    const auto firstEdit = preset::planParamValue(
        *session.document(), "Source 1 Level", "0.2500000000000000");
    REQUIRE(session.applyEdit(session.revision(), firstEdit).ok);
    const auto first = session.document();
    const auto secondEdit = preset::planParamValue(
        *session.document(), "Source 1 Level", "0.5000000000000000");
    REQUIRE(session.applyEdit(session.revision(), secondEdit).ok);
    const auto second = session.document();
    const auto thirdEdit = preset::planParamValue(
        *session.document(), "Amp Envelope Attack", "0.6");
    REQUIRE(session.applyEdit(session.revision(), thirdEdit).ok);
    const auto third = session.document();

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&](const solstice::host::PluginStateBlob& state)
    {
        ++setStateCount;
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter = [](const solstice::host::PerformanceParameter&)
    { return solstice::host::ParameterValueResult { {}, 0.0F }; };
    hooks.setParameter = [](const solstice::host::PerformanceParameter&, float)
    { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback([&statuses](const solstice::ui::HostStatusModel& status)
    { statuses.push_back(status); });
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    const auto generation = service.generation();
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(setStateCount == 1);
    REQUIRE(service.pianoReady());

    REQUIRE(service.reloadDocument(
        first,
        { { "PARAM.Source 1 Level.value", "0.2500000000000000" } },
        true).ok());
    CHECK(setStateCount == 1);
    CHECK(service.pianoReady());
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().state == solstice::ui::HostState::Loading);
    CHECK(statuses.back().detail == juce::String("Updating sound..."));

    REQUIRE(service.reloadDocument(
        second,
        { { "PARAM.Source 1 Level.value", "0.5000000000000000" } },
        true).ok());
    REQUIRE(service.reloadDocument(
        third,
        { { "PARAM.Amp Envelope Attack.value", "0.6" } },
        true).ok());
    CHECK(setStateCount == 1);
    CHECK(service.pianoReady());

    pumpUntil([&setStateCount] { return setStateCount == 2; },
              "coalesced debounced reload");
    CHECK(setStateCount == 2);

    const auto loaded =
        solstice::host::PresetStateAdapter::readLoadedPreset(currentState);
    REQUIRE(loaded.error.empty());
    CHECK(loaded.values.at("PARAM.Source 1 Level.value")
          == "0.5000000000000000");
    CHECK(loaded.values.at("PARAM.Amp Envelope Attack.value") == "0.6");

    // Verify accumulated expectedFields are checked on readback mismatch.
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    CHECK(statuses.back().state == solstice::ui::HostState::Ready);
}

TEST_CASE("preset replacement bypasses debounce and clears pending debounced edits")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int setStateCount = 0;

    app::PresetSession editSession;
    const auto edit = preset::planParamValue(
        *editSession.document(), "Source 1 Level", "0.7500000000000000");
    REQUIRE(editSession.applyEdit(editSession.revision(), edit).ok);
    const auto editedDoc = editSession.document();
    const auto replacementDoc = playOnlyDocument();

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&](const solstice::host::PluginStateBlob& state)
    {
        ++setStateCount;
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter = [](const solstice::host::PerformanceParameter&)
    { return solstice::host::ParameterValueResult { {}, 0.0F }; };
    hooks.setParameter = [](const solstice::host::PerformanceParameter&, float)
    { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    const auto generation = service.generation();
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(setStateCount == 1);

    REQUIRE(service.reloadDocument(
        editedDoc,
        { { "PARAM.Source 1 Level.value", "0.7500000000000000" } },
        true).ok());
    CHECK(setStateCount == 1);

    // Replacement must run immediately and cancel the pending debounced edit.
    REQUIRE(service.reloadDocument(replacementDoc, {}, false).ok());
    CHECK(setStateCount == 2);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid(currentState)
          == replacementDoc->uuid().value);

    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });

    // Pump past the 350 ms window to verify the cancelled edit does not fire.
    const auto waitUntilTime =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(450);
    pumpUntil([waitUntilTime]
              { return std::chrono::steady_clock::now() >= waitUntilTime; },
              "debounce cancellation window");
    CHECK(setStateCount == 2);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid(currentState)
          == replacementDoc->uuid().value);
}

TEST_CASE("destroying HostService cancels a pending debounce timer cleanly")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int setStateCount = 0;

    app::PresetSession session;
    const auto edit = preset::planParamValue(
        *session.document(), "Source 1 Level", "0.2500000000000000");
    REQUIRE(session.applyEdit(session.revision(), edit).ok);

    {
        app::HostService::TestHooks hooks;
        hooks.hash = [](const std::filesystem::path&) { return std::string(); };
        hooks.load = countLoads(loadCount);
        hooks.parameterList = [] { return performanceParameterList(); };
        hooks.state = [&currentState] { return currentState; };
        hooks.setState = [&](const solstice::host::PluginStateBlob& state)
        {
            ++setStateCount;
            currentState = state;
            return solstice::host::HostResult {};
        };
        hooks.readParameter = [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult { {}, 0.0F }; };
        hooks.setParameter = [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
        hooks.openAudio = [] { return solstice::host::HostResult {}; };

        app::HostService service(testSettings.get(), std::move(hooks));
        service.loadBundle("C:\\Current.vst3", false);
        pumpUntilLoaded(loadCount, 1);
        service.reloadActionForTesting(
            service.generation(),
            { solstice::host::PresetReloadAction::Kind::Done,
              service.generation(), currentState, {} });
        REQUIRE(setStateCount == 1);

        REQUIRE(service.reloadDocument(
            session.document(),
            { { "PARAM.Source 1 Level.value", "0.2500000000000000" } },
            true).ok());
        CHECK(setStateCount == 1);
    }

    const auto waitUntilTime =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(450);
    pumpUntil([waitUntilTime]
              { return std::chrono::steady_clock::now() >= waitUntilTime; },
              "post-destruction debounce window");
    CHECK(setStateCount == 1);
}

TEST_CASE("debounced edit after queued replacement does not inherit prior active fields")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int setStateCount = 0;
    std::vector<solstice::ui::HostStatusModel> statuses;

    app::PresetSession firstSession;
    const auto firstEdit = preset::planParamValue(
        *firstSession.document(), "Source 1 Level", "0.2500000000000000");
    REQUIRE(firstSession.applyEdit(firstSession.revision(), firstEdit).ok);
    const auto firstDoc = firstSession.document();

    app::PresetSession replacementSession;
    const auto replacementDoc = replacementSession.document();
    const auto postReplacementEdit = preset::planParamValue(
        *replacementDoc, "Amp Envelope Attack", "0.6");
    REQUIRE(replacementSession.applyEdit(
        replacementSession.revision(), postReplacementEdit).ok);
    const auto editedReplacementDoc = replacementSession.document();

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&](const solstice::host::PluginStateBlob& state)
    {
        ++setStateCount;
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter = [](const solstice::host::PerformanceParameter&)
    { return solstice::host::ParameterValueResult { {}, 0.0F }; };
    hooks.setParameter = [](const solstice::host::PerformanceParameter&, float)
    { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.setStatusCallback([&statuses](const solstice::ui::HostStatusModel& status)
    { statuses.push_back(status); });
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    const auto generation = service.generation();
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(setStateCount == 1);

    // Start R1 with a field that differs from replacementSession.
    REQUIRE(service.reloadDocument(
        firstDoc,
        { { "PARAM.Source 1 Level.value", "0.2500000000000000" } },
        true).ok());
    pumpUntil([&setStateCount] { return setStateCount == 2; },
              "first active reload");

    // Queue replacement P1 while R1 is active, then stage debounced edit E2.
    REQUIRE(service.reloadDocument(replacementDoc, {}, false).ok());
    REQUIRE(service.reloadDocument(
        editedReplacementDoc,
        { { "PARAM.Amp Envelope Attack.value", "0.6" } },
        true).ok());

    // Finish R1 -> starts P1.
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE(setStateCount == 3);

    // Finish P1, then wait for E2's debounced reload to start.
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    pumpUntil([&setStateCount] { return setStateCount == 4; },
              "post-replacement debounced reload");

    // E2 completes without inheriting R1's stale Source 1 Level field.
    service.reloadActionForTesting(
        generation,
        { solstice::host::PresetReloadAction::Kind::Done,
          generation, currentState, {} });
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().state == solstice::ui::HostState::Ready);
    CHECK(statuses.back().detail == juce::String("C:\\Current.vst3"));
}

TEST_CASE("engine compile failure keeps the accepted audio engine")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int openAudioCount = 0;
    int publishCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        {
            return solstice::host::ParameterValueResult {{}, 0.0F};
        };
    hooks.setParameter =
        [] (const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };
    bool compiles = false;
    hooks.compileEngine =
        [&compiles] (const solstice::preset::PresetDocument&, double)
        {
            if (compiles)
                return solstice::host::LiveAudioEngineResult {
                    std::make_unique<TestAudioEngine>(), {}
                };
            return solstice::host::LiveAudioEngineResult {
                nullptr, "The requested asset is unavailable."
            };
        };
    hooks.publishEngine =
        [&publishCount] (std::unique_ptr<solstice::host::LiveAudioEngine>,
                         std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine = [] (std::uint64_t) { return true; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    std::vector<solstice::ui::HostStatusModel> statuses;
    service.setStatusCallback(
        [&statuses](const solstice::ui::HostStatusModel& status)
        { statuses.push_back(status); });
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.setPresetContext({"Creep Bell.equatorpreset", "2.0.11", "editable"});
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    const auto ready = service.audioEngineStatus();
    REQUIRE(ready.phase == app::AudioEnginePhase::Ready);
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Error;
        },
        "engine compile failure");

    const auto failed = service.audioEngineStatus();
    CHECK(failed.activeEngine == app::AudioEngine::RoliStudioPlayer);
    CHECK(failed.generation == ready.generation);
    CHECK(failed.error == "Solstice cannot load Creep Bell. The requested asset is unavailable.");
    CHECK(publishCount == 0);
    CHECK(openAudioCount == 1);
    CHECK_FALSE(service.pianoReady());
    // The previous engine keeps playing, so the status must name the preset that is not heard and the reason.
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().state == solstice::ui::HostState::Error);
    CHECK(statuses.back().text == "Solstice Error");
    CHECK(statuses.back().detail == "Solstice cannot load Creep Bell. The requested asset is unavailable.");
    CHECK(statuses.back().presetBlocked);

    compiles = true;
    service.setPresetContext({"init MPE.equatorpreset", "2.0.11", "editable"});
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    // The error of Creep Bell must not stay on screen while init MPE compiles.
    CHECK(statuses.back().state == solstice::ui::HostState::Loading);
    CHECK(statuses.back().detail == "Loading init MPE.");
    CHECK_FALSE(statuses.back().presetBlocked);
    pumpUntil([&publishCount] { return publishCount == 1; },
              "published native engine");
    service.engineSwapStepForTesting();
    CHECK(service.audioEngineStatus().activeEngine == app::AudioEngine::Solstice);
    CHECK(service.pianoReady());
    CHECK(statuses.back().state == solstice::ui::HostState::Ready);
    CHECK(statuses.back().text == "Solstice Ready");
}

TEST_CASE("failed native live edit keeps external note releases")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::atomic<bool> failCompile {false};

    app::HostService::TestHooks hooks;
    hooks.compileEngine =
        [&failCompile](
            const solstice::preset::PresetDocument&, double)
        {
            return failCompile.load()
                ? solstice::host::LiveAudioEngineResult {
                    nullptr, "The requested asset is unavailable."}
                : solstice::host::LiveAudioEngineResult {
                    std::make_unique<TestAudioEngine>(), {}};
        };
    hooks.openEngine =
        [] (std::unique_ptr<solstice::host::LiveAudioEngine>)
        { return solstice::host::HostResult {}; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil(
        [&service] { return service.pianoReady(); },
        "native engine start");
    service.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOn(
            2, 60, static_cast<juce::uint8>(100)));
    REQUIRE(service.feedback().noteCount == 1);

    failCompile.store(true);
    const auto edit = preset::planParamValue(
        *presetSession.document(), "Source 1 Level", "0.5");
    REQUIRE(presetSession.applyEdit(presetSession.revision(), edit).ok);
    REQUIRE(service.reloadDocument(
                presetSession.document(),
                {{"PARAM.Source 1 Level.value", "0.5", 1.0}}, true).ok());
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Error;
        },
        "failed native live edit");

    CHECK_FALSE(service.pianoReady());
    service.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOff(
            2, 60, static_cast<juce::uint8>(64)));
    const auto released = service.feedback();
    REQUIRE(released.noteCount == 1);
    CHECK_FALSE(released.notes[0].active);
    service.receiveExternalMidi(
        "keyboard",
        juce::MidiMessage::noteOn(
            2, 61, static_cast<juce::uint8>(100)));
    const auto afterBlockedStart = service.feedback();
    CHECK(std::all_of(
        afterBlockedStart.notes.begin(),
        afterBlockedStart.notes.begin() + afterBlockedStart.noteCount,
        [] (const auto& note) { return ! note.active; }));
}

TEST_CASE("engine candidate swaps once after callback adoption")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int publishCount = 0;
    std::uint64_t publishedGeneration = 0;
    bool adopted = false;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [] (const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    hooks.compileEngine =
        [] (const solstice::preset::PresetDocument&, double)
        {
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.publishEngine =
        [&publishCount, &publishedGeneration](
            std::unique_ptr<solstice::host::LiveAudioEngine>,
            const std::uint64_t generation)
        {
            ++publishCount;
            publishedGeneration = generation;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine =
        [&adopted] (const std::uint64_t)
        { return adopted; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil([&publishCount] { return publishCount == 1; },
              "published native engine");
    CHECK(service.audioEngineStatus().phase
          == app::AudioEnginePhase::Loading);
    service.engineSwapStepForTesting();
    CHECK(service.audioEngineStatus().activeEngine
          == app::AudioEngine::RoliStudioPlayer);

    adopted = true;
    service.engineSwapStepForTesting();
    const auto status = service.audioEngineStatus();
    CHECK(status.phase == app::AudioEnginePhase::Ready);
    CHECK(status.activeEngine == app::AudioEngine::Solstice);
    CHECK(status.generation == publishedGeneration);
    CHECK(publishCount == 1);
}

TEST_CASE("native engine starts without a ROLI session")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    int hashCount = 0;
    int openCount = 0;
    std::vector<float> masters;

    app::HostService::TestHooks hooks;
    hooks.hash = [&hashCount](const std::filesystem::path&)
    {
        ++hashCount;
        return std::string();
    };
    hooks.compileEngine =
        [] (const solstice::preset::PresetDocument&, double)
        {
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.openEngine =
        [&openCount](std::unique_ptr<solstice::host::LiveAudioEngine> engine)
        {
            ++openCount;
            CHECK(engine != nullptr);
            return solstice::host::HostResult {};
        };
    hooks.nativePerformance =
        [&masters](const std::array<float, solstice::ui::liveMacroCount>&, float master)
        { masters.push_back(master); };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    CHECK_FALSE(service.outputLevel().has_value());
    service.start("C:\\Missing.vst3");
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Ready;
        },
        "native engine start");

    const auto status = service.audioEngineStatus();
    CHECK(status.activeEngine == app::AudioEngine::Solstice);
    CHECK(status.requestedEngine == app::AudioEngine::Solstice);
    CHECK(status.generation == 1);
    CHECK(hashCount == 0);
    CHECK(openCount == 1);
    CHECK(service.pianoReady());
    REQUIRE(service.outputLevel().has_value());
    CHECK(*service.outputLevel() == doctest::Approx(solstice::host::nativeUnityMaster));
    REQUIRE_FALSE(masters.empty());
    CHECK(masters.front() == doctest::Approx(solstice::host::nativeUnityMaster));
    CHECK_FALSE(testSettings.get().getUserSettings()->containsKey("host.outputLevel"));
}

TEST_CASE("standalone reports a live delay limit and restores Ready when the rate recovers")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    app::HostService::TestHooks hooks;
    hooks.compileEngine = [](const solstice::preset::PresetDocument&, double) {
        return solstice::host::LiveAudioEngineResult {std::make_unique<TestAudioEngine>(), {}};
    };
    hooks.openEngine = [](std::unique_ptr<solstice::host::LiveAudioEngine>) {
        return solstice::host::HostResult {};
    };
    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    std::vector<solstice::ui::HostStatusModel> statuses;
    service.setStatusCallback([&](const solstice::ui::HostStatusModel& status) {
        statuses.push_back(status);
    });
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil([&] { return service.pianoReady(); }, "native engine start");
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().text == "Solstice Ready");
    service.delayStorageStatusForTesting(9);
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.back().state == solstice::ui::HostState::Ready);
    CHECK(statuses.back().text == "Solstice: Delay limit");
    CHECK(statuses.back().detail == "Effect 9 is disabled at this sample rate because it exceeds the delay storage limit.");
    CHECK_FALSE(statuses.back().presetBlocked);
    CHECK(service.pianoReady());
    CHECK(service.audioEngineStatus().phase == app::AudioEnginePhase::Ready);
    const auto count = statuses.size();
    service.delayStorageStatusForTesting(9);
    CHECK(statuses.size() == count);
    service.delayStorageStatusForTesting(0);
    CHECK(statuses.back().text == "Solstice Ready");
    CHECK(statuses.back().detail.isEmpty());
    CHECK(service.pianoReady());
}

TEST_CASE("native startup plays the stored output level before opening audio")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    testSettings.get().getUserSettings()->setValue("host.outputLevel", 0.25);
    std::vector<std::string> events;
    float playedMaster = 0.0F;

    app::HostService::TestHooks hooks;
    hooks.compileEngine = [](const solstice::preset::PresetDocument&, double)
    {
        return solstice::host::LiveAudioEngineResult {
            std::make_unique<TestAudioEngine>(), {}
        };
    };
    hooks.nativePerformance =
        [&events, &playedMaster](const std::array<float, solstice::ui::liveMacroCount>&, float master)
        {
            events.push_back("master");
            playedMaster = master;
        };
    hooks.openEngine =
        [&events](std::unique_ptr<solstice::host::LiveAudioEngine>)
        {
            events.push_back("open");
            return solstice::host::HostResult {};
        };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil([&service] { return service.pianoReady(); }, "native engine start");

    REQUIRE(events.size() >= 2);
    CHECK(events[0] == "master");
    CHECK(events[1] == "open");
    CHECK(playedMaster == doctest::Approx(0.25F));
    REQUIRE(service.outputLevel().has_value());
    CHECK(*service.outputLevel() == doctest::Approx(0.25));
}

TEST_CASE("switching from native to VST3 writes the effective level to the candidate")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    testSettings.get().getUserSettings()->setValue("host.pluginPath", "C:\\Current.vst3");
    std::vector<float> activeWrites;
    std::vector<float> candidateWrites;
    int loadCount = 0;
    double expected = solstice::host::nativeUnityMaster;
    bool changeAfterStart = false;

    SUBCASE("native unity reaches the candidate")
    {
    }
    SUBCASE("the stored level reaches the candidate")
    {
        expected = 0.25;
        testSettings.get().getUserSettings()->setValue("host.outputLevel", expected);
    }
    SUBCASE("a level changed on native reaches the candidate")
    {
        expected = 0.35;
        changeAfterStart = true;
    }

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [] { return playerState(); };
    hooks.setState = [](const solstice::host::PluginStateBlob&)
    { return solstice::host::HostResult {}; };
    hooks.readParameter = [](const solstice::host::PerformanceParameter&)
    { return solstice::host::ParameterValueResult {{}, 0.8F}; };
    hooks.setParameter =
        [&activeWrites](const solstice::host::PerformanceParameter& parameter, float value)
        {
            if (parameter.id == 1335647034)
                activeWrites.push_back(value);
            return solstice::host::HostResult {};
        };
    hooks.setCandidateParameter =
        [&candidateWrites](const solstice::host::PerformanceParameter& parameter, float value)
        {
            if (parameter.id == 1335647034)
                candidateWrites.push_back(value);
            return solstice::host::HostResult {};
        };
    hooks.compileEngine = [](const solstice::preset::PresetDocument&, double)
    {
        return solstice::host::LiveAudioEngineResult {
            std::make_unique<TestAudioEngine>(), {}
        };
    };
    hooks.openEngine = [](std::unique_ptr<solstice::host::LiveAudioEngine>)
    { return solstice::host::HostResult {}; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start({});
    pumpUntil([&service] { return service.pianoReady(); }, "native engine start");
    REQUIRE(service.outputLevel().has_value());
    REQUIRE(*service.outputLevel() == doctest::Approx(
        changeAfterStart ? solstice::host::nativeUnityMaster : expected));
    if (changeAfterStart)
        REQUIRE(service.setOutputLevel(expected).ok());

    REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), playerState(), {} });

    CHECK(service.audioEngineStatus().activeEngine == app::AudioEngine::RoliStudioPlayer);
    REQUIRE(candidateWrites.size() == 1);
    CHECK(candidateWrites[0] == doctest::Approx(static_cast<float>(expected)));
    CHECK(activeWrites.empty());
    REQUIRE(service.outputLevel().has_value());
    CHECK(*service.outputLevel() == doctest::Approx(expected));
}

TEST_CASE("superseded engine candidate records its own engine")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int publishCount = 0;
    bool adopted = false;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [] (const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    hooks.compileEngine =
        [] (const solstice::preset::PresetDocument&, double)
        {
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.publishEngine =
        [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>,
                        std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine =
        [&adopted](std::uint64_t) { return adopted; };
    hooks.rejectEngine = [](std::uint64_t) { return false; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil([&publishCount] { return publishCount == 1; },
              "published superseded engine");
    REQUIRE(service.selectAudioEngine(
                app::AudioEngine::RoliStudioPlayer).ok());

    adopted = true;
    service.engineSwapStepForTesting();
    const auto status = service.audioEngineStatus();
    CHECK(status.activeEngine == app::AudioEngine::Solstice);
    CHECK(status.requestedEngine == app::AudioEngine::RoliStudioPlayer);
    CHECK(status.phase == app::AudioEnginePhase::Loading);
}

TEST_CASE("engine compile cannot publish a stale document revision")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int publishCount = 0;
    std::atomic<bool> compileStarted {false};
    std::atomic<bool> continueCompile {false};

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [] (const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    hooks.compileEngine =
        [&compileStarted, &continueCompile](
            const solstice::preset::PresetDocument&, double)
        {
            compileStarted.store(true);
            while (! continueCompile.load())
                std::this_thread::yield();
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.publishEngine =
        [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>,
                        std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    waitUntil(compileStarted, "native engine compile");

    const auto edit = preset::planParamValue(
        *presetSession.document(), "Source 1 Level",
        "0.2500000000000000");
    REQUIRE(presetSession.applyEdit(
                presetSession.revision(), edit).ok);
    REQUIRE(service.setDocument(presetSession.document()).ok());
    continueCompile.store(true);
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Error;
        },
        "stale document rejection");

    CHECK(publishCount == 0);
    CHECK(service.audioEngineStatus().error
          == "Solstice cannot load the preset. The preset changed before the engine candidate was ready.");
}

TEST_CASE("live macro updates the pending ROLI candidate")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    int activeWrites = 0;
    int candidateWrites = 0;
    float activeValue = 0.0F;
    float candidateValue = 0.0F;
    int loadCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [] { return playerState(); };
    hooks.setState =
        [] (const solstice::host::PluginStateBlob&)
        { return solstice::host::HostResult {}; };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [&activeWrites, &activeValue](
            const solstice::host::PerformanceParameter&, const float value)
        {
            ++activeWrites;
            activeValue = value;
            return solstice::host::HostResult {};
        };
    hooks.setCandidateParameter =
        [&candidateWrites, &candidateValue](
            const solstice::host::PerformanceParameter&, const float value)
        {
            ++candidateWrites;
            candidateValue = value;
            return solstice::host::HostResult {};
        };
    hooks.openAudio = []
    {
        return solstice::host::HostResult {};
    };

    app::HostService service(testSettings.get(), std::move(hooks));
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntil(
        [&service]
        { return service.performanceParameters().has_value(); },
        "performance parameter discovery");
    service.reloadActionForTesting(
        service.generation(),
        {solstice::host::PresetReloadAction::Kind::Done,
         service.generation(), playerState(), {}});
    REQUIRE(service.audioDevices() != nullptr);
    service.loadBundle("C:\\Candidate.vst3", false);
    pumpUntilLoaded(loadCount, 2);

    REQUIRE(service.setMacroValue(0, 0.75).ok());
    CHECK(activeWrites == 1);
    CHECK(candidateWrites == 1);
    CHECK(activeValue == doctest::Approx(0.75F));
    CHECK(candidateValue == activeValue);
    CHECK(service.liveMacros().values[0] == doctest::Approx(0.75));
}

TEST_CASE("native compile callback survives service shutdown")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::atomic<bool> compileStarted {false};
    std::atomic<bool> releaseCompile {false};
    std::atomic<bool> compileFinished {false};

    app::HostService::TestHooks hooks;
    hooks.compileEngine =
        [&compileStarted, &releaseCompile, &compileFinished](
            const solstice::preset::PresetDocument&, double)
        {
            compileStarted.store(true);
            while (! releaseCompile.load())
                std::this_thread::yield();
            compileFinished.store(true);
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };

    app::PresetSession presetSession;
    auto service = std::make_unique<app::HostService>(
        testSettings.get(), std::move(hooks));
    REQUIRE(service->setDocument(presetSession.document()).ok());
    service->start("C:\\Missing.vst3");
    waitUntil(compileStarted, "native compile start");

    std::thread release([&releaseCompile]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        releaseCompile.store(true);
    });
    service.reset();
    release.join();

    CHECK(compileFinished.load());
}

TEST_CASE("a ROLI bundle load keeps accepted live audio open")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int hashCount = 0;
    int openAudioCount = 0;

    app::HostService::TestHooks hooks;
    hooks.hash =
        [&hashCount](const std::filesystem::path&)
        {
            ++hashCount;
            return hashCount == 1
                ? std::string()
                : "candidate load failed";
        };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [] (const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
    hooks.openAudio = [&openAudioCount]
    {
        ++openAudioCount;
        return solstice::host::HostResult {};
    };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\First.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.pianoReady());
    REQUIRE(service.audioDevices() != nullptr);

    service.loadBundle("C:\\Candidate.vst3", false);
    CHECK(service.audioDevices() != nullptr);
    CHECK(service.pianoReady());
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Error;
        },
        "candidate load error");
    CHECK(service.audioDevices() != nullptr);
    CHECK(service.pianoReady());
    CHECK(openAudioCount == 1);
}

TEST_CASE("active Solstice keeps native performance controls live")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int parameterWrites = 0;
    int publishCount = 0;
    bool adopted = false;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [] { return performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [&parameterWrites](
            const solstice::host::PerformanceParameter&, float)
        {
            ++parameterWrites;
            return solstice::host::HostResult {};
        };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };
    hooks.compileEngine =
        [] (const solstice::preset::PresetDocument&, double)
        {
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.publishEngine =
        [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>,
                        std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine =
        [&adopted](std::uint64_t) { return adopted; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.selectAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil([&publishCount] { return publishCount == 1; },
              "native engine publication");
    adopted = true;
    service.engineSwapStepForTesting();
    REQUIRE(service.audioEngineStatus().activeEngine
            == app::AudioEngine::Solstice);
    parameterWrites = 0;

    CHECK(service.liveMacros().available);
    REQUIRE(service.setMacroValue(0, 0.5).ok());
    REQUIRE(service.setOutputLevel(0.5).ok());
    CHECK(service.liveMacros().values[0] == doctest::Approx(0.5));
    CHECK(service.outputLevel() == std::optional<double> {0.5});
    CHECK(parameterWrites == 0);
}

TEST_CASE("ROLI candidate parameters stay separate until acceptance")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    auto currentState = playerState();
    int loadCount = 0;
    int parameterLists = 0;
    std::vector<std::pair<std::size_t, float>> activeWrites;
    std::vector<std::pair<std::size_t, float>> candidateWrites;

    app::HostService::TestHooks hooks;
    hooks.hash = [] (const std::filesystem::path&)
    { return std::string(); };
    hooks.load = countLoads(loadCount);
    hooks.parameterList = [&parameterLists]
    {
        auto result = performanceParameterList();
        result.parameters.push_back(
            {66, 2062236232, "MPE Zone Type", 0.0F});
        result.parameters.push_back(
            {67, 1338910258, "MPE Number of Channels", 1.0F});
        result.parameters.push_back(
            {68, 630827508, "MIDI First Channel", 0.0F});
        result.parameters.push_back(
            {69, 959611820, "MIDI Last Channel", 0.0F});
        result.parameters.push_back(
            {70, 1616155071, "MPE Enabled", 1.0F});
        if (++parameterLists > 1)
            for (auto& parameter : result.parameters)
                ++parameter.index;
        return result;
    };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](
        const solstice::host::PluginStateBlob& state)
    {
        currentState = state;
        return solstice::host::HostResult {};
    };
    hooks.readParameter =
        [] (const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
    hooks.setParameter =
        [&activeWrites](
            const solstice::host::PerformanceParameter& parameter,
            const float value)
        {
            activeWrites.emplace_back(parameter.index, value);
            return solstice::host::HostResult {};
        };
    hooks.setCandidateParameter =
        [&candidateWrites](
            const solstice::host::PerformanceParameter& parameter,
            const float value)
        {
            candidateWrites.emplace_back(parameter.index, value);
            return solstice::host::HostResult {};
        };
    hooks.openAudio = [] { return solstice::host::HostResult {}; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.loadBundle("C:\\Accepted.vst3", false);
    pumpUntilLoaded(loadCount, 1);
    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Done,
          service.generation(), currentState, {} });
    REQUIRE(service.performanceParameters().has_value());
    REQUIRE(service.performanceParameters()->level.id == 1335647034);
    REQUIRE(service.acceptedPluginBundleForTesting()
            == std::filesystem::path("C:\\Accepted.vst3"));

    service.loadBundle("C:\\Candidate.vst3", false);
    pumpUntilLoaded(loadCount, 2);
    CHECK(service.performanceParameters()->level.id == 1335647034);
    CHECK(service.acceptedPluginBundleForTesting()
          == std::filesystem::path("C:\\Accepted.vst3"));
    CHECK(service.currentPluginBundleForTesting()
          == std::filesystem::path("C:\\Candidate.vst3"));

    activeWrites.clear();
    candidateWrites.clear();
    REQUIRE(service.setOutputLevel(0.4).ok());
    REQUIRE(service.setMpeLayout({true, true, 8}).ok());
    REQUIRE(activeWrites.size() == 6);
    REQUIRE(candidateWrites.size() == 6);
    CHECK(candidateWrites[0].first
          == activeWrites[0].first + 1);
    for (std::size_t index = 1; index < activeWrites.size(); ++index)
        CHECK(candidateWrites[index].first
              == activeWrites[index].first + 1);

    service.reloadActionForTesting(
        service.generation(),
        { solstice::host::PresetReloadAction::Kind::Failed,
          service.generation(), {}, "Candidate failed." });
    CHECK(service.performanceParameters()->level.id == 1335647034);
    CHECK(service.acceptedPluginBundleForTesting()
          == std::filesystem::path("C:\\Accepted.vst3"));
    CHECK(service.currentPluginBundleForTesting()
          == std::filesystem::path("C:\\Accepted.vst3"));
}

TEST_CASE("native settings edit publishes at once and stays ready")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    int publishCount = 0;
    std::vector<std::string> compiledLevels;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.compileEngine =
        [&compiledLevels](const solstice::preset::PresetDocument& document, double)
        {
            for (const auto& parameter : document.parameters())
                if (parameter.id == "Source 1 Level")
                    compiledLevels.push_back(parameter.value.value);
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.openEngine =
        [](std::unique_ptr<solstice::host::LiveAudioEngine>)
        { return solstice::host::HostResult {}; };
    hooks.publishEngine =
        [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>,
                        std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine = [](std::uint64_t) { return true; };
    hooks.rejectEngine = [](std::uint64_t) { return false; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Ready;
        },
        "native engine start");

    const auto edit = preset::planParamValue(
        *presetSession.document(), "Source 1 Level", "0.25");
    REQUIRE(presetSession.applyEdit(presetSession.revision(), edit).ok);
    const auto started = juce::Time::getMillisecondCounterHiRes();
    REQUIRE(service.reloadDocument(
                presetSession.document(),
                {{"PARAM.Source 1 Level.value", "0.25", 1.0}}, true).ok());
    CHECK(service.audioEngineStatus().phase == app::AudioEnginePhase::Ready);
    pumpUntil([&publishCount] { return publishCount == 1; }, "native edit publish");

    // The edit does not wait for the 350 ms ROLI reload debounce.
    CHECK(juce::Time::getMillisecondCounterHiRes() - started < 300.0);
    REQUIRE(! compiledLevels.empty());
    CHECK(compiledLevels.back() == "0.25");
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().generation == 2;
        },
        "native edit swap");
    CHECK(service.audioEngineStatus().phase == app::AudioEnginePhase::Ready);
    CHECK(service.audioEngineStatus().activeEngine == app::AudioEngine::Solstice);
}

TEST_CASE("source type audio candidates keep the accepted native engine on missing assets")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::atomic<int> compileCount {0};
    std::atomic<int> publishCount {0};

    app::HostService::TestHooks hooks;
    hooks.compileEngine =
        [&compileCount](const solstice::preset::PresetDocument& document, double)
        {
            ++compileCount;
            const auto type = std::find_if(
                document.parameters().begin(), document.parameters().end(),
                [](const solstice::preset::ParameterRecord& parameter)
                { return parameter.id == "Source 1 Type"; });
            if (type != document.parameters().end() && type->value.value == "1.0")
                return solstice::host::LiveAudioEngineResult {
                    nullptr, "The sample set is unavailable."
                };
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.openEngine =
        [](std::unique_ptr<solstice::host::LiveAudioEngine>)
        { return solstice::host::HostResult {}; };
    hooks.publishEngine =
        [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>,
                        std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
    hooks.acceptEngine = [](std::uint64_t) { return true; };
    hooks.rejectEngine = [](std::uint64_t) { return false; };

    app::PresetSession session;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(session.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil(
        [&service]
        {
            return service.audioEngineStatus().phase
                == app::AudioEnginePhase::Ready;
        },
        "native source engine start");

    const std::array<preset::SourceType, 6> transitions {
        preset::SourceType::Noise,
        preset::SourceType::Wavetable,
        preset::SourceType::Sampler,
        preset::SourceType::Wavetable,
        preset::SourceType::Granular,
        preset::SourceType::Wavetable
    };
    std::uint64_t expectedGeneration =
        service.audioEngineStatus().generation;
    int expectedPublishes = 0;
    for (const auto type : transitions)
    {
        const auto plan = preset::planSourceType(
            *session.document(), 1, type);
        REQUIRE(plan.valid());
        REQUIRE(session.applyEdit(session.revision(), plan).ok);
        const auto beforeCompile = compileCount.load();
        REQUIRE(service.reloadDocument(
            session.document(),
            {{"PARAM.Source 1 Type.value",
              std::to_string(static_cast<int>(type))}},
            true).ok());
        pumpUntil(
            [&compileCount, beforeCompile]
            { return compileCount.load() > beforeCompile; },
            "source audio compile");

        if (type == preset::SourceType::Sampler)
        {
            pumpUntil(
                [&service]
                {
                    return service.audioEngineStatus().phase
                        == app::AudioEnginePhase::Error;
                },
                "missing sample-set error");
            CHECK(service.audioEngineStatus().generation
                  == expectedGeneration);
            CHECK(service.audioEngineStatus().activeEngine
                  == app::AudioEngine::Solstice);
            CHECK(publishCount.load() == expectedPublishes);
            continue;
        }

        ++expectedGeneration;
        ++expectedPublishes;
        pumpUntil(
            [&service, expectedGeneration]
            {
                return service.audioEngineStatus().generation
                    == expectedGeneration;
            },
            "source audio swap");
        CHECK(service.audioEngineStatus().phase
              == app::AudioEnginePhase::Ready);
        CHECK(service.audioEngineStatus().activeEngine
              == app::AudioEngine::Solstice);
        CHECK(publishCount.load() == expectedPublishes);
    }
    CHECK(compileCount.load() == 7);
}

namespace
{
// Host steps for the app menu engine change: a hosted VST3 that loads in the test and a Solstice engine that the
// audio callback adopts at once.
struct EngineSwitchHost
{
    explicit EngineSwitchHost(juce::ApplicationProperties& settings)
    {
        app::HostService::TestHooks hooks;
        hooks.hash = [this](const std::filesystem::path&)
        {
            ++hashCount;
            return std::string();
        };
        hooks.load = [this](std::uint64_t, const std::filesystem::path& bundle, bool)
        {
            ++loadCount;
            loadedBundle = bundle;
        };
        hooks.parameterList = [] { return performanceParameterList(); };
        hooks.state = [this] { return currentState; };
        hooks.setState = [this](const solstice::host::PluginStateBlob& state)
        {
            currentState = state;
            return solstice::host::HostResult {};
        };
        hooks.readParameter = [](const solstice::host::PerformanceParameter&)
        { return solstice::host::ParameterValueResult {{}, 0.0F}; };
        hooks.setParameter = [](const solstice::host::PerformanceParameter&, float)
        { return solstice::host::HostResult {}; };
        hooks.setCandidateParameter =
            [this](const solstice::host::PerformanceParameter& parameter, float value)
            {
                if (parameter.id == 1335647034)
                    candidateMasters.push_back(value);
                return solstice::host::HostResult {};
            };
        hooks.openAudio = [] { return solstice::host::HostResult {}; };
        hooks.refreshAudio = [] { return solstice::host::HostResult {}; };
        hooks.compileEngine = [](const solstice::preset::PresetDocument&, double)
        {
            return solstice::host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
        hooks.openEngine = [](std::unique_ptr<solstice::host::LiveAudioEngine>)
        { return solstice::host::HostResult {}; };
        hooks.publishEngine = [this](std::unique_ptr<solstice::host::LiveAudioEngine>, std::uint64_t)
        {
            ++publishCount;
            return solstice::host::HostResult {};
        };
        hooks.acceptEngine = [](std::uint64_t) { return true; };
        service = std::make_unique<app::HostService>(settings, std::move(hooks));
        REQUIRE(service->setDocument(presetSession.document()).ok());
    }

    void finishReload()
    {
        service->reloadActionForTesting(
            service->generation(),
            { solstice::host::PresetReloadAction::Kind::Done,
              service->generation(), currentState, {} });
    }

    solstice::host::PluginStateBlob currentState = playerState();
    std::atomic<int> hashCount { 0 };
    int loadCount = 0;
    int publishCount = 0;
    std::vector<float> candidateMasters;
    std::filesystem::path loadedBundle;
    app::PresetSession presetSession;
    std::unique_ptr<app::HostService> service;
};
} // namespace

TEST_CASE("the engine switch goes to a loaded VST3 and back without a new load")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    EngineSwitchHost host(testSettings.get());
    auto& service = *host.service;
    const auto document = host.presetSession.document();

    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(host.loadCount, 1);
    host.finishReload();
    REQUIRE(service.audioEngineStatus().activeEngine == app::AudioEngine::RoliStudioPlayer);

    REQUIRE(service.switchAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil([&host] { return host.publishCount == 1; }, "published Solstice engine");
    service.engineSwapStepForTesting();
    CHECK(service.audioEngineStatus().activeEngine == app::AudioEngine::Solstice);
    CHECK(service.audioEngineStatus().phase == app::AudioEnginePhase::Ready);

    REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
    CHECK(service.audioEngineStatus().requestedEngine == app::AudioEngine::RoliStudioPlayer);
    host.finishReload();
    const auto status = service.audioEngineStatus();
    CHECK(status.activeEngine == app::AudioEngine::RoliStudioPlayer);
    CHECK(status.phase == app::AudioEnginePhase::Ready);
    CHECK(host.loadCount == 1);
    CHECK(service.acceptedPluginBundleForTesting() == std::filesystem::path("C:\\Current.vst3"));

    // A change to the engine that plays does nothing.
    REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
    CHECK(service.audioEngineStatus().phase == app::AudioEnginePhase::Ready);
    CHECK(host.presetSession.document() == document);
}

TEST_CASE("switching back to a loaded VST3 writes the native level to its candidate")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    EngineSwitchHost host(testSettings.get());
    auto& service = *host.service;
    service.loadBundle("C:\\Current.vst3", false);
    pumpUntilLoaded(host.loadCount, 1);
    host.finishReload();
    REQUIRE(service.outputLevel().has_value());
    CHECK(*service.outputLevel() == doctest::Approx(0.0));
    REQUIRE(service.switchAudioEngine(app::AudioEngine::Solstice).ok());
    pumpUntil([&host] { return host.publishCount == 1; }, "published Solstice engine");
    service.engineSwapStepForTesting();
    REQUIRE(service.audioEngineStatus().activeEngine == app::AudioEngine::Solstice);
    REQUIRE(service.setOutputLevel(0.45).ok());
    host.candidateMasters.clear();

    REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
    host.finishReload();

    REQUIRE(host.candidateMasters.size() == 1);
    CHECK(host.candidateMasters[0] == doctest::Approx(0.45F));
    CHECK(host.loadCount == 1);
}

TEST_CASE("the VST3 engine switch loads the configured bundle and Solstice cancels it")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    testSettings.get().getUserSettings()->setValue("host.pluginPath", "C:\\Configured.vst3");

    SUBCASE("the configured bundle loads")
    {
        EngineSwitchHost host(testSettings.get());
        auto& service = *host.service;
        service.start({});
        pumpUntil([&service] { return service.audioEngineStatus().phase == app::AudioEnginePhase::Ready; },
                  "Solstice start");

        REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
        pumpUntilLoaded(host.loadCount, 1);
        CHECK(host.loadedBundle == std::filesystem::path("C:\\Configured.vst3"));
        host.finishReload();
        CHECK(service.audioEngineStatus().activeEngine == app::AudioEngine::RoliStudioPlayer);
    }

    SUBCASE("Solstice Engine cancels an unfinished VST3 load")
    {
        EngineSwitchHost host(testSettings.get());
        auto& service = *host.service;
        service.start({});
        pumpUntil([&service] { return service.audioEngineStatus().phase == app::AudioEnginePhase::Ready; },
                  "Solstice start");

        REQUIRE(service.switchAudioEngine(app::AudioEngine::RoliStudioPlayer).ok());
        REQUIRE(service.switchAudioEngine(app::AudioEngine::Solstice).ok());
        pumpUntil([&host] { return host.publishCount == 1 && host.hashCount == 1; }, "Solstice candidate and hash");
        service.engineSwapStepForTesting();
        dispatchPendingMessages();

        const auto status = service.audioEngineStatus();
        CHECK(host.loadCount == 0);
        CHECK(status.activeEngine == app::AudioEngine::Solstice);
        CHECK(status.requestedEngine == app::AudioEngine::Solstice);
        CHECK(status.phase == app::AudioEnginePhase::Ready);
    }
}

TEST_CASE("the live destination stamp names only the native engine of the current document")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    int publishCount = 0;
    bool accept = false;
    bool fail = false;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.compileEngine = [&fail](const solstice::preset::PresetDocument&, double)
    {
        if (fail)
            return solstice::host::LiveAudioEngineResult { nullptr, "The preset cannot compile." };
        return solstice::host::LiveAudioEngineResult { std::make_unique<TestAudioEngine>(), {} };
    };
    hooks.openEngine = [](std::unique_ptr<solstice::host::LiveAudioEngine>) { return solstice::host::HostResult {}; };
    hooks.publishEngine = [&publishCount](std::unique_ptr<solstice::host::LiveAudioEngine>, std::uint64_t)
    {
        ++publishCount;
        return solstice::host::HostResult {};
    };
    hooks.acceptEngine = [&accept](std::uint64_t) { return accept; };
    hooks.rejectEngine = [](std::uint64_t) { return false; };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil([&service] { return service.audioEngineStatus().phase == app::AudioEnginePhase::Ready; },
              "native engine start");
    REQUIRE(service.destinationStamp().has_value());
    CHECK(*service.destinationStamp() == solstice::synth::LiveDestinationStamp { 1, 0 });

    const auto editLevel = [&](const char* value)
    {
        const auto edit = preset::planParamValue(*presetSession.document(), "Source 1 Level", value);
        REQUIRE(presetSession.applyEdit(presetSession.revision(), edit).ok);
        REQUIRE(service.reloadDocument(presetSession.document(), {}, true).ok());
    };

    // The old engine plays until the audio callback takes the candidate of the edit.
    editLevel("0.25");
    CHECK_FALSE(service.destinationStamp().has_value());
    pumpUntil([&publishCount] { return publishCount == 1; }, "native edit publish");
    CHECK_FALSE(service.destinationStamp().has_value());
    accept = true;
    pumpUntil([&service] { return service.audioEngineStatus().generation == 2; }, "native edit swap");
    REQUIRE(service.destinationStamp().has_value());
    CHECK(*service.destinationStamp() == solstice::synth::LiveDestinationStamp { 2, 0 });

    // A rejected compile keeps the old sound, which does not match the edited document.
    fail = true;
    editLevel("0.5");
    pumpUntil([&service] { return service.audioEngineStatus().phase == app::AudioEnginePhase::Error; },
              "native edit failure");
    CHECK(service.audioEngineStatus().generation == 2);
    CHECK_FALSE(service.destinationStamp().has_value());
}

TEST_CASE("a MIDI reset changes the live destination stamp before the next audio block")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    TestSettings testSettings;
    std::vector<std::uint64_t> resets;

    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.compileEngine = [](const solstice::preset::PresetDocument&, double)
    {
        return solstice::host::LiveAudioEngineResult { std::make_unique<TestAudioEngine>(), {} };
    };
    hooks.openEngine = [](std::unique_ptr<solstice::host::LiveAudioEngine>) { return solstice::host::HostResult {}; };
    hooks.resetEngine = [&resets](std::uint64_t generation)
    {
        resets.push_back(generation);
        return solstice::host::HostResult {};
    };

    app::PresetSession presetSession;
    app::HostService service(testSettings.get(), std::move(hooks));
    REQUIRE(service.setDocument(presetSession.document()).ok());
    service.start("C:\\Missing.vst3");
    pumpUntil([&service] { return service.audioEngineStatus().phase == app::AudioEnginePhase::Ready; },
              "native engine start");
    REQUIRE(service.destinationStamp().has_value());
    const auto before = *service.destinationStamp();

    // The audio thread still tags its values with the old generation until the reset reaches the render.
    service.resetMidi();
    REQUIRE(resets.size() == 1);
    REQUIRE(service.destinationStamp().has_value());
    CHECK(resets.front() == before.candidate + 1);
    CHECK(*service.destinationStamp() == solstice::synth::LiveDestinationStamp { before.candidate + 1, 0 });
    CHECK(*service.destinationStamp() != before);
    service.resetMidi();
    CHECK(resets == std::vector<std::uint64_t> { before.candidate + 1, before.candidate + 2 });
}
