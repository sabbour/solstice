#include "LiveAudioEngine.h"
#include "Preset.h"
#include "PrismJobRunner.h"
#include "PrismMatch.h"

#include <doctest/doctest.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace app = solstice::app;
namespace host = solstice::host;
namespace preset = solstice::preset;

std::shared_ptr<const preset::PresetDocument> parseFixture()
{
    const auto parsed = preset::parse(preset::emitInitMpe(
        "00000000000000000000000000006800"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> setValue(
    const std::shared_ptr<const preset::PresetDocument>& document,
    const std::string& field,
    const std::string& value)
{
    const auto planned = preset::planParamValue(*document, field, value);
    REQUIRE(planned.valid());
    const auto applied = preset::apply(*document, planned.plan);
    REQUIRE(applied.valid());
    return applied.document;
}

std::string value(
    const preset::PresetDocument& document,
    const std::string& field)
{
    const auto found = std::find_if(
        document.parameters().begin(),
        document.parameters().end(),
        [&](const auto& parameter) { return parameter.id == field; });
    return found == document.parameters().end()
        ? std::string {}
        : found->value.value;
}

std::shared_ptr<const preset::PresetDocument> proofDocument(double cutoff)
{
    auto document = parseFixture();
    document = setValue(document, "Filter 1 Enabled", "1.0");
    return setValue(
        document, "Filter 1 Cutoff", std::to_string(cutoff));
}

app::PrismRenderAudio renderNative(
    const preset::PresetDocument& document,
    const app::PrismRenderRequest& request,
    const std::function<bool()>& cancelled)
{
    auto compiled = host::compilePresetEngine(
        document, request.sampleRate, {}, {});
    if (! compiled.ok()) {
        return {{}, {}, {}, {}, compiled.error};
    }
    constexpr int blockFrames = 512;
    compiled.engine->prepare(request.sampleRate, blockFrames);
    juce::AudioBuffer<float> buffer(2, blockFrames);
    app::PrismRenderAudio result;
    result.sampleRate = request.sampleRate;
    result.channels = 2;
    result.frames = request.frames;
    result.samples.resize(request.frames * 2);
    const auto velocity = static_cast<juce::uint8>(
        64 + request.seed % 40U);
    for (std::size_t start = 0; start < request.frames; start += blockFrames) {
        if (cancelled && cancelled()) {
            compiled.engine->release();
            return {{}, {}, {}, {}, "cancelled"};
        }
        const auto count = std::min(
            static_cast<std::size_t>(blockFrames), request.frames - start);
        buffer.clear();
        juce::MidiBuffer midi;
        for (const auto& note : request.notes) {
            const auto on = static_cast<std::size_t>(
                std::llround(note.startSeconds * request.sampleRate));
            const auto off = static_cast<std::size_t>(
                std::llround(note.endSeconds * request.sampleRate));
            if (on >= start && on < start + count) {
                midi.addEvent(
                    juce::MidiMessage::noteOn(2, note.midiNote, velocity),
                    static_cast<int>(on - start));
            }
            if (off >= start && off < start + count) {
                midi.addEvent(
                    juce::MidiMessage::noteOff(2, note.midiNote),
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

app::PrismMatchStepRequest requestFor(
    const std::shared_ptr<const preset::PresetDocument>& starting,
    const app::PrismRenderAudio& reference,
    const double beforeLoss)
{
    return {
        7,
        starting,
        reference,
        {{0.10, 0.80, 60, 261.6256, 0.95F}},
        "Filter 1 Cutoff",
        0.45,
        0.0,
        1.0,
        beforeLoss,
        0x68U,
        12000,
        96000
    };
}

template <typename Predicate>
void waitUntil(Predicate predicate)
{
    const auto end = std::chrono::steady_clock::now()
        + std::chrono::seconds(30);
    while (! predicate()) {
        REQUIRE(std::chrono::steady_clock::now() < end);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

} // namespace

TEST_CASE("PRISM match proof renders one bounded improvement")
{
    const auto starting = proofDocument(0.25);
    const auto target = proofDocument(0.65);
    const auto notes = std::vector<app::PrismNote> {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const app::PrismRenderRequest renderRequest {
        notes, 0x68U, 48000, 50400
    };
    const auto reference = renderNative(*target, renderRequest, {});
    const auto first = renderNative(*starting, renderRequest, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);
    REQUIRE_MESSAGE(first.ok(), first.error);
    const auto before = app::scorePrismAudio(reference, first);
    REQUIRE(before.valid);

    auto request = requestFor(starting, reference, before.loss);
    std::atomic<std::uint64_t> revision {request.revision};
    std::optional<app::PrismMatchStepResult> result;
    std::mutex resultMutex;
    app::PrismJobRunner runner(4);
    const auto job = runner.submit(
        app::PrismJobClass::Heavy,
        [&](const app::PrismJobCancellation& cancellation) {
            auto completed = app::runPrismMatchStep(
                request,
                renderNative,
                [&] { return revision.load() == request.revision; },
                [&] { return cancellation.requested(); });
            std::lock_guard lock(resultMutex);
            result = std::move(completed);
        });
    REQUIRE(job != 0);
    waitUntil([&] {
        for (const auto& update : runner.drainUpdates(16)) {
            if (update.id == job
                && update.status == app::PrismJobStatus::Completed) {
                return true;
            }
        }
        return false;
    });

    std::lock_guard lock(resultMutex);
    REQUIRE(result.has_value());
    CHECK(result->status == app::PrismMatchStepStatus::Ready);
    REQUIRE(result->candidateDocument != nullptr);
    CHECK(result->after.valid);
    CHECK(result->after.loss < result->before.loss);
    CHECK(result->after.score > result->before.score);
    MESSAGE("cutoff 0.25 to " << result->candidateValue
            << ", loss " << result->before.loss
            << " to " << result->after.loss
            << ", score " << result->before.score
            << " to " << result->after.score);
    CHECK(result->candidateValue > 0.25);
    CHECK(std::abs(
              result->candidateValue - 0.65)
          < std::abs(0.25 - 0.65));
    CHECK(std::stod(value(
              *result->candidateDocument, "Filter 1 Cutoff"))
          == doctest::Approx(0.45).epsilon(1.0e-12));
}

TEST_CASE("PRISM match proof never reuses another render")
{
    auto starting = proofDocument(0.25);
    auto target = proofDocument(0.65);
    const app::PrismRenderRequest firstRender {
        {{0.10, 0.80, 60, 261.6256, 0.95F}},
        0x68U,
        48000,
        50400
    };
    const auto firstReference = renderNative(
        *target, firstRender, {});
    REQUIRE(firstReference.ok());
    auto firstRequest = requestFor(
        starting, firstReference, 4.0);

    starting = setValue(
        starting, "Amp Envelope Release", "0.5");
    target = setValue(
        target, "Amp Envelope Release", "0.5");
    const app::PrismRenderRequest secondRender {
        {{0.20, 0.80, 60, 261.6256, 0.95F}},
        0x68U,
        48000,
        50400
    };
    const auto secondReference = renderNative(
        *target, secondRender, {});
    REQUIRE(secondReference.ok());
    auto secondRequest = requestFor(
        starting, secondReference, 4.0);
    secondRequest.notes = secondRender.notes;

    std::size_t renders = 0;
    const auto render = [&](const preset::PresetDocument& document,
                            const app::PrismRenderRequest& input,
                            const std::function<bool()>& cancelled) {
        ++renders;
        return renderNative(document, input, cancelled);
    };
    const auto first = app::runPrismMatchStep(
        firstRequest, render, [] { return true; });
    const auto second = app::runPrismMatchStep(
        secondRequest, render, [] { return true; });
    REQUIRE(first.status == app::PrismMatchStepStatus::Ready);
    REQUIRE(second.status == app::PrismMatchStepStatus::Ready);
    CHECK(renders == 2);

    const auto secondCandidate = renderNative(
        *second.candidateDocument, secondRender, {});
    REQUIRE(secondCandidate.ok());
    const auto expected = app::scorePrismAudio(
        secondReference, secondCandidate);
    REQUIRE(expected.valid);
    CHECK(second.after.loss
          == doctest::Approx(expected.loss).epsilon(1.0e-12));
    CHECK(value(*second.candidateDocument, "Amp Envelope Release")
          == value(*starting, "Amp Envelope Release"));
}

TEST_CASE("PRISM match proof keeps no stale or cancelled candidate")
{
    const auto starting = proofDocument(0.25);
    const auto target = proofDocument(0.65);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const app::PrismRenderRequest renderRequest {
        notes, 0x68U, 48000, 50400
    };
    const auto reference = renderNative(*target, renderRequest, {});
    const auto first = renderNative(*starting, renderRequest, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);
    REQUIRE_MESSAGE(first.ok(), first.error);
    const auto before = app::scorePrismAudio(reference, first);
    REQUIRE(before.valid);

    {
        auto request = requestFor(starting, reference, before.loss);
        std::atomic<std::uint64_t> revision {request.revision};
        const auto stale = app::runPrismMatchStep(
            request,
            [&](const preset::PresetDocument& document,
                const app::PrismRenderRequest& render,
                const std::function<bool()>& cancel) {
                auto audio = renderNative(document, render, cancel);
                revision.store(request.revision + 1);
                return audio;
            },
            [&] { return revision.load() == request.revision; });
        CHECK(stale.status == app::PrismMatchStepStatus::Stale);
        CHECK(stale.candidateDocument == nullptr);
    }
    {
        auto request = requestFor(starting, reference, before.loss);
        bool cancelled = false;
        const auto stopped = app::runPrismMatchStep(
            request,
            [&](const preset::PresetDocument& document,
                const app::PrismRenderRequest& render,
                const std::function<bool()>& cancel) {
                auto audio = renderNative(document, render, cancel);
                cancelled = true;
                return audio;
            },
            [] { return true; },
            [&] { return cancelled; });
        CHECK(stopped.status == app::PrismMatchStepStatus::Cancelled);
        CHECK(stopped.candidateDocument == nullptr);
    }
}
