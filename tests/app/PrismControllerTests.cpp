#include "PrismController.h"
#include "PrismDeFormer.h"
#include "PrismHeadless.h"
#include "PrismJointMatch.h"
#include "PrismLocalImport.h"
#include "PrismSeparationInput.h"
#include "PrismSeparationOutput.h"
#include "Preset.h"
#include "RuntimePreset.h"
#include "Win.h"
#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace ui = solstice::ui;

class TestDirectory final
{
public:
    // CTest starts in a deep build folder. A cache root there puts the staged mix of the stem choice past MAX_PATH.
    // A short temp folder for each test keeps the cache paths in the range of the app.
    TestDirectory()
        : path_(std::filesystem::temp_directory_path() / ("solstice-prism-" + juce::Uuid().toString().toStdString()))
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void writeWav(const std::filesystem::path& path, std::size_t frames = 4800)
{
    std::vector<float> samples(frames);
    for (std::size_t index = 0; index < samples.size(); ++index)
        samples[index] = 0.5F * static_cast<float>(std::sin(static_cast<double>(index) * 0.05));
    auto* output = new juce::FileOutputStream(juce::File(juce::String::fromUTF8(path.u8string().c_str())));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000.0).withNumChannels(1).withBitsPerSample(24);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, static_cast<int>(samples.size())));
}

// In the x64 Debug build on ARM64, each render takes about 1.3 s. A Cut and R match renders about 24 times, and a
// match of both clips about 46 times. The match waits that went past 30 s in that build get more time.
constexpr auto slowMatchDeadline = std::chrono::seconds(120);

// The deadline leaves room for a loaded build machine. A passing wait ends as soon as done() is true.
void waitFor(app::PrismController& prism, const std::function<bool()>& done,
             const std::chrono::seconds deadlineLength = std::chrono::seconds(30))
{
    const auto deadline = std::chrono::steady_clock::now() + deadlineLength;
    while (!done() && std::chrono::steady_clock::now() < deadline)
    {
        prism.drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const auto& model = prism.panel().model();
    INFO("activity: " << model.activity << ", error: " << model.error);
    REQUIRE(done());
}

// Another page replaces the PRISM page, as an editor tab, INSTALL, or PRESETS does.
void leave(ui::AppShell& shell)
{
    shell.setSelectedTab(ui::EditorTab::Synth);
    shell.setPage(nullptr, ui::editorTabName(ui::EditorTab::Synth));
}

void prepare(ui::AppShell& shell)
{
    shell.setFixedCanvas(true);
    shell.setNavigationVisible(true);
    shell.setSize(1200, 800);
}

bool publishFakeStem(app::PrismCache& cache, const std::filesystem::path& path, std::string_view bytes,
                     app::PrismSeparationResult& result)
{
    const auto written = cache.publish(path, bytes);
    if (written.state == app::PrismCacheWrite::Published || written.state == app::PrismCacheWrite::Existing) {
        result.stems.push_back(written.path);
        return true;
    }
    result.status = app::PrismSeparationStatus::IoError;
    result.error = written.error;
    result.stems.clear();
    return false;
}

std::filesystem::path requirePublished(app::PrismCache& cache, const std::filesystem::path& path,
                                       std::string_view bytes)
{
    const auto written = cache.publish(path, bytes);
    INFO(written.error);
    REQUIRE((written.state == app::PrismCacheWrite::Published || written.state == app::PrismCacheWrite::Existing));
    return written.path;
}
} // namespace

TEST_CASE("PRISM imports a dropped WAV and reopens it from the cache after a restart")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto cacheRoot = directory.path() / "cache";
    juce::String sourceId;

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot);
        CHECK(shell.prismButton().isVisible());
        prism.open();
        REQUIRE(shell.page() == &prism.panel());

        prism.act({ ui::PrismActionKind::DropFile, juce::String(source.wstring().c_str()) });
        const auto& model = prism.panel().model();
        CHECK(model.state == ui::PrismImportState::Importing);
        CHECK(model.activity == "Importing lead.wav");
        CHECK(prism.panel().cancelButton().isVisible());
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });

        INFO(model.error);
        REQUIRE(model.state == ui::PrismImportState::Idle);
        CHECK(model.sourceName == "lead.wav");
        CHECK(model.sourceDetail == "0:00, 48.0 kHz, mono");
        CHECK(model.waveform.size() == 1024);
        CHECK(prism.panel().waveformView().isVisible());
        REQUIRE(model.recent.size() == 1);
        sourceId = model.sourceId;
        CHECK(model.recent.front().id == sourceId);

        leave(shell);
        CHECK(shell.page() != &prism.panel());
    }

    // The original file is gone, so only the cache can supply the source.
    std::filesystem::remove(source);
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot);
    prism.open();
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return !model.recent.empty(); });
    CHECK(model.recent.front().id == sourceId);
    CHECK(model.sourceId.isEmpty());

    prism.act({ ui::PrismActionKind::SelectSource, sourceId });
    CHECK(model.activity == "Opening lead.wav");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(model.sourceId == sourceId);
    CHECK(model.waveform.size() == 1024);
}

TEST_CASE("PRISM shows the importer error for a file that is not a WAV")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto text = directory.path() / "notes.txt";
    std::ofstream(text) << "not audio";

    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache");
    prism.open();
    prism.act({ ui::PrismActionKind::DropFile, juce::String(text.wstring().c_str()) });
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "The local source must be a WAV file.");
    CHECK(prism.panel().errorBanner().isVisible());
    CHECK(model.recent.empty());
}

TEST_CASE("PRISM refuses import and reopen without a cache root and writes no relative cache files")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto previous = std::filesystem::current_path();
    std::filesystem::current_path(directory.path());

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, {});
        prism.open();
        const auto& model = prism.panel().model();
        CHECK(model.recent.empty());

        prism.act({ ui::PrismActionKind::DropFile, juce::String(source.wstring().c_str()) });
        CHECK(model.state == ui::PrismImportState::Failed);
        CHECK(model.error == "PRISM cannot find the LocalAppData folder, so it cannot store sources.");
        CHECK(prism.panel().errorBanner().isVisible());

        prism.act({ ui::PrismActionKind::SelectSource, "missing" });
        prism.drain();
        CHECK(model.state == ui::PrismImportState::Failed);
    }

    std::filesystem::current_path(previous);
    CHECK_FALSE(std::filesystem::exists(directory.path() / "sources"));
}
namespace
{
namespace win = solstice::win;

void writeText(const std::filesystem::path& path, std::string_view contents)
{
    std::ofstream stream(path, std::ios::binary);
    stream << contents;
    REQUIRE(stream.good());
}

std::string sha256(const std::filesystem::path& path)
{
    const auto hash = win::sha256File(path);
    REQUIRE(hash.status.ok);
    return hash.sha256;
}

void writeZip(const std::filesystem::path& archive, const std::filesystem::path& source, const juce::String& entry)
{
    juce::ZipFile::Builder builder;
    builder.addFile(juce::File(source.wstring().c_str()), 0, entry);
    juce::FileOutputStream stream(juce::File(archive.wstring().c_str()));
    REQUIRE(stream.openedOk());
    REQUIRE(builder.writeToStream(stream, nullptr));
}

std::string toolJson(const std::string& fileName, const std::string& sha, const std::string& asset, const std::string& entry,
                     const std::string& assetSha)
{
    const std::string base = "https://github.com/test/" + asset;
    return "{\"version\":\"1.0\",\"architecture\":\"windows-x64\",\"fileName\":\"" + fileName + "\",\"sha256\":\"" + sha
        + "\",\"downloadUrl\":\"" + base + "\",\"assetName\":\"" + asset + "\",\"archiveEntry\":\"" + entry
        + "\",\"assetSha256\":\"" + assetSha + "\",\"checksumUrl\":\"" + base + ".sha256\",\"license\":\"MIT\","
        + "\"licenseUrl\":\"" + base + "/license\",\"sourceUrl\":\"" + base + "/source\",\"buildSourceUrl\":\"" + base
        + "/build\"}";
}

// Writes a synthetic local tool bundle and its manifest. The tools are text files, so no real process can start.
std::filesystem::path writeToolBundle(const std::filesystem::path& root, const std::filesystem::path& bundle)
{
    std::filesystem::create_directories(root);
    std::filesystem::create_directories(bundle);
    writeText(bundle / "yt-dlp.exe", "fake yt-dlp");
    writeText(root / "deno.exe", "fake deno");
    writeText(root / "ffmpeg.exe", "fake ffmpeg");
    writeZip(bundle / "deno-test.zip", root / "deno.exe", "deno.exe");
    writeZip(bundle / "ffmpeg-test.zip", root / "ffmpeg.exe", "ffmpeg/bin/ffmpeg.exe");
    const auto manifest = root / "youtube-tools.json";
    writeText(manifest,
              "{\"schemaVersion\":1,\"tools\":{\"ytDlp\":"
                  + toolJson("yt-dlp.exe", sha256(bundle / "yt-dlp.exe"), "yt-dlp.exe", "", sha256(bundle / "yt-dlp.exe"))
                  + ",\"deno\":"
                  + toolJson("deno.exe", sha256(root / "deno.exe"), "deno-test.zip", "deno.exe", sha256(bundle / "deno-test.zip"))
                  + ",\"ffmpeg\":"
                  + toolJson("ffmpeg.exe", sha256(root / "ffmpeg.exe"), "ffmpeg-test.zip", "ffmpeg/bin/ffmpeg.exe",
                             sha256(bundle / "ffmpeg-test.zip"))
                  + "}}");
    return manifest;
}

bool hasArgument(const win::ProcessRequest& request, const std::wstring& value)
{
    return std::find(request.arguments.begin(), request.arguments.end(), value) != request.arguments.end();
}

// A fake yt-dlp: search returns two results, a "slow" search waits for Cancel, and a download writes a WAV.
struct FakeYouTube
{
    std::mutex mutex;
    std::vector<win::ProcessRequest> requests;
    std::thread::id caller;
    std::atomic<bool> throwOnSearch { false };
    // YouTube asks for a sign-in on each download without a cookie file.
    std::atomic<bool> askSignIn { false };

    app::PrismProcessRunner runner()
    {
        return [this](const win::ProcessRequest& request, const std::function<bool()>& cancelled) {
            {
                const std::lock_guard lock(mutex);
                requests.push_back(request);
                caller = std::this_thread::get_id();
            }
            if (hasArgument(request, L"--extract-audio") && askSignIn && !hasArgument(request, L"--cookies"))
                return win::ProcessResult { win::ProcessStatus::Completed, 1, {},
                                            "ERROR: [youtube] AbCdEf123_-: Sign in to confirm you're not a bot.", {} };
            if (hasArgument(request, L"--extract-audio"))
            {
                const auto output = std::find(request.arguments.begin(), request.arguments.end(), L"--output");
                std::wstring path = *(output + 1);
                path.replace(path.find(L"%(ext)s"), 7, L"wav");
                writeWav(std::filesystem::path(path));
                return win::ProcessResult { win::ProcessStatus::Completed, 0, {}, {}, {} };
            }
            if (throwOnSearch)
                throw std::runtime_error("The fake process failed.");
            if (request.arguments.back() == L"ytsearch6:slow pad")
            {
                while (!cancelled())
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                return win::ProcessResult { win::ProcessStatus::Cancelled, 0, {}, {}, {} };
            }
            // The live YouTube Music search gives only the ID and title of a song.
            if (request.arguments.back() == L"ytsearch6:flat song")
                return win::ProcessResult { win::ProcessStatus::Completed, 0, "{\"entries\":[]}", {}, {} };
            if (request.arguments.back() == L"https://music.youtube.com/search?q=flat%20song")
                return win::ProcessResult { win::ProcessStatus::Completed, 0,
                                            "{\"entries\":[{\"title\":\"Flat Song\",\"id\":\"FlAtSoNg123\",\"_type\":\"url\"}]}",
                                            {}, {} };
            // YouTube Music finds one of the same videos, so the merged list has one row for each video ID.
            if (request.arguments.back().rfind(L"https://music.youtube.com/search?q=", 0) == 0)
                return win::ProcessResult { win::ProcessStatus::Completed, 0,
                                            "{\"entries\":[{\"id\":\"AbCdEf123_-\",\"title\":\"Neon Coast\",\"channel\":\"Night Drive\","
                                            "\"duration\":238}]}",
                                            {}, {} };
            return win::ProcessResult { win::ProcessStatus::Completed, 0,
                                        "{\"entries\":[{\"id\":\"AbCdEf123_-\",\"title\":\"Neon Coast\",\"channel\":\"Night Drive\","
                                        "\"duration\":238},{\"id\":\"ZyXwVu987_-\",\"title\":\"Glass Lead\",\"channel\":\"Studio\","
                                        "\"duration\":75}]}",
                                        {}, {} };
        };
    }

    std::size_t calls()
    {
        const std::lock_guard lock(mutex);
        return requests.size();
    }

    std::size_t downloads()
    {
        const std::lock_guard lock(mutex);
        return static_cast<std::size_t>(std::count_if(requests.begin(), requests.end(), [](const auto& request) {
            return hasArgument(request, L"--extract-audio");
        }));
    }
};
// A fake sign-in browser. The test calls the callbacks of the last session of each mode, as the WebView2 view would.
struct FakeBrowser
{
    struct Session final : app::PrismBrowserSession
    {
        explicit Session(app::PrismBrowserMode mode) : mode(mode) {}
        juce::Component* view() noexcept override { return mode == app::PrismBrowserMode::SignIn ? &content : nullptr; }
        app::PrismBrowserMode mode;
        juce::Component content;
    };

    std::vector<app::PrismBrowserMode> modes;
    std::vector<std::filesystem::path> profiles;
    std::map<app::PrismBrowserMode, app::PrismBrowserCallbacks> callbacks;

    app::PrismYouTubeBrowser browser()
    {
        return [this](const std::filesystem::path& profile, app::PrismBrowserMode mode, app::PrismBrowserCallbacks session) {
            modes.push_back(mode);
            profiles.push_back(profile);
            callbacks[mode] = std::move(session);
            return std::make_unique<Session>(mode);
        };
    }
};

std::vector<win::BrowserCookie> browserCookies(bool signedIn)
{
    const auto later = static_cast<double>(juce::Time::currentTimeMillis() / 1000 + 86400);
    std::vector<win::BrowserCookie> cookies { { "www.youtube.com", "/", "PREF", "f6=40000000", true, false, false, later } };
    if (signedIn)
        cookies.push_back({ ".youtube.com", "/", "SAPISID", "test-sapisid-value", true, false, false, later });
    return cookies;
}

// Serves the synthetic release assets of the bundle folder by their trusted URL and a JPEG for each YouTube image URL.
// A held host waits for Cancel on tool downloads. The host never asserts on the worker thread.
struct FakeToolHost
{
    std::filesystem::path bundle;
    std::string jpeg;
    std::atomic<int> calls { 0 };
    std::atomic<int> thumbnailCalls { 0 };
    std::atomic<bool> hold { false };
    std::mutex mutex;
    std::vector<std::string> thumbnailUrls;

    FakeToolHost()
    {
        juce::Image image(juce::Image::RGB, 120, 90, true, juce::SoftwareImageType());
        image.clear(image.getBounds(), juce::Colours::orange);
        juce::MemoryOutputStream stream;
        REQUIRE(juce::JPEGImageFormat().writeImageToStream(image, stream));
        jpeg.assign(static_cast<const char*>(stream.getData()), stream.getDataSize());
    }

    app::PrismYouTubeHttpsTransport transport()
    {
        return [this](const app::PrismYouTubeHttpsRequest& request, const std::function<bool(std::string_view)>& sink,
                      const std::function<bool()>& cancelled) {
            if (request.url.rfind("https://i.ytimg.com/", 0) == 0)
            {
                ++thumbnailCalls;
                {
                    const std::lock_guard lock(mutex);
                    thumbnailUrls.push_back(request.url);
                }
                sink(jpeg);
                return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Ready, 200, {}, {} };
            }
            ++calls;
            if (hold)
            {
                request.contentLength(100);
                sink("fake");
                while (!cancelled())
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Cancelled, 0, {}, {} };
            }
            const auto asset = request.url.substr(request.url.find_last_of('/') + 1);
            std::ifstream stream(bundle / asset, std::ios::binary);
            const std::string bytes { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
            if (bytes.empty() || !sink(bytes))
                return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::NetworkError, 0, {}, "No asset." };
            return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Ready, 200, {}, {} };
        };
    }
};

// Installs the synthetic tool bundle before the panel opens, so the YouTube search is ready without a download.
void installReady(app::PrismController& prism, const std::filesystem::path& manifest, const std::filesystem::path& bundle,
                  const std::filesystem::path& cacheRoot)
{
    const app::PrismYouTubeToolProvisionRequest request { bundle, true };
    REQUIRE(app::provisionPrismYouTubeToolsFromLocalBundle(manifest, cacheRoot / "tools", request).status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    prism.open();
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.youtube.toolsReady; });
}

void searchUntilDone(app::PrismController& prism, const juce::String& query)
{
    prism.act({ ui::PrismActionKind::Search, query });
    const auto& model = prism.panel().model();
    REQUIRE(model.state == ui::PrismImportState::Importing);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
}
} // namespace

TEST_CASE("PRISM downloads the tools on the first search and imports the clicked result in one step")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    const auto cacheRoot = directory.path() / "cache";
    FakeYouTube youtube;
    FakeToolHost host;
    host.bundle = directory.path() / "bundle";

    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport());
    prism.open();
    const auto& model = prism.panel().model();
    REQUIRE(model.youtube.state == ui::PrismYouTubeState::Ready);
    CHECK(prism.panel().searchField().isVisible());
    CHECK_FALSE(model.youtube.toolsReady);

    // The first search downloads the tools and then runs that same search.
    prism.act({ ui::PrismActionKind::Search, "warm pad" });
    CHECK(model.state == ui::PrismImportState::Importing);
    CHECK(model.activity == "Downloading the YouTube tools");
    CHECK(prism.panel().cancelButton().isVisible());
    waitFor(prism, [&model] { return !model.youtube.results.empty() || model.state == ui::PrismImportState::Failed; });
    INFO(model.error);
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.toolsReady);
    CHECK(host.calls == 3);
    CHECK(std::filesystem::exists(cacheRoot / "tools" / "youtube-active.json"));
    REQUIRE(model.youtube.results.size() == 2);
    CHECK(youtube.caller != std::this_thread::get_id());
    CHECK(model.youtube.results[0].title == "Neon Coast");
    CHECK(model.youtube.results[0].detail == "Night Drive, 3:58");
    CHECK(model.youtube.results[0].source == "YouTube Music");
    CHECK(model.youtube.results[1].source == "YouTube");
    CHECK(prism.panel().importButton(1).isVisible());

    // The thumbnails load after the rows show. The search output has no image URL, so each URL comes from the video ID.
    waitFor(prism, [&prism] { return prism.panel().thumbnailImage(0).isValid() && prism.panel().thumbnailImage(1).isValid(); });
    CHECK(host.thumbnailCalls == 2);
    {
        const std::lock_guard lock(host.mutex);
        std::sort(host.thumbnailUrls.begin(), host.thumbnailUrls.end());
        CHECK(host.thumbnailUrls == std::vector<std::string> { "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault.jpg",
                                                              "https://i.ytimg.com/vi/ZyXwVu987_-/hqdefault.jpg" });
    }
    CHECK(prism.panel().resultRow(0).getBounds().contains(prism.panel().thumbnailView(0).getBounds()));
    CHECK(prism.panel().thumbnailImage(0).getWidth() <= 128);

    // Later searches use the verified tools and the cached thumbnails without a new download.
    searchUntilDone(prism, "warm pad");
    CHECK(host.calls == 3);
    REQUIRE(model.youtube.results.size() == 2);
    CHECK(model.youtube.results[0].thumbnail.isValid());
    CHECK(prism.panel().thumbnailImage(1).isValid());
    for (int index = 0; index < 10; ++index)
        prism.drain();
    CHECK(host.thumbnailCalls == 2);

    // Import uses the clicked row, not the selection.
    prism.act({ ui::PrismActionKind::SelectResult, "ZyXwVu987_-" });
    prism.act({ ui::PrismActionKind::ImportResult, "missing" });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.selectedId == "ZyXwVu987_-");
    CHECK(youtube.downloads() == 0);
    prism.act({ ui::PrismActionKind::ImportResult, "AbCdEf123_-" });
    CHECK(model.youtube.selectedId == "AbCdEf123_-");
    CHECK(model.activity == "Importing Neon Coast");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(youtube.downloads() == 1);
    CHECK(model.sourceName == "Neon Coast");
    CHECK(model.waveform.size() == 1024);
    REQUIRE_FALSE(model.recent.empty());
    CHECK(model.recent.front().id == model.sourceId);
    CHECK(model.youtube.results.empty());
    {
        const std::lock_guard lock(youtube.mutex);
        for (const auto& request : youtube.requests)
            CHECK(hasArgument(request, L"--no-cookies"));
    }

    // A cancelled search shows no stale results and no error.
    prism.act({ ui::PrismActionKind::Search, "slow pad" });
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.results.empty());
    CHECK(model.error.isEmpty());
    CHECK(model.sourceName == "Neon Coast");
}

TEST_CASE("PRISM drops a request when the tool download is cancelled and imports a pasted link after the download")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    const auto cacheRoot = directory.path() / "cache";
    FakeYouTube youtube;
    FakeToolHost host;
    host.bundle = directory.path() / "bundle";
    host.hold = true;

    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport());
    prism.open();
    const auto& model = prism.panel().model();

    // Cancel during the download drops the search, so no search process starts later.
    prism.act({ ui::PrismActionKind::Search, "warm pad" });
    REQUIRE(model.activity == "Downloading the YouTube tools");
    waitFor(prism, [&model] { return model.activityProgress == 0.04; });
    CHECK(model.activity == "Downloading yt-dlp");
    CHECK(model.activityDetail == "4 B / 100 B   4%");
    CHECK(prism.jobTray().model().current->progress == 0.04);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    CHECK(model.activity == "Cancelling");
    CHECK(model.activityProgress < 0);
    CHECK_FALSE(model.activityDetail.contains("4%"));
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.error.isEmpty());
    CHECK_FALSE(model.youtube.toolsReady);
    CHECK_FALSE(std::filesystem::exists(cacheRoot / "tools" / "youtube-active.json"));
    for (int index = 0; index < 10; ++index)
        prism.drain();
    CHECK(youtube.calls() == 0);
    CHECK(model.youtube.results.empty());

    // A link that is not a clean video link never goes to YouTube as search words.
    prism.act({ ui::PrismActionKind::Search, "https://www.youtube.com/playlist?list=PL123" });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.message == "Paste a link to one YouTube or YouTube Music video.");
    CHECK(model.youtube.results.empty());

    // A clean link shows one row at once, without the tools and without a search.
    prism.act({ ui::PrismActionKind::Search, "https://music.youtube.com/watch?v=AbCdEf123_-" });
    CHECK(model.state == ui::PrismImportState::Idle);
    REQUIRE(model.youtube.results.size() == 1);
    CHECK(model.youtube.results[0].title == "YouTube video AbCdEf123_-");
    CHECK(model.youtube.results[0].detail == "Pasted link");
    CHECK(model.youtube.results[0].source == "YouTube Music");
    CHECK(model.youtube.selectedId == "AbCdEf123_-");
    CHECK(youtube.downloads() == 0);
    // A held tool download does not stop the thumbnail of the link.
    waitFor(prism, [&prism] { return prism.panel().thumbnailImage(0).isValid(); });
    CHECK(host.thumbnailCalls == 1);

    // Import downloads the tools first and then imports that link.
    host.hold = false;
    prism.act({ ui::PrismActionKind::ImportResult, "AbCdEf123_-" });
    CHECK(model.activity == "Downloading the YouTube tools");
    waitFor(prism, [&model] { return model.sourceName.isNotEmpty() || model.state == ui::PrismImportState::Failed; });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.toolsReady);
    CHECK(model.sourceName == "YouTube video AbCdEf123_-");
    CHECK(youtube.downloads() == 1);
    CHECK(youtube.calls() == 1);
}

TEST_CASE("PRISM shows a YouTube Music song without a channel or duration")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    FakeYouTube youtube;
    ui::AppShell shell;
    prepare(shell);
    FakeToolHost host;
    app::PrismController prism(shell, directory.path() / "cache", manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport());
    installReady(prism, manifest, directory.path() / "bundle", directory.path() / "cache");
    const auto& model = prism.panel().model();

    searchUntilDone(prism, "flat song");
    INFO(model.error);
    REQUIRE(model.youtube.results.size() == 1);
    CHECK(model.youtube.results[0].title == "Flat Song");
    CHECK(model.youtube.results[0].detail == "Unknown channel");
    CHECK(model.youtube.results[0].source == "YouTube Music");
}

TEST_CASE("PRISM signs in to YouTube on its page when YouTube asks, imports again, and signs out")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    const auto cacheRoot = directory.path() / "cache";
    FakeYouTube youtube;
    youtube.askSignIn = true;
    FakeBrowser browser;
    ui::AppShell shell;
    prepare(shell);
    FakeToolHost host;
    app::PrismController prism(shell, cacheRoot, manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport(), browser.browser());
    installReady(prism, manifest, directory.path() / "bundle", cacheRoot);
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.youtube.account != ui::PrismYouTubeAccountState::Unknown; });
    CHECK(model.youtube.account == ui::PrismYouTubeAccountState::SignedOut);
    CHECK(prism.panel().accountLine().isVisible());
    CHECK(prism.panel().accountButton().getButtonText() == "Sign in to YouTube");

    // YouTube refuses the download without a sign-in, so the page asks for one.
    searchUntilDone(prism, "warm pad");
    prism.act({ ui::PrismActionKind::ImportResult, "AbCdEf123_-" });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "YouTube asks for a sign-in. Sign in to YouTube, then import again.");
    CHECK(model.youtube.signInNeeded);
    CHECK(prism.panel().accountButton().getButtonText() == "Sign in to YouTube");

    // Cancel closes the sign-in page and keeps the panel as it was.
    prism.act({ ui::PrismActionKind::SignIn, {} });
    REQUIRE(shell.page() == &prism.signInPage());
    REQUIRE(prism.signInPage().onCancel);
    prism.signInPage().onCancel();
    CHECK(shell.page() == &prism.panel());
    CHECK(model.youtube.message == "The YouTube sign-in was not completed.");
    CHECK(model.youtube.account == ui::PrismYouTubeAccountState::SignedOut);

    // The page shows the browser view. A page load without a sign-in saves nothing.
    youtube.askSignIn = true;
    prism.act({ ui::PrismActionKind::ImportResult, "AbCdEf123_-" });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SignIn, {} });
    REQUIRE(shell.page() == &prism.signInPage());
    CHECK(prism.signInPage().browser() != nullptr);
    CHECK(browser.modes.back() == app::PrismBrowserMode::SignIn);
    CHECK(browser.profiles.back() == cacheRoot / "youtube-signin-webview");
    CHECK(prism.signInPage().status() == ui::YouTubeSignInPage::startText);
    browser.callbacks[app::PrismBrowserMode::SignIn].cookies(browserCookies(false));
    for (int index = 0; index < 20; ++index)
        prism.drain();
    CHECK(shell.page() == &prism.signInPage());
    CHECK_FALSE(std::filesystem::exists(cacheRoot / "youtube-cookies.dat"));

    // An active sign-in is saved encrypted, the page closes, and the refused import runs again with a cookie copy.
    browser.callbacks[app::PrismBrowserMode::SignIn].cookies(browserCookies(true));
    waitFor(prism, [&shell, &prism] { return shell.page() == &prism.panel(); });
    CHECK(model.youtube.account == ui::PrismYouTubeAccountState::SignedIn);
    CHECK_FALSE(model.youtube.signInNeeded);
    CHECK(prism.panel().accountButton().getButtonText() == "Sign out");
    CHECK(prism.signInPage().browser() == nullptr);
    waitFor(prism, [&model] { return model.sourceName == "Neon Coast" && model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Idle);
    {
        const std::lock_guard lock(youtube.mutex);
        REQUIRE_FALSE(youtube.requests.empty());
        CHECK(hasArgument(youtube.requests.back(), L"--cookies"));
    }
    const auto stored = cacheRoot / "youtube-cookies.dat";
    REQUIRE(std::filesystem::exists(stored));
    {
        std::ifstream input(stored, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        CHECK(bytes.find("test-sapisid-value") == std::string::npos);
    }

    // Sign out deletes the saved sign-in and the cookies of the sign-in profile.
    prism.act({ ui::PrismActionKind::SignOut, {} });
    waitFor(prism, [&model] { return model.youtube.account == ui::PrismYouTubeAccountState::SignedOut; });
    CHECK(browser.modes.back() == app::PrismBrowserMode::Clear);
    CHECK_FALSE(std::filesystem::exists(stored));
    CHECK(prism.panel().accountButton().getButtonText() == "Sign in to YouTube");
}

TEST_CASE("PRISM ends a search that is cancelled in the runner queue and stays usable")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    FakeYouTube youtube;
    ui::AppShell shell;
    prepare(shell);
    FakeToolHost host;
    app::PrismController prism(shell, directory.path() / "cache", manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport());
    installReady(prism, manifest, directory.path() / "bundle", directory.path() / "cache");
    const auto& model = prism.panel().model();

    // Every worker runs a blocker, so the search stays in the queue until after Cancel.
    std::atomic<bool> release { false };
    for (std::size_t index = 0; index < prism.runner().workerCount(); ++index)
        REQUIRE(prism.runner().submit(app::PrismJobClass::Normal, [&release](const app::PrismJobCancellation&) {
            while (!release)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }) != 0);
    prism.act({ ui::PrismActionKind::Search, "warm pad" });
    REQUIRE(model.state == ui::PrismImportState::Importing);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    CHECK(model.activity == "Cancelling");
    prism.drain();
    CHECK(model.state == ui::PrismImportState::Importing);
    release = true;

    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.error.isEmpty());
    CHECK(model.youtube.results.empty());
    CHECK(youtube.calls() == 0);

    searchUntilDone(prism, "warm pad");
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.youtube.results.size() == 2);
}

TEST_CASE("PRISM shows a failure when the search process throws and stays usable")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto manifest = writeToolBundle(directory.path() / "release", directory.path() / "bundle");
    FakeYouTube youtube;
    ui::AppShell shell;
    prepare(shell);
    FakeToolHost host;
    app::PrismController prism(shell, directory.path() / "cache", manifest, youtube.runner(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               host.transport());
    installReady(prism, manifest, directory.path() / "bundle", directory.path() / "cache");
    const auto& model = prism.panel().model();

    youtube.throwOnSearch = true;
    searchUntilDone(prism, "warm pad");
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "The PRISM job stopped because of an error. Try again.");
    CHECK(prism.panel().errorBanner().isVisible());
    CHECK(model.youtube.results.empty());
    CHECK(prism.panel().searchButton().isEnabled());

    youtube.throwOnSearch = false;
    searchUntilDone(prism, "warm pad");
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.error.isEmpty());
    CHECK(model.youtube.results.size() == 2);
}

namespace
{
// A fake HTDemucs separator. It runs on the job worker, waits for Cancel while hold is set, and otherwise
// publishes six small cache files for the clip and returns them in prismStemNames order.
struct FakeSeparator
{
    std::mutex mutex;
    std::vector<app::PrismSeparationClip> clips;
    std::thread::id caller;
    std::atomic<bool> hold { false };
    std::atomic<bool> running { false };
    std::atomic<bool> sawCancel { false };
    std::atomic<bool> returned { false };
    app::PrismSeparationStatus failure { app::PrismSeparationStatus::Ready };
    std::string error;

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>& cancelled, const app::PrismProgress&) {
            {
                const std::lock_guard lock(mutex);
                clips.push_back(clip);
                caller = std::this_thread::get_id();
            }
            running = true;
            app::PrismSeparationResult result;
            while (hold && !cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (cancelled())
            {
                sawCancel = true;
                result.status = app::PrismSeparationStatus::Cancelled;
            }
            else if (failure != app::PrismSeparationStatus::Ready)
            {
                result.status = failure;
                result.error = error;
            }
            else
            {
                result.status = app::PrismSeparationStatus::Ready;
                const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
                    / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame));
                for (std::size_t index = 0; index < app::prismStemNames.size(); ++index)
                {
                    const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
                    if (!publishFakeStem(cache, folder / (name + ".wav"), name, result))
                        break;
                }
            }
            running = false;
            returned = true;
            return result;
        };
    }

    std::size_t calls()
    {
        const std::lock_guard lock(mutex);
        return clips.size();
    }
};

struct FakeAnalyzer
{
    std::mutex mutex;
    std::vector<app::PrismNoteAnalysisInput> inputs;
    std::thread::id caller;
    std::atomic<bool> hold { false };
    std::atomic<bool> running { false };
    std::atomic<bool> sawCancel { false };
    std::atomic<bool> silent { false };

    app::PrismNoteAnalyzer analyzer()
    {
        return [this](app::PrismCache&, std::string_view,
                      const app::PrismNoteAnalysisInput& input,
                      const std::function<bool()>& cancelled) {
            {
                const std::lock_guard lock(mutex);
                inputs.push_back(input);
                caller = std::this_thread::get_id();
            }
            running = true;
            while (hold && !cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            app::PrismNoteAnalysisResult result;
            result.status = cancelled()
                ? app::PrismNoteAnalysisStatus::Cancelled
                : app::PrismNoteAnalysisStatus::Ready;
            if (!cancelled()) {
                result.provider = "CPU";
                if (!silent)
                    result.notes.push_back({ 0.01, 0.04, 69, 440.0, 0.8F });
            } else {
                sawCancel = true;
            }
            running = false;
            return result;
        };
    }

    std::size_t calls()
    {
        const std::lock_guard lock(mutex);
        return inputs.size();
    }
};

TEST_CASE("PRISM fake separators reject failed cache writes instead of reporting Ready")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto clips = cache.root() / "sources" / std::string(64, 'a') / "clips";
    std::filesystem::create_directories(clips);
    std::ofstream(clips / "0-1200") << "file";
    FakeSeparator separator;
    const auto result = separator.separator()(cache, std::string(64, 'a'), { 0, 1200 }, [] { return false; }, {});
    INFO(result.error);
    CHECK(result.status == app::PrismSeparationStatus::IoError);
    CHECK(result.stems.empty());
    CHECK(result.error.find("create_directories failed (native ") != std::string::npos);
    CHECK(result.error.find((clips / "0-1200").u8string()) != std::string::npos);
}

// Imports the 0.1 s test WAV through the panel and waits until its waveform shows.
void importSource(app::PrismController& prism, const std::filesystem::path& source)
{
    prism.open();
    prism.act({ ui::PrismActionKind::DropFile, juce::String(source.wstring().c_str()) });
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.state == ui::PrismImportState::Idle);
}

// Marks a clip and selects Separate, as the user does after the clips are final.
void markAndSeparate(app::PrismController& prism, const juce::String& range)
{
    prism.act({ ui::PrismActionKind::MarkClip, range });
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
}

// Marks a clip with the waveform keyboard path: Right creates a clip from the start, and Return commits it. Then
// Separate starts the separation.
void markClipWithKeyboard(app::PrismController& prism)
{
    auto& waveform = prism.panel().waveformView();
    REQUIRE(waveform.getWantsKeyboardFocus());
    REQUIRE(waveform.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    REQUIRE(waveform.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(prism.panel().separateButton().isVisible());
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
}

// Waits for the source audio and marks a clip. The new clip plays once. A second Play clip stops it, reset clears
// the counts of the fake output, and Separate starts. Thus the test counts only the A/B audio after the mark.
void markWithAudition(app::PrismController& prism, const juce::String& range, const std::function<void()>& reset)
{
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.listen.canPlay; });
    prism.act({ ui::PrismActionKind::MarkClip, range });
    CHECK(model.listen.playing == ui::PrismListenState::Clip);
    prism.act({ ui::PrismActionKind::PlayClip, juce::String(static_cast<int>(model.selectedClip)) });
    CHECK(model.listen.playing == ui::PrismListenState::None);
    reset();
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
}
} // namespace

TEST_CASE("PRISM separates a marked clip on a worker, lists six cached stems, and selects one")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    CHECK(model.clipEnd == model.clipStart);
    CHECK_FALSE(prism.panel().stemChip(0).isVisible());

    // An empty clip or a clip past the end of the source starts no job.
    markAndSeparate(prism, "0-4801");
    markAndSeparate(prism, "2400-2400");
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(fake.calls() == 0);

    markClipWithKeyboard(prism);
    CHECK(model.state == ui::PrismImportState::Importing);
    CHECK(model.activity == "Separating 0:00.0 to 0:00.1");
    CHECK(model.clipStart == 0);
    CHECK(model.clipEnd == 4800);
    CHECK(prism.panel().cancelButton().isVisible());
    // The playhead and Seek work during the job, so the waveform keeps the keyboard focus.
    CHECK(prism.panel().waveformView().getWantsKeyboardFocus());
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(fake.caller != std::this_thread::get_id());
    REQUIRE(fake.calls() == 1);
    CHECK(fake.clips.front().startFrame == 0);
    CHECK(fake.clips.front().endFrame == 4800);

    REQUIRE(model.stems.size() == 6);
    CHECK(model.stems[0].name == "Drums");
    CHECK(model.stems[2].id == "other");
    CHECK(model.stems[5].name == "Piano");
    CHECK(model.selectedStem.isEmpty());
    CHECK(prism.selectedStemPath().empty());
    for (std::size_t index = 0; index < 6; ++index)
        CHECK(prism.panel().stemChip(index).isVisible());

    // One click selects a stem. It reads the cached file and runs no new separation.
    prism.panel().stemChip(1).clicked();
    CHECK(model.selectedStem == "bass");
    CHECK(prism.panel().stemChip(1).isSelected());
    CHECK(prism.selectedStemPath().filename() == "bass.wav");
    CHECK(std::filesystem::is_regular_file(prism.selectedStemPath()));
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK(prism.selectedStemPath().filename() == "vocals.wav");
    prism.act({ ui::PrismActionKind::SelectStem, "kazoo" });
    CHECK(model.selectedStem == "vocals");
    CHECK(fake.calls() == 1);

    // A new clip clears the old stems until its own separation ends.
    markAndSeparate(prism, "1200-3600");
    CHECK(model.stems.empty());
    CHECK(model.selectedStem.isEmpty());
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.stems.size() == 6);
    CHECK(fake.calls() == 2);
}

TEST_CASE("PRISM restores the note model and keeps the stems of both clips when the size changes")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    juce::PropertySet settings;
    settings.setValue("prism.noteModel", juce::var(0));
    FakeSeparator separator;
    FakeAnalyzer analyzer;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, separator.separator(), analyzer.analyzer());
    prism.useMatchSettings(settings);
    REQUIRE(prism.noteModel() == app::PrismNoteModel::Small);
    importSource(prism, source);
    const auto& model = prism.panel().model();
    const auto idle = [&] { return model.state != ui::PrismImportState::Importing; };
    for (const auto* range : { "0-1800", "2400-4800" }) {
        if (!model.clips.empty())
            prism.act({ ui::PrismActionKind::AddClip, {} });
        markAndSeparate(prism, range);
        waitFor(prism, idle);
        prism.act({ ui::PrismActionKind::SelectStem, "bass" });
        waitFor(prism, idle);
        REQUIRE_FALSE(model.notes.empty());
        CHECK(analyzer.inputs.back().model == app::PrismNoteModel::Small);
    }
    CHECK(app::prismNoteTerms(prism.noteModel()) == "https://huggingface.co/MuScriptor/muscriptor-small");
    const auto separatorCalls = [&separator] {
        const std::lock_guard lock(separator.mutex);
        return separator.clips.size();
    };
    const auto separations = separatorCalls();
    const auto analyses = analyzer.inputs.size();
    prism.selectNoteModel(2);
    CHECK(settings.getIntValue("prism.noteModel") == 2);
    CHECK(model.pendingClips == 0);
    waitFor(prism, idle);
    CHECK(separatorCalls() == separations);
    REQUIRE(analyzer.inputs.size() == analyses + 1);
    CHECK(analyzer.inputs.back().model == app::PrismNoteModel::Large);
    CHECK_FALSE(model.notes.empty());
    // The other clip keeps its stem but finds no notes until the user selects it or changes the size.
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.notes.empty());
    CHECK(model.clipEnd == 1800);
    CHECK(model.selectedStem == "bass");
    CHECK(analyzer.inputs.size() == analyses + 1);
    prism.selectNoteModel(0);
    CHECK(settings.getValue("prism.noteModel") == "0");
    waitFor(prism, idle);
    CHECK(separatorCalls() == separations);
    CHECK(analyzer.inputs.back().model == app::PrismNoteModel::Small);
    CHECK_FALSE(model.notes.empty());
}

TEST_CASE("PRISM analyzes one selected cached stem, shows its notes, and clears stale note work")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator separator;
    FakeAnalyzer analyzer;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(
        shell, directory.path() / "cache", {}, {},
        separator.separator(), analyzer.analyzer());
    importSource(prism, source);
    markAndSeparate(prism, "2400-4800");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.notesState == ui::PrismNotesState::None);

    analyzer.hold = true;
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    CHECK(model.selectedStem == "bass");
    CHECK(model.activity == "Preparing MuScriptor Large for BASS");
    waitFor(prism, [&analyzer] { return analyzer.running.load(); });
    CHECK(prism.panel().activityProgressBar().isIndeterminate());
    CHECK(prism.jobTray().currentProgressBar().isIndeterminate());
    const auto started = model.activityElapsed;
    REQUIRE(started.isNotEmpty());
    waitFor(prism, [&] { return model.activityElapsed != started; }, std::chrono::seconds(5));
    CHECK(prism.jobTray().currentRow().model().statusText == model.activityElapsed);
    CHECK(analyzer.caller != std::this_thread::get_id());
    CHECK(analyzer.inputs.front().stemPath == prism.selectedStemPath());
    const auto report = analyzer.inputs.front().progress;
    REQUIRE(report);
    report({ "Downloading MuScriptor Large", -1.0, app::PrismTransfer { 2732821068ULL, 5465642136ULL } });
    waitFor(prism, [&] { return model.activityProgress == 0.5; });
    CHECK(model.activity == "Downloading MuScriptor Large");
    CHECK(prism.panel().notesCaption().getText() == "Downloading MuScriptor Large.");
    CHECK(model.activityDetail == "2.73 GB / 5.47 GB   50%");
    CHECK_FALSE(prism.panel().activityProgressBar().isIndeterminate());
    CHECK_FALSE(prism.jobTray().currentProgressBar().isIndeterminate());
    CHECK(prism.jobTray().model().current->title == model.activity);
    CHECK(prism.jobTray().model().current->detail == model.activityDetail);
    std::this_thread::sleep_for(std::chrono::milliseconds(510));
    report({ "Downloading MuScriptor Large", -1.0, app::PrismTransfer { 2733821068ULL, 5465642136ULL } });
    waitFor(prism, [&] { return model.activityDetail.contains("MB/s"); });
    waitFor(prism, [&] { return !model.activityDetail.contains("/s"); }, std::chrono::seconds(4));
    report({ "Downloading a package", -1.0, app::PrismTransfer { 2000, 0 } });
    waitFor(prism, [&] { return model.activity == "Downloading a package"; });
    CHECK(model.activityDetail == "2.0 kB received");
    CHECK(prism.panel().activityProgressBar().isIndeterminate());
    report({ "Verifying MuScriptor Large" });
    waitFor(prism, [&] { return model.activity == "Verifying MuScriptor Large"; });
    CHECK_FALSE(model.activityDetail.contains("received"));
    report({ "Finding notes in BASS with MuScriptor Large" });
    waitFor(prism, [&] { return model.activity == "Finding notes in BASS with MuScriptor Large"; });
    CHECK(prism.panel().notesCaption().getText() == "Finding notes in BASS with MuScriptor Large.");
    prism.act({ ui::PrismActionKind::Cancel, {} });
    report({ "Late download", -1.0, app::PrismTransfer { 1, 2 } });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(analyzer.sawCancel);
    CHECK(model.activityElapsed.isEmpty());
    CHECK_FALSE(prism.panel().activityProgressBar().isIndeterminate());
    CHECK_FALSE(prism.jobTray().currentProgressBar().isIndeterminate());
    CHECK(prism.noteAnalysis().status == app::PrismNoteAnalysisStatus::Cancelled);
    CHECK(model.notesState == ui::PrismNotesState::Stopped);
    CHECK(model.notes.empty());
    CHECK(prism.panel().notesCaption().getText() == "Note analysis stopped. Select Bass again to find the notes.");

    analyzer.hold = false;
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK(model.notesState == ui::PrismNotesState::Running);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    REQUIRE(prism.noteAnalysis().status == app::PrismNoteAnalysisStatus::Ready);
    REQUIRE(prism.noteAnalysis().notes.size() == 1);
    CHECK(prism.noteAnalysis().notes.front().midiNote == 69);
    REQUIRE(model.notesState == ui::PrismNotesState::Ready);
    REQUIRE(model.notes.size() == 1);
    CHECK(model.notes.front().midiNote == 69);
    CHECK(model.notes.front().frequencyHz == doctest::Approx(440.0));
    // Note times are positions in the source: the clip starts at 0.05 s.
    CHECK(model.notes.front().startSeconds == doctest::Approx(0.06));
    CHECK(model.notes.front().endSeconds == doctest::Approx(0.09));
    CHECK(prism.panel().noteLine(0).getText() == "A4, 440.0 Hz, 0:00.06 to 0:00.09");
    CHECK(separator.calls() == 1);
    CHECK(analyzer.calls() == 2);

    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK(analyzer.calls() == 2);
    CHECK(model.notes.size() == 1);

    // A stem with no notes shows the warning, not the notes of the last stem.
    analyzer.silent = true;
    prism.act({ ui::PrismActionKind::SelectStem, "other" });
    CHECK(model.notes.empty());
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(model.notes.empty());
    CHECK(prism.panel().noNotesBanner().isVisible());

    // A new clip clears the stems and the notes of the old clip.
    analyzer.silent = false;
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.notes.size() == 1);
    markAndSeparate(prism, "0-2400");
    CHECK(model.notesState == ui::PrismNotesState::None);
    CHECK(model.notes.empty());
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.selectedStem.isEmpty());
    CHECK(model.notes.empty());
    CHECK_FALSE(prism.panel().noteLine(0).isVisible());
}

TEST_CASE("PRISM cancels a running separation, shows a separation error, and stops the job on close")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator fake;

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator());
        importSource(prism, source);
        const auto& model = prism.panel().model();

        fake.hold = true;
        markAndSeparate(prism, "1200-3600");
        waitFor(prism, [&fake] { return fake.running.load(); });
        prism.act({ ui::PrismActionKind::Cancel, {} });
        CHECK(model.activity == "Cancelling");
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
        CHECK(fake.sawCancel);
        CHECK(model.state == ui::PrismImportState::Idle);
        CHECK(model.error.isEmpty());
        CHECK(model.stems.empty());
        CHECK(model.clipStart == 1200);
        CHECK(model.clipEnd == 3600);

        fake.hold = false;
        fake.failure = app::PrismSeparationStatus::ModelUnavailable;
        markAndSeparate(prism, "1200-3600");
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
        CHECK(model.state == ui::PrismImportState::Failed);
        CHECK(model.error
              == "The separation model did not download. Select Separate stems to try again.");
        CHECK(prism.panel().errorBanner().isVisible());
        CHECK(model.stems.empty());

        // A blocked download names the file and the server, and Separate tries again.
        fake.error = "DeFormer needs numpy.whl. files.pythonhosted.org refused the secure connection.";
        prism.act({ ui::PrismActionKind::SeparateClips, {} });
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
        CHECK(model.error == "The separation model did not download. DeFormer needs numpy.whl. "
                             "files.pythonhosted.org refused the secure connection. Select Separate stems to try again.");
        CHECK(model.pendingClips == 1);
        CHECK(prism.panel().separateButton().isVisible());
        fake.failure = app::PrismSeparationStatus::Ready;
        prism.act({ ui::PrismActionKind::SeparateClips, {} });
        waitFor(prism, [&model] { return !model.stems.empty() && model.state != ui::PrismImportState::Importing; });
        CHECK(model.error.isEmpty());
        CHECK(model.pendingClips == 0);

        // Destruction with a running separation cancels it and waits for the worker.
        fake.failure = app::PrismSeparationStatus::Ready;
        fake.hold = true;
        fake.sawCancel = false;
        fake.returned = false;
        markAndSeparate(prism, "0-2400");
        CHECK(model.error.isEmpty());
        waitFor(prism, [&fake] { return fake.running.load(); });
    }
    CHECK(fake.sawCancel);
    CHECK(fake.returned);
    CHECK_FALSE(fake.running);
}

TEST_CASE("PRISM shows an error for a marked clip when separation is not available")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache");
    importSource(prism, source);
    markAndSeparate(prism, "0-2400");
    const auto& model = prism.panel().model();
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "Stem separation is not available in this build of Solstice.");
    CHECK(model.stems.empty());
}

TEST_CASE("PRISM shows the active job and the last result in the shell tray while the panel is closed")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    auto& tray = prism.jobTray();
    const auto& trayModel = tray.model();
    // The panel shows the import, so the tray stays out of the shell.
    CHECK(shell.jobTray() == nullptr);
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->title == "Importing lead.wav");
    CHECK(trayModel.last->state == ui::PrismJobState::Done);

    fake.hold = true;
    markAndSeparate(prism, "1200-3600");
    waitFor(prism, [&fake] { return fake.running.load(); });
    CHECK(shell.prismJobBadge().isVisible());
    CHECK(shell.prismJobBadge().text() == "1");

    // Leaving and opening the PRISM page keep the job. The tray shows only while another page shows.
    leave(shell);
    CHECK(shell.page() != &prism.panel());
    REQUIRE(shell.jobTray() == &tray);
    CHECK(tray.isVisible());
    CHECK(tray.getY() >= shell.topBarHeight(shell.canvas().getWidth()));
    REQUIRE(trayModel.current.has_value());
    const auto firstJob = trayModel.current->id;
    CHECK(trayModel.current->title == "Separating 0:00.0 to 0:00.1");
    CHECK(trayModel.current->state == ui::PrismJobState::Running);
    CHECK(tray.cancelButton().isVisible());
    CHECK(tray.cancelButton().isEnabled());
    prism.open();
    CHECK(shell.jobTray() == nullptr);
    CHECK(model.state == ui::PrismImportState::Importing);
    leave(shell);
    CHECK(shell.jobTray() == &tray);
    prism.drain();
    CHECK(fake.running);
    CHECK_FALSE(fake.sawCancel);

    // A Cancel for another job ID does nothing. The tray Cancel stops its own job through the panel action.
    prism.act({ ui::PrismActionKind::Cancel, firstJob + "0" });
    prism.drain();
    CHECK_FALSE(fake.sawCancel);
    CHECK(trayModel.current->state == ui::PrismJobState::Running);
    tray.cancelButton().onClick();
    CHECK(trayModel.current.has_value());
    CHECK(trayModel.current->state == ui::PrismJobState::Cancelling);
    CHECK_FALSE(tray.cancelButton().isEnabled());
    CHECK(model.activity == "Cancelling");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(fake.sawCancel);
    CHECK_FALSE(trayModel.current.has_value());
    CHECK_FALSE(shell.prismJobBadge().isVisible());
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->title == "Separating 0:00.0 to 0:00.1");
    CHECK(trayModel.last->state == ui::PrismJobState::Stopped);
    CHECK(shell.jobTray() == &tray);
    CHECK(tray.lastRow().isVisible());

    // A job that ends on another page shows its result in the tray. A late Cancel of the old job does not stop
    // the new one, and the close button hides the tray until the next job starts.
    fake.sawCancel = false;
    markAndSeparate(prism, "1200-3600");
    waitFor(prism, [&fake] { return fake.running.load(); });
    REQUIRE(trayModel.current.has_value());
    CHECK(trayModel.current->id != firstJob);
    prism.act({ ui::PrismActionKind::Cancel, firstJob });
    prism.act({ ui::PrismActionKind::CloseJobs, {} });
    CHECK(shell.jobTray() == nullptr);
    CHECK(shell.prismJobBadge().isVisible());
    fake.hold = false;
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK_FALSE(fake.sawCancel);
    CHECK(model.stems.size() == 6);
    CHECK(shell.page() != &prism.panel());
    REQUIRE(shell.jobTray() == &tray);
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->state == ui::PrismJobState::Done);
    CHECK(trayModel.last->detail == "Open PRISM to see the result.");
    CHECK_FALSE(shell.prismJobBadge().isVisible());

    // A failure shows its reason in the tray.
    fake.failure = app::PrismSeparationStatus::ModelUnavailable;
    markAndSeparate(prism, "0-2400");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->state == ui::PrismJobState::Failed);
    CHECK(trayModel.last->detail == model.error);
}

TEST_CASE("PRISM accepts a marked clip of four seconds and refuses a longer clip")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "phrase.wav";
    writeWav(source, 5 * 48000);
    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    REQUIRE(model.frameCount == 5 * 48000);

    markAndSeparate(prism, "1000-193001");
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.clipEnd == model.clipStart);
    markAndSeparate(prism, "1000-193000");
    CHECK(model.state == ui::PrismImportState::Importing);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.stems.size() == 6);
    CHECK(fake.calls() == 1);
}
namespace
{
namespace preset = solstice::preset;

std::string fileBytes(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

std::string presetValue(
    const preset::PresetDocument& document,
    const std::string& field)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if(
        parameters.begin(),
        parameters.end(),
        [&](const auto& parameter) { return parameter.id == field; });
    return found == parameters.end()
        ? std::string()
        : found->value.value;
}

std::shared_ptr<const preset::PresetDocument> initPreset()
{
    auto parsed = preset::parse(preset::emitInitMpe("00000000000000000000000000006801"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> filterPreset(double cutoff)
{
    auto parsed = preset::parse(preset::emitInitMpe("00000000000000000000000000006801"));
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    for (const auto& [field, value] : { std::pair<std::string, std::string> { "Filter 1 Enabled", "1.0" },
                                        std::pair<std::string, std::string> { "Filter 1 Cutoff", std::to_string(cutoff) } })
    {
        const auto planned = preset::planParamValue(*document, field, value);
        REQUIRE(planned.valid());
        const auto applied = preset::apply(*document, planned.plan);
        REQUIRE(applied.valid());
        document = applied.document;
    }
    return document;
}

std::shared_ptr<const preset::PresetDocument> releasePreset(double cutoff, double release)
{
    auto document = filterPreset(cutoff);
    const auto planned = preset::planParamValue(*document, "Amp Envelope Release", std::to_string(release));
    REQUIRE(planned.valid());
    const auto applied = preset::apply(*document, planned.plan);
    REQUIRE(applied.valid());
    return applied.document;
}

std::shared_ptr<const preset::PresetDocument> levelPreset(double level)
{
    auto document = initPreset();
    const auto planned = preset::planParamValue(
        *document, "Source 1 Level", std::to_string(level));
    REQUIRE(planned.valid());
    const auto applied = preset::apply(*document, planned.plan);
    REQUIRE(applied.valid());
    return applied.document;
}

std::shared_ptr<const preset::PresetDocument> noActiveFields()
{
    auto document = initPreset();
    for (std::size_t index = 1; index <= 6; ++index) {
        const auto planned = preset::planParamValue(
            *document,
            "Source " + std::to_string(index) + " Enabled",
            "0.0");
        REQUIRE(planned.valid());
        const auto applied = preset::apply(*document, planned.plan);
        REQUIRE(applied.valid());
        document = applied.document;
    }
    return document;
}

std::shared_ptr<const preset::PresetDocument> withoutLevel(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    const auto bytes = *document->bytes();
    const auto field = bytes.find(
        "<PARAM id=\"Source 1 Level\"");
    REQUIRE(field != std::string::npos);
    auto start = bytes.rfind('\n', field);
    start = start == std::string::npos ? 0 : start + 1;
    const auto end = bytes.find('\n', field);
    REQUIRE(end != std::string::npos);
    auto partial = bytes;
    partial.erase(start, end - start + 1);
    const auto parsed = preset::parse(std::move(partial));
    REQUIRE(parsed.document != nullptr);
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> withoutCutoff(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    const auto bytes = *document->bytes();
    const auto field = bytes.find(
        "<PARAM id=\"Filter 1 Cutoff\"");
    REQUIRE(field != std::string::npos);
    auto start = bytes.rfind('\n', field);
    start = start == std::string::npos ? 0 : start + 1;
    const auto end = bytes.find('\n', field);
    REQUIRE(end != std::string::npos);
    auto partial = bytes;
    partial.erase(start, end - start + 1);
    const auto parsed = preset::parse(std::move(partial));
    REQUIRE(parsed.document != nullptr);
    return parsed.document;
}

// Encodes interleaved stereo audio as WAV bytes for a fake stem.
std::string wavBytes(const app::PrismRenderAudio& audio)
{
    std::vector<float> left(audio.frames);
    std::vector<float> right(audio.frames);
    for (std::size_t frame = 0; frame < audio.frames; ++frame)
    {
        left[frame] = audio.samples[frame * 2];
        right[frame] = audio.samples[frame * 2 + 1];
    }
    juce::MemoryBlock block;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(block, false);
        juce::AudioFormatWriterOptions options;
        options = options.withSampleRate(audio.sampleRate).withNumChannels(2).withBitsPerSample(24);
        std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
        REQUIRE(writer != nullptr);
        const float* channels[] { left.data(), right.data() };
        REQUIRE(writer->writeFromFloatArrays(channels, 2, static_cast<int>(audio.frames)));
    }
    return { static_cast<const char*>(block.getData()), block.getSize() };
}

// The synthetic end-to-end flow. The six stems hold one note rendered from a preset with Filter 1 Cutoff at 0.62.
// The analyzer reports that note. The editor preset starts at 0.25.
struct MatchFlow
{
    static constexpr std::size_t frames { 57600 };
    std::vector<app::PrismNote> notes { { 0.10, 0.80, 60, 261.6256, 0.95F } };
    std::string stem;
    std::shared_ptr<const preset::PresetDocument> live;
    std::string liveBytes;
    std::atomic<std::uint64_t> generation { 1 };
    std::atomic<std::size_t> renders { 0 };
    std::atomic<std::size_t> analyses { 0 };
    std::atomic<bool> hold { false };
    std::atomic<bool> editDuringRender { false };
    std::atomic<bool> failRender { false };
    std::atomic<bool> renderFailed { false };
    std::mutex renderedMutex;
    std::string lastRendered;
    const preset::PresetDocument* lastDocument = nullptr;
    app::PrismRenderRequest lastRequest;
    // renders counts each request. engineRenders counts only the requests that the cache did not have.
    std::atomic<std::size_t> engineRenders { 0 };
    std::mutex cacheMutex;
    std::map<std::string, app::PrismRenderAudio> renderCache;

    MatchFlow() : MatchFlow(filterPreset(0.25), filterPreset(0.62)) {}

    MatchFlow(
        std::shared_ptr<const preset::PresetDocument> starting,
        const std::shared_ptr<const preset::PresetDocument>& target,
        std::vector<app::PrismNote> clipNotes = { { 0.10, 0.80, 60, 261.6256, 0.95F } })
        : notes(std::move(clipNotes)), live(std::move(starting)), liveBytes(*live->bytes())
    {
        const auto reference = app::renderPrismNotes(
            *target, {notes, 0, 48000, frames}, {});
        REQUIRE(reference.ok());
        stem = wavBytes(reference);
    }

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>&, const app::PrismProgress&) {
            app::PrismSeparationResult result;
            result.status = app::PrismSeparationStatus::Ready;
            const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
                / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame));
            for (std::size_t index = 0; index < app::prismStemNames.size(); ++index)
            {
                const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
                if (!publishFakeStem(cache, folder / (name + ".wav"), stem, result))
                    break;
            }
            return result;
        };
    }

    app::PrismNoteAnalyzer analyzer()
    {
        return [this](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput&,
                      const std::function<bool()>&) {
            ++analyses;
            app::PrismNoteAnalysisResult result;
            result.status = app::PrismNoteAnalysisStatus::Ready;
            result.notes = notes;
            return result;
        };
    }

    app::PrismPresetSource presetSource()
    {
        return [this] { return app::PrismStartingPreset { live, generation.load() }; };
    }

    app::PrismCandidateRenderer renderer()
    {
        return [this](const preset::PresetDocument& document, const app::PrismRenderRequest& request,
                      const std::function<bool()>& cancelled) {
            ++renders;
            while (hold && !cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            // The user edits the editor preset while the first render runs.
            if (editDuringRender.exchange(false))
                ++generation;
            {
                const std::scoped_lock lock(renderedMutex);
                lastRendered = *document.bytes();
                lastDocument = &document;
                lastRequest = request;
            }
            if (failRender) {
                renderFailed = true;
                return app::PrismRenderAudio { {}, {}, {}, {}, "The test renderer failed." };
            }
            // The same document bytes and request give the same audio bytes, so a repeated search reads the cache.
            const auto key = renderKey(document, request);
            {
                const std::scoped_lock lock(cacheMutex);
                if (const auto found = renderCache.find(key); found != renderCache.end())
                    return cancelled() ? app::PrismRenderAudio { {}, {}, {}, {}, "cancelled" } : found->second;
            }
            ++engineRenders;
            auto audio = app::renderPrismNotes(document, request, cancelled);
            if (audio.ok()) {
                const std::scoped_lock lock(cacheMutex);
                renderCache.emplace(key, audio);
            }
            return audio;
        };
    }

    static std::string renderKey(const preset::PresetDocument& document, const app::PrismRenderRequest& request)
    {
        auto key = *document.bytes();
        const auto append = [&key](const auto& value) {
            key.append(reinterpret_cast<const char*>(&value), sizeof(value));
        };
        append(document.bytes()->size());
        append(request.notes.size());
        append(request.seed);
        append(request.sampleRate);
        append(request.frames);
        append(request.velocity);
        for (const auto& note : request.notes) {
            append(note.startSeconds);
            append(note.endSeconds);
            append(note.midiNote);
            append(note.frequencyHz);
            append(note.confidence);
        }
        return key;
    }

    // Existing lifecycle tests use the bounded matcher as an explicit test double.
    app::PrismJointMatchers matchers()
    {
        return {
            [](const app::PrismFieldMatchRequest& request,
               const std::vector<std::filesystem::path>&,
               const app::PrismCandidateRenderer& render,
               const std::function<bool()>& current,
               const std::function<bool()>& cancelled,
               const app::PrismMatchProgress&)
                -> std::optional<app::PrismFieldMatchResult> {
                return app::runPrismFieldMatch(request, render, current, cancelled);
            },
            [](const app::PrismPairMatchRequest& request,
               const std::vector<std::filesystem::path>&,
               const app::PrismCandidateRenderer& render,
               const std::function<bool()>& current,
               const std::function<bool()>& cancelled,
               const app::PrismMatchProgress&)
                -> std::optional<app::PrismPairMatchResult> {
                return app::runPrismPairMatch(request, render, current, cancelled);
            }
        };
    }
};

struct LevelMatchFlow : MatchFlow
{
    LevelMatchFlow()
        : MatchFlow(
              withoutCutoff(levelPreset(0.25)),
              withoutCutoff(levelPreset(0.62))) {}
};

// The stems hold a note with Filter 1 Cutoff at 0.60 and Amp Envelope Release at 0.11. The editor preset starts at
// 0.25 and 0.01. The clip has 0.75 s after the note, so the match searches Cut and R.
struct ReleaseMatchFlow : MatchFlow
{
    ReleaseMatchFlow()
        : MatchFlow(releasePreset(0.25, 0.01), releasePreset(0.60, 0.11),
                    { { 0.10, 0.45, 60, 261.6256, 0.95F } }) {}
};

struct MissingLevelMatchFlow : MatchFlow
{
    MissingLevelMatchFlow()
        : MatchFlow(
              withoutLevel(filterPreset(0.25)),
              withoutLevel(filterPreset(0.62))) {}
};

void startMatch(app::PrismController& prism)
{
    const auto& model = prism.panel().model();
    waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.canStartMatch);
    CHECK(model.activeMatchRun == 0);
    prism.act({ ui::PrismActionKind::StartMatch, {} });
}

void waitForMatch(app::PrismController& prism, const std::chrono::seconds deadlineLength = std::chrono::seconds(30))
{
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] {
        return model.error.isNotEmpty()
            || (model.state != ui::PrismImportState::Importing && model.match.state != ui::PrismMatchState::None);
    }, deadlineLength);
    INFO(model.error);
    REQUIRE(model.error.isEmpty());
}

bool sameAudio(const app::PrismRenderAudio& left, const app::PrismRenderAudio& right)
{
    return left.error == right.error && left.sampleRate == right.sampleRate && left.channels == right.channels
        && left.frames == right.frames && left.samples.size() == right.samples.size()
        && std::memcmp(left.samples.data(), right.samples.data(), left.samples.size() * sizeof(float)) == 0;
}

app::PrismPairMatchResult nativeSnapshot(const std::shared_ptr<const preset::PresetDocument>& candidate)
{
    app::PrismPairMatchResult result;
    result.status = app::PrismFieldMatchStatus::NoImprovement;
    result.before = result.after = {true, 0.1, 90};
    result.startingDocument = result.candidateDocument = candidate;
    return result;
}

} // namespace

// The match flows replay a render from their cache when the document bytes and the request are the same.
TEST_CASE("The PRISM render gives the same audio bytes for the same document and request")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto first = releasePreset(0.25, 0.01);
    const auto second = releasePreset(0.60, 0.11);
    const app::PrismRenderRequest low { { { 0.10, 0.45, 60, 261.6256, 0.95F } }, 0, 48000, MatchFlow::frames };
    const app::PrismRenderRequest high { { { 0.20, 0.50, 67, 391.9954, 0.95F } }, 0, 48000, MatchFlow::frames };
    const auto lowFirst = app::renderPrismNotes(*first, low, {});
    const auto highSecond = app::renderPrismNotes(*second, high, {});
    REQUIRE(lowFirst.ok());
    REQUIRE(highSecond.ok());

    // Other renders run between the two renders of each input, and one render runs on another thread.
    const auto lowSecond = app::renderPrismNotes(*second, low, {});
    REQUIRE(lowSecond.ok());
    CHECK_FALSE(sameAudio(lowFirst, lowSecond));
    app::PrismRenderAudio lowFirstAgain;
    std::thread([&] { lowFirstAgain = app::renderPrismNotes(*first, low, {}); }).join();
    const auto highSecondAgain = app::renderPrismNotes(*second, high, {});
    CHECK(sameAudio(lowFirst, lowFirstAgain));
    CHECK(sameAudio(highSecond, highSecondAgain));

    // A separate parse of the same bytes gives the same audio.
    const auto parsed = preset::parse(std::string(*first->bytes()));
    REQUIRE(parsed.document != nullptr);
    CHECK(sameAudio(lowFirst, app::renderPrismNotes(*parsed.document, low, {})));
}

TEST_CASE("PRISM reopens an edited legacy Factory candidate with a silent Amp Envelope self-route")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    auto bytes = *filterPreset(0.25)->bytes();
    bytes.replace(bytes.find("2.0.11"), 6, "2.0.6");
    const std::string route =
        R"(<CONNECTION source="Amp Envelope:0" dest="Amp Envelope:0" weight="0.0" unknown="keep">)"
        R"(<CURVE_STATE><NODE x="0" y="0" coef="0"/><NODE x="1" y="1"/></CURVE_STATE></CONNECTION>)";
    bytes.insert(bytes.find("<CONNECTION "), route);
    const auto original = preset::parse(bytes);
    REQUIRE(original.document);
    const auto upgraded = preset::upgradeTo2011(*original.document);
    REQUIRE(upgraded.valid());
    const auto edit = preset::planParamValue(*upgraded.document, "Filter 1 Cutoff", "0.65");
    REQUIRE(edit.valid());
    const auto edited = preset::apply(*upgraded.document, edit.plan);
    REQUIRE(edited.valid());
    const auto& candidate = edited.document;
    REQUIRE_FALSE(candidate->connections().empty());
    REQUIRE(candidate->connections().front().inherited);
    const app::PrismRenderRequest request { { { 0.10, 0.45, 60, 261.6256, 0.95F } }, 0, 48000, 24000 };
    const auto preview = app::renderPrismNotes(*candidate, request, {});
    REQUIRE_MESSAGE(preview.ok(), preview.error);
    const auto before = app::renderPrismNotes(*upgraded.document, request, {});
    REQUIRE_MESSAGE(before.ok(), before.error);
    CHECK_FALSE(sameAudio(preview, before));
    const auto direct = preset::parse(*candidate->bytes());
    REQUIRE(direct.valid());
    CHECK(sameAudio(preview, app::renderPrismNotes(*direct.document, request, {})));

    const auto target = directory.path() / "My presets" / "Legacy PRISM.equatorpreset";
    const auto saved = app::saveCandidateAs(candidate, directory.path() / "Factory", target,
                                             { candidate->tags().value, candidate->description().value });
    REQUIRE_MESSAGE(saved.ok, saved.error);
    const auto reopened = preset::parse(fileBytes(target));
    REQUIRE(reopened.valid());
    CHECK(reopened.document->version().value == "2.0.11");
    CHECK(reopened.document->uuid().value != candidate->uuid().value);
    CHECK(reopened.document->bytes()->find(route) != std::string::npos);
    REQUIRE_FALSE(reopened.document->connections().empty());
    CHECK_FALSE(reopened.document->connections().front().inherited);
    CHECK(*original.document->bytes() == bytes);
    const auto replay = app::renderPrismNotes(*reopened.document, request, {});
    REQUIRE_MESSAGE(replay.ok(), replay.error);
    CHECK(sameAudio(preview, replay));
}

TEST_CASE("PRISM scratch probe seeds Noise but production keeps its fixed stream")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto parsed = preset::parse(preset::emitInitMpe("0123456789abcdef0123456789abcdef"));
    REQUIRE(parsed.valid());
    const auto planned = preset::planSourceType(*parsed.document, 1, preset::SourceType::Noise);
    REQUIRE(planned.valid());
    const auto applied = preset::apply(*parsed.document, planned.plan);
    REQUIRE(applied.valid());
    app::PrismRenderRequest request { { { 0.10, 0.45, 60, 261.6256, 0.95F } }, 7, 48000, 24000 };
    const auto production = app::renderPrismNotes(*applied.document, request, {});
    const auto first = app::renderPrismNotesSeeded(*applied.document, request, {});
    const auto repeat = app::renderPrismNotesSeeded(*applied.document, request, {});
    REQUIRE(production.ok());
    REQUIRE(first.ok());
    REQUIRE(repeat.ok());
    CHECK(sameAudio(first, repeat));
    const auto saved = preset::parse(std::string(*applied.document->bytes()));
    REQUIRE(saved.valid());
    CHECK(sameAudio(first, app::renderPrismNotesSeeded(*saved.document, request, {})));
    request.seed = 8;
    CHECK(sameAudio(production, app::renderPrismNotes(*applied.document, request, {})));
    request.seed = 0;
    CHECK(sameAudio(production, app::renderPrismNotesSeeded(*applied.document, request, {})));
    request.seed = 8;
    const auto different = app::renderPrismNotesSeeded(*applied.document, request, {});
    REQUIRE(different.ok());
    CHECK_FALSE(sameAudio(first, different));
}

TEST_CASE("PRISM scratch wavetable position and filter drive change native audio and replay saved bytes")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    auto document = initPreset();
    const auto table = preset::planWavetableChoice(*document, 1, "scratch-morph", std::nullopt);
    REQUIRE(table.valid());
    const auto chosen = preset::apply(*document, table.plan);
    REQUIRE(chosen.valid());
    document = chosen.document;
    const auto set = [](const auto& source, const std::string& field, const std::string& value)
    {
        const auto planned = preset::planParamValue(*source, field, value);
        REQUIRE(planned.valid());
        const auto applied = preset::apply(*source, planned.plan);
        REQUIRE(applied.valid());
        return applied.document;
    };
    document = set(document, "Source 1 Wavetable Morph", "1.0");
    const auto low = set(document, "Source 1 Wavetable Position", "0.0");
    const auto high = set(document, "Source 1 Wavetable Position", "1.0");
    const app::PrismRenderRequest request { { { 0.10, 0.45, 60, 261.6256, 0.95F } }, 0, 48000, 24000 };
    const auto lowAudio = app::renderPrismNotes(*low, request, {});
    const auto highAudio = app::renderPrismNotes(*high, request, {});
    REQUIRE(lowAudio.ok());
    REQUIRE(highAudio.ok());
    CHECK_FALSE(sameAudio(lowAudio, highAudio));
    const auto saved = preset::parse(std::string(*high->bytes()));
    REQUIRE(saved.valid());
    CHECK(sameAudio(highAudio, app::renderPrismNotes(*saved.document, request, {})));
    auto filtered = set(low, "Filter 1 Enabled", "1.0");
    filtered = set(filtered, "Filter 1 Type", "0.0");
    filtered = set(filtered, "Filter 1 Cutoff", "0.6");
    filtered = set(filtered, "Filter 1 Drive", "0.0");
    const auto driven = set(filtered, "Filter 1 Drive", "1.0");
    const auto cleanAudio = app::renderPrismNotes(*filtered, request, {});
    const auto drivenAudio = app::renderPrismNotes(*driven, request, {});
    REQUIRE(cleanAudio.ok());
    REQUIRE(drivenAudio.ok());
    CHECK_FALSE(sameAudio(cleanAudio, drivenAudio));
}

TEST_CASE("PRISM reports a missing match model without running another matcher")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    app::PrismJointMatchers matchers;
    SUBCASE("The model callback is missing") {}
    SUBCASE("The model has no usable proposal") {
        matchers.field = [](const auto&, const auto&, const auto&,
                            const auto&, const auto&, const auto&)
            -> std::optional<app::PrismFieldMatchResult> {
            return std::nullopt;
        };
    }
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {},
                               flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitFor(prism, [&model] {
        return model.state == ui::PrismImportState::Failed
            && model.error.contains("match model");
    });
    CHECK(flow.renders.load() == 0);
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(flow.generation.load() == 1);
    CHECK(prism.matchResult().candidateDocument == nullptr);
}

TEST_CASE("PRISM shows a successful match with no improvement")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto factory = filterPreset(0.62);
    bool saved = false;
    app::PrismJointMatchers matchers;
    matchers.field = [factory](const auto&, const auto&, const auto&,
                               const auto&, const auto&, const auto&)
        -> std::optional<app::PrismFieldMatchResult> {
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::NoImprovement;
        result.before = { true, 0.1, 90 };
        result.after = result.before;
        result.startingDocument = factory;
        result.candidateDocument = factory;
        return result;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {},
                               flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               [&saved, factory](app::CandidateSaveAs request) {
                                   saved = request.document == factory;
                               },
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::NoImprovement);
    CHECK(model.error.isEmpty());
    CHECK(model.match.hasCandidate);
    CHECK(prism.panel().saveCandidateButton().isVisible());
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    CHECK(saved);
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

TEST_CASE("PRISM match time limit keeps the best Factory snapshot and distinguishes Cancel")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto best = filterPreset(0.62);
    std::atomic<int> calls { 0 };
    std::atomic<bool> continued { false };
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto& request, const auto&, const auto&, const auto&, const auto& stop, const auto& progress)
        -> std::optional<app::PrismFieldMatchResult> {
        ++calls;
        if (request.scored)
            for (std::size_t render = 1; render <= 300; ++render)
                request.scored(render, render == 1 ? 90 : 60, 90);
        request.factorySelected("Warm Keys");
        app::PrismPairMatchResult snapshot;
        snapshot.status = app::PrismFieldMatchStatus::Improved;
        snapshot.before = { true, 0.5, 50 };
        snapshot.after = { true, 0.1, 90 };
        snapshot.candidateDocument = best;
        progress(snapshot);
        while (!stop()) {
            if (continued && request.scored)
                request.scored(301, 70, 90);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        app::PrismFieldMatchResult last;
        last.status = app::PrismFieldMatchStatus::Cancelled;
        last.candidateDocument = flow.live;
        last.after = { true, 0.3, 70 };
        return last;
    };
    matchers.scratchField = [](const auto&, const auto&, const auto&, const auto&, const auto& stop, const auto&)
        -> std::optional<app::PrismFieldMatchResult> {
        while (!stop())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return std::nullopt;
    };
    juce::PropertySet settings;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    prism.useMatchSettings(settings);
    importSource(prism, source);
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    auto& limit = prism.panel().matchTimeLimit();
    REQUIRE(limit.isVisible());
    CHECK(limit.model().value == 300);
    limit.finishEdit("1");
    CHECK(settings.getIntValue("prism.matchSeconds") == 1);
    const auto& model = prism.panel().model();
    CHECK(model.matchSeconds == 1);
    markAndSeparate(prism, "0-57600");
    waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitFor(prism, [&] { return !model.match.scores.empty() && model.match.scores.back().renders == 300; });
    CHECK(model.match.scores.size() <= 256);
    CHECK(model.match.scores.front().renders == 1);
    CHECK(model.match.scores.back().current == 60);
    CHECK(model.match.scores.back().best == 90);
    const auto firstRun = model.activeMatchRun;
    REQUIRE(firstRun != 0);
    CHECK(prism.panel().activityProgressBar().isIndeterminate());
    CHECK(prism.jobTray().currentProgressBar().isIndeterminate());
    limit.finishEdit("300");
    waitFor(prism, [&] { return model.matchPaused; });
    CHECK(model.activityElapsed.isEmpty());
    CHECK_FALSE(prism.jobTray().currentProgressBar().isVisible());
    REQUIRE_FALSE(model.match.scores.empty());
    CHECK(model.match.factoryPreset == "Warm Keys");
    CHECK(model.match.search.samples.empty());
    CHECK(model.match.scores.back().renders == 300);
    CHECK(prism.matchResult().candidateDocument == best);
    CHECK(prism.matchResult().refinementIncomplete);
    CHECK(model.match.afterScore == 90);
    CHECK(prism.panel().matchModeCaption().getText().contains("Time limit reached"));
    CHECK(model.activeMatchSeconds == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    continued = true;
    prism.act({ ui::PrismActionKind::ContinueMatch, {}, 0, firstRun });
    CHECK_FALSE(model.matchPaused);
    CHECK(model.activeMatchRun == firstRun);
    CHECK(model.activeMatchSeconds == 61);
    CHECK(prism.panel().activityProgressBar().isIndeterminate());
    CHECK(model.activityElapsed.isNotEmpty());
    CHECK(settings.getIntValue("prism.matchSeconds") == 300);
    waitFor(prism, [&] { return model.match.scores.back().renders == 301; });
    CHECK(model.match.scores.back().seconds < 2.0);
    CHECK(calls.load() == 1);
    prism.act({ ui::PrismActionKind::StopAndKeep, {}, 0, firstRun });
    waitForMatch(prism);
    CHECK(prism.matchResult().candidateDocument == best);
    CHECK(model.match.factoryPreset == "Warm Keys");
    prism.act({ ui::PrismActionKind::ContinueMatch, {}, 0, firstRun });
    CHECK(model.activeMatchRun == 0);

    limit.finishEdit("1");
    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    startMatch(prism);
    waitFor(prism, [&] { return model.matchPaused; });
    CHECK_FALSE(model.match.hasCandidate);
    CHECK(model.match.factoryPreset.isEmpty());
    CHECK(model.match.scores.empty());
    const auto pausedRun = model.activeMatchRun;
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Stopped);
    prism.act({ ui::PrismActionKind::ContinueMatch, {}, 0, pausedRun });
    CHECK(model.activeMatchRun == 0);

    limit.finishEdit("300");
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    startMatch(prism);
    waitFor(prism, [&] { return calls.load() == 2; });
    prism.act({ ui::PrismActionKind::StopAndKeep, {}, 0, firstRun });
    CHECK(model.activeMatchSeconds == 300);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.match.timeLimitNotice.isEmpty());
    REQUIRE(prism.jobTray().model().last.has_value());
    CHECK_FALSE(prism.jobTray().model().last->detail.contains("Time limit"));
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

TEST_CASE("PRISM retires both paused workers after an editor change or shutdown")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    std::atomic<int> started { 0 }, stopped { 0 };
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto&, const auto&, const auto&, const auto&, const auto& stop, const auto& progress)
        -> std::optional<app::PrismFieldMatchResult> {
        ++started;
        progress(nativeSnapshot(flow.live));
        while (!stop())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        ++stopped;
        return std::nullopt;
    };
    matchers.scratchField = matchers.field;
    ui::AppShell shell;
    prepare(shell);
    {
        app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                                   flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
        importSource(prism, source);
        const auto& model = prism.panel().model();
        prism.act({ ui::PrismActionKind::SetMatchSeconds, {}, 1 });
        prism.act({ ui::PrismActionKind::SelectMatchMode, "both" });
        markAndSeparate(prism, "0-57600");
        waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
        prism.act({ ui::PrismActionKind::SelectStem, "bass" });
        startMatch(prism);
        waitFor(prism, [&] { return started.load() == 2 && model.matchPaused; });
        const auto run = model.activeMatchRun;
        SUBCASE("editor change") {
            ++flow.generation;
            prism.act({ ui::PrismActionKind::ContinueMatch, {}, 0, run });
            CHECK(model.activeMatchSeconds == 1);
            waitFor(prism, [&] { return stopped.load() == 2 && !model.matchPaused; });
            CHECK(model.activeMatchRun == 0);
            CHECK_FALSE(model.match.hasCandidate);
            CHECK_FALSE(model.canSwitchResult);
        }
        SUBCASE("shutdown") {}
    }
    CHECK(stopped.load() == 2);
}

TEST_CASE("PRISM match time limit plays completed improvements without restarting the search")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    std::atomic<int> calls { 0 };
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto& request, const auto&, const auto&, const auto&, const auto& stop, const auto& progress)
        -> std::optional<app::PrismFieldMatchResult> {
        ++calls;
        if (request.scored && request.ranked) {
            auto audio = request.reference;
            std::vector<app::PrismRankedCandidate> ranked;
            for (std::size_t render = 1; render <= 4; ++render) {
                const auto score = 80.0 + static_cast<double>(render);
                request.scored(render, score, score);
                std::fill(audio.samples.begin(), audio.samples.end(), render == 2 ? -0.1f : 0.1f);
                auto match = nativeSnapshot(flow.live);
                match.renders = render;
                match.after.score = score;
                ranked.insert(ranked.begin(), app::PrismRankedCandidate { match, { audio } });
                if (ranked.size() > 3)
                    ranked.pop_back();
                request.ranked(ranked);
            }
        }
        auto snapshot = nativeSnapshot(flow.live);
        snapshot.render[0] = { request.notes, 0, 48000, MatchFlow::frames };
        snapshot.after.score = 84;
        progress(snapshot);
        while (!stop())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return std::nullopt;
    };
    matchers.scratchField = matchers.field;
    std::vector<float> plays;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t, bool) {
        plays.push_back(audio.samples.front());
        status = { true, 0 };
        return std::string();
    };
    output.stop = [&] { status = {}; };
    output.status = [&] { return status; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, output, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    importSource(prism, source);
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    markWithAudition(prism, "0-57600", [&] { plays.clear(); });
    const auto& model = prism.panel().model();
    waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitFor(prism, [&] { return !model.previews.empty() && model.previews.front().renders == 4; });
    const auto run = model.activeMatchRun;
    REQUIRE(model.previews.size() == 3);
    prism.act({ ui::PrismActionKind::PreviewImprovement, {}, 0, run, 1 });
    CHECK(plays.empty());
    prism.act({ ui::PrismActionKind::PreviewImprovement, {}, 0, run, 2 });
    REQUIRE(plays.size() == 1);
    CHECK(plays.back() < 0.0f);
    prism.act({ ui::PrismActionKind::PreviewImprovement, {}, 0, run, 4 });
    REQUIRE(plays.size() == 2);
    CHECK(plays.back() > 0.0f);
    CHECK(model.playingRender == 4);
    CHECK(flow.renders.load() == 0);
    CHECK(calls.load() == 1);
    prism.act({ ui::PrismActionKind::StopAndKeep, {}, 0, run });
    waitForMatch(prism, std::chrono::seconds(5));
    CHECK_FALSE(status.playing);
    REQUIRE(model.previews.size() == 3);
    CHECK(model.match.hasCandidate);
    CHECK(model.match.canPlay);
    CHECK(model.match.timeLimitNotice.contains("kept"));
    prism.act({ ui::PrismActionKind::PreviewImprovement, {}, 0, run, 4 });
    CHECK(plays.size() == 2);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "factory", 0, 0, 4 });
    CHECK(plays.size() == 3);
}

TEST_CASE("PRISM compares the same notes in parallel and switches independent ranked results")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto factory = filterPreset(0.62);
    const auto scratch = filterPreset(0.40);
    bool fail = false;
    SUBCASE("both results") {}
    SUBCASE("Factory fails") { fail = true; }
    std::atomic<int> started { 0 };
    std::atomic<bool> release { false };
    std::array<int, 2> midi {};
    const auto matcher = [&](bool fromScratch) {
        return [&, fromScratch](const app::PrismFieldMatchRequest& request, const auto&, const auto&,
                                const auto&, const auto& stop, const auto& progress)
            -> std::optional<app::PrismFieldMatchResult> {
            midi[fromScratch] = request.notes.at(0).midiNote;
            ++started;
            if (!fromScratch && fail)
                return std::nullopt;
            auto snapshot = nativeSnapshot(fromScratch ? scratch : factory);
            snapshot.renders = 1;
            snapshot.after.score = fromScratch ? 92 : 85;
            snapshot.render[0] = { request.notes, 0, 48000, MatchFlow::frames };
            auto audio = request.reference;
            std::fill(audio.samples.begin(), audio.samples.end(), fromScratch ? -0.1f : 0.1f);
            request.ranked({ { snapshot, { audio } } });
            request.scored(1, snapshot.after.score, snapshot.after.score);
            if (!fromScratch)
                request.factorySelected("Bright Bells");
            request.trial(0, 0, 1, { audio });
            solstice::prism::PrismSearchGeneration generation;
            generation.controls = { "Cut", "Level", "Release" };
            generation.explained = 0.82;
            generation.majorRadius = 0.25;
            for (std::size_t i = 1; i <= (fromScratch ? 4u : 2u); ++i) {
                std::fill(audio.samples.begin(), audio.samples.end(), i % 2 == 0 ? 0.1f : -0.1f);
                request.trial(i, 0, i + 1, { audio });
                generation.generation = i;
                generation.previous = generation.samples;
                generation.winner = { 0.2, 0.3, i * 0.125 };
                generation.samples = { { 0.1, 0.8, 0.4, i, 0, generation.winner } };
                generation.trail.push_back(generation.center);
                request.search(generation);
            }
            progress(snapshot);
            while (!release && !stop())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            app::PrismFieldMatchResult result;
            result.status = snapshot.status;
            result.candidateDocument = snapshot.candidateDocument;
            result.before = snapshot.before;
            result.after = snapshot.after;
            result.render = snapshot.render[0];
            return result;
        };
    };
    app::PrismJointMatchers matchers;
    matchers.field = matcher(false);
    matchers.scratchField = matcher(true);
    std::vector<float> plays;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t, bool) {
        plays.push_back(audio.samples.front());
        status = { true, 0 };
        return std::string();
    };
    output.stop = [&] { status = {}; };
    output.status = [&] { return status; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, output, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    importSource(prism, source);
    markWithAudition(prism, "0-57600", [&] { plays.clear(); });
    const auto& model = prism.panel().model();
    waitFor(prism, [&] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    waitFor(prism, [&] { return model.canStartMatch; });
    prism.act({ ui::PrismActionKind::SelectMatchMode, "both" });
    CHECK(started.load() == 0);
    startMatch(prism);
    waitFor(prism, [&] { return started.load() == 2 && model.canSwitchResult && model.canPlayReference; });
    CHECK(midi[0] == midi[1]);
    CHECK(flow.analyses.load() == 1);
    const auto run = model.activeMatchRun;
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    REQUIRE(plays.size() == 1);
    prism.act({ ui::PrismActionKind::SelectResultMode, "scratch" });
    waitFor(prism, [&] { return model.match.hasCandidate && !model.previews.empty(); });
    CHECK(prism.matchResult().candidateDocument == scratch);
    CHECK(model.match.search.generation == 4);
    REQUIRE(model.match.search.samples.size() == 1);
    CHECK(model.match.search.samples.front().y == 0.8);
    CHECK(model.match.search.majorRadius == 0.25);
    CHECK(model.match.factoryPreset.isEmpty());
    const auto& plot = model.match.search;
    CHECK(plot.explained == 0.82);
    REQUIRE(plot.controls.size() == 3);
    CHECK(plot.controls.back() == "Release");
    REQUIRE(plot.heatmap.size() == 4);
    CHECK(plot.heatmap.front().back() == 0.125);
    CHECK(plot.heatmap.back().back() == 0.5);
    REQUIRE(plot.trail.size() == 4);
    CHECK(plot.trail.front().render == 0);
    CHECK(plot.samples.front().values == plot.heatmap.back());
    CHECK(plot.samples.front().loss == 0.4);
    CHECK(plot.samples.front().render == 5);
    REQUIRE(plot.previous.size() == 1);
    CHECK(plot.previous.front().render == 4);
    CHECK(plot.best.render == 1);
    CHECK(model.previews.front().current == 92);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "factory", 0, run, 1 });
    CHECK(plays.size() == 1);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, run, 1 });
    REQUIRE(plays.size() == 2);
    CHECK(plays.back() < 0);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, run, 3 });
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, run + 1, 5 });
    prism.act({ ui::PrismActionKind::PreviewImprovement, "factory", 0, run, 5 });
    CHECK(plays.size() == 2);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, run, plot.previous.front().render });
    REQUIRE(plays.size() == 3);
    CHECK(plays.back() < 0);
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, run, plot.samples.front().render });
    REQUIRE(plays.size() == 4);
    CHECK(plays.back() > 0);
    CHECK(flow.renders.load() == 0);
    CHECK(model.previews.size() == 1);
    CHECK(model.match.scores.size() == 1);
    release = true;
    waitForMatch(prism);
    CHECK(model.matchMode == "both");
    CHECK(model.canSwitchResult);
    prism.act({ ui::PrismActionKind::SelectResultMode, "factory" });
    if (fail) {
        CHECK(model.error.contains("match model"));
        CHECK_FALSE(model.match.hasCandidate);
    } else {
        CHECK(prism.matchResult().candidateDocument == factory);
        CHECK(model.match.search.generation == 2);
        CHECK(model.match.factoryPreset == "Bright Bells");
        CHECK(model.match.search.heatmap.size() == 2);
        REQUIRE(model.previews.size() == 1);
        CHECK(model.previews.front().current == 85);
        prism.act({ ui::PrismActionKind::PreviewImprovement, "factory", 0, 0, 1 });
        CHECK(plays.back() > 0);
    }
    prism.act({ ui::PrismActionKind::SelectResultMode, "scratch" });
    CHECK(model.error.isEmpty());
    CHECK(prism.matchResult().candidateDocument == scratch);
    CHECK(model.match.factoryPreset.isEmpty());
    const auto renders = flow.renders.load();
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, 0, 5 });
    CHECK(model.playingRender == 5);
    CHECK(flow.renders.load() == renders);
    CHECK(started.load() == 2);
}

TEST_CASE("PRISM waits for Start matching after a mode change and rejects late results")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto factory = filterPreset(0.62);
    const auto scratch = filterPreset(0.40);
    std::atomic<int> factoryCalls {0};
    std::atomic<int> scratchCalls {0};
    std::atomic<int> factoryScans {0};
    std::atomic<bool> holdFactory {true};
    std::atomic<bool> scratchFails {false};
    std::atomic<std::size_t> scratchFactoryList {99};
    const auto result = [](const std::shared_ptr<const preset::PresetDocument>& document) {
        app::PrismFieldMatchResult value;
        value.status = app::PrismFieldMatchStatus::NoImprovement;
        value.before = value.after = { true, 0.1, 90 };
        value.startingDocument = value.candidateDocument = document;
        return value;
    };
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto&, const auto&, const auto&, const auto&,
                         const std::function<bool()>& cancelled, const auto&)
        -> std::optional<app::PrismFieldMatchResult> {
        ++factoryCalls;
        while (holdFactory && !cancelled())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        // A late complete result after the mode change must not show.
        return result(factory);
    };
    matchers.scratchField = [&](const auto&, const std::vector<std::filesystem::path>& presets, const auto&,
                                const auto&, const auto&, const auto&)
        -> std::optional<app::PrismFieldMatchResult> {
        ++scratchCalls;
        scratchFactoryList = presets.size();
        if (scratchFails)
            return std::nullopt;
        return result(scratch);
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               [&factoryScans] {
                                   ++factoryScans;
                                   return std::vector<std::filesystem::path> { "factory.equatorpreset" };
                               },
                               matchers);
    importSource(prism, source);
    const auto& model = prism.panel().model();
    CHECK(model.canChooseMatchMode);
    // A fresh page compares both modes when both are available. An explicit choice replaces it.
    CHECK(model.matchMode == "both");
    CHECK(prism.panel().matchModeSelector().isVisible());
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    CHECK(model.matchMode == "factory");
    markAndSeparate(prism, "0-57600");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitFor(prism, [&factoryCalls] { return factoryCalls.load() == 1; });

    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    startMatch(prism);
    CHECK(model.matchMode == "scratch");
    waitFor(prism, [&] {
        return scratchCalls.load() == 1 && model.state != ui::PrismImportState::Importing
            && model.match.state != ui::PrismMatchState::None;
    });
    CHECK(model.error.isEmpty());
    CHECK(prism.matchResult().candidateDocument == scratch);
    CHECK(model.match.scratch);
    CHECK(prism.panel().matchChangeLine().getText() == "Refinement did not improve the predicted patch.");
    CHECK(factoryCalls.load() == 1);
    CHECK(factoryScans.load() == 1);
    CHECK(scratchFactoryList.load() == 0);

    holdFactory = false;
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    startMatch(prism);
    waitForMatch(prism);
    CHECK(prism.matchResult().candidateDocument == factory);
    CHECK_FALSE(model.match.scratch);
    CHECK(factoryCalls.load() == 2);
    CHECK(scratchCalls.load() == 1);

    scratchFails = true;
    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    startMatch(prism);
    waitFor(prism, [&model] { return model.state == ui::PrismImportState::Failed; });
    CHECK(model.error.contains("From scratch model"));
    CHECK(factoryCalls.load() == 2);

    // A match that the user cancelled stays stopped after a mode change, and its late result never shows.
    holdFactory = true;
    scratchFails = false;
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    startMatch(prism);
    waitFor(prism, [&factoryCalls] { return factoryCalls.load() == 3; });
    prism.act({ ui::PrismActionKind::Cancel, {} });
    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(scratchCalls.load() == 2);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK(model.match.state == ui::PrismMatchState::Stopped);
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

// Opt-in proof with real models and the installed Factory Library. Set SOLSTICE_PRISM_CONTROLLER_CLIP to a permitted
// local WAV outside Git and SOLSTICE_PRISM_CONTROLLER_NOTES to its notes, for example "62@0.10-0.45,65@0.45-0.90",
// with MIDI notes and seconds in the clip. SOLSTICE_PRISM_CONTROLLER_RANGE can give the clip as "start-end" source
// frames; the default is the first four seconds. SOLSTICE_PRISM_CONTROLLER_FACTORY_ROOT can replace the installed
// Factory root. Scope: the separator copies the clip mix into each stem and the analyzer returns the given notes, so
// the test proves the controller and both real matchers, not separation or note detection. Each mode stops at its
// first complete candidate.
TEST_CASE("PRISM runs the real Factory and From scratch matchers on one permitted clip when opted in")
{
    const auto* clipPath = std::getenv("SOLSTICE_PRISM_CONTROLLER_CLIP");
    const auto* notesText = std::getenv("SOLSTICE_PRISM_CONTROLLER_NOTES");
    if (clipPath == nullptr || *clipPath == 0 || notesText == nullptr || *notesText == 0) {
        MESSAGE("Set SOLSTICE_PRISM_CONTROLLER_CLIP and SOLSTICE_PRISM_CONTROLLER_NOTES to run this proof.");
        return;
    }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto clip = std::filesystem::u8path(clipPath);
    REQUIRE(std::filesystem::is_regular_file(clip));
    const auto* rangeText = std::getenv("SOLSTICE_PRISM_CONTROLLER_RANGE");
    const auto* rootText = std::getenv("SOLSTICE_PRISM_CONTROLLER_FACTORY_ROOT");
    const auto library = app::prismHeadlessFactory(rootText == nullptr ? std::filesystem::path {}
                                                                       : std::filesystem::u8path(rootText));
    REQUIRE_FALSE(library.empty());

    std::vector<app::PrismNote> notes;
    for (auto item : juce::StringArray::fromTokens(juce::String::fromUTF8(notesText), ",", "")) {
        item = item.trim();
        const auto midi = item.upToFirstOccurrenceOf("@", false, false).getIntValue();
        const auto times = item.fromFirstOccurrenceOf("@", false, false);
        const auto start = times.upToFirstOccurrenceOf("-", false, false).getDoubleValue();
        const auto end = times.fromFirstOccurrenceOf("-", false, false).getDoubleValue();
        REQUIRE(end > start);
        notes.push_back({ start, end, midi, 440.0 * std::pow(2.0, (midi - 69) / 12.0), 0.95F });
    }
    REQUIRE_FALSE(notes.empty());

    // The test reads the clip and the Factory files only. Their bytes must stay the same.
    const auto hash = [](const std::filesystem::path& path) { return solstice::win::sha256File(path).sha256; };
    const auto clipHash = hash(clip);
    REQUIRE_FALSE(clipHash.empty());
    std::map<std::filesystem::path, std::string> libraryHashes;
    for (const auto& path : library) {
        auto digest = hash(path);
        INFO(path.u8string());
        REQUIRE_FALSE(digest.empty());
        libraryHashes[path] = std::move(digest);
    }

    TestDirectory directory;
    MatchFlow flow;
    flow.notes = notes;
    std::atomic<int> factoryScans { 0 };
    std::atomic<int> factoryCalls { 0 };
    std::atomic<int> scratchCalls { 0 };
    std::atomic<std::size_t> factoryListed { 0 };
    std::atomic<std::size_t> scratchListed { 99 };
    const auto models = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    // The same bundled matchers that the app passes to the controller.
    app::PrismJointMatchers matchers;
    matchers.field = [&](const app::PrismFieldMatchRequest& request, const std::vector<std::filesystem::path>& presets,
                         const app::PrismCandidateRenderer& render, const std::function<bool()>& current,
                         const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
        ++factoryCalls;
        factoryListed = presets.size();
        const auto model = app::ensurePrismJointModel(models / "factory-match-model.json", cancelled);
        return app::runPrismJointFieldMatch(request, presets, model, render, current, cancelled, progress);
    };
    matchers.scratchField = [&](const app::PrismFieldMatchRequest& request,
                                const std::vector<std::filesystem::path>& presets,
                                const app::PrismCandidateRenderer& render, const std::function<bool()>& current,
                                const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress) {
        ++scratchCalls;
        scratchListed = presets.size();
        const auto model = app::ensurePrismScratchModel(models / "scratch-match-model.json", cancelled);
        return app::runPrismScratchFieldMatch(request, model, render, current, cancelled, progress);
    };
    // The controlled separator writes the 44.1 kHz clip mix that separation reads as each stem.
    const app::PrismSeparator separator = [](app::PrismCache& cache, std::string_view sourceId,
                                             app::PrismSeparationClip range, const std::function<bool()>& cancelled,
                                             const app::PrismProgress&) {
        app::PrismSeparationResult result;
        const auto input = app::preparePrismSeparationInput(cache, sourceId, range, cancelled);
        if (!input.input) {
            result.status = app::PrismSeparationStatus::IoError;
            result.error = input.error;
            return result;
        }
        const auto& audio = input.input->audio;
        const auto start = static_cast<int>(input.input->clipStartFrame);
        const auto count = static_cast<int>(input.input->clipEndFrame - input.input->clipStartFrame);
        juce::MemoryBlock block;
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(block, false);
            juce::AudioFormatWriterOptions options;
            options = options.withSampleRate(44100.0).withNumChannels(2).withBitsPerSample(32)
                          .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
            std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
            const auto right = audio.getNumChannels() > 1 ? 1 : 0;
            const float* channels[] { audio.getReadPointer(0, start), audio.getReadPointer(right, start) };
            if (writer == nullptr || !writer->writeFromFloatArrays(channels, 2, count)) {
                result.status = app::PrismSeparationStatus::IoError;
                result.error = "The test cannot write the clip mix.";
                return result;
            }
        }
        const std::string bytes { static_cast<const char*>(block.getData()), block.getSize() };
        const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
            / (std::to_string(range.startFrame) + "-" + std::to_string(range.endFrame));
        result.status = app::PrismSeparationStatus::Ready;
        for (const auto name : app::prismStemNames)
            if (!publishFakeStem(cache, folder / (juce::String(std::string(name)).toLowerCase().toStdString() + ".wav"),
                                 bytes, result))
                break;
        return result;
    };

    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, separator, flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {},
                               [&] {
                                   ++factoryScans;
                                   return library;
                               },
                               matchers);
    importSource(prism, clip);
    const auto& model = prism.panel().model();
    REQUIRE(model.canChooseMatchMode);
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    const auto fourSeconds = static_cast<std::uint64_t>(4.0 * model.sampleRate);
    const auto range = rangeText != nullptr && *rangeText != 0
        ? juce::String::fromUTF8(rangeText)
        : "0-" + juce::String(static_cast<juce::int64>(std::min<std::uint64_t>(model.frameCount, fourSeconds)));
    markAndSeparate(prism, range);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; }, std::chrono::seconds(120));
    REQUIRE(model.error.isEmpty());
    REQUIRE_FALSE(model.stems.empty());

    // Stops a running match at its first complete candidate. The controller keeps the best completed candidate.
    const auto firstCandidate = [&prism, &model] {
        waitFor(prism, [&model] {
            return model.match.hasCandidate || model.state == ui::PrismImportState::Failed;
        }, std::chrono::seconds(1800));
        INFO(model.error);
        REQUIRE(model.match.hasCandidate);
        if (model.state == ui::PrismImportState::Importing) {
            prism.act({ ui::PrismActionKind::Cancel, {} });
            waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; },
                    std::chrono::seconds(600));
        }
        INFO(model.error);
        CHECK((model.error.isEmpty() || model.error.contains("150 generations")));
        const auto result = prism.matchResult();
        REQUIRE(result.candidateDocument != nullptr);
        CHECK(result.candidateDocument->valid());
        REQUIRE(result.startingDocument != nullptr);
        CHECK((result.status == app::PrismFieldMatchStatus::Improved
               || result.status == app::PrismFieldMatchStatus::NoImprovement));
        return result;
    };

    prism.act({ ui::PrismActionKind::SelectStem, model.stems.front().id });
    startMatch(prism);
    const auto factory = firstCandidate();
    CHECK_FALSE(model.match.scratch);
    CHECK(factoryCalls.load() == 1);
    CHECK(scratchCalls.load() == 0);
    CHECK(factoryListed.load() == library.size());

    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    startMatch(prism);
    const auto scratch = firstCandidate();
    CHECK(model.match.scratch);
    CHECK(scratchCalls.load() == 1);
    CHECK(scratchListed.load() == 0);
    CHECK(factoryCalls.load() == 1);
    CHECK(factoryScans.load() == 1);
    CHECK(scratch.candidateDocument != factory.candidateDocument);
    CHECK(scratch.startingDocument != factory.startingDocument);

    CHECK(*flow.live->bytes() == flow.liveBytes);
    const auto clipAfter = hash(clip);
    REQUIRE_FALSE(clipAfter.empty());
    CHECK(clipAfter == clipHash);
    for (const auto& entry : libraryHashes) {
        const auto after = hash(entry.first);
        INFO(entry.first.u8string());
        REQUIRE_FALSE(after.empty());
        CHECK(after == entry.second);
    }
}

TEST_CASE("PRISM publishes native match snapshots and keeps the best candidate after cancellation")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto factory = filterPreset(0.62);
    std::atomic<bool> release {false};
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto&, const auto&, const auto&, const auto&,
                         const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress)
        -> std::optional<app::PrismFieldMatchResult> {
        app::PrismPairMatchResult snapshot;
        snapshot.status = app::PrismFieldMatchStatus::NoImprovement;
        snapshot.before = snapshot.after = {true, 0.1, 90};
        snapshot.startingDocument = snapshot.candidateDocument = factory;
        progress(snapshot);
        while (!release && !cancelled())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::Cancelled;
        result.before = result.after = snapshot.after;
        result.startingDocument = result.candidateDocument = factory;
        result.refinementIncomplete = true;
        return result;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
                               matchers);
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ui::PrismActionKind::SelectStem, "bass"});
    startMatch(prism);
    waitFor(prism, [&model] { return model.match.hasCandidate; });
    CHECK(model.match.afterScore == 90);
    prism.act({ui::PrismActionKind::Cancel, {}});
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(prism.matchResult().candidateDocument == factory);
    CHECK(model.match.hasCandidate);
    CHECK(model.match.state == ui::PrismMatchState::NoImprovement);
    CHECK(model.error.contains("150 generations"));
    CHECK(*flow.live->bytes() == flow.liveBytes);
    release = true;
}

TEST_CASE("PRISM rejects queued and cancelled single candidates after an editor edit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    const auto factory = filterPreset(0.62);
    std::atomic<bool> posted {false}, release {false};
    bool queued = false;
    SUBCASE("queued snapshot") { queued = true; }
    SUBCASE("cancelled final candidate") {}
    app::PrismJointMatchers matchers;
    matchers.field = [&](const auto&, const auto&, const auto&, const auto&,
                         const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress)
        -> std::optional<app::PrismFieldMatchResult> {
        if (queued) {
            progress(nativeSnapshot(factory));
            posted = true;
        } else {
            posted = true;
        }
        while (!release && !cancelled())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::Cancelled;
        result.before = result.after = {true, 0.1, 90};
        result.startingDocument = result.candidateDocument = factory;
        return result;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
                               matchers);
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ui::PrismActionKind::SelectStem, "bass"});
    startMatch(prism);
    waitFor(prism, [&model] { return model.activity == "Matching active controls"; });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!posted && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(posted.load());
    ++flow.generation;
    if (queued) {
        prism.drain();
        CHECK_FALSE(model.match.hasCandidate);
        CHECK(prism.matchResult().candidateDocument == nullptr);
    }
    prism.act({ui::PrismActionKind::Cancel, {}});
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK_FALSE(model.match.hasCandidate);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK(model.error.isEmpty());
    release = true;
}

TEST_CASE("PRISM matches the notes of a selected stem and keeps the editor preset and the audio unchanged")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    REQUIRE(model.stems.size() == 6);
    const auto sourceBytes = fileBytes(source);

    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    const auto stemBytes = fileBytes(prism.selectedStemPath());
    waitForMatch(prism);
    INFO(model.error);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto& result = prism.matchResult();
    REQUIRE(result.status == app::PrismFieldMatchStatus::Improved);
    MESSAGE("Filter 1 Cutoff 0.25 to " << result.value << ", score " << model.match.beforeScore << " to "
                                       << model.match.afterScore << " in " << result.renders << " renders, "
                                       << model.match.before.toStdString() << " to " << model.match.after.toStdString());
    CHECK(flow.renders.load() == result.renders);
    CHECK(result.renders <= app::prismMaximumCutReleaseCandidateRenders + 1);
    CHECK(result.changes.size() == 1);
    CHECK_FALSE(prism.panel().changeRow(1).isVisible());
    CHECK(result.after.loss < result.before.loss);
    CHECK(model.match.afterScore > model.match.beforeScore);
    CHECK(std::abs(result.value - 0.62) < std::abs(0.25 - 0.62));
    CHECK(model.match.control == "Filter 1 Cutoff");
    CHECK(model.match.before.isNotEmpty());
    CHECK(model.match.after != model.match.before);
    const juce::String arrow { juce::CharPointer_UTF8("\xe2\x86\x92") };
    CHECK(prism.panel().matchScoreLine().getText()
          == "Score " + juce::String(model.match.beforeScore) + " " + arrow + " " + juce::String(model.match.afterScore));
    CHECK_FALSE(prism.panel().matchChangeLine().isVisible());
    REQUIRE(prism.panel().changeRow(0).isVisible());
    CHECK(prism.panel().changeRow(0).model().title
          == "Filter 1 Cutoff " + model.match.before + " " + arrow + " " + model.match.after);
    CHECK(prism.panel().changeRow(0).model().detail.isNotEmpty());
    CHECK(prism.panel().matchCaption().getText() == "This is a candidate. The editor preset did not change.");
    CHECK(prism.panel().matchScoreLine().isVisible());

    // The candidate is a separate document. The editor preset, the stem, and the source keep their bytes.
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(result.candidateDocument != flow.live);
    CHECK(*result.candidateDocument->bytes() != flow.liveBytes);
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(flow.generation.load() == 1);
    CHECK(fileBytes(prism.selectedStemPath()) == stemBytes);
    CHECK(fileBytes(source) == sourceBytes);

    // A new clip clears the match.
    markAndSeparate(prism, "0-48000");
    CHECK(model.match.state == ui::PrismMatchState::None);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
}

TEST_CASE("PRISM saves a matched candidate as a new preset and keeps the editor preset unchanged")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MissingLevelMatchFlow flow;
    std::vector<app::CandidateSaveAs> requests;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               [&requests](app::CandidateSaveAs request) { requests.push_back(std::move(request)); },
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    INFO(model.error);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto candidate = prism.matchResult().candidateDocument;
    REQUIRE(candidate != nullptr);
    CHECK(prism.matchResult().fieldId == "Filter 1 Cutoff");
    CHECK(presetValue(*candidate, "Source 1 Level").empty());
    const auto candidateBytes = *candidate->bytes();
    CHECK(candidateBytes != flow.liveBytes);
    CHECK(prism.panel().saveCandidateButton().isVisible());
    CHECK(prism.panel().saveCandidateButton().isEnabled());

    // Save As sends the exact candidate with a check of the match generation and stem.
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].document == candidate);
    CHECK(requests[0].nameSuffix == " PRISM");
    REQUIRE(requests[0].current);
    CHECK(requests[0].current());

    // A closed dialog writes nothing. The candidate and the editor preset stay.
    CHECK(prism.matchResult().candidateDocument == candidate);
    CHECK(model.match.state == ui::PrismMatchState::Improved);

    // The write gives a new valid file with a new UUID and the candidate values.
    const auto target = directory.path() / "My presets" / "MPE" / "Lead PRISM.equatorpreset";
    const auto saved = app::saveCandidateAs(requests[0].document, directory.path() / "Factory", target,
                                            { candidate->tags().value, candidate->description().value });
    INFO(saved.error);
    REQUIRE(saved.ok);
    const auto savedBytes = fileBytes(target);
    const auto reopened = preset::parse(savedBytes);
    REQUIRE(reopened.valid());
    const auto newUuid = reopened.document->uuid().value;
    CHECK(newUuid != candidate->uuid().value);
    CHECK(newUuid != flow.live->uuid().value);
    auto restored = savedBytes;
    const auto at = restored.find(newUuid);
    REQUIRE(at != std::string::npos);
    restored.replace(at, newUuid.size(), candidate->uuid().value);
    CHECK(restored == candidateBytes);
    // A second write to the same name is refused and keeps the file.
    CHECK_FALSE(app::saveCandidateAs(candidate, directory.path() / "Factory", target, {}).ok);
    CHECK(fileBytes(target) == savedBytes);
    requests[0].saved(target);
    CHECK(prism.panel().matchCaption().getText()
          == "Saved to My presets as Lead PRISM. The editor preset did not change.");
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(*candidate->bytes() == candidateBytes);
    CHECK(flow.generation.load() == 1);

    // A preset edit makes the open request old before the next drain, and Save As then sends nothing.
    ++flow.generation;
    CHECK_FALSE(requests[0].current());
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    CHECK(requests.size() == 1);
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK_FALSE(prism.panel().saveCandidateButton().isVisible());

    // A new match of another stem also makes an older request old.
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(requests.size() == 2);
    CHECK(requests[1].current());
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK_FALSE(requests[1].current());
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
}

TEST_CASE("PRISM opens only a current candidate in the editor and sends Discard only for that open")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MissingLevelMatchFlow flow;
    std::vector<std::shared_ptr<const preset::PresetDocument>> opened;
    std::vector<std::uint64_t> discards;
    bool owning = false;
    app::PrismCandidateEditor editor {
        [&](std::shared_ptr<const preset::PresetDocument> document) {
            opened.push_back(std::move(document));
            owning = true;
            ++flow.generation;
            return static_cast<std::uint64_t>(opened.size());
        },
        [&](std::uint64_t attachment) { return owning && attachment == opened.size(); },
        [&](std::uint64_t attachment) {
            discards.push_back(attachment);
            if (attachment == opened.size())
                owning = false;
        }
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, editor,
                               {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    CHECK(prism.panel().openCandidateButton().isVisible());

    // An edit makes the result old, so Open Candidate sends nothing.
    ++flow.generation;
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    CHECK(opened.empty());
    CHECK(model.match.state == ui::PrismMatchState::Stale);

    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto candidate = prism.matchResult().candidateDocument;
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == candidate);
    CHECK(model.match.state == ui::PrismMatchState::Opened);
    CHECK(prism.panel().discardCandidateButton().isVisible());
    CHECK_FALSE(prism.panel().saveCandidateButton().isVisible());
    CHECK_FALSE(prism.panel().openCandidateButton().isVisible());
    // The editor generation changed with the open, but the open candidate gets no stale update.
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Opened);

    prism.act({ ui::PrismActionKind::DiscardCandidate, {} });
    CHECK(discards == std::vector<std::uint64_t> { 1 });
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    // A late click sends nothing.
    prism.act({ ui::PrismActionKind::DiscardCandidate, {} });
    CHECK(discards.size() == 1);

    // When the editor leaves the candidate, for example after Save As, the panel stops offering Discard.
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    REQUIRE(opened.size() == 2);
    owning = false;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK_FALSE(prism.panel().discardCandidateButton().isVisible());
    prism.act({ ui::PrismActionKind::DiscardCandidate, {} });
    CHECK(discards.size() == 1);
}

TEST_CASE("PRISM lists the changes with reasons, marks the open candidate, and keeps the pins in the next match")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MissingLevelMatchFlow flow;
    std::vector<std::shared_ptr<const preset::PresetDocument>> opened;
    std::vector<std::pair<std::uint64_t, std::vector<app::CandidateMark>>> marks;
    std::vector<std::shared_ptr<const preset::PresetDocument>> updates;
    std::vector<std::string> focused;
    std::vector<std::string> pins;
    bool owning = false;
    app::PrismCandidateEditor editor {
        [&](std::shared_ptr<const preset::PresetDocument> document) {
            opened.push_back(std::move(document));
            owning = true;
            ++flow.generation;
            return static_cast<std::uint64_t>(opened.size());
        },
        [&](std::uint64_t attachment) { return owning && attachment == opened.size(); },
        [&](std::uint64_t) { owning = false; },
        [&](std::uint64_t attachment, std::vector<app::CandidateMark> list) {
            marks.emplace_back(attachment, std::move(list));
        },
        [&](std::uint64_t attachment, std::shared_ptr<const preset::PresetDocument> document,
            std::vector<app::CandidateMark>) {
            if (!owning || attachment != opened.size())
                return false;
            updates.push_back(std::move(document));
            ++flow.generation;
            return true;
        },
        [&] { return pins; },
        [&](const std::string& fieldId) { focused.push_back(fieldId); }
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, editor,
                               {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto result = prism.matchResult();
    REQUIRE_FALSE(result.changes.empty());

    // The Changes list has one row for each change with its reason and its evidence label.
    REQUIRE(model.match.changes.size() == result.changes.size());
    auto& row = prism.panel().changeRow(0);
    REQUIRE(row.isVisible());
    CHECK(row.model().id == juce::String(result.changes[0].fieldId));
    CHECK(row.model().detail == juce::String(result.changes[0].reason));
    CHECK(row.model().statusText == (result.changes[0].clear ? "clear" : "estimate"));

    // A row asks the editor to show and focus its control.
    row.select();
    CHECK(focused == std::vector<std::string> { result.changes[0].fieldId });

    // Open Candidate marks each changed control with the same reason as the list.
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    REQUIRE(opened.size() == 1);
    REQUIRE(marks.size() == 1);
    CHECK(marks[0].first == 1);
    REQUIRE(marks[0].second.size() == result.changes.size());
    CHECK(marks[0].second[0].fieldId == result.changes[0].fieldId);
    CHECK(marks[0].second[0].reason.find(result.changes[0].reason) != std::string::npos);
    CHECK(model.match.state == ui::PrismMatchState::Opened);
    REQUIRE(prism.panel().changeRow(0).isVisible());

    // The user sets another control. A new match from the open candidate replaces it in place.
    pins = { "Source 1 Level" };
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto next = prism.matchResult().candidateDocument;
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    CHECK(opened.size() == 1);
    REQUIRE(updates.size() == 1);
    CHECK(updates[0] == next);
    CHECK(model.match.state == ui::PrismMatchState::Opened);

    // The user sets the changed control. The next match never changes it.
    pins = { result.changes[0].fieldId };
    const auto pinnedValue = presetValue(*flow.live, result.changes[0].fieldId);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    INFO(static_cast<int>(model.match.state) << " " << model.error.toStdString());
    if (model.match.state == ui::PrismMatchState::Improved) {
        const auto& pinned = prism.matchResult();
        REQUIRE(pinned.candidateDocument != nullptr);
        CHECK(presetValue(*pinned.candidateDocument, result.changes[0].fieldId) == pinnedValue);
        for (const auto& change : pinned.changes)
            CHECK(change.fieldId != result.changes[0].fieldId);
    } else {
        CHECK((model.match.state == ui::PrismMatchState::NoImprovement
               || model.error.contains(app::prismAllPinnedError)));
    }
}
TEST_CASE("PRISM plays the reference and the candidate only on request and stops for each state change")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MissingLevelMatchFlow flow;
    struct Play
    {
        std::vector<float> samples;
        std::size_t start = 0;
        bool loop = false;
    };
    std::vector<Play> plays;
    int stops = 0;
    solstice::host::LivePreviewStatus status;
    std::string playError;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool loop) {
        if (!playError.empty())
            return playError;
        plays.push_back({ audio.samples, start, loop });
        status = { true, start };
        return std::string();
    };
    output.stop = [&] {
        ++stops;
        status = {};
    };
    output.status = [&] { return status; };
    int saves = 0;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), [&saves](app::CandidateSaveAs) { ++saves; },
                               output, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markWithAudition(prism, "0-57600", [&] {
        plays.clear();
        stops = 0;
    });
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    INFO(model.error);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    auto& panel = prism.panel();

    // The job renders the candidate once more for A/B, and nothing plays until the user asks.
    CHECK(flow.renders.load() == prism.matchResult().renders + 1);
    CHECK(model.match.canPlay);
    CHECK(panel.playReferenceButton().isVisible());
    CHECK(panel.playCandidateButton().isVisible());
    CHECK(panel.stopPlaybackButton().isVisible());
    CHECK_FALSE(panel.stopPlaybackButton().isEnabled());
    CHECK(plays.empty());

    prism.act({ ui::PrismActionKind::PlayReference, {} });
    REQUIRE(plays.size() == 1);
    CHECK(plays[0].start == 0);
    CHECK(plays[0].samples.size() == MatchFlow::frames * 2);
    CHECK(model.match.playing == ui::PrismAuditionState::Reference);
    CHECK(panel.stopPlaybackButton().isEnabled());
    CHECK(panel.matchCaption().getText() == "Playing the reference. Live sound is paused until it stops.");
    // A second select of the audio that plays does not start it again.
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    CHECK(plays.size() == 1);

    // A switch starts the candidate at the same position. Both sounds have the same level.
    status.frame = 24000;
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    REQUIRE(plays.size() == 2);
    CHECK(plays[1].start == 24000);
    CHECK(plays[1].samples != plays[0].samples);
    const auto rms = [](const std::vector<float>& samples) {
        double sum = 0.0;
        for (const auto sample : samples)
            sum += static_cast<double>(sample) * sample;
        return std::sqrt(sum / static_cast<double>(samples.size()));
    };
    CHECK(rms(plays[1].samples) == doctest::Approx(rms(plays[0].samples)).epsilon(0.01));
    CHECK(model.match.playing == ui::PrismAuditionState::Candidate);
    CHECK_FALSE(plays[1].loop);

    // Loop starts the same sound again at its position and repeats it. A switch keeps the loop and the position.
    CHECK(panel.loopSwitch().isVisible());
    CHECK_FALSE(model.match.loop);
    status.frame = 12000;
    prism.act({ ui::PrismActionKind::SetLoop, "1" });
    REQUIRE(plays.size() == 3);
    CHECK(plays[2].loop);
    CHECK(plays[2].start == 12000);
    CHECK(plays[2].samples == plays[1].samples);
    CHECK(model.match.loop);
    CHECK(panel.loopSwitch().isOn());
    CHECK(model.match.playing == ui::PrismAuditionState::Candidate);
    CHECK(panel.matchCaption().getText() == "Looping the candidate. Live sound is paused until you select Stop.");
    status.frame = 6000;
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    REQUIRE(plays.size() == 4);
    CHECK(plays[3].loop);
    CHECK(plays[3].start == 6000);
    CHECK(plays[3].samples == plays[0].samples);
    // Loop off continues the same sound once to the end.
    prism.act({ ui::PrismActionKind::SetLoop, "0" });
    REQUIRE(plays.size() == 5);
    CHECK_FALSE(plays[4].loop);
    CHECK(plays[4].start == 6000);
    CHECK(model.match.playing == ui::PrismAuditionState::Reference);
    CHECK(stops == 0);

    prism.act({ ui::PrismActionKind::StopPlayback, {} });
    CHECK(stops == 1);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(panel.matchCaption().getText() == "This is a candidate. The editor preset did not change.");

    // The end of the audio shows the stopped state at the next drain.
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    status = {};
    prism.drain();
    CHECK(model.match.playing == ui::PrismAuditionState::None);

    // An output that cannot play shows its reason and plays nothing.
    playError = "Audio output is off. Choose an output device in Audio settings.";
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    CHECK(plays.size() == 6);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(panel.matchCaption().getText() == juce::String(playError));
    playError.clear();

    // A refused switch during a loop stops the loop, so no sound keeps playing after the panel hides Stop.
    prism.act({ ui::PrismActionKind::SetLoop, "1" });
    CHECK(plays.size() == 6);
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    REQUIRE(plays.size() == 7);
    CHECK(plays[6].loop);
    playError = "The audio output has not taken the last command. Try again.";
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(stops == 2);
    CHECK_FALSE(status.playing);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(panel.matchCaption().getText() == juce::String(playError));
    playError.clear();
    prism.act({ ui::PrismActionKind::SetLoop, "0" });

    // Save As, leaving the PRISM page, and a preset edit each stop the audio. PRESETS over PRISM keeps PRISM
    // selected, so its close shows the PRISM page again without the tray.
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    CHECK(saves == 1);
    CHECK(stops == 3);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    REQUIRE(shell.page() == &panel);
    REQUIRE(shell.selectedTab() == ui::EditorTab::Prism);
    juce::Component presets;
    shell.setPage(&presets, "PRESETS");
    CHECK(stops == 4);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(shell.selectedTab() == ui::EditorTab::Prism);
    CHECK(shell.jobTray() == &prism.jobTray());
    shell.setPage(&panel, ui::editorTabName(shell.selectedTab()));
    CHECK(shell.page() == &panel);
    CHECK(shell.jobTray() == nullptr);
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    ++flow.generation;
    prism.drain();
    CHECK(stops == 5);
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK_FALSE(panel.playCandidateButton().isVisible());
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(plays.size() == 10);

    // A stem change stops the audio of the old match. The editor preset never changed.
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK(stops == 6);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(*flow.live->bytes() == flow.liveBytes);
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
}

TEST_CASE("PRISM plays one candidate note above the root once and keeps the A/B position")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MissingLevelMatchFlow flow;
    struct Play
    {
        std::vector<float> samples;
        std::size_t start = 0;
        bool loop = false;
    };
    std::vector<Play> plays;
    int stops = 0;
    solstice::host::LivePreviewStatus status;
    std::string playError;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool loop) {
        if (!playError.empty())
            return playError;
        plays.push_back({ audio.samples, start, loop });
        status = { true, start };
        return std::string();
    };
    output.stop = [&] {
        ++stops;
        status = {};
    };
    output.status = [&] { return status; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, output, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markWithAudition(prism, "0-57600", [&] {
        plays.clear();
        stops = 0;
    });
    const auto& model = prism.panel().model();
    const auto idle = [&prism, &model] {
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    };
    idle();
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    auto& panel = prism.panel();
    CHECK(model.match.rootNote == 60);
    CHECK(panel.noteButton(2).isVisible());

    // The candidate plays A/B. +5th renders G4 from the exact candidate document and plays it once from its start.
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    REQUIRE(plays.size() == 1);
    const auto candidateSamples = plays[0].samples;
    status.frame = 24000;
    prism.act({ ui::PrismActionKind::SetLoop, "1" });
    REQUIRE(plays.size() == 2);
    status.frame = 24000;
    const auto renders = flow.renders.load();
    prism.act({ ui::PrismActionKind::PlayNote, "7" });
    CHECK(model.state == ui::PrismImportState::Importing);
    idle();
    CHECK(flow.renders.load() == renders + 1);
    {
        const std::scoped_lock lock(flow.renderedMutex);
        CHECK(flow.lastDocument == prism.matchResult().candidateDocument.get());
        REQUIRE(flow.lastRequest.notes.size() == 1);
        CHECK(flow.lastRequest.notes[0].midiNote == 67);
        CHECK(flow.lastRequest.notes[0].frequencyHz == doctest::Approx(391.995).epsilon(0.0001));
        CHECK(flow.lastRequest.notes[0].startSeconds == 0.0);
        CHECK(flow.lastRequest.notes[0].endSeconds == doctest::Approx(0.70));
        CHECK(flow.lastRequest.frames == 81600);
    }
    REQUIRE(plays.size() == 3);
    CHECK(plays[2].start == 0);
    CHECK_FALSE(plays[2].loop);
    CHECK(plays[2].samples.size() == 81600 * 2);
    CHECK(stops == 0);
    CHECK(model.match.playing == ui::PrismAuditionState::Note);
    CHECK(model.match.playingOffset == 7);
    CHECK(panel.matchCaption().getText() == "Playing +5th, G4, on the candidate. Live sound is paused until it stops.");
    // Loop does not repeat the note.
    prism.act({ ui::PrismActionKind::SetLoop, "0" });
    prism.act({ ui::PrismActionKind::SetLoop, "1" });
    CHECK(plays.size() == 3);

    // The note ends and live sound comes back. The candidate then continues at the A/B position with Loop.
    status = {};
    prism.drain();
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    REQUIRE(plays.size() == 4);
    CHECK(plays[3].start == 24000);
    CHECK(plays[3].loop);
    CHECK(plays[3].samples == candidateSamples);

    // Stop during a note render drops the note, and a stem chip waits for the render.
    flow.hold = true;
    prism.act({ ui::PrismActionKind::PlayNote, "0" });
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    CHECK(model.selectedStem == "bass");
    prism.act({ ui::PrismActionKind::StopPlayback, {} });
    CHECK(stops == 1);
    flow.hold = false;
    idle();
    CHECK(plays.size() == 4);
    CHECK(model.match.playing == ui::PrismAuditionState::None);

    // Leaving the PRISM page and Cancel also drop a note that is still rendering.
    flow.hold = true;
    prism.act({ ui::PrismActionKind::PlayNote, "4" });
    REQUIRE(shell.page() == &panel);
    leave(shell);
    CHECK(shell.page() != &prism.panel());
    flow.hold = false;
    idle();
    CHECK(plays.size() == 4);
    prism.open();
    flow.hold = true;
    prism.act({ ui::PrismActionKind::PlayNote, "4" });
    prism.act({ ui::PrismActionKind::Cancel, {} });
    flow.hold = false;
    idle();
    CHECK(plays.size() == 4);
    CHECK(model.match.state == ui::PrismMatchState::Improved);

    // Only Root, +3rd, +5th, and +Oct play.
    prism.act({ ui::PrismActionKind::PlayNote, "5" });
    prism.act({ ui::PrismActionKind::PlayNote, "-12" });
    CHECK(model.state != ui::PrismImportState::Importing);

    // An output that is off shows its reason and plays nothing.
    playError = "Audio output is off. Choose an output device in Audio settings.";
    prism.act({ ui::PrismActionKind::PlayNote, "12" });
    idle();
    CHECK(flow.lastRequest.notes[0].midiNote == 72);
    CHECK(plays.size() == 4);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(panel.matchCaption().getText() == juce::String(playError));
    playError.clear();

    // A note failure that waits in the inbox when the user selects Stop does not replace the caption.
    flow.failRender = true;
    prism.act({ ui::PrismActionKind::PlayNote, "0" });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!flow.renderFailed && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(flow.renderFailed);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    prism.act({ ui::PrismActionKind::StopPlayback, {} });
    idle();
    flow.failRender = false;
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.error.isEmpty());
    CHECK(model.match.playError.isEmpty());
    CHECK(panel.matchCaption().getText() == "This is a candidate. The editor preset did not change.");
    const auto& trayModel = prism.jobTray().model();
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->title == "Rendering one note");
    CHECK(trayModel.last->state == ui::PrismJobState::Stopped);

    // A queued note failure that a page change stops is also Stopped in the tray, which shows on the other page.
    flow.failRender = true;
    flow.renderFailed = false;
    prism.act({ ui::PrismActionKind::PlayNote, "0" });
    const auto closeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!flow.renderFailed && std::chrono::steady_clock::now() < closeDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(flow.renderFailed);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    leave(shell);
    REQUIRE(trayModel.current.has_value());
    CHECK(trayModel.current->state == ui::PrismJobState::Cancelling);
    idle();
    flow.failRender = false;
    CHECK(shell.jobTray() == &prism.jobTray());
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->state == ui::PrismJobState::Stopped);
    CHECK(model.match.playError.isEmpty());
    prism.open();

    // A note failure that the user did not stop shows its reason in the caption and the tray.
    flow.failRender = true;
    prism.act({ ui::PrismActionKind::PlayNote, "0" });
    idle();
    flow.failRender = false;
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(panel.matchCaption().getText() == "PRISM cannot play this note. The test renderer failed.");
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->state == ui::PrismJobState::Failed);
    CHECK(trayModel.last->detail == "PRISM cannot play this note. The test renderer failed.");

    // A preset edit during a note render makes the result old, so the note never plays.
    flow.hold = true;
    prism.act({ ui::PrismActionKind::PlayNote, "0" });
    ++flow.generation;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    flow.hold = false;
    idle();
    CHECK(plays.size() == 4);
    CHECK_FALSE(panel.noteButton(0).isVisible());
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

TEST_CASE("PRISM shows a Cut and R candidate and binds A/B and Save As to that document")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    ReleaseMatchFlow flow;
    std::vector<app::CandidateSaveAs> requests;
    std::vector<std::vector<float>> plays;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool) {
        plays.push_back(audio.samples);
        status = { true, start };
        return std::string();
    };
    output.stop = [&] { status = {}; };
    output.status = [&] { return status; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               [&requests](app::CandidateSaveAs request) { requests.push_back(std::move(request)); },
                               output, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markWithAudition(prism, "0-57600", [&] { plays.clear(); });
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    INFO(model.error);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto& result = prism.matchResult();
    REQUIRE(result.changes.size() == 2);
    const auto candidate = result.candidateDocument;
    REQUIRE(candidate != nullptr);
    CHECK(presetValue(*candidate, "Filter 1 Cutoff") != presetValue(*flow.live, "Filter 1 Cutoff"));
    CHECK(presetValue(*candidate, "Amp Envelope Release") != presetValue(*flow.live, "Amp Envelope Release"));

    // MATCH shows both changes of the one candidate with the editor formatter.
    const auto* cutSpec = ui::findControl("Filter 1 Cutoff");
    const auto* releaseSpec = ui::findControl("Amp Envelope Release");
    REQUIRE(cutSpec != nullptr);
    REQUIRE(releaseSpec != nullptr);
    const auto display = [](const preset::PresetDocument& document, const ui::ControlSpec& spec, double raw) {
        return juce::String(juce::CharPointer_UTF8(ui::formatDisplayValue(document, spec, raw).c_str()));
    };
    const juce::String arrow { juce::CharPointer_UTF8("\xe2\x86\x92") };
    CHECK(prism.panel().changeRow(0).model().title
          == "Filter 1 Cutoff " + display(*flow.live, *cutSpec, result.changes[0].startValue) + " " + arrow + " "
              + display(*candidate, *cutSpec, result.changes[0].value));
    MESSAGE(prism.panel().changeRow(0).model().title << " | " << prism.panel().changeRow(1).model().title);
    CHECK(prism.panel().changeRow(1).isVisible());
    CHECK(prism.panel().changeRow(1).model().id == "Amp Envelope Release");
    CHECK(prism.panel().changeRow(1).model().title
          == "Amp Envelope Release " + display(*flow.live, *releaseSpec, result.changes[1].startValue) + " " + arrow
              + " " + display(*candidate, *releaseSpec, result.changes[1].value));

    // The A/B render after the search is of the same candidate.
    CHECK(flow.renders.load() == result.renders + 1);
    {
        const std::scoped_lock lock(flow.renderedMutex);
        CHECK(flow.lastRendered == *candidate->bytes());
    }
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(plays.size() == 1);

    // Save As sends the same document with both edits. The editor preset keeps its bytes.
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].document == candidate);
    CHECK(requests[0].current());
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(flow.generation.load() == 1);

    // A stale result hides both change lines.
    ++flow.generation;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK_FALSE(prism.panel().changeRow(0).isVisible());
    CHECK_FALSE(prism.panel().changeRow(1).isVisible());
    CHECK_FALSE(requests[0].current());
}

TEST_CASE("PRISM stops and retries an active Source Level match and saves that exact control")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    LevelMatchFlow flow;
    std::vector<app::CandidateSaveAs> requests;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(
        shell,
        directory.path() / "cache",
        {},
        {},
        flow.separator(),
        flow.analyzer(),
        flow.presetSource(),
        flow.renderer(),
        [&requests](app::CandidateSaveAs request) {
            requests.push_back(std::move(request));
        }, {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] {
        return model.state != ui::PrismImportState::Importing;
    });
    REQUIRE(model.stems.size() == 6);
    CHECK_FALSE(solstice::synth::runtimeFilterEnabled(*flow.live, 0));

    flow.hold = true;
    prism.act({ui::PrismActionKind::SelectStem, "bass"});
    startMatch(prism);
    waitFor(prism, [&flow] { return flow.renders.load() > 0; });
    CHECK(model.activity == "Matching active controls");
    prism.act({ui::PrismActionKind::Cancel, {}});
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Stopped);
    CHECK(prism.matchResult().candidateDocument == nullptr);

    flow.hold = false;
    prism.act({ui::PrismActionKind::SelectStem, "bass"});
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto& result = prism.matchResult();
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(result.fieldId == "Source 1 Level");
    CHECK(result.renders <= app::prismMaximumCandidateRenders + 1);
    CHECK(result.after.loss < result.before.loss);
    CHECK(model.match.control == "Source 1 Level");
    CHECK(model.match.owner == "Source 1");
    CHECK(model.match.after != model.match.before);
    CHECK(std::stod(presetValue(
              *result.candidateDocument, "Source 1 Level"))
          == doctest::Approx(result.value).epsilon(1.0e-12));
    CHECK(presetValue(*result.candidateDocument, "Filter 1 Cutoff")
          .empty());
    CHECK(flow.analyses.load() == 1);

    const auto candidate = result.candidateDocument;
    prism.act({ui::PrismActionKind::SaveCandidate, {}});
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].document == candidate);
    REQUIRE(requests[0].current);
    CHECK(requests[0].current());
}

TEST_CASE("PRISM stops a cancelled match, runs it again, and drops a match after a preset edit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });

    flow.hold = true;
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitFor(prism, [&flow] { return flow.renders.load() > 0; });
    CHECK(model.activity == "Matching active controls");
    CHECK(prism.panel().cancelButton().isVisible());
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Stopped);
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK(prism.panel().matchCaption().getText() == "Matching stopped. Select Start matching to try again.");
    CHECK_FALSE(prism.panel().matchScoreLine().isVisible());

    // The same stem runs the match again with its notes and no new analysis.
    flow.hold = false;
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::None);
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(flow.analyses.load() == 1);

    // An edit of the editor preset during the match makes its result stale.
    flow.editDuringRender = true;
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    startMatch(prism);
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.error.isEmpty());
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK(prism.panel().matchCaption().getText() == "The editor preset changed. Select Start matching to match it again.");
    CHECK(*flow.live->bytes() == flow.liveBytes);

    // Without a preset source or renderer, notes start no match.
    ui::AppShell other;
    prepare(other);
    app::PrismController plain(other, directory.path() / "plain", {}, {}, flow.separator(), flow.analyzer());
    importSource(plain, source);
    markAndSeparate(plain, "0-57600");
    waitFor(plain, [&plain] { return plain.panel().model().state != ui::PrismImportState::Importing; });
    plain.act({ ui::PrismActionKind::SelectStem, "bass" });
    waitFor(plain, [&plain] { return plain.panel().model().notesState == ui::PrismNotesState::Ready; });
    CHECK(plain.panel().model().state == ui::PrismImportState::Idle);
    CHECK(plain.panel().model().match.state == ui::PrismMatchState::None);
}

TEST_CASE("PRISM asks for an active field and drops a shown result after a preset edit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, MatchFlow::frames);
    MatchFlow flow;
    flow.live = noActiveFields();
    flow.liveBytes = *flow.live->bytes();
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    markAndSeparate(prism, "0-57600");
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });

    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    INFO(model.error);
    CHECK(model.match.state == ui::PrismMatchState::FieldOff);
    CHECK(prism.matchResult().status == app::PrismFieldMatchStatus::FieldInactive);
    CHECK(flow.renders.load() == 0);
    CHECK(model.error.isEmpty());
    CHECK_FALSE(prism.panel().matchScoreLine().isVisible());
    CHECK(prism.panel().matchChangeLine().getText() == "Filter 1 is off, so Filter 1 Cutoff has no effect.");
    CHECK(prism.panel().matchCaption().getText() == "Choose a preset with Filter 1 on, then select Bass again.");
    CHECK(*flow.live->bytes() == flow.liveBytes);

    // The user opens a preset with Filter 1 and a source on. The shown result is old at the next drain.
    flow.live = filterPreset(0.25);
    flow.liveBytes = *flow.live->bytes();
    ++flow.generation;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK(prism.panel().matchCaption().getText()
          == "The editor preset changed. Select Start matching to match it again.");

    // The same stem runs the match again for the new preset.
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    REQUIRE(prism.matchResult().candidateDocument != nullptr);
    CHECK(flow.analyses.load() == 1);

    // An edit after the match ends drops the shown score, change, and candidate.
    ++flow.generation;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK_FALSE(prism.panel().matchScoreLine().isVisible());
    CHECK_FALSE(prism.panel().matchChangeLine().isVisible());
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

namespace
{
// Two clips of one generated source. Clip 1 holds C4 and clip 2 holds G4, both rendered from the same target preset.
// The fake separator publishes each stem below its own clip folder, and the analyzer reports the note of the clip.
struct TwoClipFlow : MatchFlow
{
    std::vector<app::PrismNote> secondNotes { { 0.10, 0.80, 67, 391.9954, 0.95F } };
    std::string secondStem;
    std::mutex mutex;
    std::vector<app::PrismSeparationClip> clips;
    std::vector<app::PrismNoteAnalysisInput> inputs;
    std::atomic<bool> holdSeparation { false };

    TwoClipFlow()
        : TwoClipFlow(filterPreset(0.25), filterPreset(0.62), { { 0.10, 0.80, 60, 261.6256, 0.95F } },
                      { { 0.10, 0.80, 67, 391.9954, 0.95F } })
    {
    }

    TwoClipFlow(std::shared_ptr<const preset::PresetDocument> starting,
                const std::shared_ptr<const preset::PresetDocument>& target, std::vector<app::PrismNote> firstNotes,
                std::vector<app::PrismNote> clipTwoNotes)
        : MatchFlow(std::move(starting), target, std::move(firstNotes)), secondNotes(std::move(clipTwoNotes))
    {
        const auto reference = app::renderPrismNotes(*target, { secondNotes, 0, 48000, frames }, {});
        REQUIRE(reference.ok());
        secondStem = wavBytes(reference);
    }

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>& cancelled, const app::PrismProgress&) {
            {
                const std::lock_guard lock(mutex);
                clips.push_back(clip);
            }
            app::PrismSeparationResult result;
            while (holdSeparation && !cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (cancelled()) {
                result.status = app::PrismSeparationStatus::Cancelled;
                return result;
            }
            result.status = app::PrismSeparationStatus::Ready;
            const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
                / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame));
            const auto& bytes = clip.startFrame == 0 ? stem : secondStem;
            for (std::size_t index = 0; index < app::prismStemNames.size(); ++index) {
                const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
                if (!publishFakeStem(cache, folder / (name + ".wav"), bytes, result))
                    break;
            }
            return result;
        };
    }

    app::PrismNoteAnalyzer analyzer()
    {
        return [this](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput& input,
                      const std::function<bool()>&) {
            {
                const std::lock_guard lock(mutex);
                inputs.push_back(input);
            }
            app::PrismNoteAnalysisResult result;
            result.status = app::PrismNoteAnalysisStatus::Ready;
            result.notes = input.clipStartFrame == 0 ? notes : secondNotes;
            return result;
        };
    }

    std::size_t separations()
    {
        const std::lock_guard lock(mutex);
        return clips.size();
    }

    std::size_t analysisCalls()
    {
        const std::lock_guard lock(mutex);
        return inputs.size();
    }
};
} // namespace

TEST_CASE("PRISM keeps two nonadjacent clips with their own stems, notes, match, candidate, and audio")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    TwoClipFlow flow;
    solstice::host::LivePreviewStatus status;
    int plays = 0;
    int stops = 0;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio&, std::size_t start, bool) {
        ++plays;
        status = { true, start };
        return std::string();
    };
    output.stop = [&] {
        ++stops;
        status = {};
    };
    output.status = [&] { return status; };
    std::vector<app::CandidateSaveAs> saves;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               [&saves](app::CandidateSaveAs request) { saves.push_back(std::move(request)); }, output, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    const auto idle = [&model] { return model.state != ui::PrismImportState::Importing; };
    // The source audio loads first, so each new mark plays its clip once.
    waitFor(prism, [&model] { return model.listen.canPlay; });

    // Clip 1 runs the single-clip flow: separation, notes, and a match of C4.
    CHECK(model.clips.empty());
    prism.act({ ui::PrismActionKind::AddClip, {} });
    CHECK(model.clips.empty());
    markAndSeparate(prism, "0-57600");
    waitFor(prism, idle);
    REQUIRE(model.clips.size() == 1);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    INFO(model.error);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto firstStem = prism.selectedStemPath();
    const auto firstStemBytes = fileBytes(firstStem);
    const auto firstCandidate = prism.matchResult().candidateDocument;
    REQUIRE(firstCandidate != nullptr);
    REQUIRE(prism.matchResult().render.notes.size() == 1);
    CHECK(prism.matchResult().render.notes.front().midiNote == 60);
    REQUIRE(model.notes.size() == 1);
    CHECK(model.notes.front().midiNote == 60);
    const auto firstScore = model.match.afterScore;
    CHECK(model.listen.playing == ui::PrismListenState::Clip);
    CHECK(stops == 0);
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(model.listen.playing == ui::PrismListenState::None);
    CHECK(model.match.playing == ui::PrismAuditionState::Candidate);

    // Add clip stops the audio and selects an empty second slot. Clip 1 keeps its range.
    prism.act({ ui::PrismActionKind::AddClip, {} });
    CHECK(stops == 1);
    REQUIRE(model.clips.size() == 2);
    CHECK(model.selectedClip == 1);
    CHECK(model.clips[0].start == 0);
    CHECK(model.clips[0].end == 57600);
    CHECK(model.clipStart == model.clipEnd);
    CHECK(model.stems.empty());
    CHECK(model.notesState == ui::PrismNotesState::None);
    CHECK(model.match.state == ui::PrismMatchState::None);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    prism.act({ ui::PrismActionKind::AddClip, {} });
    CHECK(model.clips.size() == 2);

    // A clip that overlaps or touches clip 1 starts no job, so two passages never form one input.
    markAndSeparate(prism, "30000-80000");
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error == "Clip 2 touches clip 1. Leave a gap between the clips, then mark it again.");
    markAndSeparate(prism, "57600-100000");
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(flow.separations() == 1);
    CHECK(model.clips[1].start == model.clips[1].end);

    // A cancelled separation of clip 2 leaves clip 1 unchanged. A clip switch waits for an idle panel.
    flow.holdSeparation = true;
    markAndSeparate(prism, "72000-129600");
    CHECK(model.state == ui::PrismImportState::Importing);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.selectedClip == 1);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, idle);
    flow.holdSeparation = false;
    CHECK(model.stems.empty());
    CHECK(model.clips[1].start == 72000);
    const auto analyses = flow.analysisCalls();
    const auto renders = flow.renders.load();
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.selectedClip == 0);
    CHECK(model.clipStart == 0);
    CHECK(model.clipEnd == 57600);
    CHECK(model.stems.size() == 6);
    CHECK(model.selectedStem == "bass");
    CHECK(prism.selectedStemPath() == firstStem);
    REQUIRE(model.notes.size() == 1);
    CHECK(model.notes.front().midiNote == 60);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(model.match.afterScore == firstScore);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    CHECK(prism.matchResult().candidateDocument == firstCandidate);

    // Clip 2 runs its own separation, notes, and match of G4 from its own stem.
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(model.clipStart == 72000);
    CHECK(model.clipEnd == 129600);
    CHECK(model.match.state == ui::PrismMatchState::None);
    markAndSeparate(prism, "72000-129600");
    waitFor(prism, idle);
    REQUIRE(model.stems.size() == 6);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto secondStem = prism.selectedStemPath();
    CHECK(secondStem != firstStem);
    CHECK(secondStem.parent_path().filename() == "72000-129600");
    CHECK(flow.analysisCalls() == analyses + 1);
    CHECK(flow.inputs.back().stemPath == secondStem);
    CHECK(flow.inputs.back().clipStartFrame == 72000);
    REQUIRE(model.notes.size() == 1);
    CHECK(model.notes.front().midiNote == 67);
    CHECK(model.notes.front().startSeconds == doctest::Approx(1.6));
    const auto secondCandidate = prism.matchResult().candidateDocument;
    REQUIRE(secondCandidate != nullptr);
    CHECK(secondCandidate != firstCandidate);
    REQUIRE(prism.matchResult().render.notes.size() == 1);
    CHECK(prism.matchResult().render.notes.front().midiNote == 67);
    CHECK(flow.renders.load() > renders);

    // Save As belongs to the candidate of its clip. A switch makes the open Save As refuse the write.
    prism.act({ ui::PrismActionKind::PlayReference, {} });
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(saves.size() == 1);
    CHECK(saves[0].document == secondCandidate);
    CHECK(saves[0].current());
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK_FALSE(saves[0].current());
    CHECK(prism.matchResult().candidateDocument == firstCandidate);
    saves[0].saved(directory.path() / "Lead PRISM.equatorpreset");
    CHECK(model.match.savedName.isEmpty());
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(saves.size() == 2);
    CHECK(saves[1].document == firstCandidate);
    CHECK(saves[1].current());
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(model.match.savedName == "Lead PRISM");
    CHECK(prism.matchResult().candidateDocument == secondCandidate);

    // Clip switches stop the audio of the old clip.
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(model.match.playing == ui::PrismAuditionState::Candidate);
    const auto stopped = stops;
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(stops == stopped + 1);
    CHECK(model.match.playing == ui::PrismAuditionState::None);
    prism.act({ ui::PrismActionKind::SelectClip, "1" });

    // A preset edit makes the result of each clip old, also of the clip that is not selected.
    ++flow.generation;
    prism.drain();
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK(prism.matchResult().candidateDocument == nullptr);
    CHECK(model.notes.size() == 1);

    // The cache keeps one entry for each clip. A new mark of clip 1 reuses its stem files without a change.
    markAndSeparate(prism, "0-57600");
    waitFor(prism, idle);
    CHECK(flow.separations() == 4);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    CHECK(prism.selectedStemPath() == firstStem);
    CHECK(fileBytes(firstStem) == firstStemBytes);
    waitForMatch(prism);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(prism.matchResult().render.notes.front().midiNote == 60);
    CHECK(fileBytes(secondStem) != firstStemBytes);
    CHECK(model.clips.size() == 2);
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(plays > 0);
}

namespace
{
// Two clips of one source with the notes of a known Cut and R preset. Clip 1 holds C4 and clip 2 holds G4, and each
// clip has a tail after its note.
struct PairFlow : TwoClipFlow
{
    PairFlow(std::vector<app::PrismNote> clipTwoNotes = { { 0.20, 0.50, 67, 391.9954, 0.95F } })
        : TwoClipFlow(releasePreset(0.25, 0.01), releasePreset(0.60, 0.11), { { 0.10, 0.45, 60, 261.6256, 0.95F } },
                      std::move(clipTwoNotes))
    {
    }
};

// Marks both clips and waits for the automatic match of each clip. Clip 2 stays selected.
void markBothClips(app::PrismController& prism)
{
    const auto& model = prism.panel().model();
    const auto idle = [&model] { return model.state != ui::PrismImportState::Importing; };
    markAndSeparate(prism, "0-57600");
    waitFor(prism, idle);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    prism.act({ ui::PrismActionKind::AddClip, {} });
    markAndSeparate(prism, "72000-129600");
    waitFor(prism, idle);
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    startMatch(prism);
    waitForMatch(prism, slowMatchDeadline);
    waitFor(prism, idle);
}
} // namespace

TEST_CASE("PRISM match time limit keeps a From scratch pair result and restores the saved limit")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    app::PrismJointMatchers matchers;
    matchers.scratchField = [&](const auto&, const auto&, const auto&, const auto&, const auto&, const auto&) {
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::NoImprovement;
        result.candidateDocument = flow.live;
        result.before = result.after = { true, 0.5, 50 };
        return result;
    };
    const auto candidate = filterPreset(0.62);
    matchers.scratchPair = [&](const auto& request, const auto&, const auto&, const auto&, const auto& stop, const auto&) {
        if (request.scored)
            request.scored(2, 90, 90);
        auto first = request.clips[0].reference;
        auto second = request.clips[1].reference;
        std::fill(first.samples.begin(), first.samples.end(), 0.1f);
        std::fill(second.samples.begin(), second.samples.end(), -0.1f);
        request.trial(1, 0, 4, { first, second });
        solstice::prism::PrismSearchGeneration plot;
        plot.generation = 1;
        plot.samples = { { 0.2, 0.4, 0.5, 1, 0, { 0.2, 0.4 } } };
        request.search(plot);
        while (!stop())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        app::PrismPairMatchResult result;
        result.status = app::PrismFieldMatchStatus::Cancelled;
        result.before = { true, 0.5, 50 };
        result.after = { true, 0.1, 90 };
        result.candidateDocument = candidate;
        return result;
    };
    juce::PropertySet settings;
    settings.setValue("prism.matchSeconds", 1);
    float played = 0.0f;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t, bool) {
        played = audio.samples.front();
        return std::string {};
    };
    output.stop = [] {};
    output.status = [] { return solstice::host::LivePreviewStatus {}; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, output, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    prism.useMatchSettings(settings);
    importSource(prism, source);
    CHECK(prism.panel().matchTimeLimit().model().value == 1);
    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    markBothClips(prism);
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&] { return prism.panel().model().matchPaused; });
    REQUIRE(prism.panel().model().match.search.samples.size() == 1);
    CHECK(prism.panel().model().match.search.samples.front().render == 4);
    played = 0.0f;
    const auto before = flow.renders.load();
    prism.act({ ui::PrismActionKind::PreviewImprovement, "scratch", 0, prism.panel().model().activeMatchRun, 4 });
    CHECK(played < 0.0f);
    CHECK(flow.renders.load() == before);
    prism.act({ ui::PrismActionKind::StopAndKeep, {}, 0, prism.panel().model().activeMatchRun });
    waitForMatch(prism);
    const auto& match = prism.panel().model().match;
    CHECK(match.pair);
    CHECK(match.scratch);
    CHECK(match.timeLimitNotice.contains("Match stopped"));
    REQUIRE(match.scores.size() == 1);
    CHECK(match.scores.front().renders == 2);
    CHECK(prism.pairMatchResult().candidateDocument == candidate);
    CHECK(prism.pairMatchResult().refinementIncomplete);
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&] { return match.scores.size() == 1 && prism.panel().model().activeMatchRun != 0; });
    const auto run = prism.panel().model().activeMatchRun;
    prism.act({ ui::PrismActionKind::ExtendMatch, {}, 0, run });
    CHECK(prism.panel().model().activeMatchSeconds == 61);
    CHECK(settings.getIntValue("prism.matchSeconds") == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    prism.drain();
    REQUIRE(prism.panel().model().activeMatchRun == run);
    prism.act({ ui::PrismActionKind::StopAndKeep, {}, 0, run });
    waitForMatch(prism, std::chrono::seconds(5));
    CHECK(prism.panel().model().activeMatchRun == 0);
    CHECK(match.timeLimitNotice.contains("Match stopped"));
    CHECK_FALSE(match.timeLimitNotice.contains("Time limit"));
    CHECK(prism.pairMatchResult().candidateDocument == candidate);
    CHECK(match.scores.size() == 1);
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

TEST_CASE("PRISM reports a missing pair model without running another matcher")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    auto matchers = flow.matchers();
    matchers.pair = {};
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {},
                               flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, matchers);
    importSource(prism, source);
    markBothClips(prism);
    const auto& model = prism.panel().model();
    REQUIRE(model.canMatchBoth);
    const auto renders = flow.renders.load();
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&model] {
        return model.state == ui::PrismImportState::Failed
            && model.error.contains("match model");
    });
    CHECK(flow.renders.load() == renders);
    CHECK(*flow.live->bytes() == flow.liveBytes);
    CHECK(prism.pairMatchResult().candidateDocument == nullptr);
}

TEST_CASE("PRISM matches both clips with one candidate and keeps the result of each clip")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    solstice::host::LivePreviewStatus status;
    std::vector<std::size_t> playedFrames;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool) {
        playedFrames.push_back(audio.frames);
        status = { true, start };
        return std::string();
    };
    output.stop = [&] { status = {}; };
    output.status = [&] { return status; };
    std::vector<app::CandidateSaveAs> saves;
    std::uint64_t opens = 0;
    app::PrismCandidateEditor editor;
    editor.open = [&opens](std::shared_ptr<const preset::PresetDocument>) { return ++opens; };
    editor.owns = [](std::uint64_t) { return true; };
    editor.discard = [](std::uint64_t) {};
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               [&saves](app::CandidateSaveAs request) { saves.push_back(std::move(request)); }, output, editor, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    const auto idle = [&model] { return model.state != ui::PrismImportState::Importing; };
    CHECK_FALSE(model.canMatchBoth);
    markBothClips(prism);
    INFO(model.error);
    REQUIRE(model.selectedClip == 1);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    const auto secondCandidate = prism.matchResult().candidateDocument;
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    const auto firstCandidate = prism.matchResult().candidateDocument;
    REQUIRE(firstCandidate != nullptr);
    REQUIRE(secondCandidate != nullptr);
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(model.canMatchBoth);
    CHECK(prism.panel().matchBothButton().isVisible());

    // Match both clips renders each clip separately with one candidate and shows the score of each clip.
    const auto before = flow.renders.load();
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    CHECK(model.activity == "Matching both clips");
    CHECK_FALSE(model.canMatchBoth);
    waitFor(prism, idle, slowMatchDeadline);
    REQUIRE(model.match.state == ui::PrismMatchState::Improved);
    CHECK(model.match.pair);
    const auto& pair = prism.pairMatchResult();
    REQUIRE(pair.status == app::PrismFieldMatchStatus::Improved);
    MESSAGE("Pair score " << pair.before.score << " to " << pair.after.score << " in " << pair.renders << " renders");
    CHECK(pair.renders <= app::prismMaximumPairRenders);
    CHECK(flow.renders.load() - before == pair.renders + 1);
    const auto pairCandidate = pair.candidateDocument;
    REQUIRE(pairCandidate != nullptr);
    CHECK(pairCandidate != firstCandidate);
    CHECK(pairCandidate != secondCandidate);
    CHECK(prism.matchResult().candidateDocument == pairCandidate);
    CHECK(model.match.clipAfter[0] == static_cast<int>(pair.clipAfter[0].score));
    CHECK(model.match.clipAfter[1] == static_cast<int>(pair.clipAfter[1].score));
    CHECK(prism.panel().matchClipScoresLine().isVisible());
    CHECK(prism.panel().matchClipScoresLine().getText().startsWith("Clip 1 "));
    CHECK_FALSE(prism.panel().openCandidateButton().isVisible());
    CHECK(model.match.rootNote == -1);

    // A/B plays clip 2, which was selected at the start. The last render is the candidate with the clip 2 note.
    {
        const std::scoped_lock lock(flow.renderedMutex);
        CHECK(flow.lastRendered == *pairCandidate->bytes());
        REQUIRE(flow.lastRequest.notes.size() == 1);
        CHECK(flow.lastRequest.notes.front().midiNote == 67);
    }
    REQUIRE(prism.matchResult().render.notes.size() == 1);
    CHECK(prism.matchResult().render.notes.front().midiNote == 67);
    prism.act({ ui::PrismActionKind::PlayCandidate, {} });
    CHECK(model.match.playing == ui::PrismAuditionState::Candidate);
    CHECK(playedFrames.back() == MatchFlow::frames);
    prism.act({ ui::PrismActionKind::OpenCandidate, {} });
    CHECK(opens == 0);

    // Save As sends the exact pair candidate and checks the pair again before the write.
    prism.act({ ui::PrismActionKind::SaveCandidate, {} });
    REQUIRE(saves.size() == 1);
    CHECK(saves[0].document == pairCandidate);
    CHECK(saves[0].current());
    saves[0].saved(directory.path() / "Lead PRISM.equatorpreset");
    CHECK(model.match.savedName == "Lead PRISM");

    // A switch shows the result of each clip again. The pair result goes away, so its Save As refuses the write.
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK_FALSE(model.match.pair);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(prism.matchResult().candidateDocument == firstCandidate);
    CHECK_FALSE(saves[0].current());
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK_FALSE(model.match.pair);
    CHECK(prism.matchResult().candidateDocument == secondCandidate);
    CHECK_FALSE(prism.panel().matchClipScoresLine().isVisible());

    // Cancel leaves the result of each clip in place.
    flow.hold = true;
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    CHECK(model.state == ui::PrismImportState::Importing);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, idle);
    flow.hold = false;
    CHECK_FALSE(model.match.pair);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(prism.matchResult().candidateDocument == secondCandidate);
    CHECK(prism.pairMatchResult().candidateDocument == nullptr);

    // A Cancel after the runner completed the job, but before the controller drains its result, also wins.
    const auto completionRequests = flow.renders.load();
    const auto completionEngineRenders = flow.engineRenders.load();
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    REQUIRE(model.state == ui::PrismImportState::Importing);
    const auto deadline = std::chrono::steady_clock::now() + slowMatchDeadline;
    bool completed = false;
    while (!completed && std::chrono::steady_clock::now() < deadline) {
        for (const auto& update : prism.runner().drainUpdates(64))
            completed = completed || update.status == app::PrismJobStatus::Completed;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    MESSAGE("Pair completion: " << flow.renders.load() - completionRequests << " render requests, "
                                << flow.engineRenders.load() - completionEngineRenders << " engine renders");
    REQUIRE(completed);
    CHECK(model.state == ui::PrismImportState::Importing);
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, idle);
    CHECK_FALSE(model.match.pair);
    CHECK(model.match.state == ui::PrismMatchState::Improved);
    CHECK(prism.matchResult().candidateDocument == secondCandidate);
    CHECK(prism.pairMatchResult().candidateDocument == nullptr);
    REQUIRE(prism.jobTray().model().last.has_value());
    CHECK(prism.jobTray().model().last->state == ui::PrismJobState::Stopped);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(prism.matchResult().candidateDocument == firstCandidate);
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(prism.matchResult().candidateDocument == secondCandidate);

    // A preset edit during the pair match makes it stale. The late result never shows.
    flow.editDuringRender = true;
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, idle);
    CHECK_FALSE(model.match.pair);
    CHECK(prism.pairMatchResult().candidateDocument == nullptr);
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.match.state == ui::PrismMatchState::Stale);
    CHECK(*flow.live->bytes() == flow.liveBytes);
}

TEST_CASE("PRISM matches both clips only when each clip has a tail after its last note")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    // Clip 2 ends 0.05 s after its note.
    PairFlow flow({ { 0.10, 1.15, 67, 391.9954, 0.95F } });
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(),
                               {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, flow.matchers());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    markBothClips(prism);
    const auto result = prism.matchResult().candidateDocument;
    const auto state = model.match.state;
    REQUIRE(model.canMatchBoth);
    const auto renders = flow.renders.load();
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    CHECK(model.state == ui::PrismImportState::Failed);
    CHECK(model.error
          == "Clip 2 ends less than 0.1 s after its last note. Mark each clip with at least 0.1 s after the last "
             "note, then match both clips again.");
    CHECK(flow.renders.load() == renders);
    CHECK_FALSE(model.match.pair);
    CHECK(model.match.state == state);
    CHECK(prism.matchResult().candidateDocument == result);
}

TEST_CASE("PRISM keeps the prior pair and clip results when a pair rematch fails")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    std::atomic<bool> fail { false };
    auto matchers = flow.matchers();
    const auto pair = matchers.pair;
    matchers.pair = [&, pair](const app::PrismPairMatchRequest& request,
                              const std::vector<std::filesystem::path>& paths,
                              const app::PrismCandidateRenderer& render,
                              const std::function<bool()>& current,
                              const std::function<bool()>& cancelled,
                              const app::PrismMatchProgress& progress) -> std::optional<app::PrismPairMatchResult> {
        return fail ? std::nullopt : pair(request, paths, render, current, cancelled, progress);
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
                               matchers);
    importSource(prism, source);
    markBothClips(prism);
    const auto& model = prism.panel().model();
    const auto clip = prism.matchResult().candidateDocument;
    REQUIRE(clip != nullptr);
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; }, slowMatchDeadline);
    REQUIRE(model.match.pair);
    const auto candidate = prism.pairMatchResult().candidateDocument;
    REQUIRE(candidate != nullptr);
    fail = true;
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&model] { return model.state == ui::PrismImportState::Failed; });
    CHECK(model.error.contains("match model"));
    CHECK(model.match.pair);
    CHECK(prism.pairMatchResult().candidateDocument == candidate);
    CHECK(prism.matchResult().candidateDocument == candidate);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK_FALSE(model.match.pair);
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(prism.matchResult().candidateDocument == clip);
}

TEST_CASE("PRISM keeps the prior pair and its mode when a pair match in the new mode fails or stops")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    bool cancel = false;
    SUBCASE("the From scratch pair match fails") {}
    SUBCASE("the user cancels the From scratch pair match") { cancel = true; }
    std::atomic<int> scratchPairs { 0 };
    auto matchers = flow.matchers();
    matchers.scratchField = [](const auto&, const auto&, const auto&, const auto&, const auto&, const auto&)
        -> std::optional<app::PrismFieldMatchResult> { return std::nullopt; };
    matchers.scratchPair = [&](const auto&, const auto&, const auto&, const auto&,
                               const std::function<bool()>& cancelled, const auto&)
        -> std::optional<app::PrismPairMatchResult> {
        ++scratchPairs;
        while (cancel && !cancelled())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return std::nullopt;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
                               matchers);
    importSource(prism, source);
    prism.act({ ui::PrismActionKind::SelectMatchMode, "factory" });
    markBothClips(prism);
    const auto& model = prism.panel().model();
    const auto clip = prism.matchResult().candidateDocument;
    REQUIRE(clip != nullptr);
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; }, slowMatchDeadline);
    REQUIRE(model.match.pair);
    REQUIRE_FALSE(model.match.scratch);
    const auto candidate = prism.pairMatchResult().candidateDocument;
    REQUIRE(candidate != nullptr);

    prism.act({ ui::PrismActionKind::SelectMatchMode, "scratch" });
    prism.act({ ui::PrismActionKind::MatchBothClips, {} });
    if (cancel) {
        waitFor(prism, [&scratchPairs] { return scratchPairs.load() == 1; });
        prism.act({ ui::PrismActionKind::Cancel, {} });
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    } else {
        waitFor(prism, [&model] { return model.state == ui::PrismImportState::Failed; });
        CHECK(model.error.contains("From scratch model"));
    }
    CHECK(scratchPairs.load() == 1);
    CHECK(model.matchMode == "scratch");
    CHECK(model.match.pair);
    CHECK_FALSE(model.match.scratch);
    CHECK(prism.pairMatchResult().candidateDocument == candidate);
    CHECK(prism.matchResult().candidateDocument == candidate);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK_FALSE(model.match.pair);
    prism.act({ ui::PrismActionKind::SelectClip, "1" });
    CHECK(prism.matchResult().candidateDocument == clip);
}

TEST_CASE("PRISM rejects stale pair snapshots and cancellations and keeps a current prior pair")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 144000);
    PairFlow flow;
    const auto prior = filterPreset(0.62);
    const auto next = filterPreset(0.65);
    std::atomic<bool> rematch {false}, posted {false};
    bool queued = false, edit = false;
    SUBCASE("queued snapshot after edit") { queued = true; edit = true; }
    SUBCASE("cancelled final candidate after edit") { edit = true; }
    SUBCASE("current cancellation keeps prior pair") { queued = true; }
    auto matchers = flow.matchers();
    matchers.field = [&](const auto&, const auto&, const auto&, const auto&, const auto&, const auto&)
        -> std::optional<app::PrismFieldMatchResult> {
        app::PrismFieldMatchResult result;
        result.status = app::PrismFieldMatchStatus::NoImprovement;
        result.before = result.after = {true, 0.1, 90};
        result.startingDocument = result.candidateDocument = prior;
        return result;
    };
    matchers.pair = [&](const auto&, const auto&, const auto&, const auto&,
                        const std::function<bool()>& cancelled, const app::PrismMatchProgress& progress)
        -> std::optional<app::PrismPairMatchResult> {
        if (!rematch)
            return nativeSnapshot(prior);
        if (queued)
            progress(nativeSnapshot(next));
        posted = true;
        while (!cancelled())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        auto result = nativeSnapshot(next);
        result.status = app::PrismFieldMatchStatus::Cancelled;
        return result;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, flow.separator(), flow.analyzer(),
                               flow.presetSource(), flow.renderer(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
                               matchers);
    importSource(prism, source);
    markBothClips(prism);
    const auto& model = prism.panel().model();
    if (!edit) {
        prism.act({ui::PrismActionKind::MatchBothClips, {}});
        waitFor(prism, [&model] { return model.match.pair; });
        REQUIRE(prism.pairMatchResult().candidateDocument == prior);
    }
    rematch = true;
    prism.act({ui::PrismActionKind::MatchBothClips, {}});
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!posted && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(posted.load());
    if (edit) {
        ++flow.generation;
        if (queued) {
            prism.drain();
            CHECK_FALSE(model.match.pair);
            CHECK(prism.pairMatchResult().candidateDocument == nullptr);
        }
    }
    prism.act({ui::PrismActionKind::Cancel, {}});
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    if (edit) {
        CHECK_FALSE(model.match.pair);
        CHECK_FALSE(model.match.hasCandidate);
        CHECK(prism.pairMatchResult().candidateDocument == nullptr);
        CHECK(prism.matchResult().candidateDocument == nullptr);
    } else {
        CHECK(model.match.pair);
        CHECK(model.match.hasCandidate);
        CHECK(prism.pairMatchResult().candidateDocument == prior);
    }
}

namespace
{
constexpr std::size_t kChoiceFrames = 24000;

std::vector<float> tone(double hz, float amplitude)
{
    std::vector<float> samples(kChoiceFrames);
    for (std::size_t index = 0; index < samples.size(); ++index)
        samples[index] = amplitude * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz * static_cast<double>(index) / 48000.0));
    return samples;
}

std::vector<float> noise(float amplitude)
{
    std::vector<float> samples(kChoiceFrames);
    std::uint32_t state = 12345;
    for (auto& sample : samples) {
        state = state * 1664525U + 1013904223U;
        sample = amplitude * (static_cast<float>(state >> 8) / 8388608.0F - 1.0F);
    }
    return samples;
}

double rms(const std::vector<float>& samples)
{
    double sum = 0.0;
    for (const auto sample : samples)
        sum += static_cast<double>(sample) * sample;
    return std::sqrt(sum / static_cast<double>(samples.size()));
}

std::string wavText(
    const std::vector<float>& samples,
    int channelCount = 1,
    double sampleRate = 48000.0,
    int bitsPerSample = 32,
    juce::AudioFormatWriterOptions::SampleFormat sampleFormat =
        juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)
{
    juce::MemoryBlock bytes;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(bytes, false);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(sampleRate).withNumChannels(channelCount)
        .withBitsPerSample(bitsPerSample).withSampleFormat(sampleFormat);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data(), samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, channelCount, static_cast<int>(samples.size())));
    writer.reset();
    return { static_cast<const char*>(bytes.getData()), bytes.getSize() };
}

// Six stems of one clip. The target is a quiet A4 in Piano. Drums has loud noise and Guitar a loud Eb4, so both
// distractors are louder than the target but have little energy at A4.
std::array<std::vector<float>, 6> choiceStems()
{
    std::array<std::vector<float>, 6> stems;
    for (auto& stem : stems)
        stem.assign(kChoiceFrames, 0.0F);
    stems[0] = noise(0.5F);
    stems[4] = tone(311.13, 0.4F);
    stems[5] = tone(440.0, 0.05F);
    return stems;
}

std::vector<std::filesystem::path> writeChoiceStems(app::PrismCache& cache, const std::filesystem::path& folder,
                                                     app::PrismSeparationResult* failure = nullptr)
{
    const auto stems = choiceStems();
    std::vector<std::filesystem::path> paths = std::vector<std::filesystem::path>(6);
    for (std::size_t index = 0; index < stems.size(); ++index) {
        const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
        const auto written = cache.publish(folder / (name + ".wav"), wavText(stems[index]));
        if (failure && written.state != app::PrismCacheWrite::Published
            && written.state != app::PrismCacheWrite::Existing) {
            failure->status = app::PrismSeparationStatus::IoError;
            failure->error = written.error;
            return {};
        }
        INFO(written.error);
        REQUIRE((written.state == app::PrismCacheWrite::Published || written.state == app::PrismCacheWrite::Existing));
        paths[index] = written.path;
    }
    return paths;
}

// Writes interleaved stereo frames as a 48 kHz float WAV.
std::string stereoWavText(const std::vector<float>& left, const std::vector<float>& right)
{
    juce::MemoryBlock bytes;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(bytes, false);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(32).withSampleFormat(
        juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { left.data(), right.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 2, static_cast<int>(left.size())));
    writer.reset();
    return { static_cast<const char*>(bytes.getData()), bytes.getSize() };
}
const std::vector<app::PrismNote> kStableA4 { { 0.0, 0.5, 69, 440.0, 0.9F } };
} // namespace

TEST_CASE("PRISM chooses the stem with the most energy at the stable clip pitch, not the loudest stem")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stems = writeChoiceStems(cache, "stems");
    const auto signals = choiceStems();
    REQUIRE(rms(signals[0]) > 5.0 * rms(signals[5]));
    REQUIRE(rms(signals[4]) > 5.0 * rms(signals[5]));

    const auto choice = app::choosePrismStem(stems, kStableA4);
    INFO(choice.error);
    CHECK(choice.status == app::PrismStemChoiceStatus::Measured);
    CHECK(choice.stem == 5);
    CHECK(choice.pitchFrames > 0);
    CHECK(choice.energy[5] > 10.0 * choice.energy[0]);
    CHECK(choice.energy[5] > 10.0 * choice.energy[4]);

    // Without stable pitch evidence, Other is an estimate. A note shorter than the stable limit is not evidence.
    for (const auto& pitches : { std::vector<app::PrismNote> {},
                                 std::vector<app::PrismNote> { { 0.1, 0.13, 69, 440.0, 0.9F } } }) {
        const auto weak = app::choosePrismStem(stems, pitches);
        CHECK(weak.status == app::PrismStemChoiceStatus::Estimate);
        CHECK(weak.stem == app::prismEstimateStem);
        CHECK(weak.pitchFrames == 0);
    }

    CHECK(app::choosePrismStem(stems, kStableA4, [] { return true; }).status == app::PrismStemChoiceStatus::Cancelled);
    auto missing = stems;
    missing[3] = directory.path() / "missing.wav";
    CHECK(app::choosePrismStem(missing, kStableA4).status == app::PrismStemChoiceStatus::Unavailable);
}

TEST_CASE("PRISM finds notes only after the user selects a stem and names the note model")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::PropertySet settings;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 48000);

    std::atomic<int> separations { 0 };
    app::PrismSeparator separator = [&separations](app::PrismCache& cache, std::string_view sourceId,
                                                   app::PrismSeparationClip clip, const std::function<bool()>&, const app::PrismProgress&) {
        ++separations;
        app::PrismSeparationResult result;
        result.status = app::PrismSeparationStatus::Ready;
        result.stems = writeChoiceStems(cache, std::filesystem::path("sources") / std::string(sourceId) / "clips"
                                                   / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame)),
                                        &result);
        return result;
    };
    std::mutex mutex;
    std::vector<app::PrismNoteAnalysisInput> inputs;
    std::atomic<bool> hold { false };
    std::atomic<bool> holding { false };
    std::atomic<bool> fail { false };
    std::atomic<bool> empty { false };
    // With ignoreCancel, the analyzer returns notes after Cancel, like a slow step without a safe point.
    std::atomic<bool> ignoreCancel { false };
    app::PrismNoteAnalyzer analyzer = [&](app::PrismCache&, std::string_view, const app::PrismNoteAnalysisInput& input,
                                          const std::function<bool()>& cancelled) {
        {
            const std::lock_guard lock(mutex);
            inputs.push_back(input);
        }
        holding = hold.load();
        while (hold && (ignoreCancel || !cancelled()))
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        holding = false;
        app::PrismNoteAnalysisResult result;
        result.status = cancelled() && !ignoreCancel ? app::PrismNoteAnalysisStatus::Cancelled
            : fail                                   ? app::PrismNoteAnalysisStatus::ModelUnavailable
                                                     : app::PrismNoteAnalysisStatus::Ready;
        if (fail)
            result.error = "The note model did not download.";
        if (result.status == app::PrismNoteAnalysisStatus::Ready && !empty)
            result.notes = kStableA4;
        return result;
    };
    const auto calls = [&] {
        const std::lock_guard lock(mutex);
        return inputs.size();
    };
    const auto lastInput = [&] {
        const std::lock_guard lock(mutex);
        return inputs.back();
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, separator, analyzer, {}, {}, {}, {});
    prism.useMatchSettings(settings);
    CHECK(prism.noteModel() == app::PrismNoteModel::Large);
    settings.setValue("prism.noteModel", 99);
    prism.useMatchSettings(settings);
    CHECK(prism.noteModel() == app::PrismNoteModel::Large);
    prism.selectNoteModel(1);
    CHECK(settings.getIntValue("prism.noteModel") == 1);
    CHECK(app::prismNoteTerms(prism.noteModel()) == "https://huggingface.co/MuScriptor/muscriptor-medium");
    importSource(prism, source);
    const auto& model = prism.panel().model();
    const auto idle = [&model] { return model.state != ui::PrismImportState::Importing; };

    // A separation selects no stem and starts no note analysis.
    markAndSeparate(prism, "0-24000");
    REQUIRE(prism.noteModelLocked());
    CHECK_FALSE(model.canChooseNoteModel);
    prism.selectNoteModel(2);
    CHECK(prism.noteModel() == app::PrismNoteModel::Medium);
    waitFor(prism, idle);
    INFO(model.error);
    CHECK(separations == 1);
    CHECK(model.stems.size() == 6);
    CHECK(model.selectedStem.isEmpty());
    CHECK(model.notesState == ui::PrismNotesState::None);
    CHECK(calls() == 0);
    CHECK(prism.jobTray().model().last.has_value());
    CHECK(prism.panel().nextStepLine().getText().contains("Select the stem that holds the synth."));

    // A chip starts the note analysis of that stem with the selected model and names the model while it runs.
    hold = true;
    prism.act({ ui::PrismActionKind::SelectStem, "piano" });
    waitFor(prism, [&] { return holding.load(); });
    CHECK(model.activity == "Preparing MuScriptor Medium for PIANO");
    CHECK(model.activityDetail == "The first use of MuScriptor Medium downloads 1.23 GB and the CPU runtime.");
    CHECK(model.notesState == ui::PrismNotesState::Running);
    CHECK(model.noteModel == "MuScriptor Medium");
    CHECK(prism.panel().notesCaption().getText() == "Preparing MuScriptor Medium for PIANO.");
    hold = false;
    waitFor(prism, idle);
    CHECK(lastInput().stemPath == prism.selectedStemPath());
    CHECK(lastInput().model == app::PrismNoteModel::Medium);
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(prism.panel().notesCaption().getText() == "MuScriptor Medium found 1 note in Piano.");

    // A NOTE MODEL change keeps the stems and the stem, saves the size, and finds the notes again with it.
    CHECK(model.canChooseNoteModel);
    CHECK(model.noteModelSize == "medium");
    prism.act({ ui::PrismActionKind::SelectNoteModel, "large" });
    CHECK(settings.getIntValue("prism.noteModel") == 2);
    CHECK(prism.noteModel() == app::PrismNoteModel::Large);
    CHECK(model.noteModelSize == "large");
    CHECK(model.selectedStem == "piano");
    waitFor(prism, idle);
    CHECK(separations == 1);
    CHECK(calls() == 2);
    CHECK(lastInput().model == app::PrismNoteModel::Large);
    CHECK(lastInput().stemPath.filename() == "piano.wav");
    CHECK(prism.panel().notesCaption().getText() == "MuScriptor Large found 1 note in Piano.");

    // A change while notes run stops that job. Its late result never shows, and the new size runs on the same stem.
    hold = true;
    ignoreCancel = true;
    prism.act({ ui::PrismActionKind::SelectNoteModel, "small" });
    waitFor(prism, [&] { return holding.load(); });
    CHECK(lastInput().model == app::PrismNoteModel::Small);
    CHECK(model.canChooseNoteModel);
    const auto oldProgress = lastInput().progress;
    REQUIRE(oldProgress);
    oldProgress({ "Downloading MuScriptor Small", -1.0, app::PrismTransfer { 100, 400 } });
    waitFor(prism, [&] { return model.activityProgress == 0.25; });
    prism.act({ ui::PrismActionKind::SelectNoteModel, "medium" });
    CHECK(model.noteModelSize == "medium");
    oldProgress({ "Verifying MuScriptor Small" });
    prism.drain();
    CHECK(model.activity == "Cancelling");
    CHECK(model.activityProgress < 0.0);
    ignoreCancel = false;
    hold = false;
    waitFor(prism, [&] { return idle() && calls() == 4; });
    CHECK(separations == 1);
    CHECK(lastInput().model == app::PrismNoteModel::Medium);
    CHECK(lastInput().stemPath.filename() == "piano.wav");
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(prism.panel().notesCaption().getText() == "MuScriptor Medium found 1 note in Piano.");
    CHECK(settings.getIntValue("prism.noteModel") == 1);

    // Settings changes the same size. The PRISM page shows it and finds the notes again.
    prism.selectNoteModel(2);
    CHECK(model.noteModelSize == "large");
    waitFor(prism, [&] { return idle() && calls() == 5; });
    CHECK(lastInput().model == app::PrismNoteModel::Large);
    prism.act({ ui::PrismActionKind::SelectStem, "guitar" });
    waitFor(prism, idle);
    CHECK(lastInput().model == app::PrismNoteModel::Large);
    CHECK(lastInput().stemPath.filename() == "guitar.wav");
    CHECK(model.noteModel == "MuScriptor Large");

    // A stem without notes shows the warning with the model name.
    empty = true;
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    waitFor(prism, idle);
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(prism.panel().noNotesBanner().isVisible());
    CHECK(prism.panel().noNotesBanner().getTitle()
          == "MuScriptor Large found no notes in Bass. Mark another clip or select another stem.");
    empty = false;

    // Cancel keeps the stem and shows that the analysis stopped.
    hold = true;
    prism.act({ ui::PrismActionKind::SelectStem, "other" });
    waitFor(prism, [&] { return holding.load(); });
    prism.act({ ui::PrismActionKind::Cancel, {} });
    waitFor(prism, idle);
    hold = false;
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.selectedStem == "other");
    CHECK(model.notesState == ui::PrismNotesState::Stopped);

    // A result that arrives after the user selected another stem never shows. The new stem gets its own notes.
    const auto before = calls();
    hold = true;
    ignoreCancel = true;
    prism.act({ ui::PrismActionKind::SelectStem, "vocals" });
    waitFor(prism, [&] { return holding.load(); });
    prism.act({ ui::PrismActionKind::SelectStem, "drums" });
    CHECK(model.activity == "Cancelling");
    ignoreCancel = false;
    hold = false;
    waitFor(prism, [&] { return calls() == before + 2; });
    waitFor(prism, idle);
    CHECK(model.selectedStem == "drums");
    CHECK(lastInput().stemPath.filename() == "drums.wav");
    CHECK(model.notesState == ui::PrismNotesState::Ready);
    CHECK(prism.panel().notesCaption().getText() == "MuScriptor Large found 1 note in Drums.");

    // A failed analysis shows its reason and the failed state.
    fail = true;
    prism.act({ ui::PrismActionKind::SelectStem, "piano" });
    waitFor(prism, [&] { return model.state == ui::PrismImportState::Failed; });
    CHECK(model.error == "The note model did not download.");
    CHECK(model.selectedStem == "piano");
    CHECK(model.notesState == ui::PrismNotesState::Failed);
    CHECK(prism.panel().notesCaption().getText()
          == "MuScriptor Large did not find the notes in Piano. Read the message, then select Piano again.");
    CHECK(separations == 1);
}

TEST_CASE("PRISM measures each stereo channel, so an antiphase target pitch keeps its energy")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    // Piano holds a strong A4 with the right channel in opposite polarity, so L + R is silent. Guitar holds a
    // weaker A4 in phase on both channels.
    const auto target = tone(440.0, 0.4F);
    auto inverted = target;
    for (auto& sample : inverted)
        sample = -sample;
    const auto weaker = tone(440.0, 0.1F);
    const std::vector<float> silence(kChoiceFrames, 0.0F);
    std::vector<std::filesystem::path> stems = std::vector<std::filesystem::path>(6);
    for (std::size_t index = 0; index < stems.size(); ++index) {
        const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
        const auto text = index == 5 ? stereoWavText(target, inverted)
            : index == 4             ? stereoWavText(weaker, weaker)
                                     : stereoWavText(silence, silence);
        stems[index] = requirePublished(cache, std::filesystem::path("stereo") / (name + ".wav"), text);
    }

    const auto choice = app::choosePrismStem(stems, kStableA4);
    INFO(choice.error);
    CHECK(choice.status == app::PrismStemChoiceStatus::Measured);
    CHECK(choice.stem == 5);
    // Each channel of Piano has four times the amplitude of Guitar, so sixteen times its band energy.
    CHECK(choice.energy[5] == doctest::Approx(16.0 * choice.energy[4]).epsilon(0.01));
}

TEST_CASE("PRISM chooses a quiet synth over a loud kick that the mix analysis hears as a low note")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    // Drums has a kick at 52 Hz every 0.25 s. Other has a quiet synth with two pitches. Basic Pitch hears a long
    // low note at the kick pitch in a real mix, so the pitches include it.
    std::vector<float> kick(kChoiceFrames, 0.0F);
    for (std::size_t index = 0; index < kick.size(); ++index) {
        const auto seconds = static_cast<double>(index % 12000) / 48000.0;
        kick[index] = static_cast<float>(0.9 * std::exp(-seconds / 0.08)
                                         * std::sin(juce::MathConstants<double>::twoPi * 52.0 * seconds));
    }
    auto synth = tone(220.0, 0.08F);
    const auto fifth = tone(330.0, 0.08F);
    for (std::size_t index = 0; index < synth.size(); ++index)
        synth[index] += fifth[index];
    const std::vector<float> silence(kChoiceFrames, 0.0F);
    std::vector<std::filesystem::path> stems = std::vector<std::filesystem::path>(6);
    for (std::size_t index = 0; index < stems.size(); ++index) {
        const auto name = juce::String(std::string(app::prismStemNames[index])).toLowerCase().toStdString();
        const auto& samples = index == 0 ? kick : index == 2 ? synth : silence;
        stems[index] = requirePublished(cache, std::filesystem::path("kick") / (name + ".wav"), wavText(samples));
    }
    const std::vector<app::PrismNote> pitches { { 0.0, 0.5, 32, 51.91, 0.4F },
                                                { 0.0, 0.5, 57, 220.0, 0.6F },
                                                { 0.0, 0.5, 64, 329.63, 0.6F } };

    const auto choice = app::choosePrismStem(stems, pitches);
    INFO(choice.error);
    // The kick has more energy at its pitch than the synth has at both of its pitches together.
    REQUIRE(choice.energy[0] > 3.0 * choice.energy[2]);
    CHECK(choice.status == app::PrismStemChoiceStatus::Measured);
    CHECK(choice.stem == 2);
    CHECK(choice.share[2] > 0.6);
    CHECK(choice.share[0] < 0.4);
}

namespace
{
// Each cache file and its bytes, without the job records.
std::map<std::string, std::string> cacheFiles(const std::filesystem::path& root)
{
    std::map<std::string, std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
        if (entry.is_regular_file() && entry.path().parent_path() != root / "jobs")
            files.emplace(std::filesystem::relative(entry.path(), root).generic_string(), fileBytes(entry.path()));
    return files;
}

std::vector<std::filesystem::path> jobRecords(const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> records;
    std::error_code error;
    for (std::filesystem::directory_iterator entry(root / "jobs", error), end; !error && entry != end; entry.increment(error))
        if (entry->path().extension() == ".job")
            records.push_back(entry->path());
    return records;
}

// This process ID with another creation time names a process that exited, as when Windows gives the ID again.
app::PrismJobOwner exitedOwner()
{
    auto owner = app::currentPrismJobOwner();
    REQUIRE(owner.known());
    --owner.started;
    return owner;
}

std::size_t clipFiles(const std::map<std::string, std::string>& files, const std::string& range)
{
    return static_cast<std::size_t>(std::count_if(files.begin(), files.end(), [&range](const auto& file) {
        return file.first.find("/clips/" + range + "/") != std::string::npos;
    }));
}
} // namespace

TEST_CASE("PRISM shows a separation that stopped at exit as Interrupted and starts no work after a restart")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto presetPath = directory.path() / "lead.equatorpreset";
    writeText(presetPath, solstice::preset::emitInitMpe("00000000000000000000000000006801"));
    const auto sourceBytes = fileBytes(source);
    const auto presetBytes = fileBytes(presetPath);
    const auto cacheRoot = directory.path() / "cache";
    FakeSeparator first;
    juce::String sourceId;

    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot, {}, {}, first.separator(), {}, {}, {}, {}, {}, {},
                                   exitedOwner());
        importSource(prism, source);
        const auto& model = prism.panel().model();
        sourceId = model.sourceId;
        const auto idle = [&model] { return model.state != ui::PrismImportState::Importing; };

        // Clip 1 finishes. The controller applies its end, so its record goes away.
        markAndSeparate(prism, "0-1200");
        waitFor(prism, idle);
        REQUIRE(model.stems.size() == 6);
        waitFor(prism, [&cacheRoot] { return jobRecords(cacheRoot).empty(); });

        // Clip 2 runs when Solstice closes.
        prism.act({ ui::PrismActionKind::AddClip, {} });
        first.hold = true;
        markAndSeparate(prism, "2400-3600");
        waitFor(prism, [&first] { return first.running.load(); });
        CHECK(jobRecords(cacheRoot).size() == 1);
    }
    CHECK(first.sawCancel);
    CHECK(first.calls() == 2);
    const auto records = jobRecords(cacheRoot);
    REQUIRE(records.size() == 1);
    // The record holds a fixed label and the owner, and no source, clip, or file name.
    const auto record = fileBytes(records.front());
    CHECK(record.find("Separating a clip") != std::string::npos);
    CHECK(record.find("lead") == std::string::npos);
    CHECK(record.find(sourceId.toStdString()) == std::string::npos);
    CHECK(record.find("2400") == std::string::npos);
    const auto cache = cacheFiles(cacheRoot);
    CHECK(clipFiles(cache, "0-1200") == 6);
    CHECK(clipFiles(cache, "2400-3600") == 0);

    // A fresh controller shows the row before PRISM opens and starts nothing.
    FakeSeparator second;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, second.separator());
    auto& tray = prism.jobTray();
    const auto& trayModel = tray.model();
    waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
    CHECK(shell.page() != &prism.panel());
    REQUIRE(shell.jobTray() == &tray);
    CHECK(tray.isVisible());
    CHECK(trayModel.interrupted->id == juce::String(records.front().filename().string()));
    CHECK(trayModel.interrupted->title == "Separating a clip");
    CHECK(trayModel.interrupted->detail == "Solstice closed before this job ended.");
    CHECK(trayModel.interrupted->state == ui::PrismJobState::Interrupted);
    CHECK(tray.interruptedRow().isVisible());
    CHECK(tray.interruptedRow().model().statusText == "Interrupted");
    CHECK_FALSE(trayModel.current.has_value());
    CHECK_FALSE(trayModel.last.has_value());
    CHECK(tray.countLine().getText() == "0 running");
    CHECK_FALSE(tray.cancelButton().isVisible());
    CHECK_FALSE(tray.closeButton().isVisible());
    CHECK(tray.closeInterruptedButton().isVisible());
    CHECK_FALSE(shell.prismJobBadge().isVisible());
    for (int turn = 0; turn < 20; ++turn)
    {
        prism.drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(second.calls() == 0);
    CHECK(first.calls() == 2);
    CHECK(cacheFiles(cacheRoot) == cache);
    CHECK(fileBytes(source) == sourceBytes);
    CHECK(fileBytes(presetPath) == presetBytes);

    // A close for another record does nothing. The row close removes only its record.
    prism.act({ ui::PrismActionKind::CloseInterrupted, "separation-1-1-1.job" });
    CHECK(trayModel.interrupted.has_value());
    tray.closeInterruptedButton().press();
    CHECK_FALSE(trayModel.interrupted.has_value());
    CHECK(shell.jobTray() == nullptr);
    waitFor(prism, [&cacheRoot] { return jobRecords(cacheRoot).empty(); });
    CHECK(cacheFiles(cacheRoot) == cache);
    CHECK(second.calls() == 0);
}

// The exact record text that a separation of this owner writes.
std::string recordText(const app::PrismJobOwner& owner, const std::string& tail = {})
{
    return "solstice-prism-job 1\njob Separating a clip\nowner " + std::to_string(owner.processId) + " "
        + std::to_string(owner.started) + tail + "\n";
}

TEST_CASE("PRISM shows only a valid exited record and leaves names and records that it cannot read unchanged")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto cacheRoot = directory.path() / "cache";
    const auto jobs = cacheRoot / "jobs";
    std::filesystem::create_directories(jobs);
    const auto owner = exitedOwner();
    const auto valid = jobs / "separation-1-2-3.job";
    writeText(valid, recordText(owner));

    // Each of these names an exited owner and is newer than the valid record, so only the strict checks keep it out.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const std::vector<std::filesystem::path> invalid {
        jobs / std::filesystem::path(L"separation-1-2-\u4E2D.job"),
        jobs / std::filesystem::path(L"\u4E2D\u6587.job"),
        jobs / "separation-1-2-4.json",
        jobs / "separation-1-2.job",
        jobs / "separation--2-5.job",
        jobs / "separation-1-2-6.job",
        jobs / "separation-1-2-7.job",
        jobs / "separation-1-2-8.job",
        jobs / "separation-1-2-9.job",
        jobs / "separation-1-2-10.job",
        jobs / "separation-1-2-11.job",
        jobs / "separation-1-2-12.job",
    };
    const std::vector<std::string> contents {
        recordText(owner),
        recordText(owner),
        recordText(owner),
        recordText(owner),
        recordText(owner),
        recordText(owner, " 7"),
        recordText(owner, "\nextra"),
        recordText(owner) + std::string(1024 * 1024, 'x'),
        "solstice-prism-job 1\njob Separating a clip\nowner -" + std::to_string(owner.processId) + " 1\n",
        "solstice-prism-job 1\njob Separating a clip\nowner 1 99999999999999999999999\n",
        std::string("\0\xFF\xFE garbage", 11),
        "",
    };
    REQUIRE(invalid.size() == contents.size());
    for (std::size_t index = 0; index < invalid.size(); ++index)
        writeText(invalid[index], contents[index]);
    std::filesystem::create_directories(jobs / "separation-1-2-13.job");

    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, fake.separator());
    const auto& trayModel = prism.jobTray().model();
    waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
    CHECK(trayModel.interrupted->id == "separation-1-2-3.job");
    CHECK_FALSE(trayModel.current.has_value());
    CHECK_FALSE(shell.prismJobBadge().isVisible());

    prism.jobTray().closeInterruptedButton().press();
    waitFor(prism, [&valid] { return !std::filesystem::exists(valid); });
    for (std::size_t index = 0; index < invalid.size(); ++index)
        CHECK(fileBytes(invalid[index]) == contents[index]);
    CHECK(std::filesystem::is_directory(jobs / "separation-1-2-13.job"));
    std::size_t entries = 0;
    for (const auto& entry : std::filesystem::directory_iterator(jobs))
    {
        (void)entry;
        ++entries;
    }
    CHECK(entries == invalid.size() + 1);
    CHECK(fake.calls() == 0);
}

TEST_CASE("PRISM does not show the running separation of another instance as Interrupted")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto cacheRoot = directory.path() / "cache";

    // A process that exited left one record.
    FakeSeparator stopped;
    {
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot, {}, {}, stopped.separator(), {}, {}, {}, {}, {}, {},
                                   exitedOwner());
        importSource(prism, source);
        stopped.hold = true;
        markAndSeparate(prism, "0-1200");
        waitFor(prism, [&stopped] { return stopped.running.load(); });
    }
    const auto exited = jobRecords(cacheRoot);
    REQUIRE(exited.size() == 1);

    // This process runs a newer separation with the same data folder.
    FakeSeparator live;
    ui::AppShell liveShell;
    prepare(liveShell);
    app::PrismController running(liveShell, cacheRoot, {}, {}, live.separator());
    importSource(running, source);
    live.hold = true;
    markAndSeparate(running, "2400-3600");
    waitFor(running, [&live] { return live.running.load(); });
    const auto both = jobRecords(cacheRoot);
    REQUIRE(both.size() == 2);
    const auto liveRecord = both.front() == exited.front() ? both.back() : both.front();
    const auto liveBytes = fileBytes(liveRecord);

    // Another instance shows only the record of the exited process, also though the live record is newer.
    ui::AppShell shell;
    prepare(shell);
    app::PrismController other(shell, cacheRoot);
    const auto& trayModel = other.jobTray().model();
    waitFor(other, [&trayModel] { return trayModel.interrupted.has_value(); });
    CHECK(trayModel.interrupted->id == juce::String(exited.front().filename().string()));
    other.jobTray().closeInterruptedButton().press();
    waitFor(other, [&exited] { return !std::filesystem::exists(exited.front()); });
    CHECK(std::filesystem::exists(liveRecord));
    CHECK(fileBytes(liveRecord) == liveBytes);

    // The live job still runs. Its own controller removes its record after the job ends.
    running.drain();
    CHECK(live.running);
    CHECK_FALSE(live.sawCancel);
    CHECK(running.jobTray().model().current.has_value());
    live.hold = false;
    const auto& model = running.panel().model();
    waitFor(running, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(model.stems.size() == 6);
    waitFor(running, [&liveRecord] { return !std::filesystem::exists(liveRecord); });
    CHECK(jobRecords(cacheRoot).empty());
}
namespace
{
// The model identity of the shipped manifest. The tests never download or read the model.
std::filesystem::path separationManifest()
{
    return std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "separation-model.json";
}

app::PrismSeparationModelId shippedModelId()
{
    return [] { return app::prismSeparationModelId(separationManifest()); };
}

// The cache folder and marker that separatePrismClip writes for one clip of the 48 kHz test source.
struct ClipEntry
{
    std::vector<std::filesystem::path> stems = std::vector<std::filesystem::path>(6);
    std::filesystem::path marker;
    std::string metadata;
};

ClipEntry clipEntry(const std::string& sourceId, std::uint64_t start, std::uint64_t end)
{
    const auto model = app::prismSeparationModelId(separationManifest());
    REQUIRE(model.size() == 64);
    const auto folder = std::filesystem::path("sources") / sourceId / "clips"
        / (std::to_string(start) + "-" + std::to_string(end) + "-" + model.substr(0, 12) + "-"
           + std::string(app::prismSeparationRecipe));
    ClipEntry entry;
    const std::array<const char*, 6> names { "drums", "bass", "other", "vocals", "guitar", "piano" };
    for (std::size_t index = 0; index < names.size(); ++index)
        entry.stems[index] = folder / (std::string(names[index]) + ".wav");
    entry.marker = folder / "complete.json";
    entry.metadata = "{\"model\":\"" + model + "\",\"start\":" + std::to_string(start) + ",\"end\":"
        + std::to_string(end) + ",\"sampleRate\":" + std::to_string(48000.0) + ",\"frames\":"
        + std::to_string(end - start) + "}";
    return entry;
}

// One generated stereo stem with the format that the output step writes.
std::string stemWav(
    std::size_t stem,
    std::size_t frames,
    double sampleRate = 48000.0,
    int channelCount = 2,
    int bitsPerSample = 32,
    juce::AudioFormatWriterOptions::SampleFormat sampleFormat =
        juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)
{
    auto samples = tone(110.0 * static_cast<double>(stem + 1), 0.1F);
    samples.resize(frames);
    return wavText(samples, channelCount, sampleRate, bitsPerSample, sampleFormat);
}

// A separation that publishes the six generated stems and the marker through the separation output step, then
// waits until the controller closes. The process ends after the stems and before the controller accepts the end.
struct StopAfterStems
{
    std::atomic<bool> published { false };
    std::atomic<bool> done { false };
    std::atomic<int> calls { 0 };
    std::string error;

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>& cancelled, const app::PrismProgress&) {
            ++calls;
            const auto entry = clipEntry(std::string(sourceId), clip.startFrame, clip.endFrame);
            const auto output = app::publishPrismSeparationOutput(
                cache, entry.stems, entry.marker, entry.metadata,
                [&clip](std::size_t stem) {
                    return stemWav(stem, static_cast<std::size_t>(clip.endFrame - clip.startFrame));
                });
            error = output.error;
            published = output.status == app::PrismSeparationOutputStatus::Ready;
            done = true;
            while (!cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            return app::PrismSeparationResult { app::PrismSeparationStatus::Cancelled, {}, {}, {} };
        };
    }
};

// Starts one separation of clip 0-1200 with an owner that exited, and closes the controller while it runs.
juce::String interruptSeparation(const std::filesystem::path& cacheRoot, const std::filesystem::path& source,
                                 app::PrismSeparator separator, const std::function<bool()>& running)
{
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, std::move(separator), {}, {}, {}, {}, {}, {},
                               exitedOwner(), shippedModelId());
    importSource(prism, source);
    const auto sourceId = prism.panel().model().sourceId;
    markAndSeparate(prism, "0-1200");
    waitFor(prism, running);
    return sourceId;
}

void waitForRetryEnd(app::PrismController& prism)
{
    const auto& trayModel = prism.jobTray().model();
    waitFor(prism, [&trayModel] { return !trayModel.current.has_value() && trayModel.last.has_value(); });
}
} // namespace

TEST_CASE("PRISM retries an interrupted separation from the cached stems without the model and keeps every byte")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto presetPath = directory.path() / "lead.equatorpreset";
    writeText(presetPath, solstice::preset::emitInitMpe("00000000000000000000000000006802"));
    const auto sourceBytes = fileBytes(source);
    const auto presetBytes = fileBytes(presetPath);
    const auto cacheRoot = directory.path() / "cache";

    StopAfterStems first;
    const auto sourceId = interruptSeparation(cacheRoot, source, first.separator(),
                                              [&first] { return first.done.load(); });
    INFO(first.error);
    REQUIRE(first.published.load());
    CHECK(first.calls == 1);
    const auto records = jobRecords(cacheRoot);
    REQUIRE(records.size() == 1);
    const auto oldName = records.front().filename().string();
    const auto record = fileBytes(records.front());
    const auto model = app::prismSeparationModelId(separationManifest());
    // The version 2 record has the opaque source ID, the range, the model, and the recipe, and no name or path.
    CHECK(record
          == "solstice-prism-job 2\njob Separating a clip\nsource " + sourceId.toStdString() + "\nclip 0 1200\nmodel "
              + model + "\nrecipe v1\n");
    const auto cache = cacheFiles(cacheRoot);
    CHECK(clipFiles(cache, "0-1200-" + model.substr(0, 12) + "-v1") == 7);

    // The restart uses the real separator with the shipped manifest and no model file.
    std::mutex mutex;
    std::vector<app::PrismSeparationResult> results;
    std::vector<std::filesystem::path> recordsDuringRetry;
    const app::PrismSeparator real = [&](app::PrismCache& cacheRef, std::string_view id, app::PrismSeparationClip clip,
                                         const std::function<bool()>& cancelled, const app::PrismProgress&) {
        // Refused keeps the test offline also if the cache check fails and the model step runs.
        auto result = app::separatePrismClip(cacheRef, separationManifest(), id, clip, cancelled,
                                             app::PrismModelDownload::Refused);
        const std::lock_guard lock(mutex);
        recordsDuringRetry = jobRecords(cacheRoot);
        results.push_back(result);
        return result;
    };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, real, {}, {}, {}, {}, {}, {}, {}, shippedModelId());
    auto& tray = prism.jobTray();
    const auto& trayModel = tray.model();
    waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
    CHECK(trayModel.interrupted->id == juce::String(oldName));
    CHECK(trayModel.interruptedRetry);
    CHECK(tray.retryButton().isVisible());
    CHECK(tray.retryButton().isEnabled());
    // Startup starts nothing.
    for (int turn = 0; turn < 10; ++turn)
        prism.drain();
    CHECK(results.empty());
    CHECK_FALSE(trayModel.current.has_value());

    // Another row name does nothing. The row button starts the retry as a new job.
    prism.act({ ui::PrismActionKind::RetryInterrupted, "separation-1-1-1.job" });
    CHECK_FALSE(trayModel.current.has_value());
    tray.retryButton().onClick();
    REQUIRE(trayModel.current.has_value());
    CHECK(trayModel.current->title == "Separating a clip");
    CHECK_FALSE(trayModel.interrupted.has_value());
    waitForRetryEnd(prism);
    REQUIRE(results.size() == 1);
    INFO(results.front().error);
    REQUIRE(results.front().status == app::PrismSeparationStatus::Ready);
    // A cache hit returns before the model, so the result has no model path and no model folder exists.
    CHECK(results.front().modelPath.empty());
    CHECK_FALSE(std::filesystem::exists(cacheRoot / "models"));
    const auto expected = clipEntry(sourceId.toStdString(), 0, 1200);
    for (std::size_t index = 0; index < expected.stems.size(); ++index)
        CHECK(results.front().stems[index] == cacheRoot / expected.stems[index]);
    // The claim gave the record a new name with the same bytes while the separation ran.
    REQUIRE(recordsDuringRetry.size() == 1);
    CHECK(recordsDuringRetry.front().filename().string() != oldName);
    REQUIRE(trayModel.last.has_value());
    CHECK(trayModel.last->state == ui::PrismJobState::Done);
    CHECK(trayModel.last->detail == "The stems are saved. Mark the clip again to use them.");
    waitFor(prism, [&cacheRoot] { return jobRecords(cacheRoot).empty(); });
    CHECK(cacheFiles(cacheRoot) == cache);
    CHECK(fileBytes(source) == sourceBytes);
    CHECK(fileBytes(presetPath) == presetBytes);
    // Retry selects no source, clip, or stem.
    const auto& model2 = prism.panel().model();
    CHECK(model2.sourceId.isEmpty());
    CHECK(model2.clips.empty());
    CHECK(model2.stems.empty());
    CHECK(model2.selectedStem.isEmpty());
}

TEST_CASE("PRISM refuses a retry when the cached audio changed or the source is gone and keeps the record")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto cacheRoot = directory.path() / "cache";
    FakeSeparator first;
    first.hold = true;
    const auto sourceId = interruptSeparation(cacheRoot, source, first.separator(),
                                              [&first] { return first.running.load(); });
    const auto records = jobRecords(cacheRoot);
    REQUIRE(records.size() == 1);
    const auto recordBytes = fileBytes(records.front());

    // One changed byte in the cached WAV.
    const auto audio = cacheRoot / "sources" / sourceId.toStdString() / "audio" / "source.wav";
    auto audioBytes = fileBytes(audio);
    audioBytes.back() = static_cast<char>(audioBytes.back() ^ 0x01);
    writeText(audio, audioBytes);

    const auto retryOnce = [&](const juce::String& reason) {
        FakeSeparator fake;
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot, {}, {}, fake.separator(), {}, {}, {}, {}, {}, {}, {},
                                   shippedModelId());
        auto& tray = prism.jobTray();
        const auto& trayModel = tray.model();
        waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
        REQUIRE(trayModel.interruptedRetry);
        tray.retryButton().onClick();
        waitForRetryEnd(prism);
        CHECK(fake.calls() == 0);
        CHECK(trayModel.last->state == ui::PrismJobState::Failed);
        CHECK(trayModel.last->detail == reason);
        // The row comes back without Retry, and the record keeps its name and bytes.
        REQUIRE(trayModel.interrupted.has_value());
        CHECK(trayModel.interrupted->id == juce::String(records.front().filename().string()));
        CHECK_FALSE(trayModel.interruptedRetry);
        CHECK_FALSE(tray.retryButton().isVisible());
        CHECK(prism.panel().model().sourceId.isEmpty());
    };
    retryOnce("The audio of this source changed. Open the source and mark the clip again.");
    REQUIRE(jobRecords(cacheRoot).size() == 1);
    CHECK(fileBytes(records.front()) == recordBytes);
    CHECK(fileBytes(audio) == audioBytes);

    std::filesystem::remove(cacheRoot / "sources" / sourceId.toStdString() / "source.json");
    retryOnce("The source of this clip is not in the Solstice data folder.");
    REQUIRE(jobRecords(cacheRoot).size() == 1);
    CHECK(fileBytes(records.front()) == recordBytes);
}

TEST_CASE("Only one of two PRISM controllers claims an interrupted separation")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    const auto cacheRoot = directory.path() / "cache";
    FakeSeparator first;
    first.hold = true;
    interruptSeparation(cacheRoot, source, first.separator(), [&first] { return first.running.load(); });
    REQUIRE(jobRecords(cacheRoot).size() == 1);

    // Both show the same row, as two Solstice processes do.
    FakeSeparator winner;
    winner.hold = true;
    FakeSeparator loser;
    ui::AppShell winnerShell;
    prepare(winnerShell);
    app::PrismController winning(winnerShell, cacheRoot, {}, {}, winner.separator(), {}, {}, {}, {}, {}, {}, {},
                                 shippedModelId());
    ui::AppShell loserShell;
    prepare(loserShell);
    app::PrismController losing(loserShell, cacheRoot, {}, {}, loser.separator(), {}, {}, {}, {}, {}, {}, {},
                                shippedModelId());
    const auto& winnerTray = winning.jobTray().model();
    const auto& loserTray = losing.jobTray().model();
    waitFor(winning, [&winnerTray] { return winnerTray.interrupted.has_value(); });
    waitFor(losing, [&loserTray] { return loserTray.interrupted.has_value(); });
    REQUIRE(winnerTray.interrupted->id == loserTray.interrupted->id);

    winning.jobTray().retryButton().onClick();
    waitFor(winning, [&winner] { return winner.running.load(); });
    losing.jobTray().retryButton().onClick();
    waitForRetryEnd(losing);
    CHECK(loser.calls() == 0);
    CHECK(loserTray.last->state == ui::PrismJobState::Failed);
    CHECK(loserTray.last->detail == "Another Solstice process took this job.");
    CHECK_FALSE(loserTray.interrupted.has_value());

    winner.hold = false;
    waitForRetryEnd(winning);
    CHECK(winner.calls() == 1);
    CHECK(winnerTray.last->state == ui::PrismJobState::Done);
    waitFor(winning, [&cacheRoot] { return jobRecords(cacheRoot).empty(); });
}

TEST_CASE("Two threads that claim one PRISM job record give exactly one winner")
{
    TestDirectory directory;
    const auto cacheRoot = directory.path() / "cache";
    std::filesystem::create_directories(cacheRoot / "jobs");
    const auto owner = exitedOwner();
    app::PrismJobRecords left(cacheRoot, app::currentPrismJobOwner());
    app::PrismJobRecords right(cacheRoot, app::currentPrismJobOwner());
    const app::PrismSeparationRetry retry { std::string(64, 'A'), 0, 1200, std::string(64, 'a'), "v1" };
    for (int round = 0; round < 100; ++round)
    {
        const auto name = "separation-" + std::to_string(owner.processId) + "-" + std::to_string(owner.started) + "-"
            + std::to_string(round + 1) + ".job";
        writeText(cacheRoot / "jobs" / name, "solstice-prism-job 2\njob Separating a clip\nsource " + retry.sourceId
                                                  + "\nclip 0 1200\nmodel " + retry.model + "\nrecipe v1\n");
        const auto leftName = left.reserveSeparation();
        const auto rightName = right.reserveSeparation();
        std::atomic<bool> go { false };
        std::atomic<bool> leftWon { false };
        std::atomic<bool> rightWon { false };
        std::thread a([&] { while (!go) {} leftWon = left.claim(name, leftName); });
        std::thread b([&] { while (!go) {} rightWon = right.claim(name, rightName); });
        go = true;
        a.join();
        b.join();
        CHECK(leftWon != rightWon);
        CHECK_FALSE(std::filesystem::exists(cacheRoot / "jobs" / name));
        CHECK(std::filesystem::exists(cacheRoot / "jobs" / leftName) == leftWon.load());
        CHECK(std::filesystem::exists(cacheRoot / "jobs" / rightName) == rightWon.load());
    }
}

TEST_CASE("PRISM shows a version 1 record without Retry and reads only exact version 2 records")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto cacheRoot = directory.path() / "cache";
    const auto jobs = cacheRoot / "jobs";
    std::filesystem::create_directories(jobs);
    const auto owner = exitedOwner();
    const auto v1 = jobs / "separation-1-2-3.job";
    writeText(v1, recordText(owner));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    // Each of these is newer and names an exited owner, so only the strict version 2 checks keep it out.
    const auto ownerName = "separation-" + std::to_string(owner.processId) + "-" + std::to_string(owner.started);
    const std::string source(64, 'A');
    const std::string model(64, 'a');
    const auto text = [&](const std::string& sourceText, const std::string& clip, const std::string& modelText,
                          const std::string& recipe) {
        return "solstice-prism-job 2\njob Separating a clip\nsource " + sourceText + "\nclip " + clip + "\nmodel "
            + modelText + "\nrecipe " + recipe + "\n";
    };
    const std::vector<std::pair<std::string, std::string>> invalid {
        { ownerName + "-10.job", text(std::string(64, 'a'), "0 1200", model, "v1") },
        { ownerName + "-11.job", text(source, "0 0", model, "v1") },
        { ownerName + "-12.job", text(source, "00 1200", model, "v1") },
        { ownerName + "-13.job", text(source, "0 1200", std::string(64, 'A'), "v1") },
        { ownerName + "-14.job", text(source, "0 1200", model, "V1") },
        { ownerName + "-15.job", text(source, "0 1200", model, "v1") + "extra\n" },
        { ownerName + "-16.job", text(source, "0 1200", model, std::string(17, 'v')) },
        { ownerName + "-17.job", text(source, "0 1200", model, "v1").substr(1) },
        { "separation-0" + std::to_string(owner.processId) + "-" + std::to_string(owner.started) + "-18.job",
          text(source, "0 1200", model, "v1") },
    };
    for (const auto& [name, contents] : invalid)
        writeText(jobs / name, contents);

    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, fake.separator(), {}, {}, {}, {}, {}, {}, {},
                               shippedModelId());
    auto& tray = prism.jobTray();
    const auto& trayModel = tray.model();
    waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
    CHECK(trayModel.interrupted->id == "separation-1-2-3.job");
    CHECK_FALSE(trayModel.interruptedRetry);
    CHECK_FALSE(tray.retryButton().isVisible());
    CHECK(tray.closeInterruptedButton().isVisible());
    prism.act({ ui::PrismActionKind::RetryInterrupted, "separation-1-2-3.job" });
    CHECK_FALSE(trayModel.current.has_value());
    CHECK(fileBytes(v1) == recordText(owner));
    for (const auto& [name, contents] : invalid)
        CHECK(fileBytes(jobs / name) == contents);
    CHECK(fake.calls() == 0);
}

TEST_CASE("PRISM refuses cached stems with a wrong header or length before the model and writes nothing")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const std::vector<std::string> badStems {
        "not a WAV file, but not empty",
        stemWav(4, 1000),
        stemWav(4, 1200, 44100.0),
        stemWav(4, 1200, 48000.0, 1),
        stemWav(4, 1200, 48000.0, 2, 32,
                juce::AudioFormatWriterOptions::SampleFormat::integral)
    };
    for (const auto& bad : badStems)
    {
        TestDirectory directory;
        const auto source = directory.path() / "lead.wav";
        writeWav(source);
        app::PrismCache cache(directory.path() / "cache");
        const auto imported = app::importPrismWavFile(cache, source, "lead.wav");
        REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
        const auto entry = clipEntry(imported.source->sourceId, 0, 1200);
        const auto output = app::publishPrismSeparationOutput(
            cache, entry.stems, entry.marker, entry.metadata,
            [&bad](std::size_t stem) { return stem == 4 ? bad : stemWav(stem, 1200); });
        INFO(output.error);
        REQUIRE(output.status == app::PrismSeparationOutputStatus::Ready);
        const auto before = cacheFiles(cache.root());

        const auto result = app::separatePrismClip(cache, separationManifest(), imported.source->sourceId, { 0, 1200 },
                                                   {}, app::PrismModelDownload::Refused);
        INFO(result.error);
        CHECK(result.status == app::PrismSeparationStatus::InvalidInput);
        CHECK(result.modelPath.empty());
        CHECK_FALSE(std::filesystem::exists(cache.root() / "models"));
        CHECK(cacheFiles(cache.root()) == before);
    }
}

namespace
{
// A fake DeFormer separator. It reports progress, waits while hold is set, then publishes the 12 DeFormer stems.
struct FakeDeFormer
{
    std::atomic<int> calls { 0 };
    std::atomic<bool> hold { false };

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache& cache, std::string_view sourceId, app::PrismSeparationClip clip,
                      const std::function<bool()>& cancelled, const app::PrismProgress& progress) {
            ++calls;
            progress({ "Separating with DeFormer", 0.5 });
            while (hold && !cancelled())
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            app::PrismSeparationResult result;
            result.status = cancelled() ? app::PrismSeparationStatus::Cancelled : app::PrismSeparationStatus::Ready;
            if (cancelled())
                return result;
            const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
                / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame) + "-deformer");
            for (const auto id : app::prismDeFormerStemIds)
                if (!publishFakeStem(cache, folder / (std::string(id) + ".wav"), id, result))
                    break;
            return result;
        };
    }
};
} // namespace

TEST_CASE("PRISM separates each clip with its own model and shows the DeFormer stems and progress")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator htdemucs;
    FakeDeFormer deformer;
    deformer.hold = true;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, htdemucs.separator(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, deformer.separator(),
                               [] { return std::string(64, 'b'); });
    importSource(prism, source);
    const auto& model = prism.panel().model();
    CHECK(model.canChooseSeparator);
    CHECK(model.separator == "htdemucs");

    // Without a clip, the choice only applies to the next mark.
    prism.act({ ui::PrismActionKind::SelectSeparator, "deformer" });
    CHECK(model.separator == "deformer");
    prism.act({ ui::PrismActionKind::SelectSeparator, "kazoo" });
    CHECK(model.separator == "deformer");
    CHECK(deformer.calls == 0);

    markClipWithKeyboard(prism);
    CHECK(model.activity == "Separating 0:00.0 to 0:00.1 with DeFormer");
    CHECK(prism.panel().activityProgressBar().isIndeterminate());
    waitFor(prism, [&model] { return model.activityProgress == 0.5; });
    CHECK_FALSE(prism.panel().activityProgressBar().isIndeterminate());
    CHECK_FALSE(prism.jobTray().currentProgressBar().isIndeterminate());
    CHECK(model.activity == "Separating with DeFormer");
    CHECK(prism.jobTray().model().current->progress == 0.5);
    deformer.hold = false;
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    INFO(model.error);
    REQUIRE(model.state == ui::PrismImportState::Idle);
    CHECK(deformer.calls == 1);
    CHECK(htdemucs.calls() == 0);
    CHECK(model.activityProgress < 0.0);
    REQUIRE(model.stems.size() == 12);
    CHECK(model.stems[4].id == "ac_guitar");
    CHECK(model.stems[4].name == "Acoustic guitar");
    CHECK(model.stems[8].name == "Keys");
    prism.act({ ui::PrismActionKind::SelectStem, "keys" });
    CHECK(prism.selectedStemPath().filename() == "keys.wav");

    // The other model makes the clip wait for Separate. Then it separates the same clip with its own stems.
    prism.act({ ui::PrismActionKind::SelectSeparator, "htdemucs" });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(model.stems.empty());
    CHECK(model.pendingClips == 1);
    CHECK(htdemucs.calls() == 0);
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    CHECK(model.activity == "Separating 0:00.0 to 0:00.1 with HTDemucs");
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(htdemucs.calls() == 1);
    CHECK(model.stems.size() == 6);

    // A new clip starts with the current model, and each clip keeps its own model.
    prism.act({ ui::PrismActionKind::SelectSeparator, "deformer" });
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
    CHECK(deformer.calls == 2);
    prism.act({ ui::PrismActionKind::AddClip, {} });
    CHECK(model.separator == "deformer");
    prism.act({ ui::PrismActionKind::SelectSeparator, "htdemucs" });
    CHECK(model.separator == "htdemucs");
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.separator == "deformer");
    CHECK(model.stems.size() == 12);
}

TEST_CASE("PRISM DeFormer places its window around the clip and runs the worker with the pinned runtime")
{
    CHECK(app::prismDeFormerWindowStart(100000, 1000, 2000) == 0);
    CHECK(app::prismDeFormerWindowStart(242550, 33075, 209475) == 33075);
    CHECK(app::prismDeFormerWindowStart(242550, 0, 1000) == 0);
    CHECK(app::prismDeFormerWindowStart(242550, 240000, 242550) == 242550 - app::prismDeFormerWindowFrames);
    CHECK(app::prismStemDisplayName("pitched_perc") == "Pitched percussion");
    CHECK(app::prismStemDisplayName("keys") == "Keys");

    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto wav = directory.path() / "lead.wav";
    writeWav(wav);
    app::PrismCache cache(directory.path() / "cache");
    const auto imported = app::importPrismWavFile(cache, wav, "lead.wav");
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "deformer-runtime.json";
    const auto model = app::prismDeFormerModelId(manifest);
    REQUIRE(model.size() == 64);

    // Without a runtime, a refused download starts no process.
    int runs = 0;
    std::vector<std::wstring> arguments;
    const app::PrismProcessRunner runner = [&](const win::ProcessRequest& request, const std::function<bool()>& cancelled) {
        ++runs;
        arguments = request.arguments;
        CHECK(request.belowNormalPriority);
        CHECK(request.memoryLimitBytes > 0);
        const auto value = [&](const wchar_t* name) {
            const auto found = std::find(request.arguments.begin(), request.arguments.end(), std::wstring(name));
            REQUIRE(found != request.arguments.end());
            return *std::next(found);
        };
        const auto frames = static_cast<std::size_t>(std::stoull(value(L"--frames")));
        std::ofstream progress(std::filesystem::path(value(L"--progress")));
        progress << "0.25";
        progress.close();
        CHECK_FALSE(cancelled());
        std::vector<float> stems(12 * 2 * frames);
        for (std::size_t stem = 0; stem < 12; ++stem)
            std::fill_n(stems.begin() + static_cast<std::ptrdiff_t>(stem * 2 * frames), 2 * frames,
                        static_cast<float>(stem + 1) * 0.01F);
        std::ofstream output(std::filesystem::path(value(L"--output")), std::ios::binary);
        output.write(reinterpret_cast<const char*>(stems.data()), static_cast<std::streamsize>(stems.size() * sizeof(float)));
        return win::ProcessResult { win::ProcessStatus::Completed, 0, {}, {}, {} };
    };
    const app::PrismSeparationClip clip { 0, 4800 };
    auto refused = app::separatePrismClipWithDeFormer(cache, manifest, directory.path() / "worker.py",
                                                      imported.source->sourceId, clip, {},
                                                      app::PrismModelDownload::Refused, runner);
    CHECK(refused.status == app::PrismSeparationStatus::ModelUnavailable);
    CHECK(runs == 0);

    // An installed runtime is a folder that active.json names, followed by the manifest bytes.
    std::ifstream manifestFile(manifest, std::ios::binary);
    const std::string manifestText((std::istreambuf_iterator<char>(manifestFile)), std::istreambuf_iterator<char>());
    const auto runtime = cache.root() / "deformer" / "deformer-s-cpu-x64-1";
    std::filesystem::create_directories(runtime / "0123abcd" / "python");
    std::ofstream(runtime / "0123abcd" / "python" / "python.exe") << "fake";
    std::ofstream(runtime / "active.json", std::ios::binary) << "0123abcd\n" << manifestText;

    std::vector<double> fractions;
    const app::PrismProgress progress = [&fractions](const auto& update) { fractions.push_back(update.fraction); };
    const auto result = app::separatePrismClipWithDeFormer(cache, manifest, directory.path() / "worker.py",
                                                           imported.source->sourceId, clip, {},
                                                           app::PrismModelDownload::Refused, runner, progress);
    INFO(result.error);
    REQUIRE(result.status == app::PrismSeparationStatus::Ready);
    CHECK(runs == 1);
    REQUIRE(result.stems.size() == 12);
    CHECK(result.stems[8].filename() == "keys.wav");
    CHECK(result.stems.front().parent_path().filename().string().find(model.substr(0, 12)) != std::string::npos);
    CHECK(std::find(arguments.begin(), arguments.end(), std::wstring(L"-I")) != arguments.end());
    CHECK(std::find(fractions.begin(), fractions.end(), 0.25) != fractions.end());
    for (const auto& stem : result.stems)
        CHECK(std::filesystem::is_regular_file(stem));

    // A second call uses the saved stems and starts no process.
    const auto reused = app::separatePrismClipWithDeFormer(cache, manifest, directory.path() / "worker.py",
                                                           imported.source->sourceId, clip, {},
                                                           app::PrismModelDownload::Refused, runner);
    CHECK(reused.status == app::PrismSeparationStatus::Ready);
    CHECK(reused.stems == result.stems);
    CHECK(runs == 1);
}

TEST_CASE("PRISM DeFormer reuses a runtime when only wheel URLs change")
{
    TestDirectory directory;
    std::ifstream pinned(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "deformer-runtime.json",
                         std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(pinned)), std::istreambuf_iterator<char>());
    const auto manifest = directory.path() / "deformer-runtime.json";
    std::ofstream(manifest, std::ios::binary) << text;
    app::PrismCache cache(directory.path() / "cache");
    const auto runtime = cache.root() / "deformer" / "deformer-s-cpu-x64-1";
    std::filesystem::create_directories(runtime / "0123abcd" / "python");
    std::ofstream(runtime / "0123abcd" / "python" / "python.exe") << "fake";
    const auto marker = runtime / "active.json";
    const auto old = [&](const std::function<void(juce::var&)>& edit) {
        auto json = juce::JSON::parse(juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
        edit(json);
        std::ofstream(marker, std::ios::binary) << "0123abcd\n" << juce::JSON::toString(json, false).toStdString();
    };
    const auto ready = [&] {
        return app::ensurePrismDeFormerRuntime(cache, manifest, {}, app::PrismModelDownload::Refused);
    };

    old([](juce::var& json) {
        auto wheels = json.getProperty("wheels", {});
        for (auto& wheel : *wheels.getArray())
            if (auto* object = wheel.getDynamicObject(); object && object->hasProperty("url"))
                object->setProperty("url", "https://old.invalid/" + object->getProperty("fileName").toString());
    });
    const auto changedUrls = ready();
    CHECK(changedUrls.status == app::PrismSeparationStatus::Ready);
    CHECK(changedUrls.modelPath == runtime / "0123abcd");
    CHECK(std::filesystem::is_regular_file(marker));

    for (const auto field : { "sha256", "sizeBytes", "fileName", "version", "license" }) {
        INFO(field);
        old([field](juce::var& json) {
            auto wheels = json.getProperty("wheels", {});
            auto& wheel = wheels.getArray()->getReference(2);
            auto* object = wheel.getDynamicObject();
            object->setProperty(field, std::string(field) == "sizeBytes" ? juce::var(1) : juce::var("different"));
        });
        CHECK(ready().status == app::PrismSeparationStatus::ModelUnavailable);
    }
    old([](juce::var& json) {
        json.getDynamicObject()->setProperty("sourceBaseUrl", "https://old.invalid/");
    });
    CHECK(ready().status == app::PrismSeparationStatus::ModelUnavailable);
    old([](juce::var& json) {
        json.getDynamicObject()->setProperty("id", "different");
    });
    CHECK(ready().status == app::PrismSeparationStatus::ModelUnavailable);
}

TEST_CASE("PRISM DeFormer names the file and the server when a download fails")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    std::ifstream pinned(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "deformer-runtime.json",
                         std::ios::binary);
    auto text = std::string((std::istreambuf_iterator<char>(pinned)), std::istreambuf_iterator<char>());
    const std::string python = "https://www.python.org/ftp/python/3.12.10/";
    const auto at = text.find(python);
    REQUIRE(at != std::string::npos);
    text.replace(at, python.size(), "https://solstice.invalid/");
    const auto manifest = directory.path() / "deformer-runtime.json";
    std::ofstream(manifest, std::ios::binary) << text;
    app::PrismCache cache(directory.path() / "cache");

    const auto result = app::ensurePrismDeFormerRuntime(cache, manifest);
    CHECK(result.status == app::PrismSeparationStatus::ModelUnavailable);
    CHECK(result.error == "DeFormer needs python-3.12.10-embed-amd64.zip. solstice.invalid cannot be found.");
    CHECK_FALSE(std::filesystem::exists(cache.root() / "deformer" / "deformer-s-cpu-x64-1" / "active.json"));
}
TEST_CASE("PRISM keeps the clip after a DeFormer memory error and retries with HTDemucs")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator htdemucs;
    FakeSeparator deformer;
    deformer.failure = app::PrismSeparationStatus::RuntimeError;
    deformer.error = "DeFormer needs 18 GB of free memory, and this computer has 7 GB free. Close other apps or use HTDemucs.";
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, htdemucs.separator(), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, deformer.separator(), [] { return std::string(64, 'b'); });
    importSource(prism, source);
    auto& panel = prism.panel();
    const auto& model = panel.model();
    prism.act({ ui::PrismActionKind::SelectSeparator, "deformer" });
    prism.act({ ui::PrismActionKind::MarkClip, "1200-3600" });
    panel.separateButton().onClick();
    waitFor(prism, [&] { return model.state == ui::PrismImportState::Failed; });
    CHECK(panel.errorBanner().getTitle() == juce::String("Stem separation failed. ") + juce::String(deformer.error));
    CHECK(model.separator == "deformer");
    CHECK(model.pendingClips == 1);
    prism.act({ ui::PrismActionKind::SelectSeparator, "htdemucs" });
    panel.separateButton().onClick();
    waitFor(prism, [&] { return model.state == ui::PrismImportState::Idle; });
    REQUIRE(htdemucs.calls() == 1);
    CHECK(htdemucs.clips.front().startFrame == 1200);
    CHECK(htdemucs.clips.front().endFrame == 3600);
    CHECK_FALSE(panel.errorBanner().isVisible());
}

TEST_CASE("PRISM separates only after Separate stems and then only the clips that changed")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source);
    FakeSeparator fake;
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator());
    importSource(prism, source);
    const auto& model = prism.panel().model();
    auto& panel = prism.panel();
    CHECK_FALSE(panel.separateButton().isVisible());

    // A mark and a second clip start no separation. The controller counts the clips that wait.
    prism.act({ ui::PrismActionKind::MarkClip, "0-1200" });
    prism.act({ ui::PrismActionKind::AddClip, {} });
    prism.act({ ui::PrismActionKind::MarkClip, "2400-3600" });
    CHECK(model.state == ui::PrismImportState::Idle);
    CHECK(fake.calls() == 0);
    CHECK(model.stems.empty());
    CHECK(model.pendingClips == 2);
    REQUIRE(panel.separateButton().isVisible());
    CHECK(panel.separateButton().getButtonText() == "Separate stems");

    // A second request during the run must not queue either clip again.
    panel.separateButton().onClick();
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    CHECK(model.pendingClips == 0);
    CHECK_FALSE(panel.separateButton().isVisible());
    waitFor(prism, [&] { return fake.calls() == 2 && model.state != ui::PrismImportState::Importing; });
    REQUIRE(fake.clips.size() == 2);
    CHECK(fake.clips[0].startFrame == 0);
    CHECK(fake.clips[1].startFrame == 2400);
    CHECK(model.selectedClip == 1);
    CHECK(model.stems.size() == 6);
    CHECK(model.pendingClips == 0);

    // A new range of clip 2 waits for Separate again. Clip 1 keeps its stems and does not separate again.
    prism.act({ ui::PrismActionKind::MarkClip, "2400-3000" });
    CHECK(model.stems.empty());
    CHECK(model.pendingClips == 1);
    CHECK(panel.separateButton().getButtonText() == "Separate stems");
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    waitFor(prism, [&] { return fake.calls() == 3 && model.state != ui::PrismImportState::Importing; });
    CHECK(fake.clips[2].startFrame == 2400);
    CHECK(fake.clips[2].endFrame == 3000);
    prism.act({ ui::PrismActionKind::SelectClip, "0" });
    CHECK(model.stems.size() == 6);
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    CHECK(fake.calls() == 3);
}

TEST_CASE("PRISM plays the whole source, pauses, seeks, and marks a clip with Space at the playhead")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "song.wav";
    // Five seconds, so a Space mark can be longer than the four-second limit.
    writeWav(source, 240000);
    FakeSeparator fake;
    struct Play
    {
        std::size_t frames = 0;
        std::size_t start = 0;
    };
    std::vector<Play> plays;
    std::vector<std::size_t> seeks;
    std::vector<bool> pauses;
    int stops = 0;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool) {
        plays.push_back({ audio.frames, start });
        status = { true, start };
        return std::string();
    };
    output.stop = [&] {
        ++stops;
        status = {};
    };
    output.status = [&] { return status; };
    output.seek = [&](std::size_t frame) {
        seeks.push_back(frame);
        status.frame = frame;
    };
    output.pause = [&](bool paused) { pauses.push_back(paused); };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, fake.separator(), {}, {}, {}, {}, output);
    importSource(prism, source);
    const auto& model = prism.panel().model();
    auto& panel = prism.panel();
    REQUIRE(panel.playSourceButton().isVisible());
    waitFor(prism, [&model] { return model.listen.canPlay; });
    CHECK(panel.playSourceButton().isEnabled());
    CHECK(plays.empty());

    // P plays the whole source from the playhead, and the playhead follows the output.
    CHECK(panel.keyPressed(juce::KeyPress('p')));
    REQUIRE(plays.size() == 1);
    CHECK(plays[0].frames == 240000);
    CHECK(plays[0].start == 0);
    CHECK(model.listen.playing == ui::PrismListenState::Source);
    CHECK(panel.playSourceButton().getButtonText() == "Pause");
    status.frame = 9600;
    prism.drain();
    CHECK(model.listen.playhead == 9600);
    CHECK(panel.timeText() == "0:00.2 / 0:05.0");

    // Pause keeps the clip and the playhead, and a seek moves the paused output in place.
    prism.act({ ui::PrismActionKind::PlaySource, {} });
    CHECK(pauses == std::vector<bool> { true });
    CHECK(model.listen.paused);
    CHECK(panel.playSourceButton().getButtonText() == "Play");
    prism.act({ ui::PrismActionKind::Seek, "24000" });
    CHECK(seeks == std::vector<std::size_t> { 24000 });
    CHECK(model.listen.playhead == 24000);

    // Space sets the clip start at the playhead. The next Space after more playback sets the end and marks the clip.
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(model.listen.marking);
    CHECK(model.listen.markIn == 24000);
    prism.act({ ui::PrismActionKind::PlaySource, {} });
    CHECK(pauses == std::vector<bool> { true, false });
    status.frame = 36000;
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK_FALSE(model.listen.marking);
    CHECK(model.clipStart == 24000);
    CHECK(model.clipEnd == 36000);
    CHECK(fake.calls() == 0);
    CHECK(model.pendingClips == 1);

    // The new clip plays once from its start.
    REQUIRE(plays.size() == 2);
    CHECK(plays[1].frames == 12000);
    CHECK(plays[1].start == 0);
    CHECK(model.listen.playing == ui::PrismListenState::Clip);
    CHECK(model.listen.playhead == 24000);
    CHECK(panel.playClipButton().getButtonText() == "Stop clip");
    status.frame = 6000;
    prism.drain();
    CHECK(model.listen.playhead == 30000);
    // The clip ends by itself, and the playhead stays at its end.
    status = {};
    prism.drain();
    CHECK(model.listen.playing == ui::PrismListenState::None);
    CHECK(model.listen.playhead == 36000);

    // Escape drops a clip start. A Space mark longer than four seconds keeps the four seconds after the start.
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(model.listen.marking);
    CHECK(panel.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(model.listen.marking);
    CHECK(model.clipStart == 24000);
    prism.act({ ui::PrismActionKind::Seek, "0" });
    prism.act({ ui::PrismActionKind::MarkPoint, {} });
    prism.act({ ui::PrismActionKind::Seek, "230000" });
    prism.act({ ui::PrismActionKind::MarkPoint, {} });
    CHECK(model.clipStart == 0);
    CHECK(model.clipEnd == 192000);

    // Play continues the source at the playhead after a clip. Leaving the page stops it.
    prism.act({ ui::PrismActionKind::Seek, "48000" });
    CHECK(model.listen.playing == ui::PrismListenState::None);
    prism.act({ ui::PrismActionKind::PlaySource, {} });
    CHECK(plays.back().frames == 240000);
    CHECK(plays.back().start == 48000);
    const auto stopsBefore = stops;
    leave(shell);
    CHECK(stops == stopsBefore + 1);
    CHECK(model.listen.playing == ui::PrismListenState::None);
}

TEST_CASE("PRISM plays the selected stem of a separated clip at its place in the source")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto source = directory.path() / "lead.wav";
    writeWav(source, 48000);
    app::PrismRenderAudio stemAudio;
    stemAudio.sampleRate = 48000;
    stemAudio.channels = 2;
    stemAudio.frames = 2400;
    stemAudio.samples.assign(stemAudio.frames * 2, 0.25F);
    const auto stemBytes = wavBytes(stemAudio);
    const app::PrismSeparator separator = [&stemBytes](app::PrismCache& cache, std::string_view sourceId,
                                                       app::PrismSeparationClip clip, const std::function<bool()>&,
                                                       const app::PrismProgress&) {
        app::PrismSeparationResult result;
        result.status = app::PrismSeparationStatus::Ready;
        const auto folder = std::filesystem::path("sources") / std::string(sourceId) / "clips"
            / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame));
        for (const auto name : app::prismStemNames)
        {
            const auto id = juce::String(std::string(name)).toLowerCase().toStdString();
            if (!publishFakeStem(cache, folder / (id + ".wav"), stemBytes, result))
                break;
        }
        return result;
    };
    std::vector<std::size_t> plays;
    solstice::host::LivePreviewStatus status;
    app::PrismAuditionOutput output;
    output.play = [&](const app::PrismRenderAudio& audio, std::size_t start, bool) {
        plays.push_back(audio.frames);
        status = { true, start };
        return std::string();
    };
    output.stop = [&] { status = {}; };
    output.status = [&] { return status; };
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, directory.path() / "cache", {}, {}, separator, {}, {}, {}, {}, output);
    importSource(prism, source);
    const auto& model = prism.panel().model();
    auto& panel = prism.panel();
    waitFor(prism, [&model] { return model.listen.canPlay; });
    prism.act({ ui::PrismActionKind::MarkClip, "12000-14400" });
    CHECK_FALSE(panel.playStemButton().isVisible());
    prism.act({ ui::PrismActionKind::SeparateClips, {} });
    waitFor(prism, [&model] { return model.stems.size() == 6 && model.state != ui::PrismImportState::Importing; });
    prism.act({ ui::PrismActionKind::SelectStem, "bass" });
    REQUIRE(panel.playStemButton().isVisible());

    plays.clear();
    prism.act({ ui::PrismActionKind::PlayStem, {} });
    waitFor(prism, [&model] { return model.listen.playing == ui::PrismListenState::Stem; });
    REQUIRE(plays == std::vector<std::size_t> { 2400 });
    CHECK(panel.playStemButton().getButtonText() == "Stop stem");
    status.frame = 1200;
    prism.drain();
    CHECK(model.listen.playhead == 13200);
    prism.act({ ui::PrismActionKind::PlayStem, {} });
    CHECK(model.listen.playing == ui::PrismListenState::None);
    CHECK_FALSE(status.playing);
}

namespace
{
// A separation that runs until the test releases it. It notes Cancel but does not stop for it, so the test can see
// the state between the removal and the end of the job.
struct HeldSeparation
{
    std::atomic<bool> release { false };
    std::atomic<bool> running { false };
    std::atomic<bool> sawCancel { false };

    app::PrismSeparator separator()
    {
        return [this](app::PrismCache&, std::string_view, app::PrismSeparationClip,
                      const std::function<bool()>& cancelled, const app::PrismProgress&) {
            running = true;
            while (!release)
            {
                if (cancelled())
                    sawCancel = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            running = false;
            return app::PrismSeparationResult { app::PrismSeparationStatus::Cancelled, {}, {}, {} };
        };
    }
};

// A remove prompt that keeps the text and the confirm function. The test confirms or declines.
struct RemovePrompt
{
    std::vector<juce::String> messages;
    std::function<void()> accept;

    app::PrismRemovePrompt prompt()
    {
        return [this](const juce::String& message, std::function<void()> confirm) {
            messages.push_back(message);
            accept = std::move(confirm);
        };
    }
};

// Each cache file below the folder of one source.
std::map<std::string, std::string> sourceFiles(const std::filesystem::path& cacheRoot, const juce::String& sourceId)
{
    std::map<std::string, std::string> files;
    for (const auto& [name, bytes] : cacheFiles(cacheRoot))
        if (name.rfind("sources/" + sourceId.toStdString() + "/", 0) == 0)
            files.emplace(name, bytes);
    return files;
}

bool listed(const ui::PrismPanelModel& model, const juce::String& sourceId)
{
    return std::any_of(model.recent.begin(), model.recent.end(),
                       [&sourceId](const ui::PrismSourceRow& row) { return row.id == sourceId; });
}

void drainFor(app::PrismController& prism, int turns)
{
    for (int turn = 0; turn < turns; ++turn)
    {
        prism.drain();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
} // namespace

TEST_CASE("PRISM removes a source during a separation, turns off Retry at once, and deletes its records and cache after the job stops")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto lead = directory.path() / "lead.wav";
    const auto pad = directory.path() / "pad.wav";
    writeWav(lead);
    writeWav(pad, 9600);
    const auto presetPath = directory.path() / "lead.equatorpreset";
    writeText(presetPath, solstice::preset::emitInitMpe("00000000000000000000000000006803"));
    const auto leadBytes = fileBytes(lead);
    const auto presetBytes = fileBytes(presetPath);
    const auto cacheRoot = directory.path() / "cache";

    // A separation of lead.wav stopped when an earlier Solstice closed, so its row can retry.
    FakeSeparator first;
    first.hold = true;
    const auto leadId = interruptSeparation(cacheRoot, lead, first.separator(), [&first] { return first.running.load(); });
    REQUIRE(jobRecords(cacheRoot).size() == 1);

    juce::String padId;
    std::map<std::string, std::string> padFiles;
    {
        HeldSeparation held;
        RemovePrompt prompt;
        ui::AppShell shell;
        prepare(shell);
        app::PrismController prism(shell, cacheRoot, {}, {}, held.separator(), {}, {}, {}, {}, {}, {}, {},
                                   shippedModelId());
        prism.setRemovePrompt(prompt.prompt());
        auto& tray = prism.jobTray();
        const auto& trayModel = tray.model();
        const auto& model = prism.panel().model();
        waitFor(prism, [&trayModel] { return trayModel.interrupted.has_value(); });
        REQUIRE(trayModel.interruptedRetry);
        importSource(prism, pad);
        padId = model.sourceId;
        padFiles = sourceFiles(cacheRoot, padId);
        REQUIRE_FALSE(padFiles.empty());
        waitFor(prism, [&model, &leadId] { return listed(model, leadId); });
        prism.act({ ui::PrismActionKind::SelectSource, leadId });
        waitFor(prism, [&model] { return model.state != ui::PrismImportState::Importing; });
        REQUIRE(model.sourceId == leadId);
        markAndSeparate(prism, "2400-3600");
        waitFor(prism, [&held] { return held.running.load(); });
        // The Interrupted record and the record of the running separation.
        REQUIRE(jobRecords(cacheRoot).size() == 2);
        const auto leadFiles = sourceFiles(cacheRoot, leadId);
        REQUIRE_FALSE(leadFiles.empty());

        // A decline keeps the source, its job, its records, and Retry.
        prism.act({ ui::PrismActionKind::RemoveSource, leadId });
        REQUIRE(prompt.messages.size() == 1);
        CHECK(prompt.messages.back().startsWith("Remove lead.wav from PRISM?"));
        prompt.accept = {};
        drainFor(prism, 10);
        CHECK(listed(model, leadId));
        CHECK(model.sourceId == leadId);
        CHECK(trayModel.interruptedRetry);
        CHECK(trayModel.current.has_value());
        CHECK_FALSE(held.sawCancel);
        CHECK(sourceFiles(cacheRoot, leadId) == leadFiles);
        CHECK(jobRecords(cacheRoot).size() == 2);

        // A confirm turns off Retry, cancels the job, and closes the source at once.
        prism.act({ ui::PrismActionKind::RemoveSource, leadId });
        REQUIRE(prompt.accept);
        prompt.accept();
        CHECK_FALSE(listed(model, leadId));
        CHECK(listed(model, padId));
        CHECK_FALSE(trayModel.interruptedRetry);
        CHECK_FALSE(tray.retryButton().isVisible());
        CHECK(model.sourceId.isEmpty());
        CHECK(model.clips.empty());
        CHECK(model.stems.empty());
        CHECK(model.waveform.empty());
        waitFor(prism, [&held] { return held.sawCancel.load(); });
        // The records and the cache stay while the job runs.
        drainFor(prism, 10);
        CHECK(trayModel.current.has_value());
        CHECK(sourceFiles(cacheRoot, leadId) == leadFiles);
        CHECK(jobRecords(cacheRoot).size() == 2);

        held.release = true;
        waitFor(prism, [&trayModel, &cacheRoot, &leadId] {
            return !trayModel.current.has_value() && !std::filesystem::exists(cacheRoot / "sources" / leadId.toStdString())
                && jobRecords(cacheRoot).empty();
        });
        CHECK_FALSE(trayModel.interrupted.has_value());
        REQUIRE(trayModel.last.has_value());
        CHECK(trayModel.last->state == ui::PrismJobState::Stopped);
        CHECK(trayModel.last->detail == "You removed the source of this job.");
        CHECK(model.sourceId.isEmpty());
        CHECK(model.error.isEmpty());
        CHECK(listed(model, padId));
        CHECK(sourceFiles(cacheRoot, padId) == padFiles);
        CHECK(std::filesystem::is_empty(cacheRoot / "removed"));
    }
    CHECK(fileBytes(lead) == leadBytes);
    CHECK(fileBytes(presetPath) == presetBytes);

    // A restart lists only the other source and shows no Interrupted row.
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, shippedModelId());
    prism.open();
    const auto& model = prism.panel().model();
    waitFor(prism, [&model] { return !model.recent.empty(); });
    drainFor(prism, 20);
    REQUIRE(model.recent.size() == 1);
    CHECK(model.recent.front().id == padId);
    CHECK_FALSE(prism.jobTray().model().interrupted.has_value());
}

TEST_CASE("PRISM keeps a source whose files another program holds and removes it on the next try")
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    TestDirectory directory;
    const auto lead = directory.path() / "lead.wav";
    writeWav(lead);
    const auto cacheRoot = directory.path() / "cache";
    ui::AppShell shell;
    prepare(shell);
    app::PrismController prism(shell, cacheRoot);
    prism.setRemovePrompt([](const juce::String&, std::function<void()> accept) { accept(); });
    importSource(prism, lead);
    const auto& model = prism.panel().model();
    const auto leadId = model.sourceId;
    const auto folder = cacheRoot / "sources" / leadId.toStdString();
    const auto files = sourceFiles(cacheRoot, leadId);
    REQUIRE_FALSE(files.empty());

    {
        std::ifstream holder(folder / "audio" / "source.wav", std::ios::binary);
        REQUIRE(holder);
        prism.act({ ui::PrismActionKind::RemoveSource, leadId });
        CHECK_FALSE(listed(model, leadId));
        waitFor(prism, [&model] { return model.state == ui::PrismImportState::Failed; });
        CHECK(model.error
              == "Solstice cannot remove lead.wav. Another program uses its files. Close that program, then remove the "
                 "source again.");
        CHECK(listed(model, leadId));
        CHECK(sourceFiles(cacheRoot, leadId) == files);
    }

    prism.act({ ui::PrismActionKind::RemoveSource, leadId });
    waitFor(prism, [&folder] { return !std::filesystem::exists(folder); });
    drainFor(prism, 5);
    CHECK_FALSE(listed(model, leadId));
    CHECK(std::filesystem::exists(lead));
}