#include "PrismMatch.h"

#include "LiveAudioEngine.h"
#include "Preset.h"
#include "RuntimePreset.h"
#include "schema/ControlCatalog.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace solstice::app {
namespace {

constexpr int kEnvelopeFrames = 512;
constexpr double kMatchSampleRate = 48000.0;
constexpr int kRenderBlockFrames = 512;
// MIDI channel 2 is the first MPE member channel, so each note plays like a
// key on the controller.
constexpr int kRenderChannel = 2;
constexpr juce::uint8 kRenderVelocity = 100;

bool stopped(const std::function<bool()>& callback)
{
    return callback && callback();
}

bool finite(const std::vector<float>& samples)
{
    return std::all_of(samples.begin(), samples.end(),
                       [](const float value) { return std::isfinite(value); });
}

std::string rawValue(const double value)
{
    std::ostringstream output;
    output << std::setprecision(17) << value;
    return output.str();
}

PrismAudioScore invalidScore()
{
    return {};
}

PrismMatchStepResult failed(
    const PrismMatchStepStatus status, std::string error = {})
{
    return {status, std::move(error), 0.0, {}, {}, {}};
}

std::size_t renderFrames(const PrismMatchStepRequest& request)
{
    if (request.notes.empty()) {
        return 0;
    }
    double endSeconds = 0.0;
    for (const auto& note : request.notes) {
        if (note.midiNote < 0 || note.midiNote > 127
            || note.startSeconds < 0.0
            || note.endSeconds <= note.startSeconds
            || ! std::isfinite(note.startSeconds)
            || ! std::isfinite(note.endSeconds)) {
            return 0;
        }
        endSeconds = std::max(endSeconds, note.endSeconds);
    }
    const auto beforeTail = std::ceil(endSeconds * 48000.0);
    if (! std::isfinite(beforeTail)
        || beforeTail > static_cast<double>(request.maximumFrames)
        || request.tailFrames > request.maximumFrames
            - static_cast<std::size_t>(beforeTail)) {
        return 0;
    }
    return static_cast<std::size_t>(beforeTail) + request.tailFrames;
}

} // namespace

PrismAudioScore scorePrismAudio(
    const PrismRenderAudio& reference,
    const PrismRenderAudio& candidate)
{
    if (! reference.ok() || ! candidate.ok()
        || reference.sampleRate != candidate.sampleRate
        || reference.channels != candidate.channels
        || reference.frames != candidate.frames
        || ! finite(reference.samples)
        || ! finite(candidate.samples)) {
        return invalidScore();
    }

    double difference = 0.0;
    double referencePower = 0.0;
    for (std::size_t index = 0; index < reference.samples.size(); ++index) {
        const auto expected =
            static_cast<double>(reference.samples[index]);
        const auto delta =
            expected - static_cast<double>(candidate.samples[index]);
        referencePower += expected * expected;
        difference += delta * delta;
    }
    const auto sampleLoss = std::sqrt(
        difference / std::max(referencePower, 1.0e-12));

    double envelopeDifference = 0.0;
    double envelopeReference = 0.0;
    std::size_t windows = 0;
    for (std::size_t start = 0; start < reference.frames; start += kEnvelopeFrames) {
        const auto count = std::min(
            static_cast<std::size_t>(kEnvelopeFrames),
            reference.frames - start);
        double expected = 0.0;
        double actual = 0.0;
        for (std::size_t frame = 0; frame < count; ++frame) {
            for (std::size_t channel = 0; channel < reference.channels; ++channel) {
                const auto offset =
                    (start + frame) * reference.channels + channel;
                const auto expectedSample =
                    static_cast<double>(reference.samples[offset]);
                const auto actualSample =
                    static_cast<double>(candidate.samples[offset]);
                expected += expectedSample * expectedSample;
                actual += actualSample * actualSample;
            }
        }
        const auto divisor = static_cast<double>(count * reference.channels);
        const auto expectedRms = std::sqrt(expected / divisor);
        const auto actualRms = std::sqrt(actual / divisor);
        envelopeReference += expectedRms * expectedRms;
        const auto delta = expectedRms - actualRms;
        envelopeDifference += delta * delta;
        ++windows;
    }
    const auto envelopeLoss = windows == 0
        ? 0.0
        : std::sqrt(envelopeDifference
                    / std::max(envelopeReference, 1.0e-12));
    const auto loss = 0.75 * sampleLoss + 0.25 * envelopeLoss;
    if (! std::isfinite(loss) || loss < 0.0) {
        return invalidScore();
    }
    return {true, loss, std::floor(100.0 / (1.0 + loss))};
}

PrismMatchStepResult runPrismMatchStep(
    const PrismMatchStepRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled)
{
    if (stopped(cancelled)) {
        return failed(PrismMatchStepStatus::Cancelled);
    }
    if (! current || ! current()) {
        return failed(PrismMatchStepStatus::Stale);
    }
    const auto frames = renderFrames(request);
    if (! request.document || request.document->bytes() == nullptr
        || ! request.reference.ok() || request.reference.sampleRate != 48000
        || request.reference.frames != frames
        || request.fieldId.empty()
        || request.minimumValue > request.maximumValue
        || request.candidateValue < request.minimumValue
        || request.candidateValue > request.maximumValue
        || ! std::isfinite(request.candidateValue)
        || ! std::isfinite(request.beforeLoss)
        || request.beforeLoss < 0.0
        || ! renderer) {
        return failed(
            PrismMatchStepStatus::InvalidInput,
            "The PRISM match step inputs are invalid.");
    }

    const auto raw = rawValue(request.candidateValue);
    const auto planned = preset::planParamValue(
        *request.document, request.fieldId, raw);
    if (! planned.valid()) {
        return failed(
            PrismMatchStepStatus::InvalidInput,
            "The PRISM match field cannot be edited.");
    }
    const auto applied = preset::apply(*request.document, planned.plan);
    if (! applied.valid()) {
        return failed(
            PrismMatchStepStatus::InvalidInput,
            "The PRISM match candidate cannot be applied.");
    }

    const PrismRenderRequest render {
        request.notes, request.seed, 48000, frames
    };
    const auto audio = renderer(
        *applied.document, render, cancelled);
    if (stopped(cancelled)) {
        return failed(PrismMatchStepStatus::Cancelled);
    }
    if (! current()) {
        return failed(PrismMatchStepStatus::Stale);
    }
    if (! audio.ok()) {
        return failed(
            PrismMatchStepStatus::RenderFailed,
            audio.error.empty()
                ? "The PRISM candidate render is invalid."
                : audio.error);
    }
    const auto after = scorePrismAudio(request.reference, audio);
    if (! after.valid) {
        return failed(
            PrismMatchStepStatus::RenderFailed,
            "The PRISM candidate score is invalid.");
    }
    const PrismAudioScore before {
        true, request.beforeLoss,
        std::floor(100.0 / (1.0 + request.beforeLoss))
    };
    if (after.loss >= request.beforeLoss) {
        return {
            PrismMatchStepStatus::NoImprovement,
            {},
            request.candidateValue,
            before,
            after,
            {}
        };
    }
    if (stopped(cancelled)) {
        return failed(PrismMatchStepStatus::Cancelled);
    }
    if (! current()) {
        return failed(PrismMatchStepStatus::Stale);
    }

    if (stopped(cancelled)) {
        return failed(PrismMatchStepStatus::Cancelled);
    }
    if (! current()) {
        return failed(PrismMatchStepStatus::Stale);
    }
    return {
        PrismMatchStepStatus::Ready,
        {},
        request.candidateValue,
        before,
        after,
        applied.document
    };
}

PrismRenderAudio readPrismReference(
    const std::filesystem::path& stem,
    const std::function<bool()>& cancelled)
{
    PrismRenderAudio audio;
    juce::File file(stem.wstring().c_str());
    auto stream = file.createInputStream();
    std::unique_ptr<juce::AudioFormatReader> reader(
        stream == nullptr
            ? nullptr
            : juce::WavAudioFormat().createReaderFor(stream.release(), true));
    if (reader == nullptr || reader->sampleRate <= 0.0
        || reader->numChannels == 0 || reader->lengthInSamples <= 0) {
        audio.error = "PRISM cannot read the selected stem.";
        return audio;
    }
    const auto sourceRate = reader->sampleRate;
    const auto sourceFrames = reader->lengthInSamples;
    const auto frames = static_cast<std::size_t>(std::llround(
        static_cast<double>(sourceFrames) * kMatchSampleRate / sourceRate));
    if (frames == 0 || frames > prismMaximumMatchFrames) {
        audio.error = "The selected stem is longer than one clip.";
        return audio;
    }
    juce::AudioBuffer<float> input(
        2, static_cast<int>(sourceFrames));
    const auto channels = std::min(2, static_cast<int>(reader->numChannels));
    if (! reader->read(&input, 0, static_cast<int>(sourceFrames), 0,
                       true, channels > 1)) {
        audio.error = "PRISM cannot read the selected stem.";
        return audio;
    }
    if (channels == 1) {
        input.copyFrom(1, 0, input, 0, 0, static_cast<int>(sourceFrames));
    }
    if (stopped(cancelled)) {
        audio.error = "cancelled";
        return audio;
    }

    audio.sampleRate = static_cast<std::uint32_t>(kMatchSampleRate);
    audio.channels = 2;
    audio.frames = frames;
    audio.samples.assign(frames * 2, 0.0F);
    std::vector<float> channel(frames);
    for (int index = 0; index < 2; ++index) {
        if (sourceRate == kMatchSampleRate) {
            std::copy_n(input.getReadPointer(index),
                        std::min<std::size_t>(frames, static_cast<std::size_t>(sourceFrames)),
                        channel.begin());
        } else {
            juce::LagrangeInterpolator resampler;
            // The resampler can read a few frames past the input, so the
            // input keeps a short silent tail.
            std::vector<float> padded(
                static_cast<std::size_t>(sourceFrames) + 8, 0.0F);
            std::copy_n(input.getReadPointer(index),
                        static_cast<std::size_t>(sourceFrames), padded.begin());
            resampler.process(sourceRate / kMatchSampleRate, padded.data(),
                              channel.data(), static_cast<int>(frames));
        }
        for (std::size_t frame = 0; frame < frames; ++frame) {
            audio.samples[frame * 2 + static_cast<std::size_t>(index)] =
                channel[frame];
        }
    }
    return audio;
}

PrismRenderAudio renderPrismNotes(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled)
{
    PrismRenderAudio result;
    if (request.sampleRate == 0 || request.frames == 0) {
        result.error = "The PRISM render request is invalid.";
        return result;
    }
    auto compiled = host::compilePresetEngine(document, request.sampleRate);
    if (! compiled.ok()) {
        result.error = compiled.error;
        return result;
    }
    compiled.engine->prepare(request.sampleRate, kRenderBlockFrames);
    juce::AudioBuffer<float> buffer(2, kRenderBlockFrames);
    result.sampleRate = request.sampleRate;
    result.channels = 2;
    result.frames = request.frames;
    result.samples.resize(request.frames * 2);
    for (std::size_t start = 0; start < request.frames;
         start += kRenderBlockFrames) {
        if (stopped(cancelled)) {
            compiled.engine->release();
            return {{}, {}, {}, {}, "cancelled"};
        }
        const auto count = std::min(
            static_cast<std::size_t>(kRenderBlockFrames),
            request.frames - start);
        buffer.clear();
        juce::MidiBuffer midi;
        for (const auto& note : request.notes) {
            const auto on = static_cast<std::size_t>(
                std::llround(note.startSeconds * request.sampleRate));
            const auto off = static_cast<std::size_t>(
                std::llround(note.endSeconds * request.sampleRate));
            if (on >= start && on < start + count) {
                midi.addEvent(
                    juce::MidiMessage::noteOn(
                        kRenderChannel, note.midiNote, kRenderVelocity),
                    static_cast<int>(on - start));
            }
            if (off >= start && off < start + count) {
                midi.addEvent(
                    juce::MidiMessage::noteOff(kRenderChannel, note.midiNote),
                    static_cast<int>(off - start));
            }
        }
        compiled.engine->processBlock(buffer, midi);
        for (std::size_t frame = 0; frame < count; ++frame) {
            result.samples[(start + frame) * 2] =
                buffer.getSample(0, static_cast<int>(frame));
            result.samples[(start + frame) * 2 + 1] =
                buffer.getSample(1, static_cast<int>(frame));
        }
    }
    compiled.engine->release();
    return result;
}

PrismFieldMatchResult runPrismFieldMatch(
    const PrismFieldMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled)
{
    PrismFieldMatchResult result;
    const auto fail = [&result](PrismFieldMatchStatus status,
                                std::string error = {}) {
        result.status = status;
        result.error = std::move(error);
        result.candidateDocument = nullptr;
        return result;
    };
    if (stopped(cancelled)) {
        return fail(PrismFieldMatchStatus::Cancelled);
    }
    if (! current || ! current()) {
        return fail(PrismFieldMatchStatus::Stale);
    }
    const auto* spec = ui::findControl(request.fieldId);
    if (! request.document || ! renderer || spec == nullptr
        || ! spec->rangeKnown || spec->maximum <= spec->minimum
        || ! request.reference.ok()
        || request.reference.sampleRate != kMatchSampleRate
        || request.reference.frames > prismMaximumMatchFrames) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "The PRISM match inputs are invalid.");
    }
    const auto& parameters = request.document->parameters();
    const auto stored = std::find_if(
        parameters.begin(), parameters.end(),
        [&](const auto& parameter) { return parameter.id == request.fieldId; });
    if (stored == parameters.end()) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "This preset does not store " + request.fieldId + ".");
    }
    char* end = nullptr;
    const auto startValue = std::strtod(stored->value.value.c_str(), &end);
    if (end == stored->value.value.c_str() || ! std::isfinite(startValue)) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "This preset has no number for " + request.fieldId + ".");
    }
    result.startValue = startValue;
    result.value = startValue;

    for (std::size_t filter = 0; filter < 2; ++filter) {
        const auto prefix = "Filter " + std::to_string(filter + 1) + " ";
        if (request.fieldId.compare(0, prefix.size(), prefix) == 0
            && ! synth::runtimeFilterEnabled(*request.document, filter)) {
            result.status = PrismFieldMatchStatus::FieldInactive;
            return result;
        }
    }

    // The last note can end at most one frame before the reference ends, so
    // the render has the same length as the reference.
    const auto frames = request.reference.frames;
    const auto lastTime =
        static_cast<double>(frames - 1) / kMatchSampleRate;
    std::vector<PrismNote> notes;
    double endSeconds = 0.0;
    for (auto note : request.notes) {
        note.endSeconds = std::min(note.endSeconds, lastTime);
        if (note.midiNote < 0 || note.midiNote > 127
            || ! std::isfinite(note.startSeconds)
            || ! std::isfinite(note.endSeconds)
            || note.startSeconds < 0.0
            || note.endSeconds <= note.startSeconds) {
            continue;
        }
        endSeconds = std::max(endSeconds, note.endSeconds);
        notes.push_back(note);
    }
    if (notes.empty()) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "No detected note is inside the clip.");
    }
    const auto beforeTail = static_cast<std::size_t>(
        std::ceil(endSeconds * kMatchSampleRate));
    if (beforeTail > frames) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "No detected note is inside the clip.");
    }

    const PrismRenderRequest render {
        notes, 0, static_cast<std::uint32_t>(kMatchSampleRate), frames
    };
    const auto first = renderer(*request.document, render, cancelled);
    ++result.renders;
    if (stopped(cancelled)) {
        return fail(PrismFieldMatchStatus::Cancelled);
    }
    if (! current()) {
        return fail(PrismFieldMatchStatus::Stale);
    }
    if (! first.ok()) {
        return fail(PrismFieldMatchStatus::RenderFailed,
                    first.error.empty()
                        ? "The PRISM render of the preset is invalid."
                        : first.error);
    }
    result.before = scorePrismAudio(request.reference, first);
    if (! result.before.valid) {
        return fail(PrismFieldMatchStatus::RenderFailed,
                    "The PRISM score of the preset is invalid.");
    }
    result.after = result.before;

    auto best = request.document;
    const auto range = spec->maximum - spec->minimum;
    auto step = 0.2;
    std::size_t candidates = 0;
    while (step >= 0.05 && candidates < prismMaximumCandidateRenders) {
        std::optional<PrismMatchStepResult> chosen;
        for (const auto direction : {1.0, -1.0}) {
            if (candidates >= prismMaximumCandidateRenders) {
                break;
            }
            const auto value = std::clamp(
                result.value + direction * step * range,
                spec->minimum, spec->maximum);
            if (value == result.value) {
                continue;
            }
            PrismMatchStepRequest trial;
            trial.document = best;
            trial.reference = request.reference;
            trial.notes = notes;
            trial.fieldId = request.fieldId;
            trial.candidateValue = value;
            trial.minimumValue = spec->minimum;
            trial.maximumValue = spec->maximum;
            trial.beforeLoss = result.after.loss;
            trial.tailFrames = frames - beforeTail;
            trial.maximumFrames = frames;
            auto tried = runPrismMatchStep(trial, renderer, current, cancelled);
            ++candidates;
            ++result.renders;
            switch (tried.status) {
            case PrismMatchStepStatus::Cancelled:
                return fail(PrismFieldMatchStatus::Cancelled);
            case PrismMatchStepStatus::Stale:
                return fail(PrismFieldMatchStatus::Stale);
            case PrismMatchStepStatus::InvalidInput:
                return fail(PrismFieldMatchStatus::InvalidInput, tried.error);
            case PrismMatchStepStatus::RenderFailed:
                return fail(PrismFieldMatchStatus::RenderFailed, tried.error);
            case PrismMatchStepStatus::NoImprovement:
                break;
            case PrismMatchStepStatus::Ready:
                if (! chosen || tried.after.loss < chosen->after.loss) {
                    chosen = std::move(tried);
                }
                break;
            }
        }
        if (chosen) {
            best = chosen->candidateDocument;
            result.value = chosen->candidateValue;
            result.after = chosen->after;
        } else {
            step /= 2.0;
        }
    }
    if (best == request.document) {
        result.status = PrismFieldMatchStatus::NoImprovement;
        return result;
    }
    result.status = PrismFieldMatchStatus::Improved;
    result.candidateDocument = best;
    return result;
}

} // namespace solstice::app
