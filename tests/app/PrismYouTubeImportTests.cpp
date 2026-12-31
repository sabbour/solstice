#include "PrismNoteAnalysis.h"
#include "PrismSeparation.h"
#include "PrismStemChoice.h"
#include "PrismYouTubeImport.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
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
        "",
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

void writeZip(
    const std::filesystem::path& archive,
    const std::filesystem::path& source,
    std::string_view entry)
{
    juce::ZipFile::Builder builder;
    builder.addFile(
        juce::File(source.wstring().c_str()),
        0,
        juce::String::fromUTF8(
            entry.data(), static_cast<int>(entry.size())));
    juce::FileOutputStream stream(
        juce::File(archive.wstring().c_str()));
    REQUIRE(stream.openedOk());
    REQUIRE(builder.writeToStream(stream, nullptr));
}

app::PrismYouTubeToolPins provisionPinsFor(
    const std::filesystem::path& referenceRoot,
    const std::filesystem::path& bundleRoot)
{
    auto pins = toolsFor(referenceRoot);
    std::filesystem::create_directories(bundleRoot);
    std::filesystem::copy_file(
        pins.ytDlp.executable,
        bundleRoot / pins.ytDlp.assetName,
        std::filesystem::copy_options::overwrite_existing);

    pins.deno.assetName = "deno-x86_64-pc-windows-msvc.zip";
    pins.deno.archiveEntry = "deno.exe";
    writeZip(
        bundleRoot / pins.deno.assetName,
        pins.deno.executable,
        pins.deno.archiveEntry);
    const auto denoArchiveHash =
        win::sha256File(bundleRoot / pins.deno.assetName);
    REQUIRE(denoArchiveHash.status.ok);
    pins.deno.assetSha256 = denoArchiveHash.sha256;

    pins.ffmpeg.assetName = "ffmpeg-win64-lgpl.zip";
    pins.ffmpeg.archiveEntry = "ffmpeg/bin/ffmpeg.exe";
    writeZip(
        bundleRoot / pins.ffmpeg.assetName,
        pins.ffmpeg.executable,
        pins.ffmpeg.archiveEntry);
    const auto ffmpegArchiveHash =
        win::sha256File(bundleRoot / pins.ffmpeg.assetName);
    REQUIRE(ffmpegArchiveHash.status.ok);
    pins.ffmpeg.assetSha256 = ffmpegArchiveHash.sha256;
    return pins;
}

std::string readBytes(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    return {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
}

std::pair<app::PrismYouTubeToolPins,
          std::unordered_map<std::string, std::string>>
networkPinsFor(
    const std::filesystem::path& referenceRoot,
    const std::filesystem::path& bundleRoot)
{
    auto pins = provisionPinsFor(referenceRoot, bundleRoot);
    const std::array<app::PrismYouTubeToolPin*, 3> toolPins {
        &pins.ytDlp, &pins.deno, &pins.ffmpeg
    };
    std::unordered_map<std::string, std::string> assets;
    for (auto* pin : toolPins) {
        pin->downloadUrl =
            "https://github.com/solstice-test/tools/releases/download/v1/"
            + pin->assetName;
        assets.emplace(
            pin->downloadUrl, readBytes(bundleRoot / pin->assetName));
    }
    return { std::move(pins), std::move(assets) };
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
            << "\",\"archiveEntry\":\"" << pin.archiveEntry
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

TEST_CASE("PRISM provisions one explicit local tool bundle and reuses it")
{
    TestDirectory directory;
    const auto bundle = directory.path() / "bundle";
    auto pins = provisionPinsFor(
        directory.path() / "reference", bundle);
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));
    const auto toolsRoot = directory.path() / "tools";

    app::PrismYouTubeToolProvisionRequest request { bundle, false };
    CHECK(app::provisionPrismYouTubeToolsFromLocalBundle(
              manifest, toolsRoot, request).status
          == app::PrismYouTubeToolProvisionStatus::InvalidRequest);

    request.userAuthorized = true;
    const auto installed =
        app::provisionPrismYouTubeToolsFromLocalBundle(
            manifest, toolsRoot, request);
    REQUIRE(installed.status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    const auto active =
        app::loadActivePrismYouTubeToolManifest(manifest, toolsRoot);
    REQUIRE(active.status
            == app::PrismYouTubeToolManifestStatus::Ready);
    CHECK(active.tools.ytDlp.executable
          == installed.tools.ytDlp.executable);
    CHECK(active.tools.deno.executable
          == installed.tools.deno.executable);
    CHECK(active.tools.ffmpeg.executable
          == installed.tools.ffmpeg.executable);

    const auto markerPath = toolsRoot / "youtube-active.json";
    const auto markerBytes = std::filesystem::file_size(markerPath);
    const auto markerWriteTime = std::filesystem::last_write_time(markerPath);
    const auto ffmpegWriteTime =
        std::filesystem::last_write_time(installed.tools.ffmpeg.executable);
    writeTool(bundle / pins.deno.assetName, "corrupt after install");

    const auto repeated =
        app::provisionPrismYouTubeToolsFromLocalBundle(
            manifest, toolsRoot, request);
    REQUIRE(repeated.status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    CHECK(repeated.tools.ytDlp.executable
          == installed.tools.ytDlp.executable);
    CHECK(std::filesystem::file_size(markerPath) == markerBytes);
    CHECK(std::filesystem::last_write_time(markerPath) == markerWriteTime);
    CHECK(std::filesystem::last_write_time(
              installed.tools.ffmpeg.executable) == ffmpegWriteTime);
    CHECK(std::distance(
              std::filesystem::directory_iterator(
                  toolsRoot / "youtube-versions"),
              std::filesystem::directory_iterator()) == 1);
}

TEST_CASE("PRISM preserves active tools for corrupt bundles and cancel")
{
    TestDirectory directory;
    const auto bundle = directory.path() / "bundle";
    auto pins = provisionPinsFor(
        directory.path() / "reference", bundle);
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));
    const auto toolsRoot = directory.path() / "tools";
    app::PrismYouTubeToolProvisionRequest request { bundle, true };

    const auto installed =
        app::provisionPrismYouTubeToolsFromLocalBundle(
            manifest, toolsRoot, request);
    REQUIRE(installed.status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    const auto originalHash =
        win::sha256File(installed.tools.ffmpeg.executable);

    auto updatePins = pins;
    updatePins.ffmpeg.sha256 = std::string(64, '0');
    writeTool(manifest, manifestText(updatePins));
    writeTool(bundle / pins.deno.assetName, "corrupt archive");
    const auto corrupt =
        app::provisionPrismYouTubeToolsFromLocalBundle(
            manifest, toolsRoot, request);
    CHECK(corrupt.status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);

    const auto cancelled =
        app::provisionPrismYouTubeToolsFromLocalBundle(
            manifest, toolsRoot, request, [] { return true; });
    CHECK(cancelled.status
          == app::PrismYouTubeToolProvisionStatus::Cancelled);

    writeTool(manifest, manifestText(pins));
    const auto preserved =
        app::loadActivePrismYouTubeToolManifest(manifest, toolsRoot);
    REQUIRE(preserved.status
            == app::PrismYouTubeToolManifestStatus::Ready);
    CHECK(preserved.tools.ffmpeg.executable
          == installed.tools.ffmpeg.executable);
    const auto preservedHash =
        win::sha256File(preserved.tools.ffmpeg.executable);
    REQUIRE(preservedHash.status.ok);
    CHECK(preservedHash.sha256 == originalHash.sha256);
}

TEST_CASE("PRISM rejects unexpected ZIP paths and executable hashes")
{
    TestDirectory directory;
    const auto bundle = directory.path() / "bundle";
    auto pins = provisionPinsFor(
        directory.path() / "reference", bundle);
    const auto manifest = directory.path() / "youtube-tools.json";
    const auto toolsRoot = directory.path() / "tools";
    app::PrismYouTubeToolProvisionRequest request { bundle, true };

    const auto wrongPath = directory.path() / "deno-wrong.exe";
    writeTool(wrongPath, "deno");
    writeZip(bundle / pins.deno.assetName, wrongPath, "../deno.exe");
    const auto pathArchiveHash =
        win::sha256File(bundle / pins.deno.assetName);
    REQUIRE(pathArchiveHash.status.ok);
    pins.deno.assetSha256 = pathArchiveHash.sha256;
    writeTool(manifest, manifestText(pins));
    CHECK(app::provisionPrismYouTubeToolsFromLocalBundle(
              manifest, toolsRoot, request).status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);

    const auto wrongExecutable = directory.path() / "deno-changed.exe";
    writeTool(wrongExecutable, "changed");
    writeZip(
        bundle / pins.deno.assetName,
        wrongExecutable,
        pins.deno.archiveEntry);
    const auto executableArchiveHash =
        win::sha256File(bundle / pins.deno.assetName);
    REQUIRE(executableArchiveHash.status.ok);
    pins.deno.assetSha256 = executableArchiveHash.sha256;
    writeTool(manifest, manifestText(pins));
    CHECK(app::provisionPrismYouTubeToolsFromLocalBundle(
              manifest, toolsRoot, request).status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);
}

TEST_CASE("PRISM provisions network tools through trusted redirects and reuses the active generation")
{
    TestDirectory directory;
    auto [pins, assets] = networkPinsFor(
        directory.path() / "reference", directory.path() / "bundle");
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));
    const auto toolsRoot = directory.path() / "tools";
    const auto firstUrl = pins.ytDlp.downloadUrl;
    const auto redirectUrl =
        std::string(
            "https://objects.githubusercontent.com/yt-dlp/"
            "releases/yt-dlp.exe");
    assets.emplace(redirectUrl, assets.at(firstUrl));
    std::vector<app::PrismProgressUpdate> transfers;
    int transportCalls = 0;
    auto transport = [&](
        const app::PrismYouTubeHttpsRequest& request,
        const std::function<bool(std::string_view)>& sink,
        const std::function<bool()>&) {
        ++transportCalls;
        CHECK(request.maximumBytes == 512ULL * 1024ULL * 1024ULL);
        CHECK(request.deadline > std::chrono::steady_clock::now());
        if (request.url == firstUrl)
            return app::PrismYouTubeHttpsResult {
                app::PrismYouTubeHttpsStatus::Redirect,
                302, redirectUrl, {}
            };
        const auto found = assets.find(request.url);
        REQUIRE(found != assets.end());
        if (request.url == redirectUrl)
            request.contentLength(found->second.size());
        CHECK(sink(found->second));
        return app::PrismYouTubeHttpsResult {
            app::PrismYouTubeHttpsStatus::Ready, 200, {}, {}
        };
    };

    const auto provisioned =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest, toolsRoot, {}, transport, [&](const auto& update) {
                if (update.transfer && update.transfer->received)
                    transfers.push_back(update);
            });
    REQUIRE(provisioned.status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    CHECK(transportCalls == 4);
    REQUIRE(transfers.size() == 3);
    CHECK(transfers.front().stage == "Downloading yt-dlp");
    CHECK(transfers.front().transfer->total == assets.at(firstUrl).size());
    CHECK(transfers[1].stage == "Downloading Deno");
    CHECK(transfers[1].transfer->total == 0);
    CHECK(transfers.back().stage == "Downloading FFmpeg");
    const auto markerPath = toolsRoot / "youtube-active.json";
    const auto markerWriteTime =
        std::filesystem::last_write_time(markerPath);

    int unexpectedCalls = 0;
    const auto reused =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            toolsRoot,
            {},
            [&](const app::PrismYouTubeHttpsRequest&,
                const std::function<bool(std::string_view)>&,
                const std::function<bool()>&) {
                ++unexpectedCalls;
                return app::PrismYouTubeHttpsResult {};
            });
    REQUIRE(reused.status
            == app::PrismYouTubeToolProvisionStatus::Ready);
    CHECK(reused.tools.ytDlp.executable
          == provisioned.tools.ytDlp.executable);
    CHECK(unexpectedCalls == 0);
    CHECK(std::filesystem::last_write_time(markerPath) == markerWriteTime);
}

TEST_CASE("PRISM rejects untrusted and unbounded HTTPS redirects")
{
    TestDirectory directory;
    auto [pins, assets] = networkPinsFor(
        directory.path() / "reference", directory.path() / "bundle");
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));
    const auto toolsRoot = directory.path() / "tools";

    const auto untrusted =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            toolsRoot,
            {},
            [](const app::PrismYouTubeHttpsRequest&,
               const std::function<bool(std::string_view)>&,
               const std::function<bool()>&) {
                return app::PrismYouTubeHttpsResult {
                    app::PrismYouTubeHttpsStatus::Redirect,
                    302, "https://example.test/tool.exe", {}
                };
            });
    CHECK(untrusted.status
          == app::PrismYouTubeToolProvisionStatus::DownloadError);

    int redirects = 0;
    const auto tooMany =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            directory.path() / "tools-too-many",
            {},
            [&](const app::PrismYouTubeHttpsRequest&,
                const std::function<bool(std::string_view)>&,
                const std::function<bool()>&) {
                ++redirects;
                return app::PrismYouTubeHttpsResult {
                    app::PrismYouTubeHttpsStatus::Redirect,
                    302, "https://release-assets.githubusercontent.com/a",
                    {}
                };
            });
    CHECK(tooMany.status
          == app::PrismYouTubeToolProvisionStatus::DownloadError);
    CHECK(redirects == 6);
    CHECK_FALSE(std::filesystem::exists(
        directory.path() / "tools-too-many" / "youtube-active.json"));
    (void) assets;
}

TEST_CASE("PRISM bounds network tool size and deadline and honors cancellation")
{
    TestDirectory directory;
    auto [pins, assets] = networkPinsFor(
        directory.path() / "reference", directory.path() / "bundle");
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));

    int sizeCalls = 0;
    const auto oversized =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            directory.path() / "tools-size",
            {},
            [&](const app::PrismYouTubeHttpsRequest& request,
                const std::function<bool(std::string_view)>&,
                const std::function<bool()>&) {
                ++sizeCalls;
                CHECK(request.maximumBytes
                      == 512ULL * 1024ULL * 1024ULL);
                return app::PrismYouTubeHttpsResult {
                    app::PrismYouTubeHttpsStatus::SizeLimit, 200, {}, {}
                };
            });
    CHECK(oversized.status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);
    CHECK(sizeCalls == 1);

    const auto timedOut =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            directory.path() / "tools-timeout",
            {},
            [](const app::PrismYouTubeHttpsRequest& request,
               const std::function<bool(std::string_view)>&,
               const std::function<bool()>&) {
                CHECK(request.deadline
                      > std::chrono::steady_clock::now());
                CHECK(request.deadline
                      <= std::chrono::steady_clock::now()
                             + std::chrono::minutes(15));
                return app::PrismYouTubeHttpsResult {
                    app::PrismYouTubeHttpsStatus::TimedOut, 0, {}, {}
                };
            });
    CHECK(timedOut.status
          == app::PrismYouTubeToolProvisionStatus::TimedOut);

    int cancelCalls = 0;
    const auto cancelled =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            directory.path() / "tools-cancel",
            [] { return true; },
            [&](const app::PrismYouTubeHttpsRequest&,
                const std::function<bool(std::string_view)>&,
                const std::function<bool()>&) {
                ++cancelCalls;
                return app::PrismYouTubeHttpsResult {};
            });
    CHECK(cancelled.status
          == app::PrismYouTubeToolProvisionStatus::Cancelled);
    CHECK(cancelCalls == 0);

    const auto missing =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest,
            directory.path() / "tools-missing",
            {},
            [](const app::PrismYouTubeHttpsRequest&,
               const std::function<bool(std::string_view)>&,
               const std::function<bool()>&) {
                return app::PrismYouTubeHttpsResult {
                    app::PrismYouTubeHttpsStatus::Ready, 404, {}, {}
                };
            });
    CHECK(missing.status
          == app::PrismYouTubeToolProvisionStatus::DownloadError);
    (void) assets;
}

TEST_CASE("PRISM rejects bad network archive and executable hashes")
{
    TestDirectory directory;
    auto [pins, assets] = networkPinsFor(
        directory.path() / "reference", directory.path() / "bundle");
    const auto manifest = directory.path() / "youtube-tools.json";
    writeTool(manifest, manifestText(pins));
    auto transport = [&](
        const app::PrismYouTubeHttpsRequest& request,
        const std::function<bool(std::string_view)>& sink,
        const std::function<bool()>&) {
        const auto found = assets.find(request.url);
        REQUIRE(found != assets.end());
        CHECK(sink(found->second));
        return app::PrismYouTubeHttpsResult {
            app::PrismYouTubeHttpsStatus::Ready, 200, {}, {}
        };
    };

    assets[pins.ytDlp.downloadUrl] = "bad archive bytes";
    const auto badArchive =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest, directory.path() / "tools-archive", {}, transport);
    CHECK(badArchive.status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);

    assets[pins.ytDlp.downloadUrl] =
        readBytes(directory.path() / "bundle" / pins.ytDlp.assetName);
    const auto badDeno = directory.path() / "bad-deno.exe";
    writeTool(badDeno, "changed executable");
    writeZip(
        directory.path() / "bad-deno.zip",
        badDeno,
        pins.deno.archiveEntry);
    assets[pins.deno.downloadUrl] =
        readBytes(directory.path() / "bad-deno.zip");
    pins.deno.assetSha256 =
        win::sha256File(directory.path() / "bad-deno.zip").sha256;
    writeTool(manifest, manifestText(pins));
    const auto badExecutable =
        app::provisionPrismYouTubeToolsFromNetwork(
            manifest, directory.path() / "tools-executable", {}, transport);
    CHECK(badExecutable.status
          == app::PrismYouTubeToolProvisionStatus::InvalidBundle);
}

TEST_CASE("PRISM merges YouTube and YouTube Music results by video ID")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    std::vector<std::wstring> targets;
    auto process = [&](
        const win::ProcessRequest& request,
        const std::function<bool()>&) {
        targets.push_back(request.arguments.back());
        CHECK(request.timeout == std::chrono::seconds(30));
        CHECK(request.maximumOutputBytes == 256 * 1024);
        const auto output = request.arguments.back().rfind(
            L"ytsearch6:", 0) == 0
            ? "{\"entries\":["
              "{\"id\":\"Aaaaaaaaaaa\",\"title\":\"A\",\"channel\":\"YouTube A\",\"duration\":1},"
              "{\"id\":\"Bbbbbbbbbbb\",\"title\":\"B\",\"channel\":\"YouTube B\",\"duration\":2},"
              "{\"id\":\"Ccccccccccc\",\"title\":\"C\",\"channel\":\"YouTube C\",\"duration\":3},"
              "{\"id\":\"Ddddddddddd\",\"title\":\"D\",\"channel\":\"YouTube D\",\"duration\":4},"
              "{\"id\":\"Eeeeeeeeeee\",\"title\":\"E\",\"channel\":\"YouTube E\",\"duration\":5},"
              "{\"id\":\"Fffffffffff\",\"title\":\"F\",\"channel\":\"YouTube F\",\"duration\":6}]}"
            : "{\"entries\":["
              "{\"id\":\"Hhhhhhhhhhh\",\"title\":\"H\",\"uploader\":\"Music H\",\"duration\":7},"
              "{\"id\":\"Bbbbbbbbbbb\",\"title\":\"B music\",\"channel\":\"Music B\",\"duration\":8},"
              "{\"id\":\"Iiiiiiiiiii\",\"title\":\"I\",\"channel\":\"Music I\",\"duration\":9},"
              "{\"id\":\"Jjjjjjjjjjj\",\"title\":\"J\",\"channel\":\"Music J\",\"duration\":10},"
              "{\"id\":\"Kkkkkkkkkkk\",\"title\":\"K\",\"channel\":\"Music K\",\"duration\":11},"
              "{\"id\":\"Aaaaaaaaaaa\",\"title\":\"A music\",\"channel\":\"Music A\",\"duration\":12}]}";
        return win::ProcessResult {
            win::ProcessStatus::Completed,
            0,
            output,
            {},
            {}
        };
    };

    const auto result = app::searchPrismYouTubeAndMusic(
        tools, "warm pad", {}, process);
    REQUIRE(result.status == app::PrismYouTubeSearchStatus::Ready);
    REQUIRE(result.items.size() == 6);
    CHECK(targets == std::vector<std::wstring> {
        L"ytsearch6:warm pad",
        L"https://music.youtube.com/search?q=warm%20pad"
    });
    CHECK(result.items[0].videoId == "Aaaaaaaaaaa");
    CHECK(result.items[0].youtube);
    CHECK(result.items[0].youtubeMusic);
    CHECK(result.items[1].videoId == "Hhhhhhhhhhh");
    CHECK_FALSE(result.items[1].youtube);
    CHECK(result.items[1].youtubeMusic);
    CHECK(result.items[2].videoId == "Bbbbbbbbbbb");
    CHECK(result.items[2].title == "B");
    CHECK(result.items[2].youtube);
    CHECK(result.items[2].youtubeMusic);
    CHECK(result.items[4].videoId == "Ccccccccccc");
    CHECK(result.items[5].videoId == "Jjjjjjjjjjj");
}

TEST_CASE("PRISM keeps YouTube Music flat songs and skips artist and album entries")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    std::vector<win::ProcessRequest> requests;
    auto process = [&](const win::ProcessRequest& request, const std::function<bool()>&) {
        requests.push_back(request);
        const auto temp = std::find_if(request.environment.begin(), request.environment.end(),
            [](const auto& variable) { return variable.first == L"TEMP"; });
        REQUIRE(temp != request.environment.end());
        CHECK(std::filesystem::is_directory(temp->second));
        // The shape of the pinned yt-dlp output for a live YouTube Music search.
        const std::string output = request.arguments.back().rfind(L"ytsearch6:", 0) == 0
            ? R"({"entries":[
                {"id":"Aaaaaaaaaaa","title":"A video","channel":"Artist","duration":340},
                {"id":"Bbbbbbbbbbb","title":"B video","channel":"Other","duration":338}]})"
            : R"({"entries":[
                {"title":"B song","ie_key":"Youtube","id":"Bbbbbbbbbbb","_type":"url"},
                {"ie_key":"YoutubeTab","id":"UCRr1xG_2WIDs18a6cIiCxeA","_type":"url",
                 "url":"https://music.youtube.com/browse/UCRr1xG_2WIDs18a6cIiCxeA"},
                {"ie_key":"YoutubeTab","id":"MPREb_K8qWMWVqXGi","_type":"url",
                 "url":"https://music.youtube.com/browse/MPREb_K8qWMWVqXGi"},
                {"title":"C song","ie_key":"Youtube","id":"Ccccccccccc","_type":"url",
                 "url":"https://music.youtube.com/watch?v=Ccccccccccc"}]})";
        return win::ProcessResult { win::ProcessStatus::Completed, 0, output, {}, {} };
    };

    const auto result = app::searchPrismYouTubeAndMusic(tools, "artist song", {}, process);
    REQUIRE(result.status == app::PrismYouTubeSearchStatus::Ready);
    REQUIRE(result.items.size() == 3);
    CHECK(result.items[0].videoId == "Aaaaaaaaaaa");
    CHECK(result.items[1].videoId == "Bbbbbbbbbbb");
    CHECK(result.items[1].title == "B song");
    CHECK(result.items[1].channel == "Other");
    CHECK(result.items[1].durationSeconds == 338.0);
    CHECK(result.items[1].youtube);
    CHECK(result.items[1].youtubeMusic);
    CHECK(result.items[2].videoId == "Ccccccccccc");
    CHECK(result.items[2].title == "C song");
    CHECK(result.items[2].channel.empty());
    CHECK(result.items[2].durationSeconds == 0.0);
    CHECK_FALSE(result.items[2].youtube);
    CHECK(result.items[2].youtubeMusic);

    REQUIRE(requests.size() == 2);
    for (const auto& request : requests) {
        REQUIRE(request.environment.size() == 2);
        CHECK(request.environment[0].first == L"TEMP");
        CHECK(request.environment[1].first == L"TMP");
        CHECK(request.environment[0].second == request.environment[1].second);
        CHECK(std::filesystem::path(request.environment[0].second).parent_path()
              == tools.ytDlp.executable.parent_path() / "temp");
        CHECK_FALSE(std::filesystem::exists(request.environment[0].second));
    }
}

TEST_CASE("PRISM parses clean YouTube links and rejects lookalike links")
{
    CHECK(app::parsePrismYouTubeUrl(
              " https://www.youtube.com/watch?v=AbCdEf123_-&list=1 ")
          == "AbCdEf123_-");
    CHECK(app::parsePrismYouTubeUrl(
              "https://youtu.be/AbCdEf123_-")
          == "AbCdEf123_-");
    CHECK(app::parsePrismYouTubeUrl(
              "https://music.youtube.com/watch?v=AbCdEf123_-")
          == "AbCdEf123_-");
    CHECK(app::parsePrismYouTubeUrl(
              "https://youtube.com/shorts/AbCdEf123_-?feature=share")
          == "AbCdEf123_-");
    CHECK(app::parsePrismYouTubeUrl(
              "http://youtube.com/watch?v=AbCdEf123_-").empty());
    CHECK(app::parsePrismYouTubeUrl(
              "https://youtube.com.evil.test/watch?v=AbCdEf123_-").empty());
    CHECK(app::parsePrismYouTubeUrl(
              "https://youtube.com/watch?v=not_valid").empty());
    CHECK(app::parsePrismYouTubeUrl(
              "https://youtube.com:8443/watch?v=AbCdEf123_-").empty());
    CHECK(app::parsePrismYouTubeUrl(
              "https://music.youtube.com/watch?v=AbCdEf123_-#fragment").empty());
}

TEST_CASE("PRISM picks a YouTube image thumbnail or derives it from the video ID")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    auto process = [](const win::ProcessRequest& request, const std::function<bool()>&) {
        const std::string output = request.arguments.back().rfind(L"ytsearch6:", 0) == 0
            ? R"({"entries":[
                {"id":"Aaaaaaaaaaa","title":"A","channel":"C","duration":1,"thumbnails":[
                  {"url":"https://i.ytimg.com/vi/Aaaaaaaaaaa/hqdefault.jpg?sqp=small"},
                  {"url":"https://i.ytimg.com/vi/Aaaaaaaaaaa/hq720.jpg?sqp=large"},
                  {"url":"https://i.ytimg.com/vi/Aaaaaaaaaaa/maxresdefault.webp?v=1"},
                  {"url":"https://i.ytimg.com/vi_webp/Aaaaaaaaaaa/maxresdefault.webp"},
                  {"url":"https://evil.test/vi/Aaaaaaaaaaa/hqdefault.jpg"}]},
                {"id":"Bbbbbbbbbbb","title":"B","channel":"C","duration":2,
                  "thumbnail":"http://i.ytimg.com/vi/Bbbbbbbbbbb/hqdefault.jpg"}]})"
            : R"({"entries":[]})";
        return win::ProcessResult { win::ProcessStatus::Completed, 0, output, {}, {} };
    };

    const auto result = app::searchPrismYouTubeAndMusic(tools, "warm pad", {}, process);
    REQUIRE(result.status == app::PrismYouTubeSearchStatus::Ready);
    REQUIRE(result.items.size() == 2);
    CHECK(result.items[0].thumbnailUrl == "https://i.ytimg.com/vi/Aaaaaaaaaaa/hq720.jpg?sqp=large");
    CHECK(result.items[1].thumbnailUrl == "https://i.ytimg.com/vi/Bbbbbbbbbbb/hqdefault.jpg");
    CHECK(app::prismYouTubeThumbnailUrl("AbCdEf123_-") == "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault.jpg");
    CHECK(app::prismYouTubeThumbnailUrl("../bad").empty());
}

TEST_CASE("PRISM fetches a thumbnail only from the YouTube image host within bounds")
{
    const std::string url = "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault.jpg";
    int calls = 0;
    auto refuse = [&calls](const app::PrismYouTubeHttpsRequest&, const std::function<bool(std::string_view)>&,
                           const std::function<bool()>&) {
        ++calls;
        return app::PrismYouTubeHttpsResult {};
    };
    for (const auto* bad : { "http://i.ytimg.com/vi/AbCdEf123_-/hqdefault.jpg",
                             "https://i.ytimg.com.evil.test/vi/AbCdEf123_-/hqdefault.jpg",
                             "https://i.ytimg.com:8443/vi/AbCdEf123_-/hqdefault.jpg",
                             "https://user@i.ytimg.com/vi/AbCdEf123_-/hqdefault.jpg",
                             "https://i.ytimg.com/vi_webp/AbCdEf123_-/hqdefault.webp",
                             "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault.webp",
                             "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault.webp?name=a.jpg",
                             "https://i.ytimg.com/vi/AbCdEf123_-/hqdefault",
                             "https://i.ytimg.com/vi/AbCdEf123_-/hq default.jpg" })
        CHECK(app::fetchPrismYouTubeThumbnail(bad, {}, refuse).status == app::PrismYouTubeHttpsStatus::InvalidUrl);
    CHECK(calls == 0);
    // A JPEG name passes before the query, in any letter case.
    CHECK(app::fetchPrismYouTubeThumbnail("https://i.ytimg.com/vi/AbCdEf123_-/hq720.JPEG?sqp=abc", {}, refuse).status
          == app::PrismYouTubeHttpsStatus::NetworkError);
    CHECK(calls == 1);
    calls = 0;

    const auto ready = app::fetchPrismYouTubeThumbnail(
        url, {},
        [&url](const app::PrismYouTubeHttpsRequest& request, const std::function<bool(std::string_view)>& sink,
               const std::function<bool()>&) {
            CHECK(request.url == url);
            CHECK(request.maximumBytes == 512U * 1024U);
            CHECK(request.deadline <= std::chrono::steady_clock::now() + std::chrono::seconds(10));
            CHECK(sink("jpeg "));
            CHECK(sink("bytes"));
            return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Ready, 200, {}, {} };
        });
    CHECK(ready.status == app::PrismYouTubeHttpsStatus::Ready);
    CHECK(ready.bytes == "jpeg bytes");

    // A redirect could leave the image host, so it fails without a second request.
    calls = 0;
    const auto redirected = app::fetchPrismYouTubeThumbnail(
        url, {},
        [&calls](const app::PrismYouTubeHttpsRequest&, const std::function<bool(std::string_view)>&,
                 const std::function<bool()>&) {
            ++calls;
            return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Redirect, 302,
                                                  "https://i.ytimg.com/vi/AbCdEf123_-/other.jpg", {} };
        });
    CHECK(redirected.status == app::PrismYouTubeHttpsStatus::NetworkError);
    CHECK(calls == 1);

    const auto large = app::fetchPrismYouTubeThumbnail(
        url, {},
        [](const app::PrismYouTubeHttpsRequest&, const std::function<bool(std::string_view)>& sink,
           const std::function<bool()>&) {
            const std::string chunk(300 * 1024, 'x');
            CHECK(sink(chunk));
            CHECK_FALSE(sink(chunk));
            return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Ready, 200, {}, {} };
        });
    CHECK(large.status == app::PrismYouTubeHttpsStatus::SizeLimit);
    CHECK(large.bytes.empty());

    const auto missing = app::fetchPrismYouTubeThumbnail(
        url, {},
        [](const app::PrismYouTubeHttpsRequest&, const std::function<bool(std::string_view)>& sink,
           const std::function<bool()>&) {
            CHECK(sink("not found"));
            return app::PrismYouTubeHttpsResult { app::PrismYouTubeHttpsStatus::Ready, 404, {}, {} };
        });
    CHECK(missing.status == app::PrismYouTubeHttpsStatus::NetworkError);

    std::atomic<bool> stop { true };
    const auto cancelled = app::fetchPrismYouTubeThumbnail(url, [&stop] { return stop.load(); }, refuse);
    CHECK(cancelled.status == app::PrismYouTubeHttpsStatus::Cancelled);
}

TEST_CASE("PRISM converts authorized YouTube media with fixed bounds")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    const auto staging = directory.path() / "staging";
    app::PrismCache cache(directory.path() / "cache");
    win::ProcessRequest captured;
    std::vector<app::PrismProgressUpdate> updates;
    auto process = [&](const win::ProcessRequest& request,
                       const std::function<bool()>& cancellation) {
        captured = request;
        CHECK(cancellation);
        CHECK_FALSE(cancellation());
        REQUIRE(request.onLine);
        request.onLine("PRISM downloading 50 NA");
        request.onLine("PRISM downloading 51 100");
        request.onLine("PRISM downloading 101 100");
        request.onLine("PRISM finished 100 100");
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
        process, nullptr, [&](const auto& update) { updates.push_back(update); });
    REQUIRE(result.status == app::PrismYouTubeImportStatus::Ready);
    REQUIRE(updates.size() == 5);
    CHECK(updates[0].stage == "Downloading A source title");
    CHECK(updates[1].transfer->total == 0);
    CHECK(updates[2].transfer->received == 51);
    CHECK(updates[2].transfer->total == 100);
    CHECK(updates[3].stage == "Converting YouTube audio to WAV");
    CHECK_FALSE(updates[3].transfer);
    REQUIRE(result.source != nullptr);
    CHECK(result.source->displayName == "A source title");
    CHECK(result.source->sampleRate == doctest::Approx(48000.0));
    CHECK(result.source->frameCount == 3);
    CHECK(std::filesystem::is_regular_file(result.source->audioPath));
    CHECK(std::filesystem::is_empty(staging));

    CHECK(captured.executable == tools.ytDlp.executable);
    REQUIRE(captured.environment.size() == 2);
    CHECK(captured.environment[0].first == L"TEMP");
    CHECK(std::filesystem::path(captured.environment[0].second).parent_path()
          == tools.ytDlp.executable.parent_path() / "temp");
    CHECK_FALSE(std::filesystem::exists(captured.environment[0].second));
    CHECK(captured.timeout == std::chrono::minutes(10));
    CHECK(captured.maximumOutputBytes == 256 * 1024);
    CHECK(captured.arguments == std::vector<std::wstring> {
        L"--ignore-config",
        L"--no-cookies",
        L"--no-cookies-from-browser",
        L"--no-playlist",
        L"--no-cache-dir",
        L"--newline",
        L"--progress-delta", L"0.5",
        L"--progress-template", L"download:PRISM %(progress.status)s %(progress.downloaded_bytes)s %(progress.total_bytes)s",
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
        captured.arguments.at(42),
        L"https://www.youtube.com/watch?v=AbCdEf123_-"
    });
    const auto templatePath = captured.arguments.at(42);
    CHECK(templatePath.rfind(staging.wstring(), 0) == 0);
    const std::wstring suffix(L"source.%(ext)s");
    CHECK(templatePath.size() >= suffix.size());
    CHECK(templatePath.compare(
              templatePath.size() - suffix.size(), suffix.size(), suffix)
          == 0);
}

TEST_CASE("PRISM accepts the yt-dlp exit code for the reached download limit")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    app::PrismCache cache(directory.path() / "cache");
    std::uint32_t exitCode = 101;
    auto process = [&](const win::ProcessRequest& request, const std::function<bool()>&) {
        writeWav(outputPath(request));
        return win::ProcessResult { win::ProcessStatus::Completed, exitCode, {}, {}, {} };
    };

    CHECK(app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process).status
          == app::PrismYouTubeImportStatus::Ready);
    exitCode = 1;
    CHECK(app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process).status
          == app::PrismYouTubeImportStatus::ProcessError);
}

namespace {

std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// The cookies of one active sign-in, as the sign-in page reads them. The values are test text.
std::vector<win::BrowserCookie> signedInCookies()
{
    const auto later = static_cast<double>(nowSeconds() + 86400);
    return {
        { ".youtube.com", "/", "SAPISID", "test-sapisid-value", true, false, false, later },
        { "www.youtube.com", "/", "PREF", "f6=40000000", true, false, false, later },
        { ".google.com", "/", "SID", "test-sid-value", true, true, false, later },
        { ".example.com", "/", "OTHER", "not-saved", false, false, true, 0.0 }
    };
}

std::wstring argumentAfter(const win::ProcessRequest& request, std::wstring_view name)
{
    const auto found = std::find(request.arguments.begin(), request.arguments.end(), name);
    return found == request.arguments.end() || found + 1 == request.arguments.end() ? std::wstring() : *(found + 1);
}

} // namespace

TEST_CASE("PRISM checks YouTube sign-in cookies with the rules of Mizan")
{
    const auto now = nowSeconds();
    const auto cookies = signedInCookies();
    CHECK(app::prismYouTubeSessionReady(cookies, now));
    auto expired = cookies;
    expired[0].expires = static_cast<double>(now - 1);
    CHECK_FALSE(app::prismYouTubeSessionReady(expired, now));
    auto session = expired;
    session[0].session = true;
    CHECK(app::prismYouTubeSessionReady(session, now));
    auto google = cookies;
    google[0].domain = ".google.com";
    CHECK_FALSE(app::prismYouTubeSessionReady(google, now));

    const auto text = app::formatPrismYouTubeCookies(cookies);
    CHECK(text.rfind("# Netscape HTTP Cookie File\n", 0) == 0);
    CHECK(text.find("\n.youtube.com\tTRUE\t/\tTRUE\t") != std::string::npos);
    CHECK(text.find("\nwww.youtube.com\tFALSE\t/\tTRUE\t") != std::string::npos);
    CHECK(text.find("\n#HttpOnly_.google.com\tTRUE\t/\tTRUE\t") != std::string::npos);
    CHECK(text.find("example.com") == std::string::npos);
    CHECK(app::validatePrismYouTubeCookies(text, now).empty());

    CHECK(app::validatePrismYouTubeCookies(".youtube.com\tTRUE\t/\tTRUE\t0\tSAPISID\tv\n", now)
          == "Choose a Netscape cookies.txt file.");
    CHECK(app::validatePrismYouTubeCookies("# Netscape HTTP Cookie File\n.youtube.com\tTRUE\t/\tTRUE\t0\tSAPISID\n", now)
          == "Cookie file line 2 is not in Netscape format.");
    CHECK(app::validatePrismYouTubeCookies("# Netscape HTTP Cookie File\nyoutube.com\tTRUE\t/\tTRUE\t0\tSAPISID\tv\n", now)
          == "Cookie file line 2 is not in Netscape format.");
    CHECK(app::validatePrismYouTubeCookies("# Netscape HTTP Cookie File\n.youtube.com\tTRUE\t/\tTRUE\tsoon\tSAPISID\tv\n", now)
          == "Cookie file line 2 is not in Netscape format.");
    CHECK(app::validatePrismYouTubeCookies("# Netscape HTTP Cookie File\n.google.com\tTRUE\t/\tTRUE\t0\tSID\tv\n", now)
          == "The cookies.txt file must contain at least one youtube.com cookie.");
    CHECK(app::validatePrismYouTubeCookies("# Netscape HTTP Cookie File\n.youtube.com\tTRUE\t/\tTRUE\t1\tSAPISID\tv\n", now)
          == "The cookies.txt file must contain an active YouTube sign-in session.");
    CHECK(app::validatePrismYouTubeCookies("\xEF\xBB\xBF# HTTP Cookie File\r\n#HttpOnly_.youtube.com\tTRUE\t/\tTRUE\t0\t__Secure-3PAPISID\tv\r\n", now)
              .empty());

    CHECK(app::prismYouTubeAsksForSignIn("ERROR: [youtube] abc: Sign in to confirm you\xE2\x80\x99re not a bot. Use --cookies"));
    CHECK(app::prismYouTubeAsksForSignIn("ERROR: Sign in to confirm your age"));
    CHECK_FALSE(app::prismYouTubeAsksForSignIn("ERROR: HTTP Error 429: Too Many Requests"));
}

TEST_CASE("PRISM keeps the YouTube sign-in encrypted and gives each import a private copy")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    app::PrismCache cache(directory.path() / "cache");
    const app::PrismYouTubeAccount account(directory.path() / "account");
    CHECK_FALSE(account.status().signedIn);
    auto expired = signedInCookies();
    expired[0].expires = 1.0;
    CHECK_FALSE(account.save(expired).ok);
    REQUIRE(account.save(signedInCookies()).ok);
    CHECK(account.status().signedIn);
    CHECK(account.savedFromBrowser());
    const auto stored = readBytes(directory.path() / "account" / "youtube-cookies.dat");
    CHECK_FALSE(stored.empty());
    CHECK(stored.find("test-sapisid-value") == std::string::npos);
    CHECK(account.browserProfile() == directory.path() / "account" / "youtube-signin-webview");

    // A crashed process left a folder with a cookie copy. The next run removes it.
    const auto temp = tools.ytDlp.executable.parent_path() / "temp";
    std::filesystem::create_directories(temp / "yt-dlp-stale");
    writeTool(temp / "yt-dlp-stale" / "cookies.txt", "left over");
    std::filesystem::last_write_time(temp / "yt-dlp-stale",
                                     std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));

    std::filesystem::path copy;
    std::string copyText;
    win::ProcessRequest captured;
    auto process = [&](const win::ProcessRequest& request, const std::function<bool()>&) {
        captured = request;
        copy = argumentAfter(request, L"--cookies");
        if (!copy.empty())
            copyText = readBytes(copy);
        writeWav(outputPath(request));
        return win::ProcessResult { win::ProcessStatus::Completed, 0, {}, {}, {} };
    };
    const auto signedIn = app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process, &account);
    REQUIRE(signedIn.status == app::PrismYouTubeImportStatus::Ready);
    REQUIRE_FALSE(copy.empty());
    CHECK(copy.parent_path().parent_path() == temp);
    CHECK(copyText.find("\tSAPISID\ttest-sapisid-value") != std::string::npos);
    CHECK(app::validatePrismYouTubeCookies(copyText, nowSeconds()).empty());
    CHECK(captured.arguments.back() == L"https://www.youtube.com/watch?v=AbCdEf123_-");
    CHECK(*(captured.arguments.end() - 3) == L"--cookies");
    CHECK_FALSE(std::filesystem::exists(copy));
    CHECK_FALSE(std::filesystem::exists(temp / "yt-dlp-stale"));

    REQUIRE(account.signOut().ok);
    CHECK_FALSE(account.status().signedIn);
    CHECK_FALSE(std::filesystem::exists(directory.path() / "account" / "youtube-cookies.dat"));
    copy.clear();
    const auto signedOut = app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process, &account);
    CHECK(signedOut.status == app::PrismYouTubeImportStatus::Ready);
    CHECK(copy.empty());
}

TEST_CASE("PRISM reports a YouTube sign-in request with or without a saved sign-in")
{
    TestDirectory directory;
    const auto tools = toolsFor(directory.path() / "tools");
    app::PrismCache cache(directory.path() / "cache");
    const app::PrismYouTubeAccount account(directory.path() / "account");
    auto process = [](const win::ProcessRequest&, const std::function<bool()>&) {
        return win::ProcessResult { win::ProcessStatus::Completed, 1, {},
                                    "ERROR: [youtube] AbCdEf123_-: Sign in to confirm you\xE2\x80\x99re not a bot.", {} };
    };
    const auto refused = app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process, &account);
    CHECK(refused.status == app::PrismYouTubeImportStatus::SignInRequired);
    CHECK(refused.error == "YouTube asks for a sign-in. Sign in to YouTube, then import again.");
    REQUIRE(account.save(signedInCookies()).ok);
    const auto rejected = app::importPrismYouTubeWav(cache, directory.path() / "staging", authorizedRequest(), tools, {}, process, &account);
    CHECK(rejected.status == app::PrismYouTubeImportStatus::SignInRequired);
    CHECK(rejected.error == "YouTube did not accept the saved sign-in. Sign in to YouTube again, then import again.");
    CHECK(rejected.error.find("test-") == std::string::npos);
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

TEST_CASE("PRISM real YouTube songs search and import")
{
    const auto* enabled = std::getenv("SOLSTICE_PRISM_YOUTUBE_SONGS");
    if (enabled == nullptr || std::string_view(enabled) != "1")
        return;

    const auto* overrideRoot = std::getenv("SOLSTICE_PRISM_YOUTUBE_SONGS_ROOT");
    const auto root = overrideRoot != nullptr
        ? std::filesystem::path(overrideRoot)
        : std::filesystem::temp_directory_path() / "solstice-prism-youtube-songs";
    std::filesystem::create_directories(root);
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "youtube-tools.json";
    const auto tools = app::provisionPrismYouTubeToolsFromNetwork(
        manifest, root / "tools");
    INFO(tools.error);
    REQUIRE(tools.status == app::PrismYouTubeToolProvisionStatus::Ready);

    const auto lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
        return text;
    };
    const std::array<std::string, 2> songs { "Instant Crush", "Veridis Quo" };
    std::string firstId;
    for (const auto& song : songs) {
        const auto result = app::searchPrismYouTubeAndMusic(
            tools.tools, "Daft Punk " + song);
        INFO(song << ": " << result.error);
        CHECK(result.status == app::PrismYouTubeSearchStatus::Ready);
        if (result.status != app::PrismYouTubeSearchStatus::Ready) {
            std::cout << "PRISM search " << song << ": error "
                      << static_cast<int>(result.status) << " | "
                      << result.error << "\n";
            continue;
        }
        for (const auto& item : result.items)
            std::cout << "PRISM search " << song << ": " << item.videoId << " | "
                      << item.title << " | " << item.channel << "\n";
        const auto found = std::find_if(result.items.begin(), result.items.end(),
            [&](const auto& item) {
                const auto title = lower(item.title);
                const auto channel = lower(item.channel);
                return title.find(lower(song)) != std::string::npos
                    && (channel.find("daft punk") != std::string::npos
                        || channel.find("daft-punk") != std::string::npos)
                    && item.durationSeconds > 0 && item.durationSeconds <= 600;
            });
        CHECK(found != result.items.end());
        if (found == result.items.end()) {
            std::cout << "PRISM search " << song
                      << ": no official video under 10 minutes\n";
            continue;
        }
        CHECK_FALSE(found->videoId.empty());
        std::cout << "PRISM choice " << song << ": " << found->videoId << " | "
                  << found->title << " | " << found->channel << "\n";
        if (firstId.empty())
            firstId = found->videoId;
        else
            CHECK(firstId != found->videoId);

        const auto* importEnabled = std::getenv("SOLSTICE_PRISM_YOUTUBE_SONGS_IMPORT");
        if (importEnabled == nullptr || std::string_view(importEnabled) != "1")
            continue;

        app::PrismCache cache(root / "cache");
        // The sign-in that the user saved in Solstice, or the folder in SOLSTICE_PRISM_YOUTUBE_SONGS_ACCOUNT.
        const auto* accountOverride = std::getenv("SOLSTICE_PRISM_YOUTUBE_SONGS_ACCOUNT");
        const auto local = win::knownFolder(win::KnownFolder::LocalAppData);
        const app::PrismYouTubeAccount account(accountOverride != nullptr
                                                   ? std::filesystem::path(accountOverride)
                                                   : local.path / "Solstice" / "prism");
        std::cout << "PRISM account " << song << ": "
                  << (account.status().signedIn ? "signed in" : "not signed in") << "\n";
        const auto imported = app::importPrismYouTubeWav(
            cache, root / "staging", { found->videoId, found->title, true }, tools.tools, {}, {}, &account);
        INFO(song << ": " << imported.error);
        CHECK(imported.status == app::PrismYouTubeImportStatus::Ready);
        if (imported.status != app::PrismYouTubeImportStatus::Ready
            || imported.source == nullptr) {
            std::cout << "PRISM import " << song << ": error "
                      << static_cast<int>(imported.status) << " | "
                      << imported.error << "\n";
            continue;
        }
        CHECK(std::filesystem::is_regular_file(imported.source->audioPath));
        CHECK(imported.source->sampleRate > 0);
        CHECK(imported.source->channels > 0);
        CHECK(imported.source->frameCount > 0);
        CHECK_FALSE(imported.source->waveform.empty());
        const auto reopened = app::readPrismCachedSource(cache, imported.source->sourceId);
        INFO(reopened.error);
        CHECK(reopened.status == app::PrismLocalImportStatus::Ready);
        if (reopened.status != app::PrismLocalImportStatus::Ready
            || reopened.source == nullptr) {
            std::cout << "PRISM cache " << song << ": error "
                      << static_cast<int>(reopened.status) << " | "
                      << reopened.error << "\n";
            continue;
        }
        CHECK(reopened.source->audioPath == imported.source->audioPath);
        CHECK(reopened.source->frameCount == imported.source->frameCount);
        std::cout << "PRISM import " << song << ": " << imported.source->sourceId
                  << " | " << imported.source->frameCount << " frames | "
                  << imported.source->sampleRate << " Hz | "
                  << imported.source->channels << " channels\n";

        // The next PRISM steps for a marked clip: separation, stem choice, and notes.
        const auto* analyzeEnabled = std::getenv("SOLSTICE_PRISM_YOUTUBE_SONGS_ANALYZE");
        if (analyzeEnabled == nullptr || std::string_view(analyzeEnabled) != "1")
            continue;
        const auto prism = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
        const auto rate = imported.source->sampleRate;
        const auto analyze = [&prism](app::PrismCache& owner, std::string_view sourceId,
                                      const app::PrismNoteAnalysisInput& input,
                                      const std::function<bool()>& cancelled) {
            return app::analyzePrismStem(owner, prism / "note-model.json", sourceId, input, cancelled);
        };
        // At these positions, the kick once made Drums win in at least one of the songs.
        for (const double at : { 45.0, 60.0, 120.0, 200.0 }) {
            const app::PrismSeparationClip clip {
                static_cast<std::uint64_t>(rate * at), static_cast<std::uint64_t>(rate * (at + 3.5))
            };
            const auto separated = app::separatePrismClip(
                cache, prism / "separation-model.json", imported.source->sourceId, clip);
            INFO(song << " at " << at << " s: " << separated.error);
            CHECK(separated.status == app::PrismSeparationStatus::Ready);
            if (separated.status != app::PrismSeparationStatus::Ready) {
                std::cout << "PRISM separate " << song << " at " << at << " s: error "
                          << static_cast<int>(separated.status) << " | " << separated.error << "\n";
                continue;
            }
            const auto choice = app::choosePrismStemForClip(
                cache, imported.source->sourceId, clip, separated.stems, analyze);
            INFO(song << " at " << at << " s: " << choice.error);
            CHECK(choice.status == app::PrismStemChoiceStatus::Measured);
            // Both songs have a pitched synth part in each clip, so the kick must not decide the choice.
            CHECK(choice.stem != 0);
            std::cout << "PRISM stem " << song << " at " << at << " s: " << app::prismStemNames[choice.stem]
                      << " | pitch frames " << choice.pitchFrames << " | energy";
            for (const auto energy : choice.energy)
                std::cout << " " << energy;
            std::cout << " | share";
            for (const auto share : choice.share)
                std::cout << " " << share;
            std::cout << "\n";
            const auto notes = analyze(cache, imported.source->sourceId,
                { separated.stems[choice.stem], std::string(app::prismStemNames[choice.stem]),
                  clip.startFrame, clip.endFrame }, {});
            INFO(song << " at " << at << " s: " << notes.error);
            CHECK(notes.status == app::PrismNoteAnalysisStatus::Ready);
            std::cout << "PRISM notes " << song << " at " << at << " s: " << notes.notes.size() << " notes";
            for (std::size_t index = 0; index < std::min<std::size_t>(notes.notes.size(), 12); ++index)
                std::cout << " | " << notes.notes[index].midiNote << " @ "
                          << notes.notes[index].startSeconds << "s";
            std::cout << "\n";
        }
    }
}
