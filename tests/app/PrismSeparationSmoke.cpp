#include "PrismCache.h"
#include "PrismLocalImport.h"
#include "PrismSeparation.h"

#include <doctest/doctest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace app = solstice::app;

class SmokeDirectory final
{
public:
    SmokeDirectory()
        : path_(std::filesystem::current_path() / "prism-separation-smoke")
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
    CHECK(reused.status == app::PrismSeparationStatus::Ready);
    CHECK(reused.stems == result.stems);
}
