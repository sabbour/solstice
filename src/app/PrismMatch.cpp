#include "PrismMatch.h"

#include "LiveAudioEngine.h"
#include "Preset.h"
#include "RuntimePreset.h"
#ifndef SOLSTICE_PRISM_RENDER_ONLY
#include "schema/ControlCatalog.h"
#endif

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <map>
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
    if (stream == nullptr) {
        audio.error = "PRISM cannot read the selected stem. File open failed.";
        return audio;
    }
    std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(stream.release(), true));
    if (reader == nullptr) {
        audio.error = "PRISM cannot read the selected stem. WAV header is invalid.";
        return audio;
    }
    if (! std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0
        || reader->numChannels == 0 || reader->lengthInSamples <= 0) {
        audio.error = "PRISM cannot read the selected stem. WAV format is invalid.";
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
    // The JUCE read takes int frames, and the resampler keeps eight extra frames.
    if (sourceFrames > std::numeric_limits<int>::max() - 8) {
        audio.error = "PRISM cannot read the selected stem. WAV format is invalid.";
        return audio;
    }
    juce::AudioBuffer<float> input(
        2, static_cast<int>(sourceFrames));
    const auto channels = std::min(2, static_cast<int>(reader->numChannels));
    if (! reader->read(&input, 0, static_cast<int>(sourceFrames), 0,
                       true, channels > 1)) {
        audio.error = "PRISM cannot read the selected stem. Sample read failed.";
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

static PrismRenderAudio renderPrismNotesWithSeed(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::uint32_t seed,
    const std::function<bool()>& cancelled)
{
    PrismRenderAudio result;
    if (request.sampleRate == 0 || request.frames == 0) {
        result.error = "The PRISM render request is invalid.";
        return result;
    }
    auto compiled = host::compilePresetEngine(document, request.sampleRate, seed);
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
                        kRenderChannel, note.midiNote, request.velocity),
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

PrismRenderAudio renderPrismNotes(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled)
{
    return renderPrismNotesWithSeed(document, request, 0, cancelled);
}

PrismRenderAudio renderPrismNotesSeeded(
    const preset::PresetDocument& document,
    const PrismRenderRequest& request,
    const std::function<bool()>& cancelled)
{
    return renderPrismNotesWithSeed(document, request, request.seed, cancelled);
}

#ifndef SOLSTICE_PRISM_RENDER_ONLY
namespace {

struct FieldSearch {
    std::string id;
    const ui::ControlSpec* spec = nullptr;
    double start = 0.0;
};

const preset::ParameterRecord* storedField(
    const preset::PresetDocument& document, const std::string& fieldId)
{
    const auto& parameters = document.parameters();
    const auto found = std::find_if(
        parameters.begin(), parameters.end(),
        [&](const auto& parameter) { return parameter.id == fieldId; });
    return found == parameters.end() ? nullptr : &*found;
}

std::string missingFieldError(
    const preset::PresetDocument& document, const std::string& fieldId)
{
    return storedField(document, fieldId) == nullptr
        ? "This preset does not store " + fieldId + "."
        : "This preset has no number for " + fieldId + ".";
}

bool findField(const preset::PresetDocument& document,
               const std::string& fieldId,
               const bool editableOnly,
               FieldSearch& search)
{
    const auto* spec = ui::findControl(fieldId);
    if (spec == nullptr || ! spec->rangeKnown
        || spec->maximum <= spec->minimum
        || (editableOnly
            && spec->editability != ui::Editability::Editable)) {
        return false;
    }
    const auto* stored = storedField(document, fieldId);
    if (stored == nullptr) {
        return false;
    }
    if (editableOnly
        && ! preset::planParamValue(document, fieldId, stored->value.value)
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
}

// One clip of a match: its reference audio and the timed render of its notes.
struct MatchClip {
    const PrismRenderAudio* reference = nullptr;
    PrismRenderRequest render;
    std::size_t beforeTail = 0;
};

// Moves each note end inside the reference and drops invalid notes. The last
// note can end at most one frame before the reference ends, so the render has
// the same length as the reference. Returns false without a note inside.
bool prepareClip(const PrismRenderAudio& reference,
                 const std::vector<PrismNote>& input,
                 MatchClip& clip)
{
    const auto frames = reference.frames;
    const auto lastTime = static_cast<double>(frames - 1) / kMatchSampleRate;
    std::vector<PrismNote> notes;
    double endSeconds = 0.0;
    for (auto note : input) {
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
        return false;
    }
    const auto beforeTail = static_cast<std::size_t>(
        std::ceil(endSeconds * kMatchSampleRate));
    if (beforeTail > frames) {
        return false;
    }
    clip.reference = &reference;
    clip.render = {
        std::move(notes), 0, static_cast<std::uint32_t>(kMatchSampleRate),
        frames
    };
    clip.beforeTail = beforeTail;
    return true;
}

PrismAudioScore meanScore(const std::vector<PrismAudioScore>& clips)
{
    double loss = 0.0;
    for (const auto& clip : clips) {
        loss += clip.loss;
    }
    loss /= static_cast<double>(clips.size());
    return {true, loss, std::floor(100.0 / (1.0 + loss))};
}

// One document of a search with its value of the searched field, its mean
// score, and the score of each clip.
struct SweepPoint {
    std::shared_ptr<const preset::PresetDocument> document;
    double value = 0.0;
    PrismAudioScore score;
    std::vector<PrismAudioScore> clips;
};

// The bounded pattern search over one or more clips. Each trial renders every
// clip separately from the same candidate document, and the loss of a trial
// is the mean loss of the clips, so each clip has equal weight. The first
// failure stops the search and stays in failure.
class Searcher {
public:
    Searcher(std::vector<MatchClip> clips,
             const PrismCandidateRenderer& renderer,
             const std::function<bool()>& current,
             const std::function<bool()>& cancelled)
        : clips_(std::move(clips)),
          renderer_(renderer),
          current_(current),
          cancelled_(cancelled)
    {
    }

    std::size_t renders = 0;
    std::optional<std::pair<PrismFieldMatchStatus, std::string>> failure;

    // Renders and scores the starting document once for each clip.
    bool baseline(std::shared_ptr<const preset::PresetDocument> document,
                  SweepPoint& point)
    {
        point.document = std::move(document);
        point.clips.clear();
        for (const auto& clip : clips_) {
            const auto audio =
                renderer_(*point.document, clip.render, cancelled_);
            ++renders;
            if (stopped(cancelled_)) {
                return fail(PrismFieldMatchStatus::Cancelled);
            }
            if (! current_()) {
                return fail(PrismFieldMatchStatus::Stale);
            }
            if (! audio.ok()) {
                return fail(PrismFieldMatchStatus::RenderFailed,
                            audio.error.empty()
                                ? "The PRISM render of the preset is invalid."
                                : audio.error);
            }
            const auto score = scorePrismAudio(*clip.reference, audio);
            if (! score.valid) {
                return fail(PrismFieldMatchStatus::RenderFailed,
                            "The PRISM score of the preset is invalid.");
            }
            point.clips.push_back(score);
        }
        point.score = meanScore(point.clips);
        return true;
    }

    // One pattern search of one field from a document. It moves the field up
    // and down by 20, 10, and 5 percent of its range and keeps only strict
    // improvements of the mean loss.
    SweepPoint sweep(const FieldSearch& search,
                     SweepPoint from,
                     const std::size_t budget)
    {
        auto best = std::move(from);
        auto step = 0.2;
        std::size_t candidates = 0;
        // A step back after a move gives the earlier best again. The same
        // stored value gives the same document and score, so the sweep
        // reuses the earlier point and does not render it again. The point
        // still counts against the budget, so the search path stays the same.
        std::map<std::string, SweepPoint> tried {
            {rawValue(best.value), best}};
        while (step >= 0.05 && candidates < budget) {
            std::optional<SweepPoint> chosen;
            for (const auto direction : {1.0, -1.0}) {
                if (candidates >= budget) {
                    break;
                }
                const auto range = search.spec->maximum - search.spec->minimum;
                const auto value = std::clamp(
                    best.value + direction * step * range,
                    search.spec->minimum, search.spec->maximum);
                if (value == best.value) {
                    continue;
                }
                ++candidates;
                const auto key = rawValue(value);
                SweepPoint point;
                bool improved = false;
                if (const auto known = tried.find(key); known != tried.end()) {
                    point = known->second;
                    improved = point.score.loss < best.score.loss;
                } else {
                    improved = trial(*best.document, search.id, value,
                                     best.score.loss, point);
                    if (failure) {
                        return {};
                    }
                    tried.emplace(key, point);
                }
                if (improved
                    && (! chosen || point.score.loss < chosen->score.loss)) {
                    chosen = std::move(point);
                }
            }
            if (chosen) {
                best = std::move(*chosen);
            } else {
                step /= 2.0;
            }
        }
        return best;
    }

private:
    bool fail(const PrismFieldMatchStatus status, std::string error = {})
    {
        failure.emplace(status, std::move(error));
        return false;
    }

    // Applies one value, renders each clip, and returns true only for a
    // strictly lower mean loss than beforeLoss.
    bool trial(const preset::PresetDocument& document,
               const std::string& fieldId,
               const double value,
               const double beforeLoss,
               SweepPoint& point)
    {
        if (stopped(cancelled_)) {
            return fail(PrismFieldMatchStatus::Cancelled);
        }
        if (! current_()) {
            return fail(PrismFieldMatchStatus::Stale);
        }
        const auto planned =
            preset::planParamValue(document, fieldId, rawValue(value));
        if (! planned.valid()) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "The PRISM match field cannot be edited.");
        }
        const auto applied = preset::apply(document, planned.plan);
        if (! applied.valid()) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "The PRISM match candidate cannot be applied.");
        }
        point.document = applied.document;
        point.value = value;
        for (const auto& clip : clips_) {
            const auto audio =
                renderer_(*point.document, clip.render, cancelled_);
            ++renders;
            if (stopped(cancelled_)) {
                return fail(PrismFieldMatchStatus::Cancelled);
            }
            if (! current_()) {
                return fail(PrismFieldMatchStatus::Stale);
            }
            if (! audio.ok()) {
                return fail(PrismFieldMatchStatus::RenderFailed,
                            audio.error.empty()
                                ? "The PRISM candidate render is invalid."
                                : audio.error);
            }
            const auto score = scorePrismAudio(*clip.reference, audio);
            if (! score.valid) {
                return fail(PrismFieldMatchStatus::RenderFailed,
                            "The PRISM candidate score is invalid.");
            }
            point.clips.push_back(score);
        }
        point.score = meanScore(point.clips);
        if (point.score.loss >= beforeLoss) {
            return false;
        }
        if (stopped(cancelled_)) {
            return fail(PrismFieldMatchStatus::Cancelled);
        }
        if (! current_()) {
            return fail(PrismFieldMatchStatus::Stale);
        }
        return true;
    }

    std::vector<MatchClip> clips_;
    const PrismCandidateRenderer& renderer_;
    const std::function<bool()>& current_;
    const std::function<bool()>& cancelled_;
};

// The best candidate of a Cut and R match. changes is empty without a
// candidate. worseClip is the first clip that the lowest-loss candidate makes
// worse when no candidate passes, or -1.
struct CutReleaseOutcome {
    SweepPoint point;
    std::vector<PrismFieldChange> changes;
    int worseClip = -1;
};

// Searches Cut, then R from the best Cut, and then Cut again only if R
// improved. The Cut and R candidate never changes Source Level. A reference
// that differs only in level needs the single-field Level search, so an
// active Level competes from the starting document with half of the budget.
// A candidate passes only with a strictly lower mean loss and no clip with a
// higher loss than the starting document. The passing candidate with the
// lowest mean loss wins, and the Cut and R candidate wins a tie.
CutReleaseOutcome searchCutRelease(Searcher& searcher,
                                   const SweepPoint& starting,
                                   const FieldSearch* cutSearch,
                                   const FieldSearch* releaseSearch,
                                   const FieldSearch* levelSearch,
                                   const std::size_t levelBudget)
{
    CutReleaseOutcome outcome;
    // A pinned Cut or R stays at its starting value, so its search is left out.
    auto cut = starting;
    if (cutSearch != nullptr) {
        auto from = starting;
        from.value = cutSearch->start;
        cut = searcher.sweep(*cutSearch, from, prismMaximumCandidateRenders);
        if (searcher.failure) {
            return outcome;
        }
    }
    auto release = cut;
    if (releaseSearch != nullptr) {
        auto from = cut;
        from.value = releaseSearch->start;
        release =
            searcher.sweep(*releaseSearch, from, prismMaximumCandidateRenders);
        if (searcher.failure) {
            return outcome;
        }
    }
    auto last = release;
    auto cutValue = cut.value;
    // The best Cut depends on R, because a longer release adds filtered tail
    // energy. Search Cut again only when R changed.
    if (cutSearch != nullptr && releaseSearch != nullptr
        && release.score.loss < cut.score.loss) {
        auto from = release;
        from.value = cut.value;
        last = searcher.sweep(*cutSearch, from, prismMaximumCandidateRenders);
        if (searcher.failure) {
            return outcome;
        }
        cutValue = last.value;
    }
    std::vector<PrismFieldChange> changes;
    if (cutSearch != nullptr && cutValue != cutSearch->start) {
        changes.push_back({cutSearch->id, cutSearch->start, cutValue});
    }
    if (releaseSearch != nullptr && release.value != releaseSearch->start) {
        changes.push_back(
            {releaseSearch->id, releaseSearch->start, release.value});
    }

    struct Candidate {
        SweepPoint point;
        std::vector<PrismFieldChange> changes;
    };
    std::vector<Candidate> candidates;
    // A renderer that gives a lower loss for the same values gives no edit to
    // report, so that candidate counts as the starting document.
    if (! changes.empty()) {
        candidates.push_back({last, std::move(changes)});
    }
    if (levelSearch != nullptr) {
        auto levelFrom = starting;
        levelFrom.value = levelSearch->start;
        auto level = searcher.sweep(*levelSearch, levelFrom, levelBudget);
        if (searcher.failure) {
            return outcome;
        }
        if (level.value != levelSearch->start) {
            const PrismFieldChange change {
                levelSearch->id, levelSearch->start, level.value
            };
            candidates.push_back({std::move(level), {change}});
        }
    }

    const Candidate* best = nullptr;
    const Candidate* lowest = nullptr;
    for (const auto& candidate : candidates) {
        if (candidate.point.score.loss >= starting.score.loss) {
            continue;
        }
        if (lowest == nullptr
            || candidate.point.score.loss < lowest->point.score.loss) {
            lowest = &candidate;
        }
        bool worse = false;
        for (std::size_t index = 0; index < starting.clips.size(); ++index) {
            worse = worse
                || candidate.point.clips[index].loss
                    > starting.clips[index].loss;
        }
        if (! worse
            && (best == nullptr
                || candidate.point.score.loss < best->point.score.loss)) {
            best = &candidate;
        }
    }
    if (best != nullptr) {
        outcome.point = best->point;
        outcome.changes = best->changes;
    } else if (lowest != nullptr) {
        for (std::size_t index = 0; index < starting.clips.size(); ++index) {
            if (lowest->point.clips[index].loss > starting.clips[index].loss) {
                outcome.worseClip = static_cast<int>(index);
                break;
            }
        }
    }
    return outcome;
}

bool pinnedField(const std::vector<std::string>& pinned, const std::string& fieldId)
{
    return std::find(pinned.begin(), pinned.end(), fieldId) != pinned.end();
}

// The evidence that a clip set gives: the total note time of the weakest
// clip and the shortest time after the last note.
struct ChangeEvidence {
    double noteSeconds = 0.0;
    std::size_t tailFrames = 0;
};

ChangeEvidence clipEvidence(const MatchClip& clip)
{
    ChangeEvidence evidence;
    for (const auto& note : clip.render.notes) {
        evidence.noteSeconds += note.endSeconds - note.startSeconds;
    }
    evidence.tailFrames = clip.reference->frames - clip.beforeTail;
    return evidence;
}

// Gives each change its reason and its evidence label. The reason names the
// direction that scored closer to the reference.
void describeChanges(std::vector<PrismFieldChange>& changes,
                     const ChangeEvidence& evidence)
{
    const auto endsWith = [](const std::string& text, const std::string& end) {
        return text.size() >= end.size()
            && text.compare(text.size() - end.size(), end.size(), end) == 0;
    };
    const auto notesClear = evidence.noteSeconds >= prismClearNoteSeconds;
    for (auto& change : changes) {
        const auto up = change.value > change.startValue;
        if (change.fieldId == prismMatchFieldId) {
            change.reason = up
                ? "More highs bring the sound closer to the reference."
                : "Fewer highs bring the sound closer to the reference.";
            change.clear = notesClear;
        } else if (change.fieldId == prismReleaseFieldId) {
            change.reason = up
                ? "A longer release matches the sound after the notes end."
                : "A shorter release matches the sound after the notes end.";
            change.clear = evidence.tailFrames >= prismClearReleaseTailFrames;
        } else if (change.fieldId.compare(0, 7, "Source ") == 0
                   && endsWith(change.fieldId, " Level")) {
            change.reason = up
                ? "A higher level matches the loudness of the reference."
                : "A lower level matches the loudness of the reference.";
            change.clear = notesClear;
        } else {
            change.reason = "This value scores closer to the reference.";
            change.clear = false;
        }
    }
}

} // namespace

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
    const auto& document = *request.document;
    const auto combinedSearch = request.fieldId.empty();
    result.fieldId = combinedSearch
        ? prismMatchFieldId
        : request.fieldId;

    FieldSearch requestedSearch;
    std::vector<std::string> fieldIds;
    // A field that the user set stays out of the search.
    bool pinSkipped = false;
    const auto searchable = [&](const std::string& fieldId) {
        if (! pinnedField(request.pinned, fieldId)) {
            return true;
        }
        pinSkipped = true;
        return false;
    };
    const auto filterOn = synth::runtimeFilterEnabled(document, 0);
    if (combinedSearch) {
        if (filterOn && searchable(prismMatchFieldId)) {
            fieldIds.push_back(prismMatchFieldId);
        }
        const auto sourceField = activeSourceLevelField(document);
        if (! sourceField.empty() && searchable(sourceField)) {
            fieldIds.push_back(sourceField);
        }
    } else {
        const auto* requestedSpec = ui::findControl(request.fieldId);
        if (requestedSpec == nullptr || ! requestedSpec->rangeKnown
            || requestedSpec->maximum <= requestedSpec->minimum) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "The PRISM match inputs are invalid.");
        }
        if (! findField(document, request.fieldId, false, requestedSearch)) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        missingFieldError(document, request.fieldId));
        }
        result.startValue = requestedSearch.start;
        result.value = requestedSearch.start;
        bool active = true;
        for (std::size_t filter = 0; filter < 2; ++filter) {
            const auto prefix =
                "Filter " + std::to_string(filter + 1) + " ";
            if (request.fieldId.compare(0, prefix.size(), prefix) == 0) {
                active = synth::runtimeFilterEnabled(document, filter);
                break;
            }
        }
        if (request.fieldId.compare(0, 7, "Source ") == 0
            && activeSourceLevelField(document) != request.fieldId) {
            active = false;
        }
        if (active && searchable(request.fieldId)) {
            fieldIds.push_back(request.fieldId);
        }
    }

    std::vector<FieldSearch> searches;
    for (const auto& fieldId : fieldIds) {
        FieldSearch search;
        if (! combinedSearch && fieldId == request.fieldId) {
            search = requestedSearch;
        } else if (! findField(document, fieldId, true, search)) {
            if (combinedSearch && fieldId == prismMatchFieldId) {
                return fail(PrismFieldMatchStatus::InvalidInput,
                            missingFieldError(document, fieldId));
            }
            continue;
        }
        searches.push_back(std::move(search));
    }
    const auto cutFound = ! searches.empty()
        && searches.front().id == prismMatchFieldId;
    const auto cutPinned = combinedSearch && filterOn
        && pinnedField(request.pinned, prismMatchFieldId);
    FieldSearch releaseSearch;
    const auto releaseReady = combinedSearch && (cutFound || cutPinned)
        && searchable(prismReleaseFieldId)
        && findField(document, prismReleaseFieldId, true, releaseSearch);
    if (searches.empty() && ! releaseReady) {
        if (pinSkipped) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        prismAllPinnedError);
        }
        result.status = PrismFieldMatchStatus::FieldInactive;
        return result;
    }

    MatchClip clip;
    if (! prepareClip(request.reference, request.notes, clip)) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "No detected note is inside the clip.");
    }
    const auto frames = request.reference.frames;
    const auto beforeTail = clip.beforeTail;
    // A release changes only the sound after note-off. Without enough clip
    // after the last note, the reference has no evidence for R, so the match
    // keeps the single-field search.
    const auto releasePath = releaseReady
        && frames - beforeTail >= prismMinimumReleaseTailFrames;
    if (searches.empty() && ! releasePath) {
        return fail(PrismFieldMatchStatus::InvalidInput, prismAllPinnedError);
    }
    const auto evidence = clipEvidence(clip);
    result.render = clip.render;
    Searcher searcher({clip}, renderer, current, cancelled);
    const auto failed = [&] {
        result.renders = searcher.renders;
        return fail(searcher.failure->first, searcher.failure->second);
    };
    SweepPoint starting;
    if (! searcher.baseline(request.document, starting)) {
        return failed();
    }
    result.renders = searcher.renders;
    result.before = starting.score;
    result.after = result.before;

    if (releasePath) {
        const auto* cutSearch = cutFound ? &searches.front() : nullptr;
        const FieldSearch* levelSearch = nullptr;
        for (const auto& search : searches) {
            if (search.id != prismMatchFieldId) {
                levelSearch = &search;
            }
        }
        auto outcome = searchCutRelease(
            searcher, starting, cutSearch, &releaseSearch, levelSearch,
            prismMaximumCandidateRenders / 2);
        if (searcher.failure) {
            return failed();
        }
        result.renders = searcher.renders;
        if (outcome.changes.empty()) {
            const auto& first = cutSearch != nullptr ? *cutSearch : releaseSearch;
            result.fieldId = first.id;
            result.startValue = first.start;
            result.value = first.start;
            result.status = PrismFieldMatchStatus::NoImprovement;
            return result;
        }
        result.changes = std::move(outcome.changes);
        describeChanges(result.changes, evidence);
        result.fieldId = result.changes.front().fieldId;
        result.startValue = result.changes.front().startValue;
        result.value = result.changes.front().value;
        result.after = outcome.point.score;
        result.status = PrismFieldMatchStatus::Improved;
        result.candidateDocument = outcome.point.document;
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
        const auto searched = searcher.sweep(search, from, fieldBudget);
        if (searcher.failure) {
            return failed();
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
    result.renders = searcher.renders;
    if (! best) {
        const auto& firstField = searches.front();
        result.fieldId = firstField.id;
        result.startValue = firstField.start;
        result.value = firstField.start;
        result.status = PrismFieldMatchStatus::NoImprovement;
        return result;
    }
    result.changes.push_back({result.fieldId, result.startValue, result.value});
    describeChanges(result.changes, evidence);
    result.status = PrismFieldMatchStatus::Improved;
    result.candidateDocument = best;
    return result;
}

PrismPairMatchResult runPrismPairMatch(
    const PrismPairMatchRequest& request,
    const PrismCandidateRenderer& renderer,
    const std::function<bool()>& current,
    const std::function<bool()>& cancelled)
{
    PrismPairMatchResult result;
    result.fieldId = prismMatchFieldId;
    const auto fail = [&result](PrismFieldMatchStatus status,
                                std::string error = {}) {
        result.status = status;
        result.error = std::move(error);
        result.changes.clear();
        result.candidateDocument = nullptr;
        return result;
    };
    if (stopped(cancelled)) {
        return fail(PrismFieldMatchStatus::Cancelled);
    }
    if (! current || ! current()) {
        return fail(PrismFieldMatchStatus::Stale);
    }
    if (! request.document || ! renderer) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    "The PRISM match inputs are invalid.");
    }
    for (const auto& clip : request.clips) {
        if (! clip.reference.ok()
            || clip.reference.sampleRate != kMatchSampleRate
            || clip.reference.frames > prismMaximumMatchFrames) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "The PRISM match inputs are invalid.");
        }
    }
    const auto& document = *request.document;
    if (! synth::runtimeFilterEnabled(document, 0)) {
        result.status = PrismFieldMatchStatus::FieldInactive;
        return result;
    }
    FieldSearch cutSearch;
    if (! findField(document, prismMatchFieldId, true, cutSearch)) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    missingFieldError(document, prismMatchFieldId));
    }
    FieldSearch releaseSearch;
    if (! findField(document, prismReleaseFieldId, true, releaseSearch)) {
        return fail(PrismFieldMatchStatus::InvalidInput,
                    missingFieldError(document, prismReleaseFieldId));
    }
    result.startValue = cutSearch.start;
    result.value = cutSearch.start;

    std::vector<MatchClip> clips;
    for (std::size_t index = 0; index < request.clips.size(); ++index) {
        const auto& input = request.clips[index];
        const auto name = "Clip " + std::to_string(index + 1);
        MatchClip clip;
        if (! prepareClip(input.reference, input.notes, clip)) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        "No detected note is inside " + name + ".");
        }
        // Both clips need release evidence, because the pair searches Cut
        // and R together.
        if (input.reference.frames - clip.beforeTail
            < prismMinimumReleaseTailFrames) {
            return fail(PrismFieldMatchStatus::InvalidInput,
                        name + " ends less than 0.1 s after its last note. "
                        "Mark each clip with at least 0.1 s after the last "
                        "note, then match both clips again.");
        }
        result.render[index] = clip.render;
        clips.push_back(std::move(clip));
    }

    FieldSearch levelSearch;
    const auto levelField = activeSourceLevelField(document);
    const auto hasLevel = ! levelField.empty()
        && ! pinnedField(request.pinned, levelField)
        && findField(document, levelField, true, levelSearch);
    const auto cutFree = ! pinnedField(request.pinned, prismMatchFieldId);
    const auto releaseFree = ! pinnedField(request.pinned, prismReleaseFieldId);
    if (! cutFree && ! releaseFree && ! hasLevel) {
        return fail(PrismFieldMatchStatus::InvalidInput, prismAllPinnedError);
    }
    auto evidence = clipEvidence(clips.front());
    for (const auto& clip : clips) {
        const auto each = clipEvidence(clip);
        evidence.noteSeconds = std::min(evidence.noteSeconds, each.noteSeconds);
        evidence.tailFrames = std::min(evidence.tailFrames, each.tailFrames);
    }

    Searcher searcher(std::move(clips), renderer, current, cancelled);
    const auto failed = [&] {
        result.renders = searcher.renders;
        return fail(searcher.failure->first, searcher.failure->second);
    };
    SweepPoint starting;
    if (! searcher.baseline(request.document, starting)) {
        return failed();
    }
    result.before = starting.score;
    result.after = starting.score;
    for (std::size_t index = 0; index < result.clipBefore.size(); ++index) {
        result.clipBefore[index] = starting.clips[index];
        result.clipAfter[index] = starting.clips[index];
    }
    auto outcome = searchCutRelease(
        searcher, starting, cutFree ? &cutSearch : nullptr,
        releaseFree ? &releaseSearch : nullptr,
        hasLevel ? &levelSearch : nullptr,
        prismMaximumCandidateRenders / 2);
    if (searcher.failure) {
        return failed();
    }
    result.renders = searcher.renders;
    if (outcome.changes.empty()) {
        result.worseClip = outcome.worseClip;
        result.status = PrismFieldMatchStatus::NoImprovement;
        return result;
    }
    result.changes = std::move(outcome.changes);
    describeChanges(result.changes, evidence);
    result.fieldId = result.changes.front().fieldId;
    result.startValue = result.changes.front().startValue;
    result.value = result.changes.front().value;
    result.after = outcome.point.score;
    for (std::size_t index = 0; index < result.clipAfter.size(); ++index) {
        result.clipAfter[index] = outcome.point.clips[index];
    }
    result.status = PrismFieldMatchStatus::Improved;
    result.candidateDocument = outcome.point.document;
    return result;
}

#endif

} // namespace solstice::app
