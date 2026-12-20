#include "PrismNoteAnalysis.h"
#include "PrismCache.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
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

class SmokeDirectory final
{
public:
    SmokeDirectory()
        : path_(std::filesystem::temp_directory_path()
                / ("spn-" + std::to_string(_getpid())))
    {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    ~SmokeDirectory()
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

void writeTone(
    const std::filesystem::path& path,
    const std::vector<double>& frequencies,
    double seconds)
{
    std::filesystem::create_directories(path.parent_path());
    constexpr int kSampleRate = 22050;
    const auto frames = static_cast<int>(seconds * kSampleRate);
    std::vector<float> samples(static_cast<std::size_t>(frames));
    constexpr double kPi = 3.14159265358979323846;
    for (int frame = 0; frame < frames; ++frame) {
        const auto time = static_cast<double>(frame) / kSampleRate;
        const auto attack = std::min(1.0, time / 0.02);
        const auto release = std::min(1.0, (seconds - time) / 0.08);
        double sample = 0.0;
        for (const auto frequency : frequencies)
            sample += std::sin(2.0 * kPi * frequency * time);
        samples[static_cast<std::size_t>(frame)] = static_cast<float>(
            0.6 * attack * release * sample
            / static_cast<double>(frequencies.size()));
    }

    std::unique_ptr<juce::OutputStream> stream(
        new juce::FileOutputStream(
            juce::File(path.wstring().c_str())));
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(kSampleRate)
        .withNumChannels(1)
        .withBitsPerSample(32);
    std::unique_ptr<juce::AudioFormatWriter> writer(
        juce::WavAudioFormat().createWriterFor(stream, options));
    REQUIRE(writer != nullptr);
    const float* channels[] { samples.data() };
    REQUIRE(writer->writeFromFloatArrays(channels, 1, frames));
}

std::filesystem::path writeCachedStem(
    const std::filesystem::path& root,
    std::string_view id,
    std::uint64_t start,
    std::uint64_t end,
    const std::vector<double>& frequencies,
    double seconds)
{
    const auto path = root / "sources" / "synthetic" / "clips"
        / (std::to_string(start) + "-" + std::to_string(end))
        / (std::string(id) + ".wav");
    writeTone(path, frequencies, seconds);
    return path;
}

const app::PrismNote* noteNear(
    const std::vector<app::PrismNote>& notes, int midi)
{
    return std::find_if(
        notes.begin(), notes.end(),
        [midi](const auto& note) {
            return std::abs(note.midiNote - midi) <= 1;
        }) == notes.end()
        ? nullptr
        : &*std::find_if(
            notes.begin(), notes.end(),
            [midi](const auto& note) {
                return std::abs(note.midiNote - midi) <= 1;
            });
}

} // namespace

TEST_CASE("PRISM runs bounded Basic Pitch CPU analysis on one selected cached stem")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(
        cache.root(), "other", 22050, 55125, { 440.0 }, 1.5);
    const app::PrismNoteAnalysisInput input {
        stem, "other", 22050, 55125
    };
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";

    const auto result = app::analyzePrismStem(
        cache, manifest, "synthetic", input);
    INFO(result.error);
    REQUIRE(result.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(result.provider == "CPU");
    CHECK(result.modelPath.filename() == "nmp.onnx");
    CHECK_FALSE(result.stemSha256.empty());
    CHECK(result.modelSha256
          == "2c3c1d144bfa61ad236e92e169c13535c880469a12a047d4e73451f2c059a0ec");
    CHECK_FALSE(result.fromCache);
    REQUIRE(result.inferenceMilliseconds > 0);
    MESSAGE("Basic Pitch inference took "
            << result.inferenceMilliseconds << " ms.");

    const auto* a4 = noteNear(result.notes, 69);
    REQUIRE(a4 != nullptr);
    CHECK(a4->startSeconds >= 0.0);
    CHECK(a4->startSeconds < 0.35);
    CHECK(a4->endSeconds > 1.0);
    CHECK(a4->endSeconds <= 1.6);
    CHECK(a4->confidence > 0.2F);
    CHECK(a4->frequencyHz == doctest::Approx(440.0));
    CHECK(std::filesystem::is_regular_file(result.cachePath));

    const auto reused = app::analyzePrismStem(
        cache, manifest, "synthetic", input);
    INFO(reused.error);
    REQUIRE(reused.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(reused.fromCache);
    CHECK(reused.inferenceMilliseconds == 0);
    CHECK(reused.cachePath == result.cachePath);
    CHECK(reused.stemSha256 == result.stemSha256);
    REQUIRE(reused.notes.size() == result.notes.size());
    for (std::size_t index = 0; index < result.notes.size(); ++index) {
        CHECK(reused.notes[index].startSeconds
              == doctest::Approx(result.notes[index].startSeconds));
        CHECK(reused.notes[index].endSeconds
              == doctest::Approx(result.notes[index].endSeconds));
        CHECK(reused.notes[index].midiNote == result.notes[index].midiNote);
        CHECK(reused.notes[index].confidence
              == doctest::Approx(result.notes[index].confidence));
    }

    const auto changedStem = writeCachedStem(
        cache.root(), "piano", 22050, 55125, { 440.0, 523.251 }, 1.5);
    const auto changed = app::analyzePrismStem(
        cache, manifest, "synthetic",
        { changedStem, "piano", 22050, 55125 });
    INFO(changed.error);
    REQUIRE(changed.status == app::PrismNoteAnalysisStatus::Ready);
    CHECK(changed.cachePath != result.cachePath);
    CHECK(changed.stemSha256 != result.stemSha256);
    REQUIRE(noteNear(changed.notes, 69) != nullptr);
    REQUIRE(noteNear(changed.notes, 72) != nullptr);
}

TEST_CASE("PRISM terminates an active Basic Pitch call on Cancel")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto stem = writeCachedStem(
        cache.root(), "other", 0, 88200, { 440.0 }, 4.0);
    const app::PrismNoteAnalysisInput input {
        stem, "other", 0, 88200
    };
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR)
        / "tools" / "prism" / "note-model.json";
    std::atomic<bool> cancel { false };
    std::atomic<bool> watched { false };
    auto pending = std::async(std::launch::async, [&] {
        const auto worker = std::this_thread::get_id();
        return app::analyzePrismStem(
            cache, manifest, "synthetic", input,
            [&cancel, &watched, worker] {
                if (std::this_thread::get_id() != worker)
                    watched = true;
                return cancel.load();
            });
    });
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!watched && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(watched);
    const auto stoppedAt = std::chrono::steady_clock::now();
    cancel = true;
    const auto result = pending.get();
    const auto stopMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - stoppedAt).count();
    MESSAGE("Basic Pitch stopped " << stopMilliseconds
                                  << " ms after Cancel.");
    CHECK(result.status == app::PrismNoteAnalysisStatus::Cancelled);
    CHECK(stopMilliseconds < 3000);
    CHECK_FALSE(std::filesystem::exists(
        cache.root() / "sources" / "synthetic" / "analysis"));
}

TEST_CASE("PRISM accepts Cancel at the serialized note cache boundary")
{
    SmokeDirectory directory;
    app::PrismCache cache(directory.path() / "cache");
    const auto serialized = std::string {
        "{\"schemaVersion\":1,\"notes\":[]}"
    };
    bool serializedBeforeCancel = false;
    const auto path = std::filesystem::path(
        "sources") / "synthetic" / "analysis" / "0-1" / "notes.json";
    const auto result = cache.publish(
        path, serialized, [&serializedBeforeCancel, &serialized] {
            serializedBeforeCancel = !serialized.empty();
            return true;
        });
    CHECK(serializedBeforeCancel);
    CHECK(result.state == app::PrismCacheWrite::Cancelled);
    CHECK_FALSE(std::filesystem::exists(cache.root() / path));
}
