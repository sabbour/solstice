#include "PrismSeparationInput.h"

#include "PrismLocalImport.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace solstice::app {
namespace {

constexpr double kTargetSampleRate = 44100.0;
constexpr double kMaximumClipSeconds = 4.0;
constexpr double kContextSeconds = 0.75;
constexpr double kMaximumSourceSampleRate = 384000.0;
constexpr int kReadBlockFrames = 4096;
constexpr std::uint64_t kMaximumOutputFrames = 250000;

class BoundedReaderSource final : public juce::AudioSource
{
public:
    BoundedReaderSource(
        juce::AudioFormatReader& reader,
        std::uint64_t startFrame,
        std::uint64_t endFrame)
        : reader_(reader), position_(startFrame), endFrame_(endFrame)
    {
    }

    void prepareToPlay(int, double) override {}
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        const auto available = position_ < endFrame_
            ? std::min<std::uint64_t>(
                static_cast<std::uint64_t>(info.numSamples), endFrame_ - position_)
            : 0;
        const auto count = static_cast<int>(available);
        if (count > 0
            && ! reader_.read(
                info.buffer, info.startSample, count,
                static_cast<juce::int64>(position_), true, true)) {
            readFailed_ = true;
        }
        if (reader_.numChannels == 1 && count > 0) {
            info.buffer->copyFrom(
                1, info.startSample,
                info.buffer->getReadPointer(0, info.startSample), count);
        }
        if (count < info.numSamples)
            info.buffer->clear(info.startSample + count, info.numSamples - count);
        position_ += available;
    }

    [[nodiscard]] bool readFailed() const noexcept { return readFailed_; }

private:
    juce::AudioFormatReader& reader_;
    std::uint64_t position_;
    std::uint64_t endFrame_;
    bool readFailed_ = false;
};

PrismSeparationInputResult failed(
    PrismSeparationInputStatus status, std::string error)
{
    return { status, std::move(error), {} };
}

std::uint64_t secondsToFrames(double seconds, double sampleRate)
{
    return static_cast<std::uint64_t>(std::llround(seconds * sampleRate));
}

std::uint64_t mapFrame(
    std::uint64_t sourceFrame,
    std::uint64_t sourceReadStart,
    double sourceSampleRate,
    std::uint64_t outputFrames,
    bool upperBound)
{
    const long double offset = static_cast<long double>(
        sourceFrame - sourceReadStart);
    const auto scaled =
        offset * static_cast<long double>(kTargetSampleRate)
        / static_cast<long double>(sourceSampleRate);
    const auto converted = upperBound ? std::ceil(scaled) : std::floor(scaled);
    return std::min<std::uint64_t>(
        outputFrames, static_cast<std::uint64_t>(converted));
}

} // namespace

PrismSeparationInputResult preparePrismSeparationInput(
    PrismCache& cache,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::function<bool()>& cancellation)
{
    if (cancellation && cancellation())
        return failed(PrismSeparationInputStatus::Cancelled, {});

    const auto cached = readPrismCachedSource(cache, sourceId, cancellation);
    if (cached.status == PrismLocalImportStatus::Cancelled)
        return failed(PrismSeparationInputStatus::Cancelled, {});
    if (cached.status == PrismLocalImportStatus::InvalidInput)
        return failed(PrismSeparationInputStatus::InvalidInput, cached.error);
    if (cached.status != PrismLocalImportStatus::Ready || ! cached.source)
        return failed(PrismSeparationInputStatus::IoError, cached.error);

    const auto& source = *cached.source;
    if (! std::isfinite(source.sampleRate)
        || source.sampleRate <= 0.0
        || source.sampleRate > kMaximumSourceSampleRate
        || (source.channels != 1 && source.channels != 2)
        || clip.endFrame <= clip.startFrame
        || clip.endFrame > source.frameCount) {
        return failed(
            PrismSeparationInputStatus::InvalidInput,
            "The PRISM clip or cached WAV format is outside the separation limits.");
    }

    const auto maximumClipFrames =
        secondsToFrames(kMaximumClipSeconds, source.sampleRate);
    if (clip.endFrame - clip.startFrame > maximumClipFrames) {
        return failed(
            PrismSeparationInputStatus::InvalidInput,
            "The PRISM clip is longer than four seconds.");
    }

    const auto contextFrames =
        secondsToFrames(kContextSeconds, source.sampleRate);
    const auto readStart =
        clip.startFrame > contextFrames ? clip.startFrame - contextFrames : 0;
    const auto readEnd = clip.endFrame >
        (source.frameCount - std::min(source.frameCount, contextFrames))
        ? source.frameCount
        : clip.endFrame + contextFrames;
    const auto readFrames = readEnd - readStart;
    const auto outputFrames = static_cast<std::uint64_t>(std::ceil(
        static_cast<long double>(readFrames) * kTargetSampleRate
        / source.sampleRate));
    if (outputFrames == 0 || outputFrames > kMaximumOutputFrames) {
        return failed(
            PrismSeparationInputStatus::InvalidInput,
            "The PRISM separation input exceeds the memory limit.");
    }
    if (outputFrames > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        return failed(
            PrismSeparationInputStatus::IoError,
            "The PRISM separation input is too large to allocate.");
    }

    const auto path = source.audioPath.u8string();
    juce::File file(juce::String::fromUTF8(path.c_str()));
    auto* stream = new juce::FileInputStream(file);
    std::unique_ptr<juce::InputStream> ownedStream(stream);
    if (! stream->openedOk())
        return failed(
            PrismSeparationInputStatus::IoError,
            "The cached PRISM WAV file cannot open.");

    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(ownedStream.release(), true));
    if (! reader)
        return failed(
            PrismSeparationInputStatus::InvalidInput,
            "The cached PRISM file is not a valid WAV file.");
    if (reader->sampleRate != source.sampleRate
        || reader->numChannels != source.channels
        || reader->lengthInSamples != static_cast<juce::int64>(source.frameCount)) {
        return failed(
            PrismSeparationInputStatus::IoError,
            "The cached PRISM WAV does not match its source record.");
    }

    auto input = std::make_unique<PrismSeparationInput>();
    input->audio.setSize(2, static_cast<int>(outputFrames));
    input->sourceSampleRate = source.sampleRate;
    input->sourceChannelCount = source.channels;
    input->sourceFrameCount = source.frameCount;
    input->sourceReadStartFrame = readStart;
    input->sourceReadEndFrame = readEnd;
    input->sourceClipStartFrame = clip.startFrame;
    input->sourceClipEndFrame = clip.endFrame;
    input->clipStartFrame =
        mapFrame(
            clip.startFrame, readStart, source.sampleRate, outputFrames, false);
    input->clipEndFrame =
        mapFrame(
            clip.endFrame, readStart, source.sampleRate, outputFrames, true);

    BoundedReaderSource bounded(*reader, readStart, readEnd);
    juce::ResamplingAudioSource resampler(&bounded, false, 2);
    resampler.setResamplingRatio(source.sampleRate / kTargetSampleRate);
    resampler.prepareToPlay(kReadBlockFrames, kTargetSampleRate);

    std::uint64_t position = 0;
    while (position < outputFrames) {
        if (cancellation && cancellation()) {
            resampler.releaseResources();
            return failed(PrismSeparationInputStatus::Cancelled, {});
        }
        const auto count = static_cast<int>(
            std::min<std::uint64_t>(kReadBlockFrames, outputFrames - position));
        juce::AudioSourceChannelInfo block(
            &input->audio, static_cast<int>(position), count);
        resampler.getNextAudioBlock(block);
        if (bounded.readFailed()) {
            resampler.releaseResources();
            return failed(
                PrismSeparationInputStatus::IoError,
                "The cached PRISM WAV samples cannot be decoded.");
        }
        position += static_cast<std::uint64_t>(count);
    }
    resampler.releaseResources();
    return { PrismSeparationInputStatus::Ready, {}, std::move(input) };
}

} // namespace solstice::app
