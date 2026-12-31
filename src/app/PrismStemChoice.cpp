#include "PrismStemChoice.h"

#include "PrismMatch.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace solstice::app {
namespace {

constexpr int kFftOrder = 12;
constexpr std::size_t kWindowFrames = std::size_t { 1 } << kFftOrder;
constexpr std::size_t kHopFrames = kWindowFrames / 4;
// A quarter tone on each side of the pitch.
const double kBandRatio = std::pow(2.0, 0.5 / 12.0);

bool stopped(const std::function<bool()>& cancelled)
{
    return cancelled && cancelled();
}

PrismStemChoice result(PrismStemChoiceStatus status, std::string error = {})
{
    PrismStemChoice choice;
    choice.status = status;
    choice.error = std::move(error);
    return choice;
}

// The stable pitches in Hz that sound at one time in clip seconds.
std::vector<double> pitchesAt(const std::vector<PrismNote>& notes, double seconds)
{
    std::vector<double> active;
    for (const auto& note : notes)
        if (note.endSeconds - note.startSeconds >= prismMinimumStableNoteSeconds && note.frequencyHz > 0.0
            && seconds >= note.startSeconds && seconds < note.endSeconds)
            active.push_back(note.frequencyHz);
    return active;
}

} // namespace

std::size_t prismEstimateStemIndex(const std::vector<std::filesystem::path>& stems)
{
    for (const auto* id : { "other", "keys" })
        for (std::size_t index = 0; index < stems.size(); ++index)
            if (stems[index].stem() == id)
                return index;
    return 0;
}

PrismStemChoice choosePrismStem(
    const std::vector<std::filesystem::path>& stems,
    const std::vector<PrismNote>& pitches,
    const std::function<bool()>& cancelled)
{
    if (stems.empty())
        return result(PrismStemChoiceStatus::Unavailable, "The clip has no stems.");
    std::vector<PrismRenderAudio> audio(stems.size());
    for (std::size_t index = 0; index < stems.size(); ++index) {
        audio[index] = readPrismReference(stems[index], cancelled);
        if (stopped(cancelled))
            return result(PrismStemChoiceStatus::Cancelled);
        if (!audio[index].ok())
            return result(PrismStemChoiceStatus::Unavailable, audio[index].error);
    }
    const auto rate = static_cast<double>(audio.front().sampleRate);
    const auto frames = audio.front().frames;

    const juce::dsp::FFT fft(kFftOrder);
    const auto binHz = rate / static_cast<double>(kWindowFrames);
    std::vector<float> buffer(kWindowFrames * 2);
    // The band energy of each stem at each active pitch of one window.
    std::vector<std::vector<double>> bands;
    std::size_t votes = 0;
    PrismStemChoice choice;
    choice.energy.assign(stems.size(), 0.0);
    choice.share.assign(stems.size(), 0.0);
    for (std::size_t start = 0; start < frames; start += kHopFrames) {
        const auto length = std::min(kWindowFrames, frames - start);
        const auto active = pitchesAt(pitches, (static_cast<double>(start) + static_cast<double>(length) / 2.0) / rate);
        if (active.empty())
            continue;
        ++choice.pitchFrames;
        bands.assign(active.size(), std::vector<double>(stems.size(), 0.0));
        for (std::size_t index = 0; index < audio.size(); ++index) {
            if (stopped(cancelled))
                return result(PrismStemChoiceStatus::Cancelled);
            const auto& stem = audio[index];
            // Each channel has its own spectrum. A sum of the waveforms would cancel a pitch in opposite polarity.
            for (std::size_t channel = 0; channel < stem.channels; ++channel) {
                std::fill(buffer.begin(), buffer.end(), 0.0F);
                for (std::size_t offset = 0; offset < length && start + offset < stem.frames; ++offset) {
                    const auto hann = 0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * static_cast<double>(offset)
                                                           / static_cast<double>(kWindowFrames - 1));
                    buffer[offset] = static_cast<float>(hann * stem.samples[(start + offset) * stem.channels + channel]);
                }
                fft.performFrequencyOnlyForwardTransform(buffer.data(), true);
                for (std::size_t slot = 0; slot < active.size(); ++slot) {
                    const auto pitch = active[slot];
                    // The nearest bin always counts, so a low pitch with a band narrower than one bin still counts.
                    const auto nearest = static_cast<std::size_t>(std::lround(pitch / binHz));
                    const auto low = std::min(nearest, static_cast<std::size_t>(std::ceil(pitch / kBandRatio / binHz)));
                    const auto high = std::max(nearest, static_cast<std::size_t>(std::floor(pitch * kBandRatio / binHz)));
                    double energy = 0.0;
                    for (auto bin = std::max<std::size_t>(low, 1); bin <= high && bin < kWindowFrames / 2; ++bin)
                        energy += static_cast<double>(buffer[bin]) * static_cast<double>(buffer[bin]);
                    bands[slot][index] += energy / static_cast<double>(stem.channels);
                }
            }
        }
        // Each pitch gives one vote, and the stems share it by their part of the band energy. A loud low pitch,
        // such as a kick that the mix analysis hears as a note, then counts as much as one synth pitch and not more.
        for (const auto& band : bands) {
            double total = 0.0;
            for (std::size_t index = 0; index < band.size(); ++index) {
                choice.energy[index] += band[index];
                total += band[index];
            }
            if (!(total > 0.0))
                continue;
            ++votes;
            for (std::size_t index = 0; index < band.size(); ++index)
                choice.share[index] += band[index] / total;
        }
    }
    if (choice.pitchFrames != 0)
        for (auto& energy : choice.energy)
            energy /= static_cast<double>(choice.pitchFrames);
    if (votes != 0)
        for (auto& share : choice.share)
            share /= static_cast<double>(votes);

    const auto best = std::max_element(choice.share.begin(), choice.share.end());
    if (votes == 0 || !(*best > 0.0)) {
        choice.status = PrismStemChoiceStatus::Estimate;
        choice.stem = prismEstimateStemIndex(stems);
        return choice;
    }
    choice.status = PrismStemChoiceStatus::Measured;
    choice.stem = static_cast<std::size_t>(best - choice.share.begin());
    return choice;
}

PrismStemChoice choosePrismStemForClip(
    PrismCache& cache,
    std::string_view sourceId,
    PrismSeparationClip clip,
    const std::vector<std::filesystem::path>& stems,
    const std::function<PrismNoteAnalysisResult(PrismCache&, std::string_view, const PrismNoteAnalysisInput&,
                                                const std::function<bool()>&)>& analyze,
    const std::function<bool()>& cancelled, PrismNoteModel model)
{
    if (!analyze)
        return result(PrismStemChoiceStatus::Unavailable, "Note analysis is not available.");
    auto prepared = preparePrismSeparationInput(cache, sourceId, clip, cancelled);
    if (prepared.status == PrismSeparationInputStatus::Cancelled || stopped(cancelled))
        return result(PrismStemChoiceStatus::Cancelled);
    if (prepared.status != PrismSeparationInputStatus::Ready || !prepared.input)
        return result(PrismStemChoiceStatus::Unavailable, prepared.error);
    const auto& input = *prepared.input;

    // Only the marked range goes to the note analyzer. The context is for separation.
    const auto first = static_cast<int>(input.clipStartFrame);
    const auto count = static_cast<int>(input.clipEndFrame - input.clipStartFrame);
    // The writer owns and deletes the stream, so the bytes go to a block that outlives it.
    juce::MemoryBlock bytes;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(bytes, false);
    juce::AudioFormatWriterOptions options;
    options = options.withSampleRate(44100.0)
                  .withNumChannels(input.audio.getNumChannels())
                  .withBitsPerSample(32)
                  .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    std::unique_ptr<juce::AudioFormatWriter> writer(juce::WavAudioFormat().createWriterFor(stream, options));
    if (writer == nullptr || !writer->writeFromAudioSampleBuffer(input.audio, first, count))
        return result(PrismStemChoiceStatus::Unavailable, "The clip mix cannot be encoded.");
    writer.reset();
    const auto relative = std::filesystem::path("sources") / std::string(sourceId) / "clips"
        / (std::to_string(clip.startFrame) + "-" + std::to_string(clip.endFrame) + "-mix-v1") / "mix.wav";
    const auto written = cache.publish(
        relative, std::string_view(static_cast<const char*>(bytes.getData()), bytes.getSize()), cancelled);
    if (written.state == PrismCacheWrite::Cancelled)
        return result(PrismStemChoiceStatus::Cancelled);
    if (written.state != PrismCacheWrite::Published && written.state != PrismCacheWrite::Existing)
        return result(PrismStemChoiceStatus::Unavailable, written.error);

    const auto notes = analyze(cache, sourceId, { cache.path(relative), "mix", clip.startFrame, clip.endFrame, model }, cancelled);
    if (notes.status == PrismNoteAnalysisStatus::Cancelled || stopped(cancelled))
        return result(PrismStemChoiceStatus::Cancelled);
    if (notes.status != PrismNoteAnalysisStatus::Ready)
        return result(PrismStemChoiceStatus::Unavailable, notes.error);
    return choosePrismStem(stems, notes.notes, cancelled);
}

} // namespace solstice::app
