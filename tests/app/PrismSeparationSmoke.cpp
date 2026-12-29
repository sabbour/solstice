#include "PrismCache.h"
#include "PrismController.h"
#include "PrismDeFormer.h"
#include "PrismLocalImport.h"
#include "PrismSeparation.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cstdlib>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
#include <memory>
#include <process.h>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace app = solstice::app;

// A short root below the user Temp folder. The cache paths are deep, so a root below a deep build folder can pass
// MAX_PATH. The process ID keeps two runs apart.
class SmokeDirectory final
{
public:
    SmokeDirectory()
        : path_(std::filesystem::temp_directory_path()
                / ("sps-" + std::to_string(_getpid())))
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~SmokeDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void writeSyntheticWav(const std::filesystem::path& path)
{
    constexpr int kSampleRate = 44100;
    constexpr int kFrames = 2 * kSampleRate;
    std::vector<float> left(static_cast<std::size_t>(kFrames));
    std::vector<float> right(static_cast<std::size_t>(kFrames));
    constexpr double kPi = 3.14159265358979323846;
    for (int frame = 0; frame < kFrames; ++frame) {
        const auto time = static_cast<double>(frame) / kSampleRate;
        const auto frequency =
            110.0 + 220.0 * static_cast<double>(frame) / kFrames;
        left[static_cast<std::size_t>(frame)] = static_cast<float>(
            0.18 * std::sin(2.0 * kPi * frequency * time));
        right[static_cast<std::size_t>(frame)] = static_cast<float>(
            0.12 * std::sin(2.0 * kPi * 440.0 * time + 0.5));
    }

    std::unique_ptr<juce::OutputStream> stream(
        new juce::FileOutputStream(
            juce::File(juce::String::fromUTF8(path.u8string().c_str()))));
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(kSampleRate)
        .withNumChannels(2)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { left.data(), right.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 2, kFrames));
}

// The panel flow uses the cache of the first case, so the model downloads only once.
void runPanelFlow(const std::filesystem::path& cacheRoot, const std::filesystem::path& sourcePath,
                  const std::filesystem::path& manifest)
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    solstice::ui::AppShell shell;
    shell.setFixedCanvas(true);
    shell.setSize(1200, 800);
    app::PrismController prism(
        shell, cacheRoot, {}, {},
        [manifest](app::PrismCache& cache, std::string_view sourceId,
                   app::PrismSeparationClip clip, const std::function<bool()>& cancelled, const app::PrismProgress&) {
            return app::separatePrismClip(cache, manifest, sourceId, clip, cancelled);
        });
    prism.open();
    const auto& model = prism.panel().model();

    // Each drain runs on the message thread. It must never wait for the import, the download, or inference.
    std::chrono::steady_clock::duration slowestDrain {};
    const auto waitIdle = [&] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(10);
        while (model.state == solstice::ui::PrismImportState::Importing
               && std::chrono::steady_clock::now() < deadline) {
            const auto start = std::chrono::steady_clock::now();
            prism.drain();
            slowestDrain = std::max(slowestDrain, std::chrono::steady_clock::now() - start);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        INFO(model.error);
        REQUIRE(model.state == solstice::ui::PrismImportState::Idle);
    };

    prism.act({ solstice::ui::PrismActionKind::DropFile, juce::String(sourcePath.wstring().c_str()) });
    waitIdle();
    REQUIRE(model.frameCount == 88200);

    const auto separationStart = std::chrono::steady_clock::now();
    prism.act({ solstice::ui::PrismActionKind::MarkClip, "22050-66150" });
    prism.act({ solstice::ui::PrismActionKind::SeparateClips, {} });
    CHECK(model.state == solstice::ui::PrismImportState::Importing);
    waitIdle();
    MESSAGE("Full separation took " << std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - separationStart).count() << " ms.");
    REQUIRE(model.stems.size() == 6);
    prism.act({ solstice::ui::PrismActionKind::SelectStem, "other" });
    const auto stem = prism.selectedStemPath();
    REQUIRE(stem.filename() == "other.wav");
    juce::File file(juce::String::fromUTF8(stem.u8string().c_str()));
    std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(file.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    CHECK(reader->lengthInSamples == 44100);
    CHECK(reader->numChannels == 2);
    const auto slowestMs = std::chrono::duration_cast<std::chrono::milliseconds>(slowestDrain).count();
    MESSAGE("Slowest drain: " << slowestMs << " ms.");
    CHECK(slowestMs < 50);
}

} // namespace

TEST_CASE("PRISM runs pinned HTDemucs CPU separation on a synthetic clip")
{
    SmokeDirectory directory;
    const auto sourcePath = directory.path() / "synthetic.wav";
    writeSyntheticWav(sourcePath);

    app::PrismCache cache(directory.path() / "cache");
    auto imported = app::importPrismWavFile(
        cache, sourcePath, "synthetic.wav");
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    REQUIRE(imported.source != nullptr);

    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "separation-model.json";
    const auto result = app::separatePrismClip(
        cache, manifest, imported.source->sourceId,
        { 22050, 44100 });
    INFO(result.error);
    REQUIRE(result.status == app::PrismSeparationStatus::Ready);
    REQUIRE(result.modelPath.filename()
            == "htdemucs_6s_fp16weights.onnx");

    bool anyNonzero = false;
    for (const auto& path : result.stems) {
        REQUIRE(std::filesystem::is_regular_file(path));
        juce::File file(juce::String::fromUTF8(path.u8string().c_str()));
        std::unique_ptr<juce::AudioFormatReader> reader(
            juce::WavAudioFormat().createReaderFor(
                file.createInputStream().release(), true));
        REQUIRE(reader != nullptr);
        CHECK(reader->sampleRate == doctest::Approx(44100.0));
        CHECK(reader->numChannels == 2);
        CHECK(reader->lengthInSamples == 22050);
        juce::AudioBuffer<float> audio(2, 22050);
        REQUIRE(reader->read(&audio, 0, 22050, 0, true, true));
        for (int frame = 0; frame < audio.getNumSamples() && ! anyNonzero; ++frame)
            anyNonzero = std::abs(audio.getSample(0, frame)) > 1e-8F
                || std::abs(audio.getSample(1, frame)) > 1e-8F;
    }
    CHECK(anyNonzero);

    const auto reused = app::separatePrismClip(
        cache, manifest, imported.source->sourceId,
        { 22050, 44100 });
    INFO(reused.error);
    CHECK(reused.status == app::PrismSeparationStatus::Ready);
    CHECK(reused.stems == result.stems);

    // Cancel during the inference call. The watcher thread polls the cancellation while ONNX Runtime runs, so a
    // call from a thread other than the caller shows that inference started.
    {
        const auto caller = std::this_thread::get_id();
        std::atomic<bool> inferenceStarted { false };
        std::atomic<bool> cancel { false };
        auto pending = std::async(std::launch::async, [&] {
            const auto worker = std::this_thread::get_id();
            return app::separatePrismClip(
                cache, manifest, imported.source->sourceId, { 11025, 33075 },
                [&cancel, &inferenceStarted, worker] {
                    if (std::this_thread::get_id() != worker)
                        inferenceStarted = true;
                    return cancel.load();
                });
        });
        (void)caller;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
        while (! inferenceStarted && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        REQUIRE(inferenceStarted);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto cancelledAt = std::chrono::steady_clock::now();
        cancel = true;
        const auto stopped = pending.get();
        const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - cancelledAt).count();
        MESSAGE("Inference stopped " << stopMs << " ms after Cancel.");
        CHECK(stopped.status == app::PrismSeparationStatus::Cancelled);
        // ONNX Runtime checks the terminate flag between graph nodes, so the stop waits for the current node.
        CHECK(stopMs < 3000);
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 cache.root() / "sources" / imported.source->sourceId / "clips"))
            CHECK(entry.path().string().find("11025-33075-") == std::string::npos);
    }
}

// Opt-in: SOLSTICE_PRISM_DEFORMER_CACHE names a persistent PRISM cache. The test downloads the pinned DeFormer runtime
// on first use, which is about 330 MB, and runs the real worker for 2 s of audio. It takes minutes on a laptop CPU.
TEST_CASE("PRISM DeFormer smoke downloads the runtime and separates 12 stems with progress")
{
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "SOLSTICE_PRISM_DEFORMER_CACHE") != 0 || value == nullptr) {
        MESSAGE("SOLSTICE_PRISM_DEFORMER_CACHE is not set, so the DeFormer smoke does not run.");
        return;
    }
    const std::filesystem::path root(value);
    std::free(value);
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    SmokeDirectory directory;
    const auto wav = directory.path() / "mix.wav";
    writeSyntheticWav(wav);
    app::PrismCache cache(root);
    const auto imported = app::importPrismWavFile(cache, wav, "mix.wav");
    INFO(imported.error);
    REQUIRE(imported.status == app::PrismLocalImportStatus::Ready);
    // The cache persists between runs, so the saved stems of an earlier run go first and the worker runs again.
    std::error_code ignored;
    std::filesystem::remove_all(root / "sources" / imported.source->sourceId / "clips", ignored);
    const auto tools = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    double last = -1.0;
    std::vector<std::string> stages;
    const app::PrismProgress progress = [&](double fraction, std::string_view stage) {
        if (stages.empty() || stages.back() != stage)
            stages.emplace_back(stage);
        last = fraction;
    };
    const auto started = std::chrono::steady_clock::now();
    const auto result = app::separatePrismClipWithDeFormer(
        cache, tools / "deformer-runtime.json", tools / "deformer_worker.py", imported.source->sourceId,
        { 0, 88200 }, {}, app::PrismModelDownload::Allowed, {}, progress);
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    MESSAGE("DeFormer smoke took " << seconds << " s. Stages: " << stages.size());
    INFO(result.error);
    REQUIRE(result.status == app::PrismSeparationStatus::Ready);
    REQUIRE(result.stems.size() == 12);
    for (const auto& stem : result.stems) {
        INFO(stem.filename().u8string());
        CHECK(std::filesystem::is_regular_file(stem));
    }
    CHECK(std::find(stages.begin(), stages.end(), "Separating with DeFormer") != stages.end());
    CHECK(last == doctest::Approx(1.0));
}