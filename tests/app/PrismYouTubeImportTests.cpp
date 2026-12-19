#include "PrismYouTubeImport.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace app = solstice::app;
namespace win = solstice::win;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "prism-youtube-import-tests")
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~TestDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void writeTool(const std::filesystem::path& path, std::string_view contents)
{
    std::ofstream stream(path, std::ios::binary);
    stream << contents;
    REQUIRE(stream.good());
}

app::PrismYouTubeToolPin pinTool(
    const std::filesystem::path& path, std::string_view name)
{
    writeTool(path, name);
    const auto hash = win::sha256File(path);
    REQUIRE(hash.status.ok);
    return {
        path,
        "test-1",
        "windows-x64",
        hash.sha256,
        "https://example.test/" + std::string(name) + ".zip",
        std::string(name) + ".exe",
        hash.sha256,
        "https://example.test/" + std::string(name) + ".sha256",
        "test-license",
        "https://example.test/" + std::string(name) + "-license",
        "https://example.test/" + std::string(name) + "-source",
        "https://example.test/" + std::string(name) + "-build-source"
    };
}

app::PrismYouTubeToolPins toolsFor(const std::filesystem::path& root)
{
    std::filesystem::create_directories(root);
    return {
        pinTool(root / "yt-dlp.exe", "yt-dlp"),
        pinTool(root / "deno.exe", "deno"),
        pinTool(root / "ffmpeg.exe", "ffmpeg")
    };
}

std::string manifestText(const app::PrismYouTubeToolPins& tools)
{
    auto tool = [](const app::PrismYouTubeToolPin& pin,
                   std::string_view fileName) {
        std::ostringstream stream;
        stream
            << "{\"version\":\"" << pin.version
            << "\",\"architecture\":\"" << pin.architecture
            << "\",\"fileName\":\"" << fileName
            << "\",\"sha256\":\"" << pin.sha256
            << "\",\"downloadUrl\":\"" << pin.downloadUrl
            << "\",\"assetName\":\"" << pin.assetName
            << "\",\"assetSha256\":\"" << pin.assetSha256
            << "\",\"checksumUrl\":\"" << pin.checksumUrl
            << "\",\"license\":\"" << pin.license
            << "\",\"licenseUrl\":\"" << pin.licenseUrl
            << "\",\"sourceUrl\":\"" << pin.sourceUrl
            << "\",\"buildSourceUrl\":\"" << pin.buildSourceUrl << "\"}";
        return stream.str();
    };
    return "{\"schemaVersion\":1,\"tools\":{\"ytDlp\":"
        + tool(tools.ytDlp, "yt-dlp.exe") + ",\"deno\":"
        + tool(tools.deno, "deno.exe") + ",\"ffmpeg\":"
        + tool(tools.ffmpeg, "ffmpeg.exe") + "}}";
}

std::filesystem::path outputPath(const win::ProcessRequest& request)
{
    const auto found = std::find(
        request.arguments.begin(), request.arguments.end(), L"--output");
    REQUIRE(found != request.arguments.end());
    REQUIRE(found + 1 != request.arguments.end());
    std::wstring value = *(found + 1);
    const auto token = std::wstring(L"%(ext)s");
    const auto position = value.find(token);
    REQUIRE(position != std::wstring::npos);
    value.replace(position, token.size(), L"wav");
    return std::filesystem::path(value);
}

void writeWav(const std::filesystem::path& path)
{
    const std::vector<float> samples { -0.5F, 0.0F, 0.5F };
    auto* output = new juce::FileOutputStream(
        juce::File(juce::String::fromUTF8(path.u8string().c_str())));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000.0)
        .withNumChannels(1)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(
        channels, 1, static_cast<int>(samples.size())));
}

app::PrismYouTubeImportRequest authorizedRequest()
{
    return { "AbCdEf123_-", "A source title", true };
}

} // namespace

TEST_CASE("PRISM loads only complete tools with matching installed hashes")
{
    TestDirectory directory;
    const auto root = directory.path() / "tools";
    auto tools = toolsFor(root);
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(tools));

    const auto loaded = app::loadPrismYouTubeToolManifest(manifest, root);
    REQUIRE(loaded.status
            == app::PrismYouTubeToolManifestStatus::Ready);
    CHECK(loaded.tools.ytDlp.executable == tools.ytDlp.executable);
    CHECK(loaded.tools.deno.executable == tools.deno.executable);
    CHECK(loaded.tools.ffmpeg.executable == tools.ffmpeg.executable);

    writeTool(root / "ffmpeg.exe", "changed");
    const auto mismatch = app::loadPrismYouTubeToolManifest(manifest, root);
    CHECK(mismatch.status
          == app::PrismYouTubeToolManifestStatus::ToolsUnverified);

    writeTool(root / "ffmpeg.exe", "ffmpeg");
    std::filesystem::remove(root / "deno.exe");
    const auto missing = app::loadPrismYouTubeToolManifest(manifest, root);
    CHECK(missing.status
          == app::PrismYouTubeToolManifestStatus::ToolsUnverified);

    writeTool(manifest, "{\"schemaVersion\":1,\"tools\":{}}");
    const auto incomplete = app::loadPrismYouTubeToolManifest(
        manifest, root);
    CHECK(incomplete.status
          == app::PrismYouTubeToolManifestStatus::InvalidManifest);
}

TEST_CASE("PRISM tracked tool manifest has valid release metadata")
{
    TestDirectory directory;
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "youtube-tools.json";
    const auto result = app::loadPrismYouTubeToolManifest(
        manifest, directory.path() / "missing-tools");
    CHECK(result.status
          == app::PrismYouTubeToolManifestStatus::ToolsUnverified);
}

TEST_CASE("PRISM converts authorized YouTube media with fixed bounds")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    const auto staging = directory.path() / "staging";
    app::PrismCache cache(directory.path() / "cache");
    win::ProcessRequest captured;
    auto process = [&](const win::ProcessRequest& request,
                       const std::function<bool()>& cancellation) {
        captured = request;
        CHECK(cancellation);
        CHECK_FALSE(cancellation());
        writeWav(outputPath(request));
        return win::ProcessResult {
            win::ProcessStatus::Completed, 0, {}, {}, {}
        };
    };

    const auto result = app::importPrismYouTubeWav(
        cache,
        staging,
        authorizedRequest(),
        tools,
        [] { return false; },
        process);
    REQUIRE(result.status == app::PrismYouTubeImportStatus::Ready);
    REQUIRE(result.source != nullptr);
    CHECK(result.source->displayName == "A source title");
    CHECK(result.source->sampleRate == doctest::Approx(48000.0));
    CHECK(result.source->frameCount == 3);
    CHECK(std::filesystem::is_regular_file(result.source->audioPath));
    CHECK(std::filesystem::is_empty(staging));

    CHECK(captured.executable == tools.ytDlp.executable);
    CHECK(captured.timeout == std::chrono::minutes(10));
    CHECK(captured.maximumOutputBytes == 256 * 1024);
    CHECK(captured.arguments == std::vector<std::wstring> {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--no-cache-dir",
        L"--no-progress",
        L"--no-warnings",
        L"--no-overwrites",
        L"--max-filesize",
        L"1G",
        L"--match-filter",
        L"duration <= 600",
        L"--max-downloads",
        L"1",
        L"--retries",
        L"1",
        L"--fragment-retries",
        L"1",
        L"--concurrent-fragments",
        L"1",
        L"--socket-timeout",
        L"30",
        L"--format",
        L"bestaudio/best",
        L"--extract-audio",
        L"--audio-format",
        L"wav",
        L"--audio-quality",
        L"0",
        L"--ffmpeg-location",
        tools.ffmpeg.executable.wstring(),
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_i:-xerror",
        L"--postprocessor-args",
        L"ExtractAudio+ffmpeg_o:-fs 1073741824 -t 600",
        L"--js-runtimes",
        L"deno:" + tools.deno.executable.wstring(),
        L"--output",
        captured.arguments.at(38),
        L"https://www.youtube.com/watch?v=AbCdEf123_-"
    });
    const auto templatePath = captured.arguments.at(38);
    CHECK(templatePath.rfind(staging.wstring(), 0) == 0);
    const std::wstring suffix(L"source.%(ext)s");
    CHECK(templatePath.size() >= suffix.size());
    CHECK(templatePath.compare(
              templatePath.size() - suffix.size(), suffix.size(), suffix)
          == 0);
}

TEST_CASE("PRISM authorizes YouTube media and requires complete verified tool pins")
{
    TestDirectory directory;
    auto tools = toolsFor(directory.path() / "tools");
    app::PrismCache cache(directory.path() / "cache");
    bool processCalled = false;
    auto process = [&](const win::ProcessRequest&,
                       const std::function<bool()>&) {
        processCalled = true;
        return win::ProcessResult {};
    };

    auto request = authorizedRequest();
    request.userAuthorized = false;
    CHECK(app::importPrismYouTubeWav(
              cache, directory.path() / "staging", request, tools, {}, process)
              .status
          == app::PrismYouTubeImportStatus::InvalidRequest);
    request = authorizedRequest();
    request.videoId = "not_valid!";
    CHECK(app::importPrismYouTubeWav(
              cache, directory.path() / "staging", request, tools, {}, process)
              .status
          == app::PrismYouTubeImportStatus::InvalidRequest);

    tools.ffmpeg.sha256 = std::string(64, '0');
    CHECK(app::importPrismYouTubeWav(
              cache, directory.path() / "staging",
              authorizedRequest(), tools, {}, process)
              .status
          == app::PrismYouTubeImportStatus::ToolsUnverified);
    CHECK_FALSE(processCalled);
}

TEST_CASE("PRISM cancels and cleans private YouTube conversion staging")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    const auto staging = directory.path() / "staging";
    app::PrismCache cache(directory.path() / "cache");
    bool processCalled = false;
    auto process = [&](const win::ProcessRequest&,
                       const std::function<bool()>&) {
        processCalled = true;
        return win::ProcessResult {
            win::ProcessStatus::Completed, 0, {}, {}, {}
        };
    };

    const auto cancelled = app::importPrismYouTubeWav(
        cache, staging, authorizedRequest(), tools, [] { return true; }, process);
    CHECK(cancelled.status == app::PrismYouTubeImportStatus::Cancelled);
    CHECK_FALSE(processCalled);

    const auto processCancelled = app::importPrismYouTubeWav(
        cache,
        staging,
        authorizedRequest(),
        tools,
        {},
        [&](const win::ProcessRequest& request,
            const std::function<bool()>&) {
            writeTool(outputPath(request).parent_path() / "download.part", "partial");
            return win::ProcessResult {
                win::ProcessStatus::Cancelled, 0, {}, {}, {}
            };
        });
    CHECK(processCancelled.status == app::PrismYouTubeImportStatus::Cancelled);
    CHECK(std::filesystem::is_empty(staging));
}

TEST_CASE("PRISM rejects oversized and missing YouTube WAV output")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    app::PrismCache cache(directory.path() / "cache");

    const auto oversized = app::importPrismYouTubeWav(
        cache,
        directory.path() / "oversized-staging",
        authorizedRequest(),
        tools,
        {},
        [](const win::ProcessRequest& request,
           const std::function<bool()>&) {
            const auto path = outputPath(request);
            std::ofstream(path).close();
            std::filesystem::resize_file(path, 1024ULL * 1024ULL * 1024ULL);
            return win::ProcessResult {
                win::ProcessStatus::Completed, 0, {}, {}, {}
            };
        });
    CHECK(oversized.status == app::PrismYouTubeImportStatus::InvalidOutput);
    CHECK(std::filesystem::is_empty(
        directory.path() / "oversized-staging"));

    const auto missing = app::importPrismYouTubeWav(
        cache,
        directory.path() / "missing-staging",
        authorizedRequest(),
        tools,
        {},
        [](const win::ProcessRequest&,
           const std::function<bool()>&) {
            return win::ProcessResult {
                win::ProcessStatus::Completed, 0, {}, {}, {}
            };
        });
    CHECK(missing.status == app::PrismYouTubeImportStatus::InvalidOutput);
    CHECK(std::filesystem::is_empty(
        directory.path() / "missing-staging"));

    const auto capped = app::importPrismYouTubeWav(
        cache,
        directory.path() / "capped-staging",
        authorizedRequest(),
        tools,
        {},
        [](const win::ProcessRequest& request,
           const std::function<bool()>&) {
            writeWav(outputPath(request));
            return win::ProcessResult {
                win::ProcessStatus::Completed, 1, {}, "File size limit", {}
            };
        });
    CHECK(capped.status == app::PrismYouTubeImportStatus::ProcessError);
    CHECK(std::filesystem::is_empty(
        directory.path() / "capped-staging"));
    CHECK_FALSE(std::filesystem::exists(cache.root() / "sources"));

    const auto outputLimit = app::importPrismYouTubeWav(
        cache,
        directory.path() / "output-limit-staging",
        authorizedRequest(),
        tools,
        {},
        [](const win::ProcessRequest&,
           const std::function<bool()>&) {
            return win::ProcessResult {
                win::ProcessStatus::Completed, 0,
                std::string(256 * 1024 + 1, 'x'), {}, {}
            };
        });
    CHECK(outputLimit.status == app::PrismYouTubeImportStatus::InvalidOutput);
    CHECK(std::filesystem::is_empty(
        directory.path() / "output-limit-staging"));
}
