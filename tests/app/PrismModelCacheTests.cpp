#include "PrismModelCache.h"

#include "Win.h"

#include <doctest/doctest.h>
#include <juce_core/juce_core.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <process.h>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace app = solstice::app;

class ModelDirectory
{
public:
    ModelDirectory()
        : path_(std::filesystem::temp_directory_path()
                / ("smp-" + std::to_string(_getpid())))
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~ModelDirectory()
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

app::PrismModelPin pin(std::string url)
{
    return {
        "test-model",
        "v1",
        "model.onnx",
        std::move(url),
        "2d711642b726b04401627ca9fbac32f5c8530fb1903cc4db02258717921a4881",
        1
    };
}

std::filesystem::path targetFor(
    const app::PrismCache& cache, const app::PrismModelPin& model)
{
    return cache.root() / "models" / model.id / model.version / model.fileName;
}

} // namespace

TEST_CASE("PRISM model transfer counts written bytes and stops at cancellation")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.sizeBytes = 4;
    bool stop = false;
    app::PrismModelDownloadTestHooks test;
    test.transfer = [&](const auto&, const auto& sink, auto&) {
        CHECK(sink("ab"));
        stop = true;
        return sink("cd");
    };
    std::vector<app::PrismTransfer> counts;
    const auto result = app::ensurePrismModel(cache, model, [&] { return stop; },
        app::PrismModelDownload::Allowed, test, [&](const auto& update) {
            if (update.transfer)
                counts.push_back(*update.transfer);
        });
    CHECK(result.status == app::PrismModelInstallStatus::Cancelled);
    REQUIRE(counts.size() == 2);
    CHECK(counts.front().received == 0);
    CHECK(counts.back().received == 2);
    CHECK(counts.back().total == 4);
    CHECK_FALSE(std::filesystem::exists(targetFor(cache, model)));
}

TEST_CASE("PRISM model download names an unknown host")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto result = app::ensurePrismModel(
        cache, pin("https://solstice.invalid/model.onnx"));

    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error == "solstice.invalid cannot be found.");
    CHECK_FALSE(std::filesystem::exists(
        targetFor(cache, pin("https://solstice.invalid/model.onnx"))));
}

TEST_CASE("PRISM model download names a host after a request redirect fails")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    app::PrismModelDownloadTestHooks redirected {
        [] {
            return std::string(
                "https://private-user:private-password@us.aws.cdn.hf.co/objects/model.onnx");
        }
    };

    const auto result = app::ensurePrismModel(
        cache,
        pin("https://solstice.invalid/model.onnx"),
        {},
        app::PrismModelDownload::Allowed,
        redirected);

    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error == "us.aws.cdn.hf.co cannot be found.");
}

TEST_CASE("PRISM model download strips fragments and keeps a direct source first")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx?key=value%23part#sha256=fixture");
    model.packageName = "model";
    std::vector<std::string> requests;
    app::PrismModelDownloadTestHooks test {
        {}, [&] { requests.push_back("index"); return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string&) {
            requests.push_back(url);
            return sink("x");
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == targetFor(cache, model));
    REQUIRE(requests.size() == 1);
    CHECK(requests[0] == "https://pinned.invalid/model.onnx?key=value%23part");
}

TEST_CASE("PRISM model download uses the configured package feed after a pinned source fails")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/numpy-2.2.6-cp312-cp312-win_amd64.whl");
    model.version = "wheels";
    model.fileName = "numpy-2.2.6-cp312-cp312-win_amd64.whl";
    model.packageName = "NumPy";
    std::vector<std::string> requests;
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            requests.push_back(url);
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            if (url == "https://feed.invalid/simple/numpy/") {
                return sink("<a href='https://artifacts.invalid/packages/wrong.whl'>wrong</a>"
                            "<a href='https://artifacts.invalid/packages/"
                            "numpy-2.2.6-cp312-cp312-win_amd64.whl?key=value&amp;part=2#sha256=fixture'>wheel</a>");
            }
            if (url == "https://artifacts.invalid/packages/numpy-2.2.6-cp312-cp312-win_amd64.whl?key=value&part=2")
                return sink("x");
            error = "Unexpected URL.";
            return false;
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == targetFor(cache, model));
    REQUIRE(requests.size() == 3);
    CHECK(requests[2] == "https://artifacts.invalid/packages/numpy-2.2.6-cp312-cp312-win_amd64.whl?key=value&part=2");
}

TEST_CASE("PRISM model download finds a wheel in a package index larger than 1 MiB")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.packageName = "model";
    constexpr std::size_t indexBytes = 2388961;
    const std::string anchor = "<a href='https://artifacts.invalid/model.onnx#sha256=fixture'>wheel</a>";
    std::string html(indexBytes - anchor.size(), ' ');
    html += anchor;
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            if (url == "https://feed.invalid/simple/model/") {
                const auto split = 1024 * 1024;
                return sink(std::string_view(html).substr(0, split))
                    && sink(std::string_view(html).substr(split));
            }
            if (url == "https://artifacts.invalid/model.onnx")
                return sink("x");
            return false;
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == targetFor(cache, model));
}

TEST_CASE("PRISM model download bounds oversized package indexes")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.packageName = "model";
    const std::string block(8 * 1024 * 1024, ' ');
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            return sink(block) && sink(" ");
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error.find("feed.invalid sent too much package index data.") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(targetFor(cache, model)));
}

TEST_CASE("PRISM model download reports a missing feed wheel and preserves the pinned failure")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.packageName = "model";
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            return sink("<a href='https://artifacts.invalid/wrong.whl'>wrong</a>");
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error == "pinned.invalid did not accept the connection. "
          "The package feed: feed.invalid does not list model.onnx.");
    CHECK_FALSE(std::filesystem::exists(targetFor(cache, model)));
}

TEST_CASE("PRISM model download reads the global Python package index from pip configuration")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.packageName = "model";
    const auto config = directory.path() / "pip.ini";
    std::ofstream(config) << "[install]\nindex-url = https://wrong.invalid/simple\n"
                          << "[global]\nindex-url = https://feed.invalid/simple\n";
    app::PrismModelDownloadTestHooks test {
        {}, {}, [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            if (url == "https://feed.invalid/simple/model/")
                return sink("<a href='model.onnx#sha256=fixture'>wheel</a>");
            if (url == "https://feed.invalid/simple/model/model.onnx")
                return sink("x");
            return false;
        }, config
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);
    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == targetFor(cache, model));
}

TEST_CASE("PRISM model download rejects a feed wheel with the wrong pinned hash")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    auto model = pin("https://pinned.invalid/model.onnx");
    model.packageName = "model";
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://feed.invalid/simple"); },
        [&](const std::string& url, const std::function<bool(std::string_view)>& sink, std::string& error) {
            if (url == model.url) {
                error = "pinned.invalid did not accept the connection.";
                return false;
            }
            if (url == "https://feed.invalid/simple/model/")
                return sink("<a href='../artifacts/model.onnx#sha256=wrong'>wheel</a>");
            if (url == "https://feed.invalid/simple/artifacts/model.onnx")
                return sink("y");
            return false;
        }
    };
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);

    CHECK(result.status == app::PrismModelInstallStatus::HashMismatch);
    CHECK(result.error == "The PRISM model checksum does not match the manifest.");
    CHECK_FALSE(std::filesystem::exists(targetFor(cache, model)));
}

TEST_CASE("PRISM model download refuses URL credentials without exposing them")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto model = pin("https://private-user:private-password@solstice.invalid/model.onnx");
    const auto result = app::ensurePrismModel(cache, model);
    CHECK(result.status == app::PrismModelInstallStatus::InvalidPin);
    CHECK(result.error == "The PRISM model pin is invalid.");

    auto wheel = pin("https://pinned.invalid/model.onnx");
    wheel.packageName = "model";
    app::PrismModelDownloadTestHooks test {
        {}, [] { return std::string("https://private-user:private-password@feed.invalid/simple"); },
        [&](const std::string&, const std::function<bool(std::string_view)>&, std::string& error) {
            error = "pinned.invalid did not accept the connection.";
            return false;
        }
    };
    const auto feed = app::ensurePrismModel(
        cache, wheel, {}, app::PrismModelDownload::Allowed, test);
    CHECK(feed.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(feed.error == "pinned.invalid did not accept the connection. "
          "The package feed: The configured Python package index is invalid.");
}

TEST_CASE("PRISM model download names a host when TLS times out")
{
    juce::StreamingSocket listener;
    REQUIRE(listener.createListener(0, "127.0.0.1"));
    const auto port = listener.getBoundPort();
    REQUIRE(port > 0);
    std::thread server([&] {
        auto client = listener.waitForNextConnection();
        if (client == nullptr)
            return;
        std::array<char, 5> header {};
        if (client->read(header.data(), static_cast<int>(header.size()), true)
            != static_cast<int>(header.size()))
            return;
        const auto length =
            (static_cast<unsigned char>(header[3]) << 8)
            | static_cast<unsigned char>(header[4]);
        std::vector<char> clientHello(length);
        if (client->read(clientHello.data(), length, true) != length)
            return;
        const char response[] {
            0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x70
        };
        client->write(response, static_cast<int>(sizeof(response)));
    });

    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto model = pin(
        "https://127.0.0.1:" + std::to_string(port) + "/model.onnx");
    const auto result = app::ensurePrismModel(cache, model);
    server.join();

    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error
          == "127.0.0.1 did not answer before the request timed out.");
}

TEST_CASE("PRISM model retry reuses a verified cached file")
{
    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto model = pin("https://solstice.invalid/model.onnx");
    const auto target = targetFor(cache, model);
    std::filesystem::create_directories(target.parent_path());
    std::ofstream(target, std::ios::binary) << "x";

    bool opened = false;
    app::PrismModelDownloadTestHooks test {
        {}, {}, [&](const std::string&, const std::function<bool(std::string_view)>&, std::string&) {
            opened = true;
            return false;
        }
    };
    const auto online = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Allowed, test);
    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Refused);

    CHECK_FALSE(opened);
    CHECK(online.status == app::PrismModelInstallStatus::Ready);
    CHECK(online.path == target);
    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == target);
    CHECK(result.error.empty());
}

TEST_CASE("PRISM live configured package feed supplies the pinned NumPy wheel")
{
    if (std::getenv("SOLSTICE_PRISM_LIVE_PACKAGE_FEED_PROOF") == nullptr)
        return;

    std::ifstream stream(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "deformer-runtime.json");
    REQUIRE(stream.good());
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto manifest = juce::JSON::parse(juce::String::fromUTF8(text.data(), static_cast<int>(text.size())));
    const auto* wheels = manifest.getProperty("wheels", {}).getArray();
    REQUIRE(wheels != nullptr);
    juce::var numpy;
    for (const auto& wheel : *wheels)
        if (wheel.getProperty("name", {}).toString() == "numpy")
            numpy = wheel;
    REQUIRE(numpy.isObject());
    app::PrismModelPin model;
    model.id = manifest.getProperty("id", {}).toString().toStdString();
    model.version = "wheels";
    model.fileName = numpy.getProperty("fileName", {}).toString().toStdString();
    model.url = "https://127.0.0.1:1/" + model.fileName;
    model.sha256 = numpy.getProperty("sha256", {}).toString().toStdString();
    model.sizeBytes = static_cast<std::uint64_t>(static_cast<juce::int64>(numpy.getProperty("sizeBytes", {})));
    model.packageName = "numpy";
    REQUIRE_FALSE(model.id.empty());
    REQUIRE_FALSE(model.fileName.empty());
    REQUIRE(model.sha256.size() == 64);
    REQUIRE(model.sizeBytes > 0);

    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto result = app::ensurePrismModel(cache, model);
    REQUIRE(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == targetFor(cache, model));
    CHECK(std::filesystem::file_size(result.path) == model.sizeBytes);
    const auto digest = solstice::win::sha256File(result.path);
    REQUIRE(digest.status.ok);
    CHECK(digest.sha256 == juce::String(model.sha256).toUpperCase().toStdString());
}

TEST_CASE("PRISM live HTDemucs redirect names the CDN that rejects the pinned size")
{
    if (std::getenv("SOLSTICE_PRISM_LIVE_REDIRECT_PROOF") == nullptr)
        return;

    ModelDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const app::PrismModelPin model {
        "htdemucs-live-proof",
        "v1",
        "model.onnx",
        "https://huggingface.co/StemSplitio/htdemucs-6s-onnx/resolve/"
        "49df9b6989cf2150840ea65b0bef77a2e471b678/"
        "htdemucs_6s_fp16weights.onnx",
        "0000000000000000000000000000000000000000000000000000000000000000",
        1
    };

    const auto result = app::ensurePrismModel(cache, model);

    MESSAGE(result.error);
    CHECK(result.status == app::PrismModelInstallStatus::Unavailable);
    CHECK(result.error.find("huggingface.co") == std::string::npos);
    CHECK(result.error.find(".hf.co sent more data than the pinned size.")
          != std::string::npos);
}
