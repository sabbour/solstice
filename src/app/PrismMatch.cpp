#include "PrismMatch.h"

#include "LiveAudioEngine.h"
#include "Preset.h"
#include "RuntimePreset.h"
#include "schema/ControlCatalog.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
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
constexpr std::array<int, 3> kSpectrumOrders {9, 10, 11};
constexpr std::size_t kSpectralWindowsPerResolution = 4;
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

double spectralLoss(
    const PrismRenderAudio& reference,
    const PrismRenderAudio& candidate)
{
    double resolutionLoss = 0.0;
    for (const auto order : kSpectrumOrders) {
        const int size = 1 << order;
        const juce::dsp::FFT fft(order);
        std::array<std::vector<float>, 2> buffers;
        buffers[0].resize(static_cast<std::size_t>(size * 2));
        buffers[1].resize(static_cast<std::size_t>(size * 2));
        double windowLoss = 0.0;
        std::size_t windows = 0;
        const auto available = (reference.frames
                                + static_cast<std::size_t>(size) - 1)
            / static_cast<std::size_t>(size);
        const auto measured =
            std::min(available, kSpectralWindowsPerResolution);
        for (std::size_t windowIndex = 0; windowIndex < measured;
             ++windowIndex) {
            const auto sampledIndex = measured == 1
                ? 0
                : windowIndex * (available - 1) / (measured - 1);
            const auto start =
                sampledIndex * static_cast<std::size_t>(size);
            for (std::size_t channel = 0;
                 channel < reference.channels;
                 ++channel) {
                for (int index = 0; index < size; ++index) {
                    const auto frame = start + static_cast<std::size_t>(index);
                    const auto offset = frame * reference.channels + channel;
                    const auto hann = 0.5
                        - 0.5 * std::cos(
                            juce::MathConstants<double>::twoPi * index
                            / static_cast<double>(size - 1));
                    buffers[0][static_cast<std::size_t>(index)] =
                        frame < reference.frames
                            ? reference.samples[offset]
                                * static_cast<float>(hann)
                            : 0.0F;
                    buffers[1][static_cast<std::size_t>(index)] =
                        frame < candidate.frames
                            ? candidate.samples[offset]
                                * static_cast<float>(hann)
                            : 0.0F;
                }
                fft.performFrequencyOnlyForwardTransform(
                    buffers[0].data(), true);
                fft.performFrequencyOnlyForwardTransform(
                    buffers[1].data(), true);

                double difference = 0.0;
                double referencePower = 0.0;
                double candidatePower = 0.0;
                for (int bin = 0; bin <= size / 2; ++bin) {
                    const auto expected = static_cast<double>(
                        buffers[0][static_cast<std::size_t>(bin)]);
                    const auto actual = static_cast<double>(
                        buffers[1][static_cast<std::size_t>(bin)]);
                    const auto delta = expected - actual;
                    difference += delta * delta;
                    referencePower += expected * expected;
                    candidatePower += actual * actual;
                }
                const auto power = std::max(
                    {referencePower, candidatePower, 1.0e-20});
                windowLoss += std::sqrt(difference / power);
                ++windows;
            }
        }
        resolutionLoss += windows == 0 ? 0.0 : windowLoss / windows;
    }
    return resolutionLoss / kSpectrumOrders.size();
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

double parameterNumber(
    const preset::PresetDocument& document,
    const std::string& field,
    const double fallback = 0.0)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if(
        parameters.begin(), parameters.end(),
        [&](const auto& parameter) { return parameter.id == field; });
    if (found == parameters.end()) {
        return fallback;
    }
    char* end = nullptr;
    const auto value = std::strtod(found->value.value.c_str(), &end);
    return end != found->value.value.c_str() && *end == '\0'
            && std::isfinite(value)
        ? value
        : fallback;
}

bool sourceActive(
    const preset::PresetDocument& document,
    const std::size_t index,
    const bool soloActive)
{
    const auto prefix = "Source " + std::to_string(index + 1) + " ";
    const auto enabled = parameterNumber(document, prefix + "Enabled") > 0.5;
    const auto muted = parameterNumber(document, prefix + "Mute") > 0.5;
    const auto solo = parameterNumber(document, prefix + "Solo") > 0.5;
    return enabled && ! muted && (! soloActive || solo);
}

std::string activeSourceLevelField(
    const preset::PresetDocument& document)
{
    bool soloActive = false;
    for (std::size_t index = 0; index < 6; ++index) {
        const auto prefix = "Source " + std::to_string(index + 1) + " ";
        if (parameterNumber(document, prefix + "Enabled") > 0.5
            && parameterNumber(document, prefix + "Mute") <= 0.5
            && parameterNumber(document, prefix + "Solo") > 0.5) {
            soloActive = true;
            break;
        }
    }
    for (std::size_t index = 0; index < 6; ++index) {
        if (sourceActive(document, index, soloActive)) {
            return "Source " + std::to_string(index + 1) + " Level";
        }
    }
    return {};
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

    double envelopeDifference = 0.0;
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
        envelopeDifference += std::abs(expectedRms - actualRms)
            / std::max({expectedRms, actualRms, 1.0e-8});
        ++windows;
    }
    const auto envelopeLoss = windows == 0
        ? 0.0
        : envelopeDifference / static_cast<double>(windows);
    const auto loss = 0.75 * spectralLoss(reference, candidate)
        + 0.25 * envelopeLoss;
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
    if (! request.document || ! renderer
        || ! request.reference.ok()
        || request.reference.sampleRate != kMatchSampleRate
        || request.reference.frames > prismMaximumMatchFrames) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "The PRISM match inputs are invalid.");
    }
    const auto combinedSearch = request.fieldId.empty();
    result.fieldId = combinedSearch
        ? prismMatchFieldId
        : request.fieldId;

    const auto& parameters = request.document->parameters();
    struct FieldSearch {
        std::string id;
        const ui::ControlSpec* spec = nullptr;
        double start = 0.0;
    };
    const auto validField = [&](const std::string& fieldId,
                                const bool editableOnly,
                                FieldSearch& search) {
        const auto* spec = ui::findControl(fieldId);
        if (spec == nullptr || ! spec->rangeKnown
            || spec->maximum <= spec->minimum
            || (editableOnly
                && spec->editability != ui::Editability::Editable)) {
            return false;
        }
        const auto stored = std::find_if(
            parameters.begin(), parameters.end(),
            [&](const auto& parameter) { return parameter.id == fieldId; });
        if (stored == parameters.end()) {
            return false;
        }
        if (editableOnly
            && ! preset::planParamValue(
                    *request.document, fieldId, stored->value.value)
                    .valid()) {
            return false;
        }
        char* end = nullptr;
        const auto value = std::strtod(stored->value.value.c_str(), &end);
        if (end == stored->value.value.c_str() || *end != '\0'
            || ! std::isfinite(value)) {
            return false;
        }
        search = {fieldId, spec, value};
        return true;
    };
    FieldSearch requestedSearch;
    std::vector<std::string> fieldIds;
    if (combinedSearch) {
        if (synth::runtimeFilterEnabled(*request.document, 0)) {
            fieldIds.push_back(prismMatchFieldId);
        }
        const auto sourceField = activeSourceLevelField(*request.document);
        if (! sourceField.empty()) {
            fieldIds.push_back(sourceField);
        }
    } else {
        const auto* requestedSpec = ui::findControl(request.fieldId);
        if (requestedSpec == nullptr || ! requestedSpec->rangeKnown
            || requestedSpec->maximum <= requestedSpec->minimum) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "The PRISM match inputs are invalid.");
        }
        if (! validField(request.fieldId, false, requestedSearch)) {
            const auto stored = std::find_if(
                parameters.begin(), parameters.end(),
                [&](const auto& parameter) {
                    return parameter.id == request.fieldId;
                });
            return fail(
                PrismFieldMatchStatus::InvalidInput,
                stored == parameters.end()
                    ? "This preset does not store " + request.fieldId + "."
                    : "This preset has no number for "
                        + request.fieldId + ".");
        }
        result.startValue = requestedSearch.start;
        result.value = requestedSearch.start;
        bool active = true;
        for (std::size_t filter = 0; filter < 2; ++filter) {
            const auto prefix =
                "Filter " + std::to_string(filter + 1) + " ";
            if (request.fieldId.compare(0, prefix.size(), prefix) == 0) {
                active =
                    synth::runtimeFilterEnabled(*request.document, filter);
                break;
            }
        }
        if (request.fieldId.compare(0, 7, "Source ") == 0
            && activeSourceLevelField(*request.document)
                != request.fieldId) {
            active = false;
        }
        if (active) {
            fieldIds.push_back(request.fieldId);
        }
    }

    std::vector<FieldSearch> searches;
    for (const auto& fieldId : fieldIds) {
        FieldSearch search;
        if (! combinedSearch && fieldId == request.fieldId) {
            search = requestedSearch;
        } else if (! validField(fieldId, true, search)) {
            if (combinedSearch && fieldId == prismMatchFieldId) {
                const auto stored = std::find_if(
                    parameters.begin(), parameters.end(),
                    [&](const auto& parameter) {
                        return parameter.id == fieldId;
                    });
                return fail(
                    PrismFieldMatchStatus::InvalidInput,
                    stored == parameters.end()
                        ? "This preset does not store " + fieldId + "."
                        : "This preset has no number for " + fieldId + ".");
            }
            continue;
        }
        searches.push_back(std::move(search));
    }
    if (searches.empty()) {
        result.status = PrismFieldMatchStatus::FieldInactive;
        return result;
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
    result.render = render;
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

    // One pattern search of one field from a document. It moves the field up
    // and down by 20, 10, and 5 percent of its range and keeps only strict
    // improvements. A failed trial sets failure and ends the search.
    struct FieldSweep {
        std::shared_ptr<const preset::PresetDocument> document;
        double value = 0.0;
        PrismAudioScore score;
    };
    std::optional<PrismFieldMatchResult> failure;
    const auto sweep = [&](const FieldSearch& search,
                           FieldSweep from,
                           const std::size_t fieldBudget) {
        auto fieldBest = from.document;
        auto fieldValue = from.value;
        auto fieldScore = from.score;
        auto step = 0.2;
        std::size_t candidates = 0;
        while (step >= 0.05 && candidates < fieldBudget) {
            std::optional<PrismMatchStepResult> chosen;
            for (const auto direction : {1.0, -1.0}) {
                if (candidates >= fieldBudget) {
                    break;
                }
                const auto range = search.spec->maximum
                    - search.spec->minimum;
                const auto value = std::clamp(
                    fieldValue + direction * step * range,
                    search.spec->minimum, search.spec->maximum);
                if (value == fieldValue) {
                    continue;
                }
                PrismMatchStepRequest trial;
                trial.document = fieldBest;
                trial.reference = request.reference;
                trial.notes = notes;
                trial.fieldId = search.id;
                trial.candidateValue = value;
                trial.minimumValue = search.spec->minimum;
                trial.maximumValue = search.spec->maximum;
                trial.beforeLoss = fieldScore.loss;
                trial.tailFrames = frames - beforeTail;
                trial.maximumFrames = frames;
                auto tried = runPrismMatchStep(
                    trial, renderer, current, cancelled);
                ++candidates;
                ++result.renders;
                switch (tried.status) {
                case PrismMatchStepStatus::Cancelled:
                    failure = fail(PrismFieldMatchStatus::Cancelled);
                    return FieldSweep {};
                case PrismMatchStepStatus::Stale:
                    failure = fail(PrismFieldMatchStatus::Stale);
                    return FieldSweep {};
                case PrismMatchStepStatus::InvalidInput:
                    failure = fail(
                        PrismFieldMatchStatus::InvalidInput, tried.error);
                    return FieldSweep {};
                case PrismMatchStepStatus::RenderFailed:
                    failure = fail(
                        PrismFieldMatchStatus::RenderFailed, tried.error);
                    return FieldSweep {};
                case PrismMatchStepStatus::NoImprovement:
                    break;
                case PrismMatchStepStatus::Ready:
                    if (! chosen
                        || tried.after.loss < chosen->after.loss) {
                        chosen = std::move(tried);
                    }
                    break;
                }
            }
            if (chosen) {
                fieldBest = chosen->candidateDocument;
                fieldValue = chosen->candidateValue;
                fieldScore = chosen->after;
            } else {
                step /= 2.0;
            }
        }
        return FieldSweep {fieldBest, fieldValue, fieldScore};
    };
    const FieldSweep starting {request.document, 0.0, result.before};

    // A release changes only the sound after note-off. Without enough clip
    // after the last note, the reference has no evidence for R, so the match
    // keeps the single-field search.
    FieldSearch releaseSearch;
    const auto releasePath = combinedSearch
        && searches.front().id == prismMatchFieldId
        && frames - beforeTail >= prismMinimumReleaseTailFrames
        && validField(prismReleaseFieldId, true, releaseSearch);
    if (releasePath) {
        const auto& cutSearch = searches.front();
        auto from = starting;
        from.value = cutSearch.start;
        auto cut = sweep(cutSearch, from, prismMaximumCandidateRenders);
        if (failure) {
            return *failure;
        }
        from = cut;
        from.value = releaseSearch.start;
        auto release =
            sweep(releaseSearch, from, prismMaximumCandidateRenders);
        if (failure) {
            return *failure;
        }
        auto last = release;
        auto cutValue = cut.value;
        // The best Cut depends on R, because a longer release adds filtered
        // tail energy. Search Cut again only when R changed.
        if (release.score.loss < cut.score.loss) {
            from = release;
            from.value = cut.value;
            auto refined =
                sweep(cutSearch, from, prismMaximumCandidateRenders);
            if (failure) {
                return *failure;
            }
            last = refined;
            cutValue = refined.value;
        }
        std::vector<PrismFieldChange> changes;
        if (cutValue != cutSearch.start) {
            changes.push_back({cutSearch.id, cutSearch.start, cutValue});
        }
        if (release.value != releaseSearch.start) {
            changes.push_back(
                {releaseSearch.id, releaseSearch.start, release.value});
        }
        // The Cut and R candidate never changes Source Level. A reference
        // that differs only in level needs the single-field Level search, so
        // it competes from the starting document with its old budget.
        auto bestChanges = std::move(changes);
        // A renderer that gives a lower loss for the same values gives no
        // edit to report, so that candidate counts as the starting document.
        auto bestSweep = bestChanges.empty() ? starting : last;
        if (searches.size() > 1) {
            const auto& levelSearch = searches[1];
            auto levelFrom = starting;
            levelFrom.value = levelSearch.start;
            const auto level = sweep(
                levelSearch, levelFrom,
                prismMaximumCandidateRenders / searches.size());
            if (failure) {
                return *failure;
            }
            if (level.score.loss < bestSweep.score.loss
                && level.value != levelSearch.start) {
                bestSweep = level;
                bestChanges = {
                    {levelSearch.id, levelSearch.start, level.value}};
            }
        }
        if (bestSweep.score.loss >= result.before.loss
            || bestChanges.empty()) {
            result.fieldId = cutSearch.id;
            result.startValue = cutSearch.start;
            result.value = cutSearch.start;
            result.status = PrismFieldMatchStatus::NoImprovement;
            return result;
        }
        result.changes = std::move(bestChanges);
        result.fieldId = result.changes.front().fieldId;
        result.startValue = result.changes.front().startValue;
        result.value = result.changes.front().value;
        result.after = bestSweep.score;
        result.status = PrismFieldMatchStatus::Improved;
        result.candidateDocument = bestSweep.document;
        return result;
    }

    std::shared_ptr<const preset::PresetDocument> best;
    auto bestLoss = result.before.loss;
    for (std::size_t searchIndex = 0; searchIndex < searches.size();
         ++searchIndex) {
        const auto& search = searches[searchIndex];
        const auto fieldBudget =
            prismMaximumCandidateRenders / searches.size()
            + (searchIndex
                   < prismMaximumCandidateRenders % searches.size()
               ? 1U
               : 0U);
        auto from = starting;
        from.value = search.start;
        const auto searched = sweep(search, from, fieldBudget);
        if (failure) {
            return *failure;
        }
        if (searched.score.loss < bestLoss
            && searched.value != search.start) {
            best = searched.document;
            bestLoss = searched.score.loss;
            result.fieldId = search.id;
            result.startValue = search.start;
            result.value = searched.value;
            result.after = searched.score;
        }
    }
    if (! best) {
        const auto& firstField = searches.front();
        result.fieldId = firstField.id;
        result.startValue = firstField.start;
        result.value = firstField.start;
        result.status = PrismFieldMatchStatus::NoImprovement;
        return result;
    }
    result.changes.push_back({result.fieldId, result.startValue, result.value});
    result.status = PrismFieldMatchStatus::Improved;
    result.candidateDocument = best;
    return result;
}

} // namespace solstice::app
