#include "PrismAudition.h"

#include "HostService.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>

namespace solstice::app {

namespace {

double rms(const PrismRenderAudio& audio)
{
    double sum = 0.0;
    for (const auto sample : audio.samples)
        sum += static_cast<double>(sample) * sample;
    return audio.samples.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(audio.samples.size()));
}

float peak(const PrismRenderAudio& audio)
{
    auto value = 0.0F;
    for (const auto sample : audio.samples)
        value = std::max(value, std::abs(sample));
    return value;
}

void scale(PrismRenderAudio& audio, double gain)
{
    for (auto& sample : audio.samples)
        sample = static_cast<float>(sample * gain);
}

} // namespace

void levelPrismAudition(PrismRenderAudio& reference, PrismRenderAudio& candidate)
{
    if (!reference.ok() || !candidate.ok())
        return;
    const auto referenceLevel = rms(reference);
    const auto candidateLevel = rms(candidate);
    if (!(referenceLevel > 1.0e-6) || !(candidateLevel > 1.0e-6))
        return;
    scale(candidate, std::clamp(referenceLevel / candidateLevel, 0.125, 8.0));
    const auto loudest = std::max(peak(reference), peak(candidate));
    if (loudest > 0.98F) {
        scale(reference, 0.98 / loudest);
        scale(candidate, 0.98 / loudest);
    }
}

std::unique_ptr<host::LivePreviewClip> makePrismPreviewClip(const PrismRenderAudio& audio, double deviceRate)
{
    if (!audio.ok() || !(deviceRate > 0.0))
        return nullptr;
    std::vector<float> left(audio.frames);
    std::vector<float> right(audio.frames);
    for (std::size_t frame = 0; frame < audio.frames; ++frame) {
        left[frame] = audio.samples[frame * audio.channels];
        right[frame] = audio.samples[frame * audio.channels + (audio.channels > 1 ? 1 : 0)];
    }
    auto clip = std::make_unique<host::LivePreviewClip>();
    clip->sampleRate = deviceRate;
    if (deviceRate == static_cast<double>(audio.sampleRate)) {
        clip->left = std::move(left);
        clip->right = std::move(right);
        return clip;
    }
    const auto ratio = static_cast<double>(audio.sampleRate) / deviceRate;
    const auto frames = static_cast<int>(std::floor(static_cast<double>(audio.frames) / ratio));
    if (frames <= 0)
        return nullptr;
    clip->left.resize(static_cast<std::size_t>(frames));
    clip->right.resize(static_cast<std::size_t>(frames));
    // Each channel reads frames * ratio input samples. The pad keeps the last read inside the input.
    left.resize(left.size() + 8, 0.0F);
    right.resize(right.size() + 8, 0.0F);
    juce::LagrangeInterpolator interpolator;
    interpolator.process(ratio, left.data(), clip->left.data(), frames);
    interpolator.reset();
    interpolator.process(ratio, right.data(), clip->right.data(), frames);
    return clip;
}

int prismRootNote(const PrismRenderRequest& render) noexcept
{
    const auto first = std::min_element(render.notes.begin(), render.notes.end(),
                                        [](const PrismNote& a, const PrismNote& b) { return a.startSeconds < b.startSeconds; });
    return first == render.notes.end() ? -1 : first->midiNote;
}

PrismRenderRequest makePrismNoteRequest(const PrismRenderRequest& render, int semitones)
{
    PrismRenderRequest request;
    request.seed = render.seed;
    request.sampleRate = render.sampleRate;
    const auto first = std::min_element(render.notes.begin(), render.notes.end(),
                                        [](const PrismNote& a, const PrismNote& b) { return a.startSeconds < b.startSeconds; });
    if (first == render.notes.end() || render.sampleRate == 0)
        return request;
    const auto midi = first->midiNote + semitones;
    if (first->midiNote < 0 || midi < 0 || midi > 127)
        return request;
    const auto length = std::clamp(first->endSeconds - first->startSeconds, prismNoteAuditionMinimumSeconds,
                                   prismNoteAuditionMaximumSeconds);
    PrismNote note;
    note.midiNote = midi;
    note.frequencyHz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    note.endSeconds = length;
    note.confidence = first->confidence;
    request.notes.push_back(note);
    request.frames = static_cast<std::size_t>(std::llround((length + prismNoteAuditionTailSeconds) * render.sampleRate));
    return request;
}

PrismAuditionOutput makePrismAuditionOutput(HostService& host)
{
    // The ratio from device frames to render frames of the last play, for status.
    auto ratio = std::make_shared<double>(1.0);
    PrismAuditionOutput output;
    output.play = [&host, ratio](const PrismRenderAudio& audio, std::size_t startFrame, bool loop) -> std::string {
        const auto rate = host.previewSampleRate();
        if (!rate)
            return "Audio output is off. Choose an output device in Audio settings.";
        auto clip = makePrismPreviewClip(audio, *rate);
        if (clip == nullptr)
            return "PRISM cannot play this audio.";
        const auto scaleToDevice = *rate / static_cast<double>(audio.sampleRate);
        const auto start = std::min(clip->left.size() - 1,
                                    static_cast<std::size_t>(std::floor(static_cast<double>(startFrame) * scaleToDevice)));
        const auto result = host.playPreview(std::move(clip), start, loop);
        if (result.ok())
            *ratio = 1.0 / scaleToDevice;
        return result.error;
    };
    output.stop = [&host] { host.stopPreview(); };
    output.status = [&host, ratio] {
        auto status = host.previewStatus();
        status.frame = static_cast<std::size_t>(std::floor(static_cast<double>(status.frame) * *ratio));
        return status;
    };
    return output;
}

} // namespace solstice::app
