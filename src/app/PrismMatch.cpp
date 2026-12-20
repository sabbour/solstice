#include "PrismMatch.h"

#include "Preset.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

namespace solstice::app {
namespace {

constexpr int kEnvelopeFrames = 512;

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
    return {status, std::move(error), 0.0, {}, {}, {}, {}, false};
}

struct CachedStep {
    std::string fieldId;
    std::string raw;
    double beforeLoss = 0.0;
    double afterLoss = 0.0;
};

std::string jsonText(const juce::var& value, const char* name)
{
    const auto child = value[name];
    return child.isString() ? child.toString().toStdString() : std::string {};
}

double jsonNumber(const juce::var& value, const char* name)
{
    return static_cast<double>(value[name]);
}

bool sameNumber(const double left, const double right)
{
    return left == right || std::abs(left - right)
        <= 1.0e-12 * std::max(1.0, std::max(std::abs(left), std::abs(right)));
}

std::optional<CachedStep> readCachedStep(
    const PrismCache& cache,
    const std::filesystem::path& path,
    const PrismMatchStepRequest& request,
    const std::string& expectedRaw)
{
    const auto read = cache.read(path);
    if (read.error) {
        return std::nullopt;
    }
    if (! read.found) {
        return std::nullopt;
    }
    std::string bytes;
    bytes.assign(reinterpret_cast<const char*>(read.bytes.data()), read.bytes.size());
    const auto value = juce::JSON::parse(juce::String::fromUTF8(
        bytes.data(), static_cast<int>(bytes.size())));
    if (value.getDynamicObject() == nullptr
        || static_cast<int>(value["schemaVersion"]) != 1
        || jsonText(value, "scoreVersion") != "v1"
        || static_cast<std::uint64_t>(
               static_cast<juce::int64>(value["revision"])) != request.revision
        || static_cast<std::uint32_t>(
               static_cast<juce::int64>(value["seed"])) != request.seed
        || jsonText(value, "fieldId") != request.fieldId
        || jsonText(value, "value") != expectedRaw) {
        return std::nullopt;
    }
    const auto beforeLoss = jsonNumber(value, "beforeLoss");
    const auto afterLoss = jsonNumber(value, "afterLoss");
    if (! std::isfinite(beforeLoss) || ! std::isfinite(afterLoss)
        || beforeLoss < 0.0 || afterLoss >= beforeLoss) {
        return std::nullopt;
    }
    return CachedStep {
        request.fieldId, expectedRaw, beforeLoss, afterLoss
    };
}

std::string cacheJson(
    const PrismMatchStepRequest& request,
    const std::string& value,
    const PrismAudioScore& after)
{
    juce::DynamicObject::Ptr output = new juce::DynamicObject();
    output->setProperty("schemaVersion", 1);
    output->setProperty("scoreVersion", "v1");
    output->setProperty(
        "revision", static_cast<juce::int64>(request.revision));
    output->setProperty("seed", static_cast<juce::int64>(request.seed));
    output->setProperty("fieldId", juce::String(request.fieldId));
    output->setProperty("value", juce::String(value));
    output->setProperty("beforeLoss", request.beforeLoss);
    output->setProperty("afterLoss", after.loss);
    return juce::JSON::toString(juce::var(output.get()), true).toStdString();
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
    PrismCache& cache,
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
        || request.cachePath.empty()
        || cache.root().empty()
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

    const auto cached =
        readCachedStep(cache, request.cachePath, request, raw);
    if (cached) {
        if (stopped(cancelled)) {
            return failed(PrismMatchStepStatus::Cancelled);
        }
        if (! current()) {
            return failed(PrismMatchStepStatus::Stale);
        }
        if (! sameNumber(cached->beforeLoss, request.beforeLoss)) {
            return failed(
                PrismMatchStepStatus::CacheFailed,
                "The cached PRISM match score has different inputs.");
        }
        return {
            PrismMatchStepStatus::Ready,
            {},
            request.candidateValue,
            {true, cached->beforeLoss,
             std::floor(100.0 / (1.0 + cached->beforeLoss))},
            {true, cached->afterLoss,
             std::floor(100.0 / (1.0 + cached->afterLoss))},
            applied.document,
            cache.root() / request.cachePath,
            true
        };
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
            {},
            {},
            false
        };
    }
    if (stopped(cancelled)) {
        return failed(PrismMatchStepStatus::Cancelled);
    }
    if (! current()) {
        return failed(PrismMatchStepStatus::Stale);
    }

    const auto written = cache.publish(
        request.cachePath,
        cacheJson(request, raw, after),
        [&] {
            return stopped(cancelled) || ! current();
        });
    if (written.state == PrismCacheWrite::Cancelled) {
        return failed(
            stopped(cancelled)
                ? PrismMatchStepStatus::Cancelled
                : PrismMatchStepStatus::Stale);
    }
    if (written.state != PrismCacheWrite::Published
        && written.state != PrismCacheWrite::Existing) {
        return failed(
            PrismMatchStepStatus::CacheFailed, written.error);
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
        applied.document,
        written.path,
        false
    };
}

} // namespace solstice::app
