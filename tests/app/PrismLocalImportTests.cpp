#include "PrismCache.h"
#include "PrismJobRunner.h"
#include "PrismLocalImport.h"
#include "PrismMatch.h"
#include "PrismSeparation.h"
#include "PrismSeparationInput.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;

class TestDirectory final
{
public:
    TestDirectory()
        : path_(std::filesystem::current_path() / "prism-local-import-tests")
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

void writeWav(const std::filesystem::path& path)
{
    const std::vector<float> left { -1.0F, -0.5F, 0.0F, 0.25F, 0.5F, 1.0F };
    const std::vector<float> right { -0.25F, -0.75F, -0.5F, 0.5F, 0.75F, 0.25F };
    auto* output = new juce::FileOutputStream(
        juce::File(juce::String::fromUTF8(path.u8string().c_str())));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(48000.0)
        .withNumChannels(2)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { left.data(), right.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 2, static_cast<int>(left.size())));
}

void writeConstantWav(
    const std::filesystem::path& path,
    double sampleRate,
    int channelCount,
    std::uint64_t frameCount)
{
    auto* output = new juce::FileOutputStream(
        juce::File(juce::String::fromUTF8(path.u8string().c_str())));
    REQUIRE(output->openedOk());
    std::unique_ptr<juce::OutputStream> stream(output);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(sampleRate)
        .withNumChannels(channelCount)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    std::vector<std::vector<float>> values(
        static_cast<std::size_t>(channelCount),
        std::vector<float>(static_cast<std::size_t>(frameCount)));
    for (std::uint64_t frame = 0; frame < frameCount; ++frame) {
        values[0][static_cast<std::size_t>(frame)] = 0.25F;
        if (channelCount == 2)
            values[1][static_cast<std::size_t>(frame)] = -0.5F;
    }
    std::vector<const float*> channels;
    for (const auto& channel : values)
        channels.push_back(channel.data());
    REQUIRE(writer->writeFromFloatArrays(
        channels.data(), channelCount, static_cast<int>(frameCount)));
}

app::PrismLocalImportResult waitForResult(
    app::PrismLocalImporter& importer, std::uint64_t jobId)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        auto results = importer.drainResults(8);
        for (auto& result : results)
            if (result.jobId == jobId)
                return std::move(result);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(false);
    return {};
}

bool processHasLongPathManifest()
{
    const auto module = GetModuleHandleW(nullptr);
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(1), RT_MANIFEST);
    if (resource == nullptr)
        return false;
    const auto size = SizeofResource(module, resource);
    const auto data = static_cast<const char*>(LockResource(LoadResource(module, resource)));
    if (data == nullptr || size == 0)
        return false;
    if (std::string_view(data, size).find("longPathAware") != std::string_view::npos)
        return true;
    return size % sizeof(wchar_t) == 0
        && std::wstring_view(reinterpret_cast<const wchar_t*>(data), size / sizeof(wchar_t))
            .find(L"longPathAware") != std::wstring_view::npos;
}

} // namespace

TEST_CASE("PRISM imports a WAV when only its staging name exceeds MAX_PATH")
{
    TestDirectory directory;
    const auto input = directory.path() / "tone.wav";
    writeWav(input);
    const auto key = std::filesystem::path("sources") / std::string(64, 'A') / "audio" / "source.wav";
    const auto baseLength = (directory.path() / key).native().size();
    std::size_t targetLength = 0;
    SUBCASE("the staging path needs the extended prefix") { targetLength = 247; }
    SUBCASE("the audio directory also needs the extended prefix") { targetLength = MAX_PATH - 1; }
    REQUIRE(baseLength + 1 < targetLength);
    const auto root = directory.path() / std::wstring(targetLength - baseLength - 1, L'r');
    REQUIRE((root / key).native().size() == targetLength);
    app::PrismCache cache(root);
    const auto imported = app::importPrismWavFile(cache, input, "tone.wav");
    REQUIRE_MESSAGE(imported.status == app::PrismLocalImportStatus::Ready, imported.error);
    REQUIRE(imported.source != nullptr);
    CHECK(std::filesystem::is_regular_file(imported.source->audioPath));
    CHECK(std::filesystem::is_regular_file(input));
    std::filesystem::remove_all(solstice::win::extendedPath(root, true));
}

TEST_CASE("PRISM imports and separates a clip when cache descendants exceed MAX_PATH")
{
    CHECK_FALSE(processHasLongPathManifest());
    TestDirectory directory;
    const auto sourcePath = directory.path() / "tone.wav";
    writeWav(sourcePath);
    std::filesystem::path cleanup;
    std::filesystem::path root;
    SUBCASE("short root and long descendants") {
        REQUIRE(directory.path().native().size() < 170);
        const auto tail = std::filesystem::path("Solstice") / "prism";
        const auto padding = 190 - directory.path().native().size() - 1 - tail.native().size() - 1;
        cleanup = directory.path() / std::wstring(padding, L'r');
        root = cleanup / tail;
        REQUIRE(root.native().size() == 190);
    }
    SUBCASE("long root") {
        cleanup = directory.path() / std::wstring(65, L'a');
        root = cleanup / std::wstring(65, L'b') / std::wstring(65, L'c') / "Solstice" / "prism";
        REQUIRE(root.native().size() > 260);
    }
    REQUIRE(std::filesystem::create_directories(solstice::win::extendedPath(root)));
    app::PrismCache cache(root);
    if (root.native().size() < 260) {
        CHECK(cache.root() == root);
        CHECK(cache.path("short") == root / "short");
    }
    CHECK(cache.path({}) == cache.root());
    auto imported = app::importPrismWavFile(cache, sourcePath, "tone.wav");
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(imported.source != nullptr);
    const auto sourceId = imported.source->sourceId;
    CHECK(imported.source->audioPath.wstring().rfind(L"\\\\?\\", 0) == 0);
    CHECK(imported.source->audioPath.native().size() > 260);
    CHECK(std::filesystem::is_regular_file(imported.source->audioPath));
    const auto reopened = app::readPrismCachedSource(cache, sourceId);
    REQUIRE(reopened.status == app::PrismLocalImportStatus::Ready);
    CHECK(reopened.source->audioPath == imported.source->audioPath);

    const std::string model(64, 'A');
    const std::vector<std::string> names { "drums", "bass", "other", "vocals", "guitar", "piano" };
    const auto prepare = [](const std::function<bool()>&) {
        return app::PrismSeparationResult { app::PrismSeparationStatus::Ready, {}, "model", {} };
    };
    const auto infer = [](const std::filesystem::path&, const app::PrismSeparationInput& input,
                          std::vector<juce::AudioBuffer<float>>& stems, const std::function<bool()>&) {
        for (auto& stem : stems) {
            stem.setSize(2, input.audio.getNumSamples());
            stem.clear(0, 0, stem.getNumSamples());
            stem.clear(1, 0, stem.getNumSamples());
        }
        return app::PrismSeparationResult { app::PrismSeparationStatus::Ready, {}, {}, {} };
    };
    auto result = app::separatePrismClipWith(cache, model, names, sourceId, { 0, 6 }, prepare, infer);
    INFO(result.error);
    REQUIRE(result.status == app::PrismSeparationStatus::Ready);
    REQUIRE(result.stems.size() == names.size());
    for (const auto& path : result.stems) {
        CHECK(path.wstring().rfind(L"\\\\?\\", 0) == 0);
        CHECK(std::filesystem::is_regular_file(path));
        const auto reference = app::readPrismReference(path);
        INFO(path.filename().u8string());
        REQUIRE_MESSAGE(reference.ok(), reference.error);
        CHECK(reference.frames == 6);
        CHECK(reference.channels == 2);
    }
    const auto folder = std::filesystem::path("sources") / sourceId / "clips"
        / (std::string("0-6-") + model.substr(0, 12) + "-v1");
    const auto staging = folder / ".solstice-interrupted.tmp";
    const auto keep = folder / "keep.txt";
    REQUIRE(cache.publish(keep, "keep").state == app::PrismCacheWrite::Published);
    {
        std::ofstream stream(cache.path(staging), std::ios::binary);
        stream << "partial";
        REQUIRE(stream.good());
    }
    CHECK(cache.removeStagingFiles() == 1);
    CHECK_FALSE(std::filesystem::exists(cache.path(staging)));
    CHECK(cache.read(keep).found);
    const auto unexpected = [](const std::function<bool()>&) {
        FAIL("A complete clip must not prepare its model.");
        return app::PrismSeparationResult {};
    };
    result = app::separatePrismClipWith(cache, model, names, sourceId, { 0, 6 }, unexpected, infer);
    CHECK(result.status == app::PrismSeparationStatus::Ready);
    CHECK(result.modelPath.empty());
    CHECK(cache.removeSource(sourceId) == app::PrismCacheRemove::Removed);
    CHECK_FALSE(std::filesystem::exists(cache.path(std::filesystem::path("sources") / sourceId)));
    CHECK(app::readPrismCachedSource(cache, sourceId).status == app::PrismLocalImportStatus::IoError);
    CHECK(cache.read(folder / "complete.json").found == false);
    CHECK_FALSE(std::filesystem::exists(cache.path(keep)));
    std::filesystem::remove_all(solstice::win::extendedPath(cleanup, true));
}

TEST_CASE("PRISM imports local WAV and reopens its cache")
{
    TestDirectory directory;
    const auto sourcePath = directory.path() / "tone.wav";
    writeWav(sourcePath);
    app::PrismCache cache(directory.path() / "cache");
    app::PrismJobRunner runner(2);
    app::PrismLocalImporter importer(cache, runner);

    auto imported = waitForResult(importer, importer.import(sourcePath));
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(imported.source != nullptr);
    CHECK(imported.source->sourceId.size() == 64);
    CHECK(imported.source->displayName == "tone.wav");
    CHECK(imported.source->sampleRate == doctest::Approx(48000.0));
    CHECK(imported.source->channels == 2);
    CHECK(imported.source->frameCount == 6);
    CHECK(imported.source->waveform.size() == 1024);
    CHECK(imported.source->waveform.front().minimum == doctest::Approx(-1.0));
    CHECK(imported.source->waveform.front().maximum == doctest::Approx(-0.25));
    CHECK(std::filesystem::is_regular_file(imported.source->audioPath));

    const auto id = imported.source->sourceId;
    std::filesystem::remove(sourcePath);
    auto reopened = waitForResult(importer, importer.reopen(id));
    INFO(reopened.error);
    REQUIRE(reopened.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(reopened.source != nullptr);
    CHECK(reopened.source->sourceId == id);
    REQUIRE(reopened.source->waveform.size() == imported.source->waveform.size());
    CHECK(reopened.source->waveform.front().minimum
          == imported.source->waveform.front().minimum);
    CHECK(reopened.source->waveform.back().maximum
          == imported.source->waveform.back().maximum);
    CHECK(reopened.source->audioPath == imported.source->audioPath);
}

TEST_CASE("PRISM rejects invalid local WAV input")
{
    TestDirectory directory;
    const auto sourcePath = directory.path() / "broken.wav";
    {
        std::ofstream stream(sourcePath, std::ios::binary);
        stream << "not a wav";
    }
    app::PrismCache cache(directory.path() / "cache");
    app::PrismJobRunner runner(2);
    app::PrismLocalImporter importer(cache, runner);

    const auto result = waitForResult(importer, importer.import(sourcePath));
    CHECK(result.status == app::PrismLocalImportStatus::InvalidInput);
    CHECK(result.source == nullptr);
    CHECK_FALSE(result.error.empty());
    const auto hash = solstice::win::sha256File(sourcePath);
    REQUIRE(hash.status.ok);
    const auto audio = cache.read(std::filesystem::path("sources")
                                  / hash.sha256 / "audio" / "source.wav");
    CHECK_FALSE(audio.found);
    CHECK(cache.removeStagingFiles() == 0);
}

TEST_CASE("PRISM prepares bounded stereo separation input at 44.1 kHz")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");

    const auto stereoPath = directory.path() / "stereo-48k.wav";
    writeConstantWav(stereoPath, 48000.0, 2, 240000);
    auto stereo = app::importPrismWavFile(cache, stereoPath, "stereo-48k.wav");
    REQUIRE(stereo.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(stereo.source != nullptr);

    auto start = app::preparePrismSeparationInput(
        cache, stereo.source->sourceId, { 0, 4800 });
    INFO(start.error);
    REQUIRE(start.status == app::PrismSeparationInputStatus::Ready);
    REQUIRE(start.input != nullptr);
    CHECK(start.input->audio.getNumChannels() == 2);
    CHECK(start.input->audio.getNumSamples() <= 250000);
    CHECK(start.input->sourceReadStartFrame == 0);
    CHECK(start.input->sourceReadEndFrame == 40800);
    CHECK(start.input->sourceClipStartFrame == 0);
    CHECK(start.input->sourceClipEndFrame == 4800);
    CHECK(start.input->clipStartFrame == 0);
    CHECK(start.input->clipEndFrame == 4410);

    const auto tooLong = app::preparePrismSeparationInput(
        cache, stereo.source->sourceId, { 0, 192001 });
    CHECK(tooLong.status == app::PrismSeparationInputStatus::InvalidInput);
    CHECK(tooLong.input == nullptr);

    const auto monoPath = directory.path() / "mono-32k.wav";
    writeConstantWav(monoPath, 32000.0, 1, 160000);
    auto mono = app::importPrismWavFile(cache, monoPath, "mono-32k.wav");
    REQUIRE(mono.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(mono.source != nullptr);

    auto end = app::preparePrismSeparationInput(
        cache, mono.source->sourceId, { 155000, 160000 });
    INFO(end.error);
    REQUIRE(end.status == app::PrismSeparationInputStatus::Ready);
    REQUIRE(end.input != nullptr);
    CHECK(end.input->sourceReadStartFrame == 131000);
    CHECK(end.input->sourceReadEndFrame == 160000);
    CHECK(end.input->clipStartFrame == 33075);
    CHECK(end.input->clipEndFrame
          == static_cast<std::uint64_t>(end.input->audio.getNumSamples()));
    bool channelsMatch = true;
    for (int sample = 0; sample < end.input->audio.getNumSamples(); ++sample)
        channelsMatch =
            channelsMatch
            && end.input->audio.getSample(0, sample)
                == end.input->audio.getSample(1, sample);
    CHECK(channelsMatch);

    const auto cancelled = app::preparePrismSeparationInput(
        cache, mono.source->sourceId, { 0, 32000 },
        [] { return true; });
    CHECK(cancelled.status == app::PrismSeparationInputStatus::Cancelled);
    CHECK(cancelled.input == nullptr);
}

TEST_CASE("PRISM preserves a positive sub-frame clip after rate conversion")
{
    TestDirectory directory;
    app::PrismCache cache(directory.path() / "cache");

    const auto sourcePath = directory.path() / "one-frame-384k.wav";
    writeConstantWav(sourcePath, 384000.0, 1, 576001);
    auto source = app::importPrismWavFile(
        cache, sourcePath, "one-frame-384k.wav");
    REQUIRE(source.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(source.source != nullptr);

    auto result = app::preparePrismSeparationInput(
        cache, source.source->sourceId, { 288000, 288001 });
    INFO(result.error);
    REQUIRE(result.status == app::PrismSeparationInputStatus::Ready);
    REQUIRE(result.input != nullptr);
    CHECK(result.input->clipStartFrame == 33075);
    CHECK(result.input->clipEndFrame == 33076);
    CHECK(result.input->clipEndFrame > result.input->clipStartFrame);
}

TEST_CASE("PRISM cancels a queued local import")
{
    TestDirectory directory;
    const auto sourcePath = directory.path() / "tone.wav";
    writeWav(sourcePath);
    app::PrismCache cache(directory.path() / "cache");
    app::PrismJobRunner runner(2);

    std::atomic<bool> started { false };
    std::atomic<bool> release { false };
    const auto blocker = runner.submit(
        app::PrismJobClass::Normal,
        [&](const app::PrismJobCancellation&) {
            started.store(true);
            while (! release.load())
                std::this_thread::yield();
        });
    while (! started.load())
        std::this_thread::yield();

    {
        app::PrismLocalImporter importer(cache, runner);
        const auto importId = importer.import(sourcePath);
        REQUIRE(importId != 0);
        importer.cancel(importId);
        const auto result = waitForResult(importer, importId);
        CHECK(result.status == app::PrismLocalImportStatus::Cancelled);
    }
    release.store(true);
    runner.cancel(blocker);

    const auto hash = solstice::win::sha256File(sourcePath);
    REQUIRE(hash.status.ok);
    const auto manifest = cache.read(
        std::filesystem::path("sources") / hash.sha256 / "source.json");
    CHECK_FALSE(manifest.found);
    const auto audio = cache.read(std::filesystem::path("sources")
                                  / hash.sha256 / "audio" / "source.wav");
    CHECK_FALSE(audio.found);
    CHECK(cache.removeStagingFiles() == 0);
}
