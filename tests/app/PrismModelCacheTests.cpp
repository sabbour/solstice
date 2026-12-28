#include "PrismModelCache.h"

#include <doctest/doctest.h>
#include <juce_core/juce_core.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
                "https://us.aws.cdn.hf.co/objects/model.onnx");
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

    const auto result = app::ensurePrismModel(
        cache, model, {}, app::PrismModelDownload::Refused);

    CHECK(result.status == app::PrismModelInstallStatus::Ready);
    CHECK(result.path == target);
    CHECK(result.error.empty());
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
