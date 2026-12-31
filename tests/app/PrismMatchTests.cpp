#include "Preset.h"
#include "PrismAudition.h"
#include "PrismJobRunner.h"
#include "PrismJointMatch.h"
#include "PrismMatch.h"
#include "PrismRefinement.h"
#include "RuntimePreset.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace app = solstice::app;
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

std::shared_ptr<const preset::PresetDocument> proofDocument(
    double cutoff, double release)
{
    return setValue(
        proofDocument(cutoff), "Amp Envelope Release",
        std::to_string(release));
}

double cutoffHz(const double raw)
{
    return 20.0 * std::pow(750.0, raw);
}

double releaseSeconds(const double raw)
{
    return 0.005 + 31.995 * raw * raw;
}

std::vector<std::string> changedFields(
    const preset::PresetDocument& before,
    const preset::PresetDocument& after)
{
    std::vector<std::string> fields;
    for (const auto& parameter : before.parameters()) {
        if (value(before, parameter.id) != value(after, parameter.id)) {
            fields.push_back(parameter.id);
        }
    }
    return fields;
}

std::shared_ptr<const preset::PresetDocument> levelDocument(double level)
{
    auto document = parseFixture();
    return setValue(document, "Source 1 Level", std::to_string(level));
}

std::shared_ptr<const preset::PresetDocument> withoutSources()
{
    auto document = parseFixture();
    for (std::size_t index = 1; index <= 6; ++index) {
        document = setValue(
            document,
            "Source " + std::to_string(index) + " Enabled",
            "0.0");
    }
    return document;
}

std::shared_ptr<const preset::PresetDocument> withoutLevel(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    const auto bytes = *document->bytes();
    const auto field = bytes.find(
        "<PARAM id=\"Source 1 Level\"");
    REQUIRE(field != std::string::npos);
    auto start = bytes.rfind('\n', field);
    if (start == std::string::npos) {
        start = 0;
    } else {
        ++start;
    }
    auto end = bytes.find('\n', field);
    REQUIRE(end != std::string::npos);
    auto partial = bytes;
    partial.erase(start, end - start + 1);
    const auto parsed = preset::parse(std::move(partial));
    REQUIRE(parsed.document != nullptr);
    return parsed.document;
}

std::shared_ptr<const preset::PresetDocument> withoutCutoff(
    const std::shared_ptr<const preset::PresetDocument>& document)
{
    const auto bytes = *document->bytes();
    const auto field = bytes.find(
        "<PARAM id=\"Filter 1 Cutoff\"");
    REQUIRE(field != std::string::npos);
    auto start = bytes.rfind('\n', field);
    start = start == std::string::npos ? 0 : start + 1;
    const auto end = bytes.find('\n', field);
    REQUIRE(end != std::string::npos);
    auto partial = bytes;
    partial.erase(start, end - start + 1);
    const auto parsed = preset::parse(std::move(partial));
    REQUIRE(parsed.document != nullptr);
    return parsed.document;
}

app::PrismRenderAudio renderNative(
    const preset::PresetDocument& document,
    const app::PrismRenderRequest& request,
    const std::function<bool()>& cancelled)
{
    return app::renderPrismNotes(document, request, cancelled);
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

app::PrismRenderAudio spectralAudio(
    const std::size_t frames,
    const std::function<float(std::size_t, std::size_t)>& sample = {})
{
    app::PrismRenderAudio audio {
        48000, 2, frames, std::vector<float>(frames * 2), {}
    };
    if (sample) {
        for (std::size_t frame = 0; frame < frames; ++frame) {
            for (std::size_t channel = 0; channel < 2; ++channel)
                audio.samples[frame * 2 + channel] = sample(frame, channel);
        }
    }
    return audio;
}

float spectralTone(const std::size_t frame, const double hz)
{
    return static_cast<float>(0.25 * std::sin(
        juce::MathConstants<double>::twoPi * static_cast<double>(frame) * hz / 48000.0));
}

double refinementLoss(const app::PrismRenderAudio& reference, const app::PrismRenderAudio& candidate)
{
    const auto score = app::scorePrismRefinementAudio(reference, candidate);
    REQUIRE(score.valid);
    return score.loss;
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

TEST_CASE("PRISM full-clip score handles silence, identity and invalid inputs")
{
    const auto silence = spectralAudio(4097);
    const auto exact = app::scorePrismFullClip(silence, silence);
    REQUIRE(exact.valid);
    CHECK(exact.loss == doctest::Approx(0.0));
    CHECK(exact.score == 100.0);

    const auto sound = spectralAudio(4097, [](const auto frame, const auto) {
        return spectralTone(frame, 1000.0);
    });
    const auto difference = app::scorePrismFullClip(silence, sound);
    REQUIRE(difference.valid);
    CHECK(std::isfinite(difference.loss));
    CHECK(difference.loss > 0.0);
    CHECK(difference.score < 100.0);
    const auto reversed = app::scorePrismFullClip(sound, silence);
    REQUIRE(reversed.valid);
    CHECK(reversed.loss == doctest::Approx(difference.loss));

    auto invalid = sound;
    invalid.samples[17] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(app::scorePrismFullClip(sound, invalid).valid);
    invalid = sound;
    invalid.samples[17] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(app::scorePrismFullClip(invalid, sound).valid);
    invalid = sound;
    invalid.sampleRate = 44100;
    CHECK_FALSE(app::scorePrismFullClip(sound, invalid).valid);
    invalid = sound;
    invalid.channels = 1;
    invalid.frames *= 2;
    CHECK_FALSE(app::scorePrismFullClip(sound, invalid).valid);
    CHECK_FALSE(app::scorePrismFullClip(sound, spectralAudio(4096)).valid);
    CHECK_FALSE(app::scorePrismFullClip(spectralAudio(0), spectralAudio(0)).valid);
}

TEST_CASE("PRISM full-clip score covers short tails and all three resolutions")
{
    constexpr std::size_t frames = 4 * 48000;
    const auto reference = spectralAudio(frames, [](const auto frame, const auto) {
        return spectralTone(frame, 750.0);
    });
    auto candidate = reference;
    for (std::size_t frame = frames - 17; frame < frames; ++frame) {
        candidate.samples[frame * 2] = spectralTone(frame, 3000.0);
        candidate.samples[frame * 2 + 1] = candidate.samples[frame * 2];
    }
    const auto tail = app::scorePrismFullClip(reference, candidate);
    REQUIRE(tail.valid);
    CHECK(tail.loss > 0.0);

    candidate = reference;
    for (std::size_t frame = frames / 2; frame < frames / 2 + 17; ++frame) {
        candidate.samples[frame * 2] = spectralTone(frame, 3000.0);
        candidate.samples[frame * 2 + 1] = candidate.samples[frame * 2];
    }
    const auto middle = app::scorePrismFullClip(reference, candidate);
    REQUIRE(middle.valid);
    CHECK(middle.loss > 0.0);

    auto single = spectralAudio(1);
    single.samples[0] = 0.25F;
    single.samples[1] = 0.25F;
    const auto shortTail = app::scorePrismFullClip(spectralAudio(1), single);
    REQUIRE(shortTail.valid);
    CHECK(shortTail.loss > 0.0);
    CHECK(std::isfinite(shortTail.loss));

    const auto shortReference = spectralAudio(513, [](const auto frame, const auto) {
        return spectralTone(frame, 750.0);
    });
    auto shortCandidate = shortReference;
    shortCandidate.samples[(513 - 1) * 2] = 0.25F;
    shortCandidate.samples[(513 - 1) * 2 + 1] = 0.25F;
    const auto shortDifference = app::scorePrismFullClip(shortReference, shortCandidate);
    REQUIRE(shortDifference.valid);
    CHECK(shortDifference.loss > 0.0);
}

TEST_CASE("PRISM full-clip score distinguishes stereo mid and side and gain and onset")
{
    const auto reference = spectralAudio(4096, [](const auto frame, const auto channel) {
        return spectralTone(frame, channel == 0 ? 750.0 : 1500.0);
    });
    auto swapped = reference;
    for (std::size_t frame = 0; frame < reference.frames; ++frame)
        std::swap(swapped.samples[frame * 2], swapped.samples[frame * 2 + 1]);
    const auto stereo = app::scorePrismFullClip(reference, swapped);
    REQUIRE(stereo.valid);
    CHECK(stereo.loss > 0.0);
    const auto same = app::scorePrismFullClip(reference, reference);
    REQUIRE(same.valid);
    CHECK(same.loss == doctest::Approx(0.0));

    const auto mono = spectralAudio(4096, [](const auto frame, const auto) {
        return spectralTone(frame, 750.0);
    });
    auto opposite = mono;
    for (std::size_t frame = 0; frame < opposite.frames; ++frame)
        opposite.samples[frame * 2 + 1] = -opposite.samples[frame * 2 + 1];
    const auto side = app::scorePrismFullClip(mono, opposite);
    REQUIRE(side.valid);
    CHECK(side.loss > 0.0);

    auto gain = mono;
    for (auto& sample : gain.samples)
        sample *= 0.5F;
    const auto gainLoss = app::scorePrismFullClip(mono, gain);
    REQUIRE(gainLoss.valid);
    CHECK(gainLoss.loss > 0.0);

    auto onset = spectralAudio(4096);
    for (std::size_t frame = 240; frame < onset.frames; ++frame) {
        onset.samples[frame * 2] = mono.samples[(frame - 240) * 2];
        onset.samples[frame * 2 + 1] = mono.samples[(frame - 240) * 2 + 1];
    }
    const auto onsetLoss = app::scorePrismFullClip(mono, onset);
    REQUIRE(onsetLoss.valid);
    CHECK(onsetLoss.loss > 0.0);
}

TEST_CASE("PRISM full-clip score gives a loud attack more weight than a quiet tail")
{
    const auto sound = [](double attack, double tail) {
        return spectralAudio(24000, [=](const auto frame, const auto) {
            return frame < 6000 ? spectralTone(frame, attack) : 0.25F * spectralTone(frame, tail);
        });
    };
    const auto reference = sound(375.0, 375.0);
    const auto wrongAttack = app::scorePrismFullClip(reference, sound(750.0, 375.0));
    const auto wrongTail = app::scorePrismFullClip(reference, sound(375.0, 750.0));
    REQUIRE(wrongAttack.valid);
    REQUIRE(wrongTail.valid);
    CHECK(wrongTail.loss < wrongAttack.loss);
}

TEST_CASE("PRISM refinement fits stereo level across polarity changes within the gain limits")
{
    const auto reference = spectralAudio(12000, [](const auto frame, const auto channel) {
        return spectralTone(frame, channel == 0 ? 375.0 : 562.5);
    });
    for (const auto gain : {-0.5F, 2.0F, -0.0625F, 16.0F}) {
        auto candidate = reference;
        for (auto& sample : candidate.samples)
            sample *= gain;
        const auto result = app::scorePrismRefinementAudio(reference, candidate);
        REQUIRE(result.valid);
        if (std::abs(gain) < 0.25F || std::abs(gain) > 4.0F)
            CHECK(result.loss > 0.0);
        else
            CHECK(result.loss == doctest::Approx(0.0));
    }
}

TEST_CASE("PRISM refinement ranks articulated notes above a matching noise floor")
{
    std::minstd_rand random(63);
    const auto noise = spectralAudio(24000, [&](const auto, const auto) {
        return static_cast<float>(random()) / static_cast<float>(random.max()) - 0.5F;
    });
    auto clean = noise, reference = noise, octave = noise, bright = noise, sustained = noise, hiss = noise;
    for (std::size_t i = 0; i < noise.samples.size(); ++i) {
        const auto frame = i / 2;
        const auto hz = 375.0 * (1.0 + 0.5 * static_cast<double>((frame / 6000) % 3));
        const auto envelope = static_cast<float>(std::exp(-static_cast<double>(frame % 6000) / 2200.0));
        const auto floor = 0.00005F * noise.samples[i];
        const auto harmonic = envelope * spectralTone(frame, hz * 2.0);
        clean.samples[i] = envelope * spectralTone(frame, hz);
        reference.samples[i] = clean.samples[i] + floor;
        octave.samples[i] = harmonic + floor;
        bright.samples[i] = reference.samples[i] + 0.15F * harmonic;
        sustained.samples[i] = spectralTone(frame, hz) + floor;
        hiss.samples[i] = 0.5F * envelope * noise.samples[i];
    }
    auto late = clean;
    std::rotate(late.samples.begin(), late.samples.begin() + 3000 * 2, late.samples.end());
    const auto closest = app::scorePrismRefinementAudio(reference, clean);
    REQUIRE(closest.valid);
    for (const auto* candidate : {&octave, &bright, &sustained, &late, &hiss}) {
        const auto other = app::scorePrismRefinementAudio(reference, *candidate);
        REQUIRE(other.valid);
        CHECK(closest.loss < other.loss);
    }
}

TEST_CASE("PRISM keeps a changing lead above the noise that masks it")
{
    std::minstd_rand random(997);
    const auto noise = spectralAudio(24000, [&](auto, auto) {
        return static_cast<float>(random()) / random.max() - 0.5F;
    });
    const auto sound = [&](float lead, float hiss, double detune, bool swap = false) {
        return spectralAudio(noise.frames, [&](auto frame, auto channel) {
            const auto high = (frame / 6000) % 2 == 0;
            const auto hz = (high != swap ? 554.37 : 493.88) + detune;
            return lead * spectralTone(frame, hz) + hiss * noise.samples[2 * frame + channel];
        });
    };
    const auto reference = sound(1.0F, 0.7F, 0.0);
    const auto clean = sound(1.0F, 0.01F, 5.0);
    const auto masked = sound(0.13F, 0.6F, 0.0);
    const auto cleanLoss = refinementLoss(reference, clean);
    CHECK(cleanLoss < refinementLoss(reference, masked));
    CHECK(cleanLoss < refinementLoss(reference, sound(1.0F, 0.01F, 5.0, true)));
    CHECK(refinementLoss(noise, masked) < refinementLoss(noise, clean));
}

TEST_CASE("PRISM keeps chord voices and noise bursts in a drum part")
{
    std::minstd_rand random(68);
    const auto drums = [&](float noise) {
        return spectralAudio(24000, [&](auto frame, auto) {
            const auto burst = static_cast<float>(random()) / random.max() - 0.5F;
            return (noise * burst + spectralTone(frame, 60.0))
                * static_cast<float>(std::exp(-static_cast<double>(frame % 6000) / 1200.0));
        });
    };
    const auto hits = drums(1.0F);
    const auto otherHits = drums(1.0F);
    CHECK(refinementLoss(hits, otherHits) < refinementLoss(hits, drums(0.0F)));

    const auto chord = [](double detune) {
        return spectralAudio(24000, [&](auto frame, auto) {
            return spectralTone(frame, 440.0 + detune) + spectralTone(frame, 554.37 + detune)
                + spectralTone(frame, 659.25 + detune);
        });
    };
    const auto full = chord(0.0);
    const auto single = spectralAudio(24000, [](auto frame, auto) { return spectralTone(frame, 440.0); });
    CHECK(refinementLoss(full, chord(4.0)) < refinementLoss(full, single));
}

TEST_CASE("PRISM native selection keeps a playable sound when silence scores higher")
{
    const auto reference = spectralAudio(12000, [](auto frame, auto) {
        return spectralTone(frame, 375.0);
    });
    const auto playable = spectralAudio(reference.frames, [](auto frame, auto) {
        return spectralTone(frame, 3000.0);
    });
    const auto silence = spectralAudio(reference.frames);
    const auto silentLoss = refinementLoss(reference, silence);
    const auto playableLoss = refinementLoss(reference, playable);
    REQUIRE(silentLoss < playableLoss);

    const auto original = proofDocument(0.25);
    app::PrismProposalMatchRequest request;
    request.clips[0] = {reference, {{0.0, 0.2, 66, 370.0, 1.0F}}};
    request.proposals = {{original, {}, {}, {}, 1, true}};
    request.refinementGenerations = 150;
    const auto edit = proofDocument(0.65);
    auto expected = original;
    SUBCASE("Silent Factory edit") {
        request.proposals.push_back({edit, {}, {}, {}, 1, false});
    }
    SUBCASE("Silent Factory original with a playable edit") {
        request.proposals.push_back({edit, {}, {}, {}, 1, false});
        expected = edit;
    }
    SUBCASE("Silent refinement draw") {
        request.trial = [&](auto generation, auto, auto, const auto& audio) {
            if (generation != 0)
                CHECK(audio.front().samples == silence.samples);
        };
    }
    SUBCASE("No playable Factory candidate") {
        bool reported = false;
        const auto result = app::runPrismProposalMatch(request,
            [&](const auto&, const auto&, const auto&) { return silence; }, [] { return true; },
            [&] { return reported; }, [&](const auto&) { reported = true; });
        CHECK_FALSE(reported);
        CHECK_FALSE(result.candidateDocument);
        return;
    }
    std::size_t scored = 0;
    request.scored = [&](auto renders, auto, auto) { scored = renders; };
    const auto result = app::runPrismProposalMatch(request,
        [&](const auto& document, const auto&, const auto&) {
            return &document == expected.get() ? playable : silence;
        }, [] { return true; }, [&] { return scored >= 2; });
    REQUIRE(result.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(result.candidateDocument == expected);
    CHECK(result.after.loss == doctest::Approx(playableLoss));
}

TEST_CASE("PRISM factory keeps the quieter matching proposal when refinement stops")
{
    const auto original = proofDocument(0.25);
    const auto edited = proofDocument(0.65);
    const auto reference = spectralAudio(12000, [](const auto frame, const auto channel) {
        return spectralTone(frame, channel == 0 ? 375.0 : 562.5);
    });
    app::PrismProposalMatchRequest request;
    request.clips[0] = {reference, {{0.0, 0.2, 66, 370.0, 1.0F}}};
    request.proposals = {
        {original, {}, {}, {}, 1, true},
        {edited, {}, {{"Filter 1 Cutoff", 0.25, 0.65, "proposal", false}}, {}, 1, false}
    };
    request.refinementGenerations = 150;
    std::optional<app::PrismPairMatchResult> update;
    const auto result = app::runPrismProposalMatch(request,
        [&](const auto& document, const auto&, const auto&) {
            return spectralAudio(reference.frames, [&](const auto frame, const auto channel) {
                const auto sample = reference.samples[frame * 2 + channel];
                if (&document == edited.get())
                    return -0.5F * sample;
                return sample + 0.35F * spectralTone(frame, channel == 0 ? 750.0 : 1125.0);
            });
        },
        [] { return true; }, [&] { return update.has_value(); },
        [&](const auto& progress) { update = progress; });
    REQUIRE(update.has_value());
    CHECK(update->before.loss > update->after.loss);
    CHECK(update->candidateDocument == edited);
    REQUIRE(result.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(result.candidateDocument == edited);
    CHECK(result.after.loss == update->after.loss);
}

TEST_CASE("PRISM full-clip pair gives independent lengths equal weight")
{
    const auto shortReference = spectralAudio(513, [](const auto frame, const auto) {
        return spectralTone(frame, 750.0);
    });
    const auto longReference = spectralAudio(4097, [](const auto frame, const auto) {
        return spectralTone(frame, 1500.0);
    });
    const auto shortSilence = spectralAudio(shortReference.frames);
    const auto longSilence = spectralAudio(longReference.frames);
    const auto shortLoss = app::scorePrismFullClip(shortReference, shortSilence);
    const auto longLoss = app::scorePrismFullClip(longReference, longReference);
    REQUIRE(shortLoss.valid);
    REQUIRE(longLoss.valid);
    const auto pair = app::scorePrismFullClipPair(
        shortReference, shortSilence, longReference, longReference);
    REQUIRE(pair.combined.valid);
    CHECK(pair.clips[0].loss == doctest::Approx(shortLoss.loss));
    CHECK(pair.clips[1].loss == doctest::Approx(longLoss.loss));
    CHECK(pair.combined.loss == doctest::Approx((shortLoss.loss + longLoss.loss) / 2.0));
    CHECK(pair.combined.score == std::floor(100.0 / (1.0 + pair.combined.loss)));

    const auto reversed = app::scorePrismFullClipPair(
        longReference, longReference, shortReference, shortSilence);
    REQUIRE(reversed.combined.valid);
    CHECK(reversed.combined.loss == doctest::Approx(pair.combined.loss));
    CHECK(reversed.clips[1].loss == doctest::Approx(pair.clips[0].loss));

    const auto invalid = app::scorePrismFullClipPair(
        shortReference, shortSilence, longReference, shortSilence);
    CHECK_FALSE(invalid.combined.valid);
    CHECK(invalid.clips[0].valid);
    CHECK_FALSE(invalid.clips[1].valid);
}

TEST_CASE("PRISM score ignores fixed same-timbre phase inversion")
{
    const auto target = proofDocument(0.62);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    auto reference = renderNative(
        *target, {notes, 0x68U, 48000, 50400}, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);
    app::PrismRenderAudio inverted = reference;
    for (auto& sample : inverted.samples) {
        sample = -sample;
    }

    const auto exact = app::scorePrismAudio(reference, reference);
    const auto opposite = app::scorePrismAudio(reference, inverted);
    REQUIRE(exact.valid);
    REQUIRE(opposite.valid);
    CHECK(exact.loss == doctest::Approx(0.0));
    CHECK(opposite.loss == doctest::Approx(0.0).epsilon(1.0e-6));
    CHECK(opposite.score == exact.score);
}

TEST_CASE("PRISM score finds same-level timbre changes outside the center")
{
    constexpr std::size_t frames = 4 * 48000;
    constexpr std::size_t changedFrames = 8192;
    app::PrismRenderAudio reference {
        48000, 2, frames, std::vector<float>(frames * 2), {}
    };
    auto candidate = reference;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const auto position =
            frame < changedFrames
                ? 0
                : frame >= frames - changedFrames ? 2 : 1;
        constexpr std::array<double, 3> referenceHz {
            750.0, 1875.0, 3000.0
        };
        constexpr std::array<double, 3> candidateHz {
            1500.0, 1875.0, 3750.0
        };
        const auto phase =
            juce::MathConstants<double>::twoPi * static_cast<double>(frame)
            / 48000.0;
        for (std::size_t channel = 0; channel < reference.channels;
             ++channel) {
            const auto offset = frame * reference.channels + channel;
            reference.samples[offset] =
                static_cast<float>(0.25 * std::sin(referenceHz[position] * phase));
            candidate.samples[offset] =
                static_cast<float>(0.25 * std::sin(candidateHz[position] * phase));
        }
    }
    const auto rms = [](const app::PrismRenderAudio& audio) {
        double power = 0.0;
        for (const auto sample : audio.samples)
            power += static_cast<double>(sample) * sample;
        return std::sqrt(
            power / static_cast<double>(audio.samples.size()));
    };
    CHECK(rms(candidate) == doctest::Approx(rms(reference)).epsilon(1.0e-5));

    const auto score = app::scorePrismAudio(reference, candidate);
    REQUIRE(score.valid);
    CHECK(score.loss > 0.01);
    CHECK(score.score < 100.0);
}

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

TEST_CASE("PRISM field match moves Filter 1 Cutoff toward a rendered reference within its bound")
{
    const auto starting = proofDocument(0.25);
    const auto startingBytes = std::string(*starting->bytes());
    const auto target = proofDocument(0.62);
    // The reference is a whole 1.2 s clip, so the tail after the note fills the rest of it.
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 57600}, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);

    std::size_t renders = 0;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            CHECK(request.frames == reference.frames);
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    MESSAGE("cutoff 0.25 to " << result.value << ", score "
            << result.before.score << " to " << result.after.score
            << " in " << result.renders << " renders");
    CHECK(result.renders == renders);
    // The clip has 0.4 s after the note, so the match also searches R. The
    // reference uses the same R, so R stays and the candidate changes one control.
    CHECK(renders <= app::prismMaximumCutReleaseCandidateRenders + 1);
    CHECK(result.fieldId == "Filter 1 Cutoff");
    REQUIRE(result.changes.size() == 1);
    CHECK(result.changes[0].fieldId == "Filter 1 Cutoff");
    CHECK(result.startValue == doctest::Approx(0.25));
    CHECK(std::abs(result.value - 0.62) < std::abs(0.25 - 0.62));
    CHECK(result.after.loss < result.before.loss);
    CHECK(result.after.score > result.before.score);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(std::stod(value(*result.candidateDocument, "Filter 1 Cutoff"))
          == doctest::Approx(result.value).epsilon(1.0e-12));
    CHECK(*starting->bytes() == startingBytes);

    // The best candidate gets the same score again from a new render.
    const auto again = renderNative(
        *result.candidateDocument, {notes, 0, 48000, 57600}, {});
    REQUIRE(again.ok());
    CHECK(app::scorePrismAudio(reference, again).loss
          == doctest::Approx(result.after.loss).epsilon(1.0e-12));
}

TEST_CASE("PRISM field match recovers Filter 1 Cut and Amp Envelope R from a known render")
{
    constexpr double startCut = 0.25;
    constexpr double targetCut = 0.60;
    constexpr double startRelease = 0.01;
    constexpr double targetRelease = 0.11;
    constexpr std::size_t frames = 96000;
    const auto starting = proofDocument(startCut, startRelease);
    const auto startingBytes = std::string(*starting->bytes());
    const auto target = proofDocument(targetCut, targetRelease);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.45, 60, 261.6256, 0.95F}
    };
    const auto fields = changedFields(*starting, *target);
    REQUIRE(fields.size() == 2);
    const auto reference = renderNative(
        *target, {notes, 0, 48000, frames}, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);

    std::size_t renders = 0;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    REQUIRE(result.candidateDocument != nullptr);
    const auto cut = std::stod(
        value(*result.candidateDocument, "Filter 1 Cutoff"));
    const auto release = std::stod(
        value(*result.candidateDocument, "Amp Envelope Release"));
    MESSAGE("Cut " << cutoffHz(startCut) << " Hz to " << cutoffHz(cut)
            << " Hz (target " << cutoffHz(targetCut) << "), R "
            << releaseSeconds(startRelease) * 1000.0 << " ms to "
            << releaseSeconds(release) * 1000.0 << " ms (target "
            << releaseSeconds(targetRelease) * 1000.0 << "), score "
            << result.before.score << " to " << result.after.score
            << " in " << result.renders << " renders");
    CHECK(result.after.score >= 90.0);
    CHECK(std::abs(cutoffHz(cut) - cutoffHz(targetCut)) / cutoffHz(targetCut)
          <= 0.10);
    CHECK(std::abs(releaseSeconds(release) - releaseSeconds(targetRelease))
          <= 0.050);
    CHECK(result.renders == renders);
    CHECK(renders <= app::prismMaximumCutReleaseCandidateRenders + 1);

    // The candidate changes Cut and R and nothing else. The result lists them
    // in that order with the exact candidate values.
    auto edits = changedFields(*starting, *result.candidateDocument);
    std::sort(edits.begin(), edits.end());
    CHECK(edits == std::vector<std::string> {
        "Amp Envelope Release", "Filter 1 Cutoff"});
    REQUIRE(result.changes.size() == 2);
    CHECK(result.changes[0].fieldId == "Filter 1 Cutoff");
    CHECK(result.changes[0].startValue == doctest::Approx(startCut));
    CHECK(result.changes[0].value == doctest::Approx(cut).epsilon(1.0e-12));
    CHECK(result.changes[1].fieldId == "Amp Envelope Release");
    CHECK(result.changes[1].startValue == doctest::Approx(startRelease));
    CHECK(result.changes[1].value
          == doctest::Approx(release).epsilon(1.0e-12));
    // Each change names the direction that scored closer and its evidence.
    CHECK(result.changes[0].reason
          == "More highs bring the sound closer to the reference.");
    CHECK(result.changes[0].clear);
    CHECK(result.changes[1].reason
          == "A longer release matches the sound after the notes end.");
    CHECK(result.changes[1].clear);
    CHECK(result.fieldId == "Filter 1 Cutoff");
    CHECK(value(*result.candidateDocument, "Source 1 Level")
          == value(*starting, "Source 1 Level"));
    CHECK(*starting->bytes() == startingBytes);

    // A new render of the candidate gives the same score.
    const auto again = renderNative(
        *result.candidateDocument, {notes, 0, 48000, frames}, {});
    REQUIRE(again.ok());
    CHECK(app::scorePrismAudio(reference, again).loss
          == doctest::Approx(result.after.loss).epsilon(1.0e-12));

    // A clip that ends 20 ms after the note has no tail, so the match does
    // not search R and never claims an R change.
    const auto shortFrames = static_cast<std::size_t>(0.47 * 48000);
    const auto clipped = renderNative(
        *target, {notes, 0, 48000, shortFrames}, {});
    REQUIRE(clipped.ok());
    renders = 0;
    const auto noTail = app::runPrismFieldMatch(
        {starting, clipped, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    CHECK(renders <= app::prismMaximumCandidateRenders + 1);
    CHECK(noTail.changes.size() <= 1);
    for (const auto& change : noTail.changes) {
        CHECK(change.fieldId != "Amp Envelope Release");
    }
    CHECK(noTail.fieldId != "Amp Envelope Release");
    if (noTail.candidateDocument != nullptr) {
        CHECK(value(*noTail.candidateDocument, "Amp Envelope Release")
              == value(*starting, "Amp Envelope Release"));
        CHECK(changedFields(*starting, *noTail.candidateDocument).size()
              == 1);
    }
    CHECK(*starting->bytes() == startingBytes);
}

TEST_CASE("PRISM field match keeps each pinned field and searches the others")
{
    const auto starting = proofDocument(0.25, 0.01);
    const auto startingBytes = std::string(*starting->bytes());
    const auto target = proofDocument(0.60, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.45, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 96000}, {});
    REQUIRE(reference.ok());
    std::size_t renders = 0;
    const app::PrismCandidateRenderer renderer =
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        };

    // A pinned Cut keeps its value. The match still finds R.
    app::PrismFieldMatchRequest request {starting, reference, notes};
    request.pinned = {"Filter 1 Cutoff"};
    const auto result = app::runPrismFieldMatch(
        request, renderer, [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(value(*result.candidateDocument, "Filter 1 Cutoff")
          == value(*starting, "Filter 1 Cutoff"));
    for (const auto& change : result.changes) {
        CHECK(change.fieldId != "Filter 1 Cutoff");
        CHECK_FALSE(change.reason.empty());
    }
    CHECK(*starting->bytes() == startingBytes);

    // With every searchable field pinned, nothing renders.
    renders = 0;
    request.pinned = {
        "Filter 1 Cutoff", "Amp Envelope Release", "Source 1 Level"};
    const auto none = app::runPrismFieldMatch(
        request, renderer, [] { return true; });
    CHECK(none.status == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(none.error == app::prismAllPinnedError);
    CHECK(none.candidateDocument == nullptr);
    CHECK(renders == 0);
}

TEST_CASE("PRISM Cut and R match still finds a Source Level change with Filter 1 on and a long tail")
{
    const auto starting = setValue(
        proofDocument(0.62), "Source 1 Level", "0.25");
    const auto startingBytes = std::string(*starting->bytes());
    const auto target = setValue(
        proofDocument(0.62), "Source 1 Level", "0.62");
    REQUIRE(changedFields(*starting, *target)
            == std::vector<std::string> {"Source 1 Level"});
    // The clip has 0.4 s after the note, so the match also searches Cut and R.
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 57600}, {});
    REQUIRE(reference.ok());

    std::size_t renders = 0;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    MESSAGE("Level 0.25 to " << result.value << ", score "
            << result.before.score << " to " << result.after.score
            << " in " << result.renders << " renders");
    CHECK(result.renders == renders);
    CHECK(app::prismMaximumCutReleaseCandidateRenders == 28);
    CHECK(renders <= app::prismMaximumCutReleaseCandidateRenders + 1);
    CHECK(result.fieldId == "Source 1 Level");
    REQUIRE(result.changes.size() == 1);
    CHECK(result.changes[0].fieldId == "Source 1 Level");
    CHECK(result.changes[0].startValue == doctest::Approx(0.25));
    CHECK(std::abs(result.value - 0.62) < std::abs(0.25 - 0.62));
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(changedFields(*starting, *result.candidateDocument)
          == std::vector<std::string> {"Source 1 Level"});
    CHECK(std::stod(value(*result.candidateDocument, "Source 1 Level"))
          == doctest::Approx(result.value).epsilon(1.0e-12));
    CHECK(*starting->bytes() == startingBytes);
}

TEST_CASE("PRISM field match never reports a candidate without a change for an inconsistent renderer")
{
    const auto starting = proofDocument(0.25, 0.01);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.45, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *starting, {notes, 0, 48000, 96000}, {});
    REQUIRE(reference.ok());
    // The renderer gives silence for its first render and the reference for
    // each later render, so every trial looks better than the start, and
    // no trial looks better than another.
    for (const auto release : {true, false}) {
        CAPTURE(release);
        const auto clip = release
            ? reference
            : renderNative(
                *starting,
                {notes, 0, 48000, static_cast<std::size_t>(0.47 * 48000)},
                {});
        REQUIRE(clip.ok());
        std::size_t renders = 0;
        const auto result = app::runPrismFieldMatch(
            {starting, clip, notes},
            [&](const preset::PresetDocument&,
                const app::PrismRenderRequest& request,
                const std::function<bool()>&) {
                auto audio = clip;
                if (++renders == 1) {
                    std::fill(audio.samples.begin(), audio.samples.end(),
                              0.0F);
                }
                CHECK(audio.frames == request.frames);
                return audio;
            },
            [] { return true; });
        CHECK(result.renders == renders);
        if (result.status == app::PrismFieldMatchStatus::Improved) {
            REQUIRE_FALSE(result.changes.empty());
            REQUIRE(result.candidateDocument != nullptr);
            CHECK(changedFields(*starting, *result.candidateDocument).size()
                  == result.changes.size());
            for (const auto& change : result.changes) {
                CHECK(change.value != change.startValue);
            }
        } else {
            CHECK(result.changes.empty());
            CHECK(result.candidateDocument == nullptr);
        }
    }
}

TEST_CASE("PRISM Cut and R match keeps no candidate after a cancel or a stale input in the R search")
{
    const auto starting = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.60, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.45, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 96000}, {});
    REQUIRE(reference.ok());
    // Render 1 is the start and renders 2 to 9 search Cut, so render 11 is
    // a trial of R.
    constexpr std::size_t releaseRender = 11;

    std::size_t renders = 0;
    bool cancel = false;
    const auto cancelled = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& stop) {
            if (++renders == releaseRender) {
                cancel = true;
            }
            return renderNative(document, request, stop);
        },
        [] { return true; },
        [&] { return cancel; });
    CHECK(renders == releaseRender);
    CHECK(cancelled.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(cancelled.candidateDocument == nullptr);

    renders = 0;
    bool current = true;
    const auto stale = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& stop) {
            if (++renders == releaseRender) {
                current = false;
            }
            return renderNative(document, request, stop);
        },
        [&] { return current; });
    CHECK(renders == releaseRender);
    CHECK(stale.status == app::PrismFieldMatchStatus::Stale);
    CHECK(stale.candidateDocument == nullptr);
}

TEST_CASE("PRISM field match keeps cutoff when an active Source Level is not stored")
{
    const auto starting = withoutLevel(proofDocument(0.25));
    const auto target = withoutLevel(proofDocument(0.62));
    CHECK(value(*starting, "Filter 1 Cutoff") != "");
    CHECK(value(*starting, "Source 1 Level").empty());
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 57600}, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);

    std::size_t renders = 0;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    CHECK(result.fieldId == "Filter 1 Cutoff");
    CHECK(std::abs(result.value - 0.62) < std::abs(0.25 - 0.62));
    CHECK(result.renders <= app::prismMaximumCutReleaseCandidateRenders + 1);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(std::stod(value(
              *result.candidateDocument, "Filter 1 Cutoff"))
          == doctest::Approx(result.value).epsilon(1.0e-12));
    CHECK(value(*result.candidateDocument, "Source 1 Level").empty());

    const auto explicitLevel = app::runPrismFieldMatch(
        {starting, reference, notes, "Source 1 Level"},
        renderNative,
        [] { return true; });
    CHECK(explicitLevel.status
          == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(explicitLevel.error
          == "This preset does not store Source 1 Level.");
    CHECK(explicitLevel.candidateDocument == nullptr);
}

TEST_CASE("PRISM field match moves an active Source Level while Filter 1 is off")
{
    const auto starting = withoutCutoff(levelDocument(0.25));
    const auto target = withoutCutoff(levelDocument(0.62));
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 57600}, {});
    REQUIRE_MESSAGE(reference.ok(), reference.error);
    CHECK_FALSE(solstice::synth::runtimeFilterEnabled(*starting, 0));
    CHECK(value(*starting, "Filter 1 Cutoff").empty());

    std::size_t renders = 0;
    std::set<std::string> rendered;
    bool renderedTwice = false;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            // A step back to an earlier value reuses its score.
            renderedTwice = renderedTwice || ! rendered.insert(*document.bytes()).second;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    CHECK(result.fieldId == "Source 1 Level");
    CHECK_FALSE(renderedTwice);
    CHECK(result.startValue == doctest::Approx(0.25));
    CHECK(std::abs(result.value - 0.62) < std::abs(0.25 - 0.62));
    CHECK(renders < app::prismMaximumCandidateRenders + 1);
    CHECK(result.renders == renders);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(result.after.loss < result.before.loss);
    CHECK(result.after.score > result.before.score);
    CHECK(std::stod(value(*result.candidateDocument, "Source 1 Level"))
          == doctest::Approx(result.value).epsilon(1.0e-12));
    CHECK(value(*result.candidateDocument, "Filter 1 Cutoff")
          .empty());

    const auto explicitCutoff = app::runPrismFieldMatch(
        {starting, reference, notes, "Filter 1 Cutoff"},
        renderNative,
        [] { return true; });
    CHECK(explicitCutoff.status
          == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(explicitCutoff.error
          == "This preset does not store Filter 1 Cutoff.");
}

TEST_CASE("PRISM field match renders nothing when Filter 1 and all sources are off")
{
    const auto starting = withoutSources();
    CHECK_FALSE(solstice::synth::runtimeFilterEnabled(*starting, 0));
    CHECK(solstice::synth::runtimeFilterEnabled(*proofDocument(0.25), 0));
    const auto target = proofDocument(0.65);
    const std::vector<app::PrismNote> notes {
        {0.05, 0.40, 64, 329.6276, 0.9F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 33600}, {});
    REQUIRE(reference.ok());

    std::size_t renders = 0;
    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancelled) {
            ++renders;
            return renderNative(document, request, cancelled);
        },
        [] { return true; });
    CHECK(result.status == app::PrismFieldMatchStatus::FieldInactive);
    CHECK(renders == 0);
    CHECK(result.renders == 0);
    CHECK_FALSE(result.before.valid);
    CHECK(result.value == result.startValue);
    CHECK(result.fieldId == "Filter 1 Cutoff");
    CHECK(result.candidateDocument == nullptr);
}

TEST_CASE("PRISM field match reports no improvement when the preset already matches")
{
    const auto starting = proofDocument(0.62);
    const std::vector<app::PrismNote> notes {
        {0.05, 0.40, 64, 329.6276, 0.9F}
    };
    const auto reference = renderNative(
        *starting, {notes, 0, 48000, 33600}, {});
    REQUIRE(reference.ok());

    const auto result = app::runPrismFieldMatch(
        {starting, reference, notes}, renderNative, [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::NoImprovement,
                    result.error);
    CHECK(result.before.valid);
    CHECK(result.after.loss == result.before.loss);
    CHECK(result.value == result.startValue);
    CHECK(result.candidateDocument == nullptr);
    CHECK(result.changes.empty());
    CHECK(result.renders <= app::prismMaximumCutReleaseCandidateRenders + 1);
}

TEST_CASE("PRISM field match keeps no candidate after a cancel or a stale input")
{
    const auto starting = proofDocument(0.25);
    const auto target = proofDocument(0.65);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.50, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 38400}, {});
    REQUIRE(reference.ok());

    std::size_t renders = 0;
    bool stopped = false;
    const auto cancelled = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancel) {
            stopped = ++renders == 3;
            return renderNative(document, request, cancel);
        },
        [] { return true; },
        [&] { return stopped; });
    CHECK(cancelled.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(cancelled.candidateDocument == nullptr);
    CHECK(renders == 3);

    bool current = true;
    renders = 0;
    const auto stale = app::runPrismFieldMatch(
        {starting, reference, notes},
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& request,
            const std::function<bool()>& cancel) {
            current = ++renders < 2;
            return renderNative(document, request, cancel);
        },
        [&] { return current; });
    CHECK(stale.status == app::PrismFieldMatchStatus::Stale);
    CHECK(stale.candidateDocument == nullptr);
}

TEST_CASE("PRISM reads a cached stem as a 48 kHz stereo reference")
{
    const auto folder = std::filesystem::current_path() / "prism-match-reference";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto write = [&](const std::filesystem::path& path, double rate, int frames) {
        std::vector<float> samples(static_cast<std::size_t>(frames));
        for (int index = 0; index < frames; ++index)
            samples[static_cast<std::size_t>(index)] =
                0.5F * static_cast<float>(std::sin(index * 2.0 * 3.14159265358979 * 440.0 / rate));
        auto* output = new juce::FileOutputStream(juce::File(path.wstring().c_str()));
        REQUIRE(output->openedOk());
        std::unique_ptr<juce::OutputStream> stream(output);
        juce::AudioFormatWriterOptions options;
        options = options.withSampleRate(rate).withNumChannels(1).withBitsPerSample(24);
        std::unique_ptr<juce::AudioFormatWriter> writer(
            juce::WavAudioFormat().createWriterFor(stream, options));
        REQUIRE(writer != nullptr);
        const float* channels[] { samples.data() };
        REQUIRE(writer->writeFromFloatArrays(channels, 1, frames));
    };
    write(folder / "clip.wav", 44100.0, 22050);
    write(folder / "long.wav", 44100.0, 44100 * 5);
    write(folder / "empty.wav", 44100.0, 0);

    const auto reference = app::readPrismReference(folder / "clip.wav");
    REQUIRE_MESSAGE(reference.ok(), reference.error);
    CHECK(reference.sampleRate == 48000);
    CHECK(reference.channels == 2);
    CHECK(reference.frames == 24000);
    float peak = 0.0F;
    for (std::size_t frame = 0; frame < reference.frames; ++frame) {
        CHECK(reference.samples[frame * 2] == reference.samples[frame * 2 + 1]);
        peak = std::max(peak, std::abs(reference.samples[frame * 2]));
    }
    CHECK(peak == doctest::Approx(0.5F).epsilon(0.01));
    const auto longReference = app::readPrismReference(folder / "long.wav");
    CHECK_FALSE(longReference.ok());
    CHECK(longReference.error == "The selected stem is longer than one clip.");
    const auto missing = app::readPrismReference(folder / "missing.wav");
    CHECK_FALSE(missing.ok());
    CHECK(missing.error == "PRISM cannot read the selected stem. File open failed.");
    CHECK(missing.error.find(folder.u8string()) == std::string::npos);
    {
        std::ofstream stream(folder / "invalid.wav", std::ios::binary);
        stream << "not a WAV file";
    }
    const auto invalid = app::readPrismReference(folder / "invalid.wav");
    CHECK_FALSE(invalid.ok());
    CHECK(invalid.error == "PRISM cannot read the selected stem. WAV header is invalid.");
    CHECK(invalid.error.find(folder.u8string()) == std::string::npos);
    const auto empty = app::readPrismReference(folder / "empty.wav");
    CHECK_FALSE(empty.ok());
    CHECK(empty.error == "PRISM cannot read the selected stem. WAV format is invalid.");
    {
        juce::File file((folder / "empty.wav").wstring().c_str());
        auto stream = file.createInputStream();
        REQUIRE(stream != nullptr);
        std::unique_ptr<juce::AudioFormatReader> reader(
            juce::WavAudioFormat().createReaderFor(stream.release(), true));
        REQUIRE(reader != nullptr);
        CHECK(reader->sampleRate == 44100.0);
        CHECK(reader->lengthInSamples == 0);
    }
    std::string bytes;
    {
        std::ifstream valid(folder / "clip.wav", std::ios::binary);
        REQUIRE(valid.is_open());
        bytes.assign(std::istreambuf_iterator<char>(valid), std::istreambuf_iterator<char>());
    }
    const auto fmt = bytes.find("fmt ");
    REQUIRE(fmt != std::string::npos);
    REQUIRE(bytes.size() >= fmt + 16);
    auto invalidFormat = bytes;
    // JUCE pads the header with JUNK. The sample rate is 12 bytes after the fmt chunk ID.
    std::fill_n(invalidFormat.begin() + static_cast<std::ptrdiff_t>(fmt + 12), 4, '\0');
    {
        std::ofstream stream(folder / "format.wav", std::ios::binary);
        stream.write(invalidFormat.data(), static_cast<std::streamsize>(invalidFormat.size()));
    }
    const auto format = app::readPrismReference(folder / "format.wav");
    CHECK_FALSE(format.ok());
    CHECK(format.error == "PRISM cannot read the selected stem. WAV header is invalid.");
    const auto cancelled = app::readPrismReference(folder / "clip.wav", [] { return true; });
    CHECK_FALSE(cancelled.ok());
    CHECK(cancelled.error == "cancelled");
    std::filesystem::remove_all(folder);
}

TEST_CASE("PRISM A/B audio has one level and plays at the device rate")
{
    app::PrismRenderAudio reference { 48000, 2, 4800, std::vector<float>(9600, 0.0F), {} };
    app::PrismRenderAudio candidate = reference;
    for (std::size_t index = 0; index < reference.samples.size(); ++index) {
        reference.samples[index] = 0.4F * static_cast<float>(std::sin(static_cast<double>(index) * 0.01));
        candidate.samples[index] = 0.05F * static_cast<float>(std::sin(static_cast<double>(index) * 0.02));
    }
    app::levelPrismAudition(reference, candidate);
    const auto rms = [](const app::PrismRenderAudio& audio) {
        double sum = 0.0;
        for (const auto sample : audio.samples)
            sum += static_cast<double>(sample) * sample;
        return std::sqrt(sum / static_cast<double>(audio.samples.size()));
    };
    CHECK(rms(candidate) == doctest::Approx(rms(reference)).epsilon(0.001));
    CHECK(rms(reference) == doctest::Approx(0.4 / std::sqrt(2.0)).epsilon(0.01));

    // A silent candidate keeps its level.
    app::PrismRenderAudio silent { 48000, 2, 4800, std::vector<float>(9600, 0.0F), {} };
    app::levelPrismAudition(reference, silent);
    CHECK(rms(silent) == 0.0);

    const auto same = app::makePrismPreviewClip(reference, 48000.0);
    REQUIRE(same != nullptr);
    CHECK(same->left.size() == 4800);
    CHECK(same->left[10] == reference.samples[20]);
    CHECK(same->right[10] == reference.samples[21]);
    const auto resampled = app::makePrismPreviewClip(reference, 44100.0);
    REQUIRE(resampled != nullptr);
    CHECK(resampled->sampleRate == 44100.0);
    CHECK(resampled->left.size() == 4410);
    CHECK(resampled->valid());
    CHECK(app::makePrismPreviewClip(reference, 0.0) == nullptr);
    CHECK(app::makePrismPreviewClip(app::PrismRenderAudio {}, 48000.0) == nullptr);
}
TEST_CASE("A PRISM note audition starts at the first note, keeps a bounded length, and refuses notes above MIDI 127")
{
    app::PrismRenderRequest match;
    match.seed = 7;
    match.frames = 96000;
    match.notes = { { 0.90, 1.00, 64, 329.63, 0.9F }, { 0.10, 3.90, 116, 6644.88, 0.9F } };
    CHECK(app::prismRootNote(match) == 116);
    const auto fifth = app::makePrismNoteRequest(match, 7);
    REQUIRE(fifth.notes.size() == 1);
    CHECK(fifth.notes[0].midiNote == 123);
    CHECK(fifth.notes[0].startSeconds == 0.0);
    CHECK(fifth.notes[0].endSeconds == app::prismNoteAuditionMaximumSeconds);
    CHECK(fifth.frames == 144000);
    CHECK(fifth.seed == 7);
    const auto octave = app::makePrismNoteRequest(match, 12);
    CHECK(octave.notes.empty());
    CHECK(octave.frames == 0);
    CHECK(app::prismRootNote({}) == -1);
    CHECK(app::makePrismNoteRequest({}, 0).frames == 0);
}

namespace {

// Two clean clips of one known Wavetable preset with a low-pass filter. Each
// clip has its own note and a long tail after it.
struct PairFixture {
    static constexpr std::size_t frames = 96000;
    std::shared_ptr<const preset::PresetDocument> starting =
        proofDocument(0.25, 0.01);
    std::shared_ptr<const preset::PresetDocument> target =
        proofDocument(0.60, 0.11);
    std::vector<app::PrismNote> first {{0.10, 0.45, 60, 261.6256, 0.95F}};
    std::vector<app::PrismNote> second {{0.20, 0.50, 67, 391.9954, 0.95F}};

    app::PrismPairMatchRequest request(
        const std::shared_ptr<const preset::PresetDocument>& clipTwoTarget = {},
        const std::size_t secondFrames = frames)
    {
        app::PrismPairMatchRequest pair;
        pair.document = starting;
        pair.clips[0].notes = first;
        pair.clips[0].reference =
            renderNative(*target, {first, 0, 48000, frames}, {});
        pair.clips[1].notes = second;
        pair.clips[1].reference = renderNative(
            clipTwoTarget ? *clipTwoTarget : *target,
            {second, 0, 48000, secondFrames}, {});
        REQUIRE(pair.clips[0].reference.ok());
        REQUIRE(pair.clips[1].reference.ok());
        return pair;
    }
};

} // namespace

TEST_CASE("PRISM pair match recovers Cut and R from two clean clips of one known preset")
{
    PairFixture fixture;
    const auto startingBytes = std::string(*fixture.starting->bytes());
    const auto request = fixture.request();

    std::size_t renders = 0;
    std::vector<app::PrismRenderRequest> seen;
    const auto result = app::runPrismPairMatch(
        request,
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++renders;
            seen.push_back(render);
            return renderNative(document, render, cancelled);
        },
        [] { return true; });
    REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved,
                    result.error);
    REQUIRE(result.candidateDocument != nullptr);
    const auto cut = std::stod(
        value(*result.candidateDocument, "Filter 1 Cutoff"));
    const auto release = std::stod(
        value(*result.candidateDocument, "Amp Envelope Release"));
    MESSAGE("Cut " << cutoffHz(0.25) << " Hz to " << cutoffHz(cut)
            << " Hz (target " << cutoffHz(0.60) << "), R "
            << releaseSeconds(0.01) * 1000.0 << " ms to "
            << releaseSeconds(release) * 1000.0 << " ms (target "
            << releaseSeconds(0.11) * 1000.0 << "), score "
            << result.before.score << " to " << result.after.score
            << ", clips " << result.clipBefore[0].score << " to "
            << result.clipAfter[0].score << " and "
            << result.clipBefore[1].score << " to "
            << result.clipAfter[1].score << " in " << result.renders
            << " renders");
    CHECK(result.after.score == 100.0);
    CHECK(result.clipAfter[0].score == 100.0);
    CHECK(result.clipAfter[1].score == 100.0);
    CHECK(std::abs(cutoffHz(cut) - cutoffHz(0.60)) / cutoffHz(0.60) <= 0.10);
    CHECK(std::abs(releaseSeconds(release) - releaseSeconds(0.11)) <= 0.050);
    CHECK(result.renders == renders);
    CHECK(renders <= app::prismMaximumPairRenders);
    CHECK(app::prismMaximumPairRenders == 58);

    // Each render plays the notes of one clip at the length of that clip.
    // The search never joins the audio or the notes of the two clips.
    REQUIRE(renders % 2 == 0);
    for (std::size_t index = 0; index < seen.size(); ++index) {
        const auto& expected = index % 2 == 0 ? fixture.first : fixture.second;
        REQUIRE(seen[index].notes.size() == 1);
        CHECK(seen[index].notes.front().midiNote == expected.front().midiNote);
        CHECK(seen[index].frames == PairFixture::frames);
    }

    // The candidate changes Cut and R and nothing else. The mean score
    // weighs both clips equally, and neither clip is worse.
    auto edits = changedFields(*fixture.starting, *result.candidateDocument);
    std::sort(edits.begin(), edits.end());
    CHECK(edits == std::vector<std::string> {
        "Amp Envelope Release", "Filter 1 Cutoff"});
    REQUIRE(result.changes.size() == 2);
    CHECK(result.changes[0].fieldId == "Filter 1 Cutoff");
    CHECK(result.changes[1].fieldId == "Amp Envelope Release");
    CHECK(result.after.loss
          == doctest::Approx(
              (result.clipAfter[0].loss + result.clipAfter[1].loss) / 2.0));
    for (std::size_t index = 0; index < 2; ++index) {
        CHECK(result.clipAfter[index].loss <= result.clipBefore[index].loss);
        const auto again = renderNative(
            *result.candidateDocument, result.render[index], {});
        REQUIRE(again.ok());
        CHECK(app::scorePrismAudio(request.clips[index].reference, again).loss
              == doctest::Approx(result.clipAfter[index].loss)
                     .epsilon(1.0e-12));
    }
    CHECK(*fixture.starting->bytes() == startingBytes);
}

TEST_CASE("PRISM pair match refuses a clip without a tail and a preset with Filter 1 off before any render")
{
    PairFixture fixture;
    std::size_t renders = 0;
    const auto counted = [&](const preset::PresetDocument& document,
                             const app::PrismRenderRequest& render,
                             const std::function<bool()>& cancelled) {
        ++renders;
        return renderNative(document, render, cancelled);
    };

    // Clip 2 ends 20 ms after its note, so it has no release evidence.
    const auto shortTail = fixture.request(
        {}, static_cast<std::size_t>(0.52 * 48000));
    const auto refused = app::runPrismPairMatch(
        shortTail, counted, [] { return true; });
    CHECK(refused.status == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(refused.error.rfind("Clip 2 ends less than 0.1 s", 0) == 0);
    CHECK(refused.candidateDocument == nullptr);
    CHECK(renders == 0);

    auto filterOff = fixture.request();
    filterOff.document = setValue(
        fixture.starting, "Filter 1 Enabled", "0.0");
    const auto inactive = app::runPrismPairMatch(
        filterOff, counted, [] { return true; });
    CHECK(inactive.status == app::PrismFieldMatchStatus::FieldInactive);
    CHECK(inactive.candidateDocument == nullptr);
    CHECK(renders == 0);
}

TEST_CASE("PRISM pair match keeps no candidate that makes one clip worse")
{
    // Clip 2 comes from a darker Cut than the starting preset, and clip 1
    // from a brighter Cut. A brighter Cut improves the mean of both clips,
    // but it makes clip 2 worse.
    PairFixture fixture;
    const auto request = fixture.request(proofDocument(0.20, 0.01));
    const auto result = app::runPrismPairMatch(
        request, renderNative, [] { return true; });
    REQUIRE_MESSAGE(
        result.status == app::PrismFieldMatchStatus::NoImprovement,
        result.error);
    MESSAGE("clips " << result.clipBefore[0].score << " and "
            << result.clipBefore[1].score << ", worse clip "
            << result.worseClip << " in " << result.renders << " renders");
    CHECK(result.worseClip == 1);
    CHECK(result.candidateDocument == nullptr);
    CHECK(result.changes.empty());
    CHECK(result.renders <= app::prismMaximumPairRenders);
}

TEST_CASE("PRISM joint search chooses the complete audio proposal")
{
    const auto starting = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const app::PrismRenderRequest render {
        notes, 0, 48000, 50400
    };
    const auto reference = renderNative(*target, render, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.document = starting;
    request.clips[0] = { reference, notes };
    request.maximumRenders = 8;
    request.proposals = {
        { proofDocument(0.25, 0.01), {}, {}, {}, 1, true },
        { proofDocument(0.65, 0.01), {}, {
            { "Filter 1 Cutoff", 0.25, 0.65, "proposal", false } }, {}, 1, false },
        { proofDocument(0.25, 0.11), {}, {
            { "Amp Envelope Release", 0.01, 0.11, "proposal", false } }, {}, 1, false },
        { target, {}, {
            { "Filter 1 Cutoff", 0.25, 0.65, "proposal", false },
            { "Amp Envelope Release", 0.01, 0.11, "proposal", false } }, {}, 1, false }
    };

    const auto result = app::runPrismProposalMatch(
        request, renderNative, [] { return true; });
    REQUIRE_MESSAGE(
        result.status == app::PrismFieldMatchStatus::Improved,
        result.error);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(std::stod(value(
              *result.candidateDocument, "Filter 1 Cutoff"))
          == doctest::Approx(0.65));
    CHECK(std::stod(value(
              *result.candidateDocument, "Amp Envelope Release"))
          == doctest::Approx(0.11));
    CHECK(result.after.loss == doctest::Approx(0.0).epsilon(1.0e-12));
    CHECK(result.changes.size() == 2);
    CHECK(result.renders == 4);
}

TEST_CASE("PRISM skips rejected factory candidates and keeps a valid candidate")
{
    auto factory = proofDocument(0.65, 0.11);
    factory = setValue(factory, "Source 1 Type", "2");
    const auto effect = preset::planEffectType(*factory, 9, preset::EffectType::GrainDelay);
    REQUIRE(effect.valid());
    const auto changed = preset::apply(*factory, effect.plan);
    REQUIRE(changed.valid());
    factory = changed.document;
    factory = setValue(factory, "Effect 9 Delay BPM Sync Enabled", "1");
    factory = setValue(factory, "Effect 9 Grain Delay Time", "1");
    const auto rejected = proofDocument(0.25, 0.01);
    const auto notes = std::vector<app::PrismNote> {{0.10, 0.80, 60, 261.6256, 0.95F}};
    const auto reference = renderNative(*factory, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    const auto millisecond = renderNative(*factory, {notes, 0, 48000, 48}, {});
    REQUIRE_MESSAGE(millisecond.ok(), millisecond.error);
    CHECK(millisecond.frames == 48);
    app::PrismProposalMatchRequest request;
    request.clips[0] = {reference, notes};
    request.proposals = {{rejected, {}, {}, {}, 1, true}, {factory, {}, {}, {}, 2, true}};
    request.maximumRenders = 2;
    std::size_t calls = 0;
    const auto render = [&](const preset::PresetDocument& document,
                            const app::PrismRenderRequest& input,
                            const std::function<bool()>& cancelled) {
        ++calls;
        if (&document == rejected.get())
            return app::PrismRenderAudio {{}, {}, {}, {}, "candidate rejected"};
        return renderNative(document, input, cancelled);
    };
    const auto matched = app::runPrismProposalMatch(request, render, [] { return true; });
    REQUIRE_MESSAGE(matched.status == app::PrismFieldMatchStatus::NoImprovement, matched.error);
    CHECK(matched.candidateDocument == factory);
    CHECK(matched.renders == 2);
    CHECK(calls == 2);

    request.proposals.pop_back();
    calls = 0;
    const auto failed = app::runPrismProposalMatch(request, render, [] { return true; });
    CHECK(failed.status == app::PrismFieldMatchStatus::RenderFailed);
    CHECK(failed.error == "candidate rejected");
    CHECK(failed.candidateDocument == nullptr);
    CHECK(calls == 1);

    request.proposals.push_back({factory, {}, {}, {}, 2, true});
    bool current = true;
    bool cancelled = false;
    calls = 0;
    const auto stop = [&](bool& flag, const char* error) {
        return app::runPrismProposalMatch(request,
            [&](const preset::PresetDocument&, const app::PrismRenderRequest&,
                const std::function<bool()>&) {
                ++calls;
                flag = ! flag;
                return app::PrismRenderAudio {{}, {}, {}, {}, error};
            }, [&] { return current; }, [&] { return cancelled; });
    };
    const auto stale = stop(current, "candidate rejected");
    CHECK(stale.status == app::PrismFieldMatchStatus::Stale);
    CHECK(stale.candidateDocument == nullptr);
    CHECK(calls == 1);
    current = true;
    calls = 0;
    const auto stopped = stop(cancelled, "candidate rejected");
    CHECK(stopped.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(stopped.candidateDocument == nullptr);
    CHECK(calls == 1);
}

TEST_CASE("PRISM joint search keeps clip order from changing seeds or the candidate")
{
    PairFixture fixture;
    const auto pair = fixture.request();
    REQUIRE(fixture.first.size() == 1);
    REQUIRE(fixture.second.size() == 1);
    CHECK(fixture.first.front().midiNote != fixture.second.front().midiNote);
    app::PrismProposalMatchRequest request;
    request.document = fixture.starting;
    request.clipCount = 2;
    request.maximumRenders = 4;
    request.proposals = {
        { fixture.starting, {}, {}, {}, 1, true },
        { fixture.target, {}, {}, {}, 1, false }
    };
    const auto run = [&](const bool swapped) {
        request.clips = pair.clips;
        if (swapped)
            std::swap(request.clips[0], request.clips[1]);
        std::vector<std::uint32_t> seeds;
        const auto result = app::runPrismProposalMatch(
            request,
            [&](const preset::PresetDocument& document,
                const app::PrismRenderRequest& render,
                const std::function<bool()>& cancelled) {
                seeds.push_back(render.seed);
                return renderNative(document, render, cancelled);
            },
            [] { return true; });
        REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::Improved, result.error);
        REQUIRE(result.candidateDocument != nullptr);
        CHECK(result.startingDocument == fixture.starting);
        CHECK(*result.candidateDocument->bytes() == *fixture.target->bytes());
        CHECK(result.renders == 4);
        CHECK(seeds == std::vector<std::uint32_t>{0, 0, 0, 0});
        CHECK(result.render[0].seed == 0);
        CHECK(result.render[1].seed == 0);
        REQUIRE(result.render[0].notes.size() == 1);
        REQUIRE(result.render[1].notes.size() == 1);
        CHECK(result.render[0].notes.front().midiNote
              == (swapped ? fixture.second : fixture.first).front().midiNote);
        CHECK(result.render[1].notes.front().midiNote
              == (swapped ? fixture.first : fixture.second).front().midiNote);
        return result;
    };
    const auto forward = run(false);
    const auto reversed = run(true);
    CHECK(*forward.candidateDocument->bytes() == *reversed.candidateDocument->bytes());
    CHECK(forward.after.loss == reversed.after.loss);
}

TEST_CASE("PRISM joint search keeps a pinned control")
{
    const auto starting = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(
        *target, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.document = starting;
    request.clips[0] = { reference, notes };
    request.pinned = { "Amp Envelope Release" };
    request.maximumRenders = 4;
    request.proposals = {
        { proofDocument(0.25, 0.01), {}, {}, {}, 1, true },
        { target, { "Filter 1 Cutoff", "Amp Envelope Release" }, {
            { "Filter 1 Cutoff", 0.25, 0.65, "proposal", false },
            { "Amp Envelope Release", 0.01, 0.11, "proposal", false } }, {}, 1, false }
    };

    const auto result = app::runPrismProposalMatch(
        request, renderNative, [] { return true; });
    REQUIRE_MESSAGE(
        result.status == app::PrismFieldMatchStatus::Improved,
        result.error);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(std::stod(value(
              *result.candidateDocument, "Amp Envelope Release"))
          == doctest::Approx(0.01));
    CHECK(std::all_of(
        result.changes.begin(), result.changes.end(),
        [](const auto& change) {
            return change.fieldId != "Amp Envelope Release";
        }));
}

TEST_CASE("PRISM keeps the selected factory preset without scoring the open preset")
{
    const auto open = proofDocument(0.25, 0.01);
    const auto factory = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    const auto reference = renderNative(*factory, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.document = open;
    request.clips[0] = { reference, notes };
    request.proposals = { { factory, {}, {}, {}, 1, true } };
    bool renderedOpen = false;
    const auto result = app::runPrismProposalMatch(
        request,
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            renderedOpen = renderedOpen || &document == open.get();
            return renderNative(document, render, cancelled);
        },
        [] { return true; });
    CHECK_FALSE(renderedOpen);
    CHECK(result.status == app::PrismFieldMatchStatus::NoImprovement);
    CHECK(result.startingDocument == factory);
    CHECK(result.candidateDocument == factory);
    CHECK(result.after.loss == doctest::Approx(0.0).epsilon(1.0e-12));
}

TEST_CASE("PRISM rejects a factory edit that worsens either clip")
{
    PairFixture fixture;
    const auto pair = fixture.request(proofDocument(0.20, 0.01));
    const auto factory = proofDocument(0.25, 0.01);
    app::PrismProposalMatchRequest request;
    request.document = fixture.starting;
    request.clips = pair.clips;
    request.clipCount = 2;
    request.maximumRenders = 4;
    request.proposals = {
        { factory, {}, {}, {}, 1, true },
        { fixture.target, {}, {
            { "Filter 1 Cutoff", 0.25, 0.60, "proposal", false }
        }, {}, 1, false }
    };
    const auto result = app::runPrismProposalMatch(
        request, renderNative, [] { return true; });
    CHECK(result.status == app::PrismFieldMatchStatus::NoImprovement);
    CHECK(result.candidateDocument == factory);
    CHECK(result.startingDocument == factory);
}

TEST_CASE("PRISM factory proposals use fixed seeds for both clip orders")
{
    PairFixture fixture;
    const auto pair = fixture.request();
    app::PrismProposalMatchRequest request;
    request.document = fixture.starting;
    request.clips = pair.clips;
    request.clipCount = 2;
    request.proposals = { { fixture.target, {}, {}, {}, 1, true } };
    for (const bool reverse : { false, true }) {
        if (reverse)
            std::swap(request.clips[0], request.clips[1]);
        std::vector<std::uint32_t> seeds;
        const auto result = app::runPrismProposalMatch(
            request,
            [&](const preset::PresetDocument& document,
                const app::PrismRenderRequest& render,
                const std::function<bool()>& cancelled) {
                seeds.push_back(render.seed);
                return renderNative(document, render, cancelled);
            },
            [] { return true; });
        REQUIRE_MESSAGE(result.status == app::PrismFieldMatchStatus::NoImprovement,
                        result.error);
        CHECK(seeds == std::vector<std::uint32_t> { 0, 0 });
        CHECK(result.candidateDocument == fixture.target);
    }
}

TEST_CASE("PRISM match time limit receives the last complete Factory proposal before refinement")
{
    const auto factory = proofDocument(0.25, 0.01);
    const auto other = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes { {0.10, 0.80, 60, 261.6256, 0.95F} };
    const auto reference = renderNative(*factory, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.clips[0] = {reference, notes};
    request.proposals = {{factory, {}, {}, {}, 1, true}, {other, {}, {}, {}, 2, true}};
    request.refinementGenerations = 150;
    for (const bool report : {false, true}) {
        request.reportPartialProposal = report;
        int calls = 0;
        std::optional<app::PrismPairMatchResult> partial;
        const auto result = app::runPrismProposalMatch(request,
            [&](const auto&, const auto&, const auto&) { ++calls; return reference; },
            [] { return true; }, [&] { return calls >= 2; }, [&](const auto& update) { partial = update; });
        CHECK(result.status == app::PrismFieldMatchStatus::Cancelled);
        REQUIRE(partial.has_value() == report);
        if (partial)
            CHECK(partial->candidateDocument == factory);
    }
}

TEST_CASE("PRISM uses measured rests for the baseline, refinement and replay without cutting chords")
{
    app::PrismProposalMatchRequest request;
    request.document = setValue(proofDocument(0.25, 0.4), "Amp Envelope Attack", "0.4");
    request.proposals = {{request.document, {}, {}, {}, 1, true}};
    request.refinementGenerations = 150;
    auto& clip = request.clips[0];
    clip.notes = {{0.0, 0.36, 48, 130.81, 0.4F}, {0.0, 0.36, 60, 261.63, 0.4F},
                  {0.36, 0.50, 62, 293.66, 0.4F}};
    bool trim = false, existing = false, held = false, rebound = false;
    SUBCASE("Aligned octaves") { trim = true; }
    SUBCASE("Chord with an existing rest") {
        existing = true;
        clip.notes[1].midiNote = 55;
        clip.notes[0].endSeconds = clip.notes[1].endSeconds = 0.19;
    }
    SUBCASE("Chord without a rest in the notes") { clip.notes[1].midiNote = 55; }
    SUBCASE("A quiet interval ends before the next attack") { rebound = true; }
    SUBCASE("A sustained sound cancels in mono") { held = true; }
    SUBCASE("One uncertain octave") { clip.notes[1].confidence = 0.1F; }
    SUBCASE("A note continues into the next group") { clip.notes[1].endSeconds = 0.45; }
    SUBCASE("An earlier note overlaps the start of the group") {
        clip.notes[0].startSeconds = clip.notes[1].startSeconds = 0.05;
        clip.notes.push_back({0.0, 0.15, 55, 196.0, 0.9F});
    }
    clip.reference = spectralAudio(24000, [&](auto frame, auto channel) {
        const bool quiet = ! held && frame >= 9600 && frame < (rebound ? 13440u : 17280u);
        return quiet ? 0.0F : spectralTone(frame, 250.0) * (channel ? -1.0F : 1.0F);
    });
    std::vector<app::PrismRenderRequest> renders;
    const auto result = app::runPrismProposalMatch(request,
        [&](const auto& doc, const auto& render, const auto&) {
            renders.push_back(render);
            if (renders.size() == 2) {
                const auto release = releaseSeconds(std::stod(value(doc, app::prismReleaseFieldId)));
                if (trim || existing)
                    CHECK(release == doctest::Approx(0.020));
                else
                    CHECK(release > 1.0);
                if (existing)
                    CHECK(std::stod(value(doc, "Amp Envelope Attack")) == 0.4);
            }
            return clip.reference;
        }, [] { return true; }, [&] { return renders.size() >= 3; });
    REQUIRE(result.status == app::PrismFieldMatchStatus::Cancelled);
    REQUIRE(renders.size() == 3);
    renders.push_back(result.render[0]);
    for (const auto& render : renders) {
        REQUIRE(render.notes.size() == clip.notes.size());
        for (std::size_t i = 0; i < render.notes.size(); ++i) {
            CHECK(render.notes[i].startSeconds == clip.notes[i].startSeconds);
            CHECK(render.notes[i].midiNote == clip.notes[i].midiNote);
            if (i < 2)
                CHECK(render.notes[i].endSeconds == (trim ? 0.20 : clip.notes[i].endSeconds));
        }
    }
    CHECK(clip.notes[0].endSeconds == (existing ? 0.19 : 0.36));
}

TEST_CASE("PRISM factory integration uses native full scoring and keeps a completed candidate on cancellation")
{
    const auto factory = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes { {0.10, 0.80, 60, 261.6256, 0.95F} };
    const auto reference = renderNative(*target, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.document = factory;
    request.clips[0] = {reference, notes};
    request.proposals = {{factory, {}, {}, {}, 1, true}};
    request.refinementGenerations = 150;
    std::size_t calls = 0;
    std::vector<app::PrismPairMatchResult> updates;
    std::vector<std::size_t> scored;
    request.scored = [&](std::size_t renders, double, double) { scored.push_back(renders); };
    std::vector<std::size_t> previews;
    request.preview = [&](std::size_t renders, const auto& audio) {
        if (audio.size() == 1 && audio.front().ok())
            previews.push_back(renders);
    };
    const auto result = app::runPrismProposalMatch(request,
        [&](const preset::PresetDocument&, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return renderNative(*factory, render, cancelled);
        },
        [] { return true; }, [&] { return calls >= 3; },
        [&](const app::PrismPairMatchResult& update) { updates.push_back(update); });
    REQUIRE(result.status == app::PrismFieldMatchStatus::Cancelled);
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(result.candidateDocument == factory);
    CHECK(result.candidateDocument->valid());
    CHECK(result.startingDocument == factory);
    CHECK(result.renders == 3);
    CHECK(result.refinementIncomplete);
    CHECK(result.after.valid);
    REQUIRE_FALSE(updates.empty());
    CHECK(updates.front().renders == 1);
    CHECK_FALSE(updates.front().refinementIncomplete);
    CHECK(updates.front().status == app::PrismFieldMatchStatus::NoImprovement);
    CHECK(updates.front().candidateDocument == factory);
    CHECK(updates.front().after.valid);
    CHECK(updates.front().after.loss > 0.0);
    CHECK(result.renders == updates.front().renders + 2);
    REQUIRE(scored.size() == 2);
    CHECK(scored.front() == 1);
    CHECK(scored.back() == 2);
    REQUIRE(previews.size() == 1);
    CHECK(previews.front() == 1);
    CHECK(result.renders < updates.front().renders + 150 * 8);
}

TEST_CASE("PRISM ranks distinct complete pairs even when the first sound wins")
{
    const auto factory = proofDocument(0.25, 0.01);
    app::PrismProposalMatchRequest request;
    request.clipCount = 2;
    request.refinementGenerations = 150;
    request.proposals = {{factory, {}, {}, "Bells", 1, true}, {proofDocument(0.65, 0.11), {}, {}, "Pad", 2, true}};
    const auto tone = [](double frequency) {
        return spectralAudio(8192, [=](auto frame, auto) { return spectralTone(frame, frequency); });
    };
    for (std::size_t i = 0; i < 2; ++i)
        request.clips[i] = {tone(440.0 + i * 110.0), {{0.0, 0.05, 69, 440.0, 1.0F}}};
    std::vector<app::PrismRankedCandidate> ranked;
    std::vector<std::size_t> sizes;
    request.ranked = [&](const auto& sounds) {
        sizes.push_back(sounds.size());
        ranked = sounds;
    };
    std::size_t generations = 0, renders = 0, scores = 0, records = 0;
    std::string factoryName;
    request.factorySelected = [&](const auto& name) { factoryName = name; };
    std::size_t trials = 0;
    request.trial = [&](std::size_t generation, std::size_t draw, std::size_t render, const auto& audio) {
        CHECK(factoryName == "Bells");
        REQUIRE(audio.size() == 2);
        if (trials == 0) {
            CHECK(generation == 0);
            CHECK(render == 2);
            CHECK(audio[1].samples == request.clips[1].reference.samples);
        } else {
            CHECK(generation == 1);
            CHECK(draw == trials - 1);
            CHECK(render == 6 + draw * 2);
            for (std::size_t clip = 0; clip < 2; ++clip)
                CHECK(audio[clip].samples == tone(440.0 + clip * 110.0 + (8 - draw) * 40.0).samples);
        }
        ++trials;
    };
    request.search = [&](const auto& plot) {
        ++generations;
        CHECK(plot.samples.size() == 8);
        CHECK(plot.generation == 1);
    };
    request.scored = [&](std::size_t count, double, double best) {
        ++scores;
        CHECK(count == scores * 2);
        CHECK(best == 100.0);
    };
    const auto result = app::runPrismProposalMatch(request,
        [&](const auto&, const app::PrismRenderRequest& render, const auto&) {
            const auto draw = renders++ / 2;
            if (draw < 2)
                return request.clips[render.seed].reference;
            return tone(440.0 + render.seed * 110.0 + (10 - draw) * 40.0);
        }, [] { return true; }, [&] { return renders >= 21; }, [&](const auto&) { ++records; });
    CHECK(result.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(result.candidateDocument == factory);
    CHECK(scores == 10);
    CHECK(trials == 9);
    CHECK(records == 1);
    CHECK(generations == 1);
    REQUIRE(sizes.size() >= 3);
    CHECK(sizes[0] == 1);
    CHECK(sizes[1] == 2);
    REQUIRE(ranked.size() == 3);
    CHECK(ranked.front().match.candidateDocument == factory);
    CHECK(ranked.front().match.renders == 2);
    for (std::size_t index = 1; index < ranked.size(); ++index) {
        const auto& sound = ranked[index];
        CHECK(sound.match.after.loss >= ranked[index - 1].match.after.loss);
        CHECK(sound.match.renders >= 6);
        CHECK(sound.match.renders <= 20);
        REQUIRE(sound.match.candidateDocument);
        CHECK(sound.match.startingDocument == factory);
        REQUIRE(sound.audio.size() == 2);
        const auto draw = sound.match.renders / 2 - 1;
        for (std::size_t clip = 0; clip < 2; ++clip) {
            CHECK(sound.match.clipAfter[clip].valid);
            CHECK(sound.audio[clip].samples == tone(440.0 + clip * 110.0 + (10 - draw) * 40.0).samples);
        }
    }
}

TEST_CASE("PRISM factory refinement failure keeps the initialized candidate")
{
    const auto factory = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes { {0.10, 0.80, 60, 261.6256, 0.95F} };
    const auto reference = renderNative(*target, {notes, 0, 48000, 50400}, {});
    REQUIRE(reference.ok());
    app::PrismProposalMatchRequest request;
    request.document = factory;
    request.clips[0] = {reference, notes};
    request.proposals = {{factory, {}, {}, {}, 1, true}};
    request.refinementGenerations = 150;
    std::size_t calls = 0;
    std::vector<app::PrismPairMatchResult> updates;
    const auto result = app::runPrismProposalMatch(request,
        [&](const preset::PresetDocument& document, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            if (++calls == 2)
                return app::PrismRenderAudio {{}, {}, {}, {}, "synthetic refinement failure"};
            return renderNative(document, render, cancelled);
        },
        [] { return true; }, {},
        [&](const app::PrismPairMatchResult& update) { updates.push_back(update); });
    REQUIRE(result.status == app::PrismFieldMatchStatus::RenderFailed);
    CHECK(result.error == "synthetic refinement failure");
    REQUIRE(result.candidateDocument != nullptr);
    CHECK(result.candidateDocument == factory);
    CHECK(result.candidateDocument->valid());
    CHECK(result.startingDocument == factory);
    CHECK(result.renders == 2);
    CHECK(result.renders == calls);
    CHECK(result.refinementIncomplete);
    REQUIRE(updates.size() == 1);
    CHECK(updates.front().renders == 1);
    CHECK_FALSE(updates.front().refinementIncomplete);
    CHECK(updates.front().candidateDocument == factory);
    CHECK(result.before.valid);
    CHECK(result.after.valid);
}

TEST_CASE("PRISM indexes factory presets by content and stops on cancellation")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-factory-index-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup { folder };
    std::filesystem::create_directory(folder / "first");
    std::filesystem::create_directory(folder / "second");
    const auto known = folder / "first" / "same.equatorpreset";
    const auto changed = folder / "second" / "same.equatorpreset";
    { std::ofstream file(known, std::ios::binary); file << "known"; }
    { std::ofstream file(changed, std::ios::binary); file << "changed"; }
    const auto index = app::indexPrismFactoryPresets(
        { changed, folder / "missing.equatorpreset", known });
    REQUIRE(index.has_value());
    const auto found = index->find(
        "7117fff2d0fd294462b3c802b7cb8753579f23f3946b99cf55f38e873f013f10");
    REQUIRE(found != index->end());
    CHECK(found->second == known);
    CHECK(index->size() == 2);
    CHECK_FALSE(app::indexPrismFactoryPresets(
        { known }, [] { return true; }).has_value());
}

TEST_CASE("PRISM factory ranking skips Equator 1 and uneditable presets before the four-start limit")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-factory-editability-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };

    const auto bundled = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    const auto model = app::ensurePrismJointModel(bundled / "factory-match-model.json");
    REQUIRE(model.error.empty());
    const auto reference = spectralAudio(96000, [](const auto frame, const auto) {
        return spectralTone(frame, 220.0);
    });
    const auto probe = app::probePrismJointModel(model, reference);
    REQUIRE(probe.has_value());
    std::vector<std::pair<float, int>> ranked;
    for (std::size_t index = 0; index < probe->classLogits.size(); ++index)
        ranked.emplace_back(probe->classLogits[index], static_cast<int>(index));
    std::sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
        return left.first > right.first;
    });
    REQUIRE(ranked.size() >= 6);
    REQUIRE(ranked[3].first > ranked[4].first);
    REQUIRE(ranked[4].first > ranked[5].first);

    std::vector<std::string> sourceBytes;
    std::vector<std::filesystem::path> paths;
    const std::array<std::string, 4> unsupported { "1.9.0", "1.12.1", "1.8.0", "2.0.5" };
    for (std::size_t index = 0; index < 6; ++index) {
        const auto uuid = std::string(31, '0') + std::to_string(index + 1);
        auto bytes = preset::emitInitMpe(uuid);
        if (index < 4 || index == 5) {
            const auto version = bytes.find("2.0.11");
            REQUIRE(version != std::string::npos);
            bytes.replace(version, 6, index < 4 ? unsupported[index] : "2.0.9");
        }
        const auto parsed = preset::parse(bytes);
        REQUIRE(parsed.document != nullptr);
        if (index < 4) {
            CHECK_FALSE(parsed.valid());
            CHECK(preset::playable(*parsed.document));
            CHECK_FALSE(preset::canUpgradeTo2011(*parsed.document));
            CHECK(preset::isEquator1Version(parsed.document->version().value) == (index < 2));
        } else if (index == 5) {
            CHECK_FALSE(parsed.valid());
            CHECK(preset::canUpgradeTo2011(*parsed.document));
        } else {
            CHECK(parsed.valid());
        }
        const auto path = folder / (std::to_string(index) + ".equatorpreset");
        { std::ofstream file(path, std::ios::binary); file << bytes; }
        paths.push_back(path);
        sourceBytes.push_back(std::move(bytes));
    }

    std::ifstream labelsFile(model.labels, std::ios::binary);
    REQUIRE(labelsFile.good());
    const std::string labelsBytes {
        std::istreambuf_iterator<char>(labelsFile), std::istreambuf_iterator<char>()
    };
    const auto labels = juce::JSON::parse(labelsBytes);
    REQUIRE(labels.getDynamicObject() != nullptr);
    const auto labelsPath = folder / "labels.json";
    const auto writeLabels = [&](const std::size_t count) {
        juce::var presets = new juce::DynamicObject();
        for (std::size_t index = 0; index < count; ++index) {
            juce::var row = new juce::DynamicObject();
            row.getDynamicObject()->setProperty("sha256",
                juce::String(solstice::win::sha256Bytes(sourceBytes[index]).sha256));
            presets.getDynamicObject()->setProperty(std::to_string(ranked[index].second).c_str(), row);
        }
        labels.getDynamicObject()->setProperty("presets", presets);
        std::ofstream(labelsPath, std::ios::binary) << juce::JSON::toString(labels).toStdString();
    };
    writeLabels(paths.size());
    const app::PrismJointModel fixtureModel { model.onnx, labelsPath, {} };

    app::PrismFieldMatchRequest request;
    request.document = proofDocument(0.65);
    request.reference = reference;
    request.notes = {{0.10, 0.80, 57, 220.0, 0.95F}};
    request.pinned = {"Filter 1 Cutoff"};
    bool cancel = false;
    std::vector<std::string> rendered;
    const auto renderer = [&](const preset::PresetDocument& document,
                              const app::PrismRenderRequest&,
                              const std::function<bool()>&) {
        rendered.push_back(document.uuid().value);
        CHECK(document.valid());
        CHECK(document.version().value == "2.0.11");
        CHECK(std::stod(value(document, "Filter 1 Cutoff")) == doctest::Approx(0.65));
        return reference;
    };
    const auto result = app::runPrismJointFieldMatch(request, paths, fixtureModel, renderer,
        [] { return true; }, [&] { return cancel; },
        [&](const app::PrismPairMatchResult&) { cancel = true; });
    REQUIRE(result.has_value());
    CHECK(result->status == app::PrismFieldMatchStatus::Cancelled);
    REQUIRE(result->candidateDocument != nullptr);
    CHECK(result->candidateDocument->uuid().value == std::string(31, '0') + "5");
    CHECK(result->candidateDocument->valid());
    CHECK(std::find(rendered.begin(), rendered.end(), std::string(31, '0') + "6") != rendered.end());
    for (std::size_t index = 0; index < 4; ++index)
        CHECK(std::find(rendered.begin(), rendered.end(), std::string(31, '0')
            + std::to_string(index + 1)) == rendered.end());

    writeLabels(3);
    rendered.clear();
    const auto none = app::runPrismJointFieldMatch(request,
        {paths.begin(), paths.begin() + 3}, fixtureModel, renderer, [] { return true; });
    REQUIRE(none.has_value());
    CHECK(none->status == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(none->error.find("editable factory preset") != std::string::npos);
    CHECK(none->error.find("Equator2") != std::string::npos);
    CHECK(none->candidateDocument == nullptr);
    CHECK(rendered.empty());
    for (std::size_t index = 0; index < paths.size(); ++index) {
        std::ifstream file(paths[index], std::ios::binary);
        const std::string actual { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
        CHECK(actual == sourceBytes[index]);
    }
}

TEST_CASE("PRISM factory model reports a missing manifest and preserves explicit errors")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-model-manifest-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };
    const auto manifest = folder / "factory-match-model.json";
    const auto model = app::ensurePrismJointModel(manifest);
    CHECK(model.error.find("manifest") != std::string::npos);
    app::PrismFieldMatchRequest request;
    const auto result = app::runPrismJointFieldMatch(
        request, {}, model, {}, [] { return true; });
    REQUIRE(result.has_value());
    CHECK(result->status == app::PrismFieldMatchStatus::InvalidInput);
    CHECK(result->error == model.error);
    CHECK(result->candidateDocument == nullptr);
}

TEST_CASE("PRISM From scratch never falls back when its bundled model is absent")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-scratch-model-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };
    const auto manifest = folder / "scratch-match-model.json";
    auto model = app::ensurePrismScratchModel(manifest);
    CHECK(model.onnx.empty());
    CHECK(model.error.find("From scratch") != std::string::npos);
    CHECK(model.error.find("Restore") != std::string::npos);
    std::ofstream(manifest) << "{\"schemaVersion\":1,\"id\":\"prism-scratch-match\","
        "\"delivery\":\"download\",\"fileName\":\"scratch-model.onnx\"}";
    model = app::ensurePrismScratchModel(manifest);
    CHECK(model.onnx.empty());
    CHECK(model.error.find("pin is invalid") != std::string::npos);
    model = app::ensurePrismScratchModel(manifest, [] { return true; });
    CHECK(model.error.find("stopped") != std::string::npos);
}

app::PrismScratchPrediction scratchFixture()
{
    const auto path = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    std::ifstream stream(path);
    REQUIRE(stream);
    const std::string bytes {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const auto data = juce::JSON::parse(bytes);
    const auto* outputs = data["outputs"].getArray();
    REQUIRE(outputs);
    app::PrismScratchPrediction prediction;
    prediction.continuous.assign(40, 0.5F);
    prediction.categorical.assign(42, -10.0F);
    prediction.topology.assign(20, -10.0F);
    prediction.active.assign(58, -10.0F);
    int categorical = 0, topology = 0;
    for (int index = 0; index < outputs->size(); ++index) {
        const auto& item = (*outputs)[index];
        const auto id = item["id"].toString().toStdString();
        const auto kind = item["kind"].toString().toStdString();
        if (kind == "continuous") {
            if (id == "Source 1 Level" || id == "Source 1 Coarse" || id == "Filter 1 Cutoff"
                || id == "Filter 1 Resonance" || id == "Amp Envelope Attack" || id == "Amp Envelope Decay"
                || id == "Amp Envelope Sustain" || id == "Amp Envelope Release")
                prediction.active[index] = 10.0F;
            continue;
        }
        const auto* choices = item["choices"].getArray();
        REQUIRE(choices);
        int selected = 0;
        if (id == "Source 1 Enabled" || id == "Filter 1 Enabled") selected = 1;
        if (id == "Source 1 Type" || id == "Source 2 Type" || id == "Filter 1 Type" || id == "Source 1 Wavetable Asset"
            || id == "Source 1 Wavetable Unison") prediction.active[index] = 10.0F;
        if (kind == "categorical") {
            prediction.categorical[categorical + selected] = 10.0F;
            categorical += choices->size();
        } else {
            prediction.topology[topology + selected] = 10.0F;
            topology += choices->size();
        }
    }
    return prediction;
}

struct ScratchHead
{
    int active = -1, offset = -1, width = 0;
};

ScratchHead scratchHead(const std::string& id)
{
    const auto path = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    std::ifstream stream(path);
    REQUIRE(stream);
    const std::string bytes {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const auto data = juce::JSON::parse(bytes);
    const auto* outputs = data["outputs"].getArray();
    REQUIRE(outputs);
    int categorical = 0, topology = 0, continuous = 0;
    for (int index = 0; index < outputs->size(); ++index) {
        const auto& output = (*outputs)[index];
        const auto kind = output["kind"].toString().toStdString();
        if (kind == "continuous") {
            if (output["id"].toString().toStdString() == id)
                return { index, continuous, 1 };
            ++continuous;
            continue;
        }
        const auto width = output["choices"].getArray()->size();
        if (output["id"].toString().toStdString() == id)
            return { index, kind == "categorical" ? categorical : topology, width };
        if (kind == "categorical") categorical += width;
        else topology += width;
    }
    FAIL("Unknown scratch head: " << id);
    return {};
}

void scratchSelect(std::vector<float>& logits, const std::string& id, const int choice)
{
    const auto head = scratchHead(id);
    REQUIRE(choice >= 0);
    REQUIRE(choice < head.width);
    for (int index = 0; index < head.width; ++index)
        logits[static_cast<std::size_t>(head.offset + index)] = index == choice ? 10.0F : -10.0F;
}

TEST_CASE("PRISM From scratch materializes synthetic output on the neutral scaffold and keeps pins")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    const auto neutral = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(neutral.document);
    CHECK(neutral.error.empty());
    CHECK(value(*neutral.document, "Source 1 Enabled") == "1.0");
    CHECK(value(*neutral.document, "Source 2 Enabled") == "0.0");
    CHECK(value(*neutral.document, "Filter 1 Enabled") == "1.0");
    CHECK(value(*neutral.document, "Filter 1 Cutoff") == "0.5");
    CHECK(neutral.document->wavetableSlots().front().id.value == "sine");
    const auto scaffold = preset::parse(preset::emitInitMpe("00000000000000000000000000000000"));
    REQUIRE(scaffold.valid());
    REQUIRE(neutral.document->connections().size() == scaffold.document->connections().size());
    for (std::size_t index = 0; index < scaffold.document->connections().size(); ++index) {
        const auto& expected = scaffold.document->connections()[index];
        const auto& actual = neutral.document->connections()[index];
        CHECK(actual.source == expected.source);
        CHECK(actual.destination == expected.destination);
        CHECK(actual.weight.value == expected.weight.value);
    }
    CHECK(std::find(neutral.controls.begin(), neutral.controls.end(), "Source 1 Coarse") == neutral.controls.end());
    CHECK(std::find(neutral.controls.begin(), neutral.controls.end(), "Filter 1 Cutoff") != neutral.controls.end());
    const auto pin = setValue(parseFixture(), "Filter 1 Cutoff", "0.75");
    const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction, pin, {"Filter 1 Cutoff"});
    REQUIRE(pinned.document);
    CHECK(value(*pinned.document, "Filter 1 Cutoff") == "0.75");
    CHECK(value(*pin, "Filter 1 Cutoff") == "0.75");
    prediction.continuous[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(app::decodePrismScratchPrediction(vocabulary, prediction).document);
    prediction = scratchFixture();
    prediction.categorical.pop_back();
    CHECK_FALSE(app::decodePrismScratchPrediction(vocabulary, prediction).document);
}

TEST_CASE("PRISM From scratch keeps detected pitch unless the user pins Source 1 Coarse")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    for (const float estimate : {0.375F, 0.542F, 0.625F}) {
        prediction.continuous.front() = estimate; // Source 1 Coarse is the first continuous output.
        const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
        REQUIRE(decoded.document);
        CHECK(std::stod(value(*decoded.document, "Source 1 Coarse")) == 0.0);
    }
    for (const auto* octave : {"-0.25", "0.25"}) {
        const auto pin = setValue(parseFixture(), "Source 1 Coarse", octave);
        const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction, pin, {"Source 1 Coarse"});
        REQUIRE(pinned.document);
        CHECK(value(*pinned.document, "Source 1 Coarse") == octave);
    }
}

TEST_CASE("PRISM From scratch uses the wavetable after pins to select Position")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    const std::string position = "Source 1 Wavetable Position";
    const std::string asset = "Source 1 Wavetable Asset";
    const auto head = scratchHead(position);
    auto prediction = scratchFixture();
    prediction.continuous[head.offset] = 0.25F;
    prediction.active[head.active] = -10.0F;
    const auto sine = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(sine.document);
    scratchSelect(prediction.categorical, asset, 5);
    const auto morph = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(morph.document);
    CHECK(value(*morph.document, position) == "0.25");
    CHECK(std::count(morph.controls.begin(), morph.controls.end(), position) == 1);

    prediction.active[head.active] = 10.0F;
    const auto pinnedSine = app::decodePrismScratchPrediction(vocabulary, prediction, sine.document, {asset});
    REQUIRE(pinnedSine.document);
    CHECK(pinnedSine.document->wavetableSlots().front().id.value == "sine");
    CHECK(value(*pinnedSine.document, position) == value(*sine.document, position));
    CHECK(std::count(pinnedSine.controls.begin(), pinnedSine.controls.end(), position) == 0);

    prediction = scratchFixture();
    const auto source = setValue(morph.document, position, "0.75");
    const auto pinnedMorph = app::decodePrismScratchPrediction(vocabulary, prediction, source, {"Source 1 Wavetable"});
    REQUIRE(pinnedMorph.document);
    CHECK(pinnedMorph.document->wavetableSlots().front().id.value == "scratch-morph");
    CHECK(value(*pinnedMorph.document, position) == "0.5");
    CHECK(std::count(pinnedMorph.controls.begin(), pinnedMorph.controls.end(), position) == 1);
    const auto pinnedBoth = app::decodePrismScratchPrediction(vocabulary, prediction, source, {asset, position});
    REQUIRE(pinnedBoth.document);
    CHECK(value(*pinnedBoth.document, position) == "0.75");
}

TEST_CASE("PRISM From scratch skips bypassed effects but still refines Source 1 Level")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    const std::string level = "Source 1 Level", mix = "Effect 1 Chorus Dry / Wet", bypass = "Effects Bypass";
    auto prediction = scratchFixture();
    for (const auto* field : {"Filter 1 Cutoff", "Filter 1 Resonance", "Amp Envelope Attack",
                              "Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Release"})
        prediction.active[scratchHead(field).active] = -10.0F;
    scratchSelect(prediction.topology, "Effect 1 Enabled", 1);
    scratchSelect(prediction.categorical, "Effect 1 Type", 1);
    prediction.active[scratchHead(mix).active] = 10.0F;
    prediction.continuous[scratchHead(mix).offset] = 0.375F;
    const auto active = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(active.document);
    REQUIRE((active.controls == std::vector<std::string>{level, mix}));
    REQUIRE(std::stod(value(*active.document, mix)) == 0.375);

    const auto source = setValue(active.document, bypass, "1.0");
    const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction, source, {bypass});
    REQUIRE(decoded.document);
    REQUIRE(decoded.controls == std::vector<std::string>{level});
    CHECK(*decoded.document->bytes() == *source->bytes());

    app::PrismRefinementRequest request;
    request.document = decoded.document;
    request.controls = decoded.controls;
    request.pinned = {bypass};
    request.clips = {{"fit", {{48000, 2, 12000, std::vector<float>(24000, 0.1F)}, {{0.01, 0.15, 57, 220.0, 1.0F}}}}};
    int scored = 0;
    request.evaluated = [&](const auto& snapshot, std::size_t, const auto&) {
        ++scored;
        if (scored == 2)
            CHECK(value(*snapshot.document, level) != value(*source, level));
        CHECK(value(*snapshot.document, bypass) == value(*source, bypass));
        CHECK(value(*snapshot.document, mix) == value(*source, mix));
    };
    const auto result = app::runPrismRefinement(request, {}, {}, [&] { return scored >= 2; });
    INFO(result.error);
    REQUIRE(result.status == app::PrismRefinementStatus::Cancelled);
    CHECK(result.controls == decoded.controls);
    CHECK(result.renders >= 2);
    CHECK(scored >= 2);

    request.controls = active.controls;
    const auto invalid = app::runPrismRefinement(request);
    CHECK(invalid.status == app::PrismRefinementStatus::InvalidInput);
    CHECK(invalid.renders == 0);

    prediction.active[scratchHead(level).active] = -10.0F;
    const auto empty = app::decodePrismScratchPrediction(vocabulary, prediction, source, {bypass});
    REQUIRE(empty.document);
    CHECK(empty.controls.empty());
    CHECK(value(*empty.document, bypass) == value(*source, bypass));
    CHECK(value(*empty.document, mix) == value(*source, mix));
}

TEST_CASE("PRISM replays fixed morph Position winners on unseen notes")
{
    const auto* replay = std::getenv("SOLSTICE_PRISM_MORPH_REPLAY");
    if (! replay || std::string(replay) != "1") return;

    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    const std::string position = "Source 1 Wavetable Position";
    auto prediction = scratchFixture();
    scratchSelect(prediction.categorical, "Source 1 Wavetable Asset", 5);
    prediction.continuous[scratchHead(position).offset] = 0.25F;
    const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(decoded.document);
    REQUIRE(std::count(decoded.controls.begin(), decoded.controls.end(), position) == 1);
    const auto target = setValue(decoded.document, position, "0.82");
    const app::PrismRenderRequest fit {{{0.01, 0.21, 57, 220.0, 1.0F}}, 0, 48000, 14400};
    const auto reference = app::renderPrismNotes(*target, fit, {});
    REQUIRE(reference.ok());
    std::array<app::PrismRefinementResult, 2> winners;
    for (std::size_t arm = 0; arm < winners.size(); ++arm) {
        app::PrismRefinementRequest request;
        request.clips = {{"fit", {reference, fit.notes}}};
        request.seed = 941;
        request.generations = 150;
        request.population = 8;
        request.controls = {"Source 1 Level"};
        if (arm == 0) {
            // The old decoder left Position at the scaffold value and omitted it from the search.
            request.document = setValue(decoded.document, position, value(*parseFixture(), position));
        } else {
            request.document = decoded.document;
            request.controls.push_back(position);
        }
        winners[arm] = app::runPrismRefinement(request);
        INFO(winners[arm].error);
        REQUIRE(winners[arm].status == app::PrismRefinementStatus::Completed);
        REQUIRE(winners[arm].renders == 1 + request.generations * request.population);
        REQUIRE(winners[arm].best.document);
    }
    const app::PrismRenderRequest unseen {
        {{0.01, 0.17, 64, 329.6276, 1.0F}, {0.21, 0.41, 69, 440.0, 1.0F}}, 0, 48000, 24000};
    const auto second = app::renderPrismNotes(*target, unseen, {});
    REQUIRE(second.ok());
    std::array<double, 2> losses {};
    for (std::size_t arm = 0; arm < winners.size(); ++arm) {
        const auto& winner = winners[arm].best;
        const auto audio = app::renderPrismNotes(*winner.document, unseen, {});
        const auto score = app::scorePrismRefinementAudio(second, audio);
        REQUIRE(score.valid);
        losses[arm] = score.loss;
        MESSAGE("arm=" << arm << " renders=" << winners[arm].renders << " fit=" << winner.combined.loss
                << " replay=" << score.loss << " position=" << value(*winner.document, position));
    }
    CHECK(losses[1] < losses[0]);
}

TEST_CASE("PRISM From scratch enabled parents own type choices even when their active heads are off")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    const std::array<std::pair<std::string, int>, 6> types {{
        {"Source 1 Type", 0}, {"Source 2 Type", 1}, {"Filter 1 Type", 2},
        {"Effect 1 Type", 1}, {"Effect 2 Type", 2}, {"Effect 3 Type", 3}
    }};
    for (const auto& [id, choice] : types) {
        auto prediction = scratchFixture();
        const auto parent = id.substr(0, id.size() - 5) + " Enabled";
        scratchSelect(prediction.topology, parent, 1);
        scratchSelect(prediction.categorical, id, choice);
        prediction.active[static_cast<std::size_t>(scratchHead(id).active)] = -10.0F;
        const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
        REQUIRE(decoded.document);
        CHECK(decoded.error.empty());
        const auto type = id == "Source 2 Type" ? "2.0"
            : id == "Filter 1 Type" ? "2.0" : id == "Effect 1 Type" ? "4.0"
            : id == "Effect 2 Type" ? "5.0" : id == "Effect 3 Type" ? "8.0" : "0.0";
        CHECK(value(*decoded.document, id) == type);
        if (id == "Source 2 Type")
            CHECK(value(*decoded.document, "Source 2 Enabled") == "1.0");
        const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction,
            setValue(parseFixture(), "Filter 1 Cutoff", "0.75"), {"Filter 1 Cutoff"});
        REQUIRE(pinned.document);
        CHECK(value(*pinned.document, "Filter 1 Cutoff") == "0.75");
        scratchSelect(prediction.topology, parent, 0);
        prediction.active[static_cast<std::size_t>(scratchHead(id).active)] = 10.0F;
        if (id == "Source 1 Type") {
            scratchSelect(prediction.topology, "Source 2 Enabled", 1);
            scratchSelect(prediction.categorical, "Source 2 Type", 1);
        }
        const auto disabled = app::decodePrismScratchPrediction(vocabulary, prediction);
        REQUIRE(disabled.document);
        CHECK(value(*disabled.document, parent) == "0.0");
    }
    auto prediction = scratchFixture();
    scratchSelect(prediction.topology, "Source 2 Enabled", 1);
    scratchSelect(prediction.categorical, "Source 2 Type", 1);
    prediction.active[static_cast<std::size_t>(scratchHead("Source 2 Type").active)] = -10.0F;
    const auto pin = setValue(parseFixture(), "Source 2 Type", "0.0");
    const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction, pin, {"Source 2 Type"});
    REQUIRE(pinned.document);
    CHECK(value(*pinned.document, "Source 2 Type") == "0.0");
    CHECK(value(*pinned.document, "Source 2 Enabled") == "1.0");
}

TEST_CASE("PRISM From scratch restores an inactive Noise Level and keeps pins")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    scratchSelect(prediction.topology, "Source 2 Enabled", 1);
    scratchSelect(prediction.categorical, "Source 2 Type", 1);
    const std::string level = "Source 2 Level";
    const auto head = scratchHead(level);
    prediction.continuous[head.offset] = 0.125F;
    prediction.active[head.active] = -10.0F;
    const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(decoded.document);
    CHECK(value(*decoded.document, level) == "0.125");
    CHECK(std::count(decoded.controls.begin(), decoded.controls.end(), level) == 1);
    const auto pin = setValue(parseFixture(), level, "0.25");
    const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction, pin, {level});
    REQUIRE(pinned.document);
    CHECK(value(*pinned.document, level) == "0.25");
    for (const auto& parent : {"Source 2 Enabled", "Source 2 Type"}) {
        const auto changed = app::decodePrismScratchPrediction(vocabulary, prediction,
            setValue(pin, parent, "0.0"), {parent});
        REQUIRE(changed.document);
        CHECK(std::count(changed.controls.begin(), changed.controls.end(), level) == 0);
    }
    prediction.active[head.active] = 10.0F;
    const auto active = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(active.document);
    CHECK(active.controls == decoded.controls);
    CHECK(value(*active.document, level) == value(*decoded.document, level));
}

TEST_CASE("PRISM From scratch uses the training envelope for active Filter 1 sweeps and keeps pins")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    const auto weight = scratchHead("Envelope 2:0->Filter 1:0");
    const auto decay = scratchHead("Envelope 2 Decay");
    prediction.continuous[weight.offset] = 0.375F;
    prediction.continuous[decay.offset] = 0.25F;
    prediction.active[decay.active] = 10.0F;
    const auto scaffold = parseFixture();
    const auto unchanged = [&] {
        const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
        REQUIRE(decoded.document);
        for (const auto* id : {"Envelope 2 Attack", "Envelope 2 Sustain"})
            CHECK(value(*decoded.document, id) == value(*scaffold, id));
    };
    unchanged();
    scratchSelect(prediction.topology, "route:enabled:Envelope 2:0->Filter 1:0", 1);
    const auto decoded = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(decoded.document);
    CHECK(std::stod(value(*decoded.document, "Envelope 2 Attack")) == 0.0);
    CHECK(std::stod(value(*decoded.document, "Envelope 2 Sustain")) == 0.0);
    CHECK(std::stod(value(*decoded.document, "Envelope 2 Decay")) == 0.25);
    const auto pins = setValue(setValue(scaffold, "Envelope 2 Attack", "0.125"), "Envelope 2 Sustain", "0.6");
    const auto attack = app::decodePrismScratchPrediction(vocabulary, prediction, pins, {"Envelope 2 Attack"});
    REQUIRE(attack.document);
    CHECK(value(*attack.document, "Envelope 2 Attack") == "0.125");
    CHECK(std::stod(value(*attack.document, "Envelope 2 Sustain")) == 0.0);
    const auto pinned = app::decodePrismScratchPrediction(vocabulary, prediction, pins,
        {"Envelope 2 Attack", "Envelope 2 Sustain"});
    REQUIRE(pinned.document);
    CHECK(value(*pinned.document, "Envelope 2 Attack") == "0.125");
    CHECK(value(*pinned.document, "Envelope 2 Sustain") == "0.6");
    scratchSelect(prediction.topology, "Filter 1 Enabled", 0);
    unchanged();
    scratchSelect(prediction.topology, "Filter 1 Enabled", 1);
    prediction.continuous[weight.offset] = 0.5F;
    unchanged();
}

TEST_CASE("PRISM From scratch route topology owns the weight and rejects malformed predictions")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    std::ifstream stream(vocabulary);
    REQUIRE(stream);
    const std::string bytes {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const auto data = juce::JSON::parse(bytes);
    const auto* outputs = data["outputs"].getArray();
    REQUIRE(outputs);
    int continuous = 0, topology = 0;
    int routeActive = -1, routeWeightActive = -1, routeTopology = -1, routeWeight = -1, frequency = -1;
    for (int index = 0; index < outputs->size(); ++index) {
        const auto& output = (*outputs)[index];
        const auto id = output["id"].toString().toStdString();
        const auto kind = output["kind"].toString().toStdString();
        if (id == "route:enabled:LFO 1:0->Filter 1:0") {
            routeActive = index;
            routeTopology = topology;
        } else if (id == "LFO 1:0->Filter 1:0") {
            routeWeightActive = index;
            routeWeight = continuous;
            prediction.active[index] = -10.0F;
        } else if (id == "LFO 1 Frequency") {
            frequency = index;
            prediction.active[index] = 10.0F;
        }
        if (kind == "continuous") ++continuous;
        else if (kind == "topology") topology += output["choices"].getArray()->size();
    }
    REQUIRE(routeActive >= 0);
    REQUIRE(routeWeightActive >= 0);
    REQUIRE(routeTopology >= 0);
    REQUIRE(routeWeight >= 0);
    REQUIRE(frequency >= 0);
    prediction.topology[routeTopology] = -10.0F;
    prediction.topology[routeTopology + 1] = 10.0F;
    prediction.active[routeActive] = -10.0F;
    prediction.continuous[routeWeight] = 0.75F;
    const auto route = [](const preset::PresetDocument& document) {
        const auto& connections = document.connections();
        return std::find_if(connections.begin(), connections.end(), [](const auto& item) {
            return item.source == "LFO 1:0" && item.destination == "Filter 1:0";
        });
    };
    const auto enabled = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(enabled.document);
    CHECK(enabled.error.empty());
    REQUIRE(route(*enabled.document) != enabled.document->connections().end());
    CHECK(std::stod(route(*enabled.document)->weight.value) == 1.0);
    CHECK(std::find(enabled.controls.begin(), enabled.controls.end(), "LFO 1 Frequency") != enabled.controls.end());
    prediction.topology[routeTopology] = 10.0F;
    prediction.topology[routeTopology + 1] = -10.0F;
    prediction.active[routeWeightActive] = 10.0F;
    prediction.active[frequency] = 10.0F;
    const auto disabled = app::decodePrismScratchPrediction(vocabulary, prediction);
    REQUIRE(disabled.document);
    CHECK(route(*disabled.document) == disabled.document->connections().end());
    CHECK(std::find(disabled.controls.begin(), disabled.controls.end(), "LFO 1 Frequency") == disabled.controls.end());
    prediction.topology[routeTopology] = -10.0F;
    prediction.topology[routeTopology + 1] = 10.0F;
    prediction.continuous[routeWeight] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(app::decodePrismScratchPrediction(vocabulary, prediction).document);
}

TEST_CASE("PRISM From scratch rejects unsupported active topology and invalid pins")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    auto prediction = scratchFixture();
    scratchSelect(prediction.topology, "Effect 1 Enabled", 1);
    scratchSelect(prediction.categorical, "Effect 1 Type", 0);
    prediction.active[static_cast<std::size_t>(scratchHead("Effect 1 Type").active)] = -10.0F;
    const auto unsupported = app::decodePrismScratchPrediction(vocabulary, prediction);
    CHECK_FALSE(unsupported.document);
    CHECK(unsupported.error.find("effect type is unsupported: Effect 1 Type") != std::string::npos);
    prediction = scratchFixture();
    prediction.active[0] = -10.0F;
    const auto missingAsset = app::decodePrismScratchPrediction(vocabulary, prediction);
    CHECK_FALSE(missingAsset.document);
    CHECK(missingAsset.error.find("active wavetable") != std::string::npos);
    prediction = scratchFixture();
    const auto pin = parseFixture();
    CHECK_FALSE(app::decodePrismScratchPrediction(vocabulary, prediction, pin, {"Not a control"}).document);
    const auto invalid = setValue(pin, "Source 2 Type", "1.0");
    const auto invalidPin = app::decodePrismScratchPrediction(vocabulary, prediction, invalid, {"Source 2 Type"});
    CHECK_FALSE(invalidPin.document);
    CHECK(invalidPin.error.find("pin is invalid: Source 2 Type") != std::string::npos);
}

TEST_CASE("PRISM From scratch rejects enabled source pins outside its topology and preserves disabled pins")
{
    const auto vocabulary = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "scratch-model.json";
    const auto prediction = scratchFixture();
    for (int slot = 3; slot <= 6; ++slot) {
        const auto id = "Source " + std::to_string(slot) + " Enabled";
        const auto enabled = setValue(parseFixture(), id, "1.0");
        const auto rejected = app::decodePrismScratchPrediction(vocabulary, prediction, enabled, {id});
        CHECK_FALSE(rejected.document);
        CHECK(rejected.error.find("does not support an enabled source pin: " + id) != std::string::npos);
        const auto disabled = app::decodePrismScratchPrediction(vocabulary, prediction, parseFixture(), {id});
        REQUIRE(disabled.document);
        CHECK(value(*disabled.document, id) == "0.0");
    }
}

TEST_CASE("PRISM From scratch feature extraction uses training FP16 and stereo mid and side")
{
    const auto silence = spectralAudio(48000);
    const auto silent = app::prismScratchFeatures(silence);
    REQUIRE(silent.size() == 200 * 2 * 128);
    CHECK(std::all_of(silent.begin(), silent.end(), [](const float value) { return value == -11.515625F; }));
    const auto mono = spectralAudio(48000, [](const auto frame, const auto) { return spectralTone(frame, 440.0); });
    const auto mid = app::prismScratchFeatures(mono);
    CHECK(std::any_of(mid.begin(), mid.begin() + 128, [](const float value) { return value > -11.515625F; }));
    CHECK(std::all_of(mid.begin() + 128, mid.begin() + 256, [](const float value) { return value == -11.515625F; }));
    const auto opposite = spectralAudio(48000, [](const auto frame, const auto channel) {
        return channel == 0 ? spectralTone(frame, 440.0) : -spectralTone(frame, 440.0);
    });
    const auto side = app::prismScratchFeatures(opposite);
    CHECK(std::all_of(side.begin(), side.begin() + 128, [](const float value) { return value == -11.515625F; }));
    CHECK(std::any_of(side.begin() + 128, side.begin() + 256, [](const float value) { return value > -11.515625F; }));
    CHECK(std::all_of(side.begin() + 50 * 256, side.end(), [](const float value) { return value == -11.515625F; }));
    const auto longTone = spectralAudio(192000, [](const auto frame, const auto) { return spectralTone(frame, 440.0); });
    const auto full = app::prismScratchFeatures(longTone);
    for (const auto frame : { 174, 175, 199 })
        CHECK(std::any_of(full.begin() + frame * 256, full.begin() + (frame + 1) * 256,
                          [](const float value) { return value > -11.515625F; }));
    auto extra = longTone;
    extra.frames = 192001;
    extra.samples.push_back(1.0F);
    extra.samples.push_back(1.0F);
    CHECK(app::prismScratchFeatures(extra) == full);
    CHECK(app::prismScratchValidFrames(0) == 0);
    CHECK(app::prismScratchValidFrames(96000) == 100);
    CHECK(app::prismScratchValidFrames(167999) == 175);
    CHECK(app::prismScratchValidFrames(168000) == 175);
    CHECK(app::prismScratchValidFrames(168001) == 176);
    CHECK(app::prismScratchValidFrames(192000) == 200);
    CHECK(app::prismScratchValidFrames(192001) == 200);
    auto invalid = mono;
    invalid.samples[0] = std::numeric_limits<float>::infinity();
    CHECK(app::prismScratchFeatures(invalid).empty());
}

TEST_CASE("PRISM From scratch runs actual CPU output and shared native refinement when opted in")
{
    const auto* delivery = std::getenv("SOLSTICE_PRISM_SCRATCH_DELIVERY");
    if (! delivery || ! *delivery) return;
    const auto folder = std::filesystem::path(delivery);
    const auto model = app::ensurePrismScratchModel(folder / "scratch-match-model.json");
    REQUIRE(model.error.empty());
    app::PrismFieldMatchRequest request;
    request.reference = spectralAudio(48000, [](const auto frame, const auto) { return spectralTone(frame, 440.0); });
    request.notes = {{0.1, 0.6, 69, 440.0, 1.0F}};
    std::vector<app::PrismPairMatchResult> snapshots;
    std::vector<app::PrismRankedCandidate> ranked;
    request.ranked = [&](const auto& sounds) { ranked = sounds; };
    const auto result = app::runPrismScratchFieldMatch(request, model, renderNative, [] { return true; }, {},
        [&](const auto& value) { snapshots.push_back(value); });
    REQUIRE(result);
    REQUIRE(result->candidateDocument);
    CHECK(result->startingDocument);
    CHECK(result->after.valid);
    CHECK_FALSE(snapshots.empty());
    REQUIRE_FALSE(ranked.empty());
    CHECK(ranked.size() <= 3);
    REQUIRE(ranked.front().audio.size() == 1);
    CHECK(ranked.front().audio.front().ok());
    CHECK(ranked.front().match.after.loss == result->after.loss);
    CHECK(result->renders >= 1);
}

TEST_CASE("PRISM From scratch rejects unsupported schemas and a different ONNX graph")
{
    const auto root = std::filesystem::path(SOLSTICE_SOURCE_DIR);
    const auto folder = std::filesystem::current_path()
        / ("prism-scratch-contract-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };
    const auto hash = [](const std::filesystem::path& path) {
        auto value = solstice::win::sha256File(path).sha256;
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char part) { return static_cast<char>(std::tolower(part)); });
        return value;
    };
    const auto hashBytes = [](const std::string& bytes) {
        auto value = solstice::win::sha256Bytes(bytes).sha256;
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char part) { return static_cast<char>(std::tolower(part)); });
        return value;
    };
    const auto write = [&](const std::filesystem::path& path, const juce::var& value) {
        std::ofstream(path, std::ios::binary) << juce::JSON::toString(value).toStdString();
    };
    const auto vocabularyPath = root / "tools" / "prism" / "scratch-model.json";
    std::ifstream source(vocabularyPath);
    REQUIRE(source.good());
    const std::string text { std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>() };
    auto metadata = juce::JSON::parse(text);
    REQUIRE(metadata.getDynamicObject() != nullptr);
    auto* object = metadata.getDynamicObject();
    object->setProperty("schema_sha256", juce::String(hash(root / "preset-schema" / "2.0.11.document.json")));
    object->setProperty("field_schema_sha256", juce::String(hash(root / "preset-schema" / "2.0.11.field-values.json")));
    object->setProperty("vocabulary_sha256", juce::String(hash(vocabularyPath)));
    object->setProperty("checkpoint_sha256", juce::String(std::string(64, 'a')));
    juce::var model = new juce::DynamicObject();
    auto* modelObject = model.getDynamicObject();
    modelObject->setProperty("format", "onnx");
    modelObject->setProperty("opset", 17);
    modelObject->setProperty("file", "model.onnx");
    const auto weights = root / "tools" / "prism" / "model.onnx";
    const auto weightHash = hash(weights);
    modelObject->setProperty("sha256", juce::String(weightHash));
    const auto size = static_cast<juce::int64>(std::filesystem::file_size(weights));
    modelObject->setProperty("bytes", size);
    juce::var inputs = new juce::DynamicObject();
    inputs.getDynamicObject()->setProperty("features", juce::JSON::parse("[\"batch\",200,2,128]"));
    inputs.getDynamicObject()->setProperty("valid_frames", juce::JSON::parse("[\"batch\"]"));
    modelObject->setProperty("inputs", inputs);
    juce::var outputs = new juce::DynamicObject();
    outputs.getDynamicObject()->setProperty("continuous", juce::JSON::parse("[40]"));
    outputs.getDynamicObject()->setProperty("categorical_logits", juce::JSON::parse("[42]"));
    outputs.getDynamicObject()->setProperty("topology_logits", juce::JSON::parse("[20]"));
    outputs.getDynamicObject()->setProperty("active_logits", juce::JSON::parse("[58]"));
    modelObject->setProperty("outputs", outputs);
    juce::var positions = new juce::DynamicObject();
    const auto* rows = metadata["outputs"].getArray();
    REQUIRE(rows != nullptr);
    int continuous = 0, categorical = 0, topology = 0;
    for (int index = 0; index < rows->size(); ++index) {
        const auto& row = (*rows)[index];
        const auto kind = row["kind"].toString().toStdString();
        const auto* choices = row["choices"].getArray();
        const auto width = choices == nullptr ? 1 : choices->size();
        juce::var position = new juce::DynamicObject();
        position.getDynamicObject()->setProperty("kind", juce::String(kind));
        position.getDynamicObject()->setProperty("active_index", index);
        position.getDynamicObject()->setProperty("offset", kind == "continuous" ? continuous
            : kind == "categorical" ? categorical : topology);
        positions.getDynamicObject()->setProperty(row["id"].toString().toStdString().c_str(), position);
        if (kind == "continuous") continuous += width;
        else if (kind == "categorical") categorical += width;
        else topology += width;
    }
    modelObject->setProperty("positions", positions);
    object->setProperty("model", model);
    const auto pinPath = folder / "scratch-match-model.json";
    const auto metadataPath = folder / "scratch-match-manifest.json";
    const auto modelPath = folder / "scratch-model.onnx";
    std::filesystem::copy_file(weights, modelPath);
    const auto writePin = [&] {
        write(metadataPath, metadata);
        std::ifstream stream(metadataPath, std::ios::binary);
        const std::string bytes { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
        juce::var pin = new juce::DynamicObject();
        auto* value = pin.getDynamicObject();
        value->setProperty("schemaVersion", 1);
        value->setProperty("id", "prism-scratch-match");
        value->setProperty("version", "prism-scratch-model-v2");
        value->setProperty("delivery", "bundled");
        value->setProperty("fileName", "scratch-model.onnx");
        value->setProperty("sha256", juce::String(weightHash));
        value->setProperty("sizeBytes", size);
        value->setProperty("manifest", "scratch-match-manifest.json");
        value->setProperty("manifest_sha256", juce::String(hashBytes(bytes)));
        value->setProperty("checkpoint_sha256", juce::String(std::string(64, 'a')));
        write(pinPath, pin);
    };
    writePin();
    auto result = app::ensurePrismScratchModel(pinPath);
    INFO(result.error);
    CHECK(result.onnx.empty());
    CHECK(result.error.find("ONNX tensor contract") != std::string::npos);
    const auto bundled = juce::JSON::parse(juce::File((root / "tools" / "prism"
        / "scratch-match-manifest.json").wstring().c_str()));
    REQUIRE(bundled.hasProperty("schema_sha256"));
    object->setProperty("schema_sha256", bundled["schema_sha256"]);
    writePin();
    result = app::ensurePrismScratchModel(pinPath);
    CHECK(result.onnx.empty());
    CHECK(result.error.find("metadata contract differs") != std::string::npos);
    object->setProperty("schema_sha256", juce::String(std::string(64, '0')));
    writePin();
    result = app::ensurePrismScratchModel(pinPath);
    INFO(result.error);
    CHECK(result.onnx.empty());
    CHECK(result.error.find("metadata contract differs") != std::string::npos);
}

TEST_CASE("PRISM From scratch loads the bundled delivery on the native CPU runtime")
{
    const auto* delivery = std::getenv("SOLSTICE_PRISM_SCRATCH_DELIVERY");
    const auto folder = delivery && *delivery ? std::filesystem::path(delivery)
        : std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism";
    const auto manifest = folder / "scratch-match-model.json";
    const auto model = app::ensurePrismScratchModel(manifest);
    CHECK_MESSAGE(model.error.empty(), model.error);
    CHECK(model.onnx == manifest.parent_path() / "scratch-model.onnx");
    CHECK(model.labels == manifest.parent_path() / "scratch-match-manifest.json");
}

TEST_CASE("PRISM factory model verifies its bundled file offline")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-model-cache-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(folder));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };
    const auto manifest = folder / "factory-match-model.json";
    const auto labels = folder / "factory-match-labels.json";
    const std::string hash =
        "2d711642b726b04401627ca9fbac32f5c8530fb1903cc4db02258717921a4881";
    const std::string labelBytes = "{\"model_version\":\"test-v1\",\"model_sha256\":\"" + hash
        + "\",\"model_size\":1,\"controls\":[\"Filter 1 Cutoff\",\"Filter 2 Cutoff\"]}";
    const auto labelHash = solstice::win::sha256Bytes(labelBytes).sha256;
    std::string lowerHash = labelHash;
    std::transform(lowerHash.begin(), lowerHash.end(), lowerHash.begin(),
                   [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    std::ofstream(manifest) << "{\"schemaVersion\":1,\"id\":\"prism-factory-match\","
        "\"version\":\"test-v1\",\"fileName\":\"model.onnx\","
        "\"delivery\":\"bundled\","
        "\"sha256\":\"" << hash << "\",\"sizeBytes\":1,\"labels\":\"factory-match-labels.json\","
        "\"labels_sha256\":\"" << lowerHash << "\"}";
    std::ofstream(labels) << labelBytes;
    const auto bundled = folder / "model.onnx";
    std::ofstream(bundled, std::ios::binary) << "x";
    const auto model = app::ensurePrismJointModel(manifest);
    CHECK(model.error.empty());
    CHECK(model.onnx == bundled);
    CHECK(model.labels == labels);
    auto swapped = labelBytes;
    const auto first = swapped.find("Filter 1");
    const auto second = swapped.find("Filter 2");
    std::swap(swapped[first + 7], swapped[second + 7]);
    REQUIRE(swapped.size() == labelBytes.size());
    std::ofstream(labels, std::ios::trunc) << swapped;
    const auto tampered = app::ensurePrismJointModel(manifest);
    CHECK(tampered.error.find("labels checksum") != std::string::npos);
    std::ofstream(labels, std::ios::trunc) << labelBytes;
    std::ofstream(bundled, std::ios::binary | std::ios::trunc) << "y";
    const auto corrupt = app::ensurePrismJointModel(manifest);
    CHECK(corrupt.error.find("checksum") != std::string::npos);
}

TEST_CASE("PRISM resolves opaque factory asset IDs from local headers")
{
    const auto folder = std::filesystem::current_path()
        / ("prism-model-assets-" + std::to_string(
              std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directories(folder / "Wavetables"));
    REQUIRE(std::filesystem::create_directories(folder / "Samples" / "granular"));
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
    } cleanup { folder };
    const std::string raw = "1234567890abcdef1234567890ABCDEF";
    const std::string header = std::string("ROLI", 4) + std::string(4, '\0') + raw;
    const auto digest = [](const std::string& value) {
        auto hash = solstice::win::sha256Bytes(value).sha256;
        std::transform(hash.begin(), hash.end(), hash.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return hash;
    };
    std::ofstream(folder / "Wavetables" / "one.equatorwavetable", std::ios::binary) << header;
    std::ofstream(folder / "Samples" / "one.roliinstrument", std::ios::binary) << header;
    std::ofstream(folder / "Samples" / "granular" / "ignored.roliinstrument", std::ios::binary) << header;
    CHECK(app::resolvePrismFactoryAsset(folder, "wavetable", digest(raw)) == raw);
    const auto sampler = raw.substr(0, 8) + "-" + raw.substr(8, 4) + "-" + raw.substr(12, 4) + "-"
        + raw.substr(16, 4) + "-" + raw.substr(20);
    CHECK(app::resolvePrismFactoryAsset(folder, "sampler", digest(sampler)) == sampler);
    CHECK_FALSE(app::resolvePrismFactoryAsset(folder, "wavetable", digest("missing")));
}

TEST_CASE("PRISM bundled model accepts finite and masked categorical outputs")
{
    const auto manifest = std::filesystem::path(SOLSTICE_SOURCE_DIR) / "tools" / "prism" / "factory-match-model.json";
    const auto model = app::ensurePrismJointModel(manifest);
    REQUIRE(model.error.empty());
    const auto reference = app::renderPrismNotes(*proofDocument(0.25, 0.01),
        { { { 0.10, 0.80, 60, 261.6256, 0.95F } }, 0, 48000, 57600 }, {});
    REQUIRE(reference.ok());
    const auto result = app::probePrismJointModel(model, reference);
    REQUIRE(result.has_value());
    CHECK_FALSE(result->features.empty());
    CHECK(std::all_of(result->classLogits.begin(), result->classLogits.end(),
                      [](float value) { return std::isfinite(value); }));
}

TEST_CASE("PRISM local matcher model renders a complete proposal")
{
    const auto model = app::findPrismJointModel({});
    const auto* root = std::getenv("SOLSTICE_PRISM_FACTORY_ROOT");
    if (! model || root == nullptr || std::strlen(root) == 0)
        return;
    std::vector<std::filesystem::path> factory;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator iterator(
             std::filesystem::path(root),
             std::filesystem::directory_options::skip_permission_denied,
             error),
         end;
         iterator != end && ! error; iterator.increment(error)) {
        if (iterator->is_regular_file(error)
            && iterator->path().extension() == ".equatorpreset")
            factory.push_back(iterator->path());
    }
    REQUIRE(error.value() == 0);
    REQUIRE(factory.size() > 100);

    const auto starting = proofDocument(0.25, 0.01);
    const auto target = proofDocument(0.65, 0.11);
    const std::vector<app::PrismNote> notes {
        {0.10, 0.80, 60, 261.6256, 0.95F}
    };
    app::PrismFieldMatchRequest request;
    request.document = starting;
    request.notes = notes;
    request.reference = renderNative(
        *target, {notes, 0, 48000, 50400}, {});
    REQUIRE(request.reference.ok());
    std::optional<std::size_t> initializationRenders;
    std::size_t calls = 0;
    const auto result = app::runPrismJointFieldMatch(
        request, factory, *model,
        [&](const preset::PresetDocument& document, const app::PrismRenderRequest& render,
            const std::function<bool()>& cancelled) {
            ++calls;
            return renderNative(document, render, cancelled);
        },
        [] { return true; }, {},
        [&](const app::PrismPairMatchResult& update) {
            if (! initializationRenders.has_value())
                initializationRenders = update.renders;
        });
    REQUIRE(result.has_value());
    const auto completed =
        result->status == app::PrismFieldMatchStatus::Improved
        || result->status == app::PrismFieldMatchStatus::NoImprovement;
    CHECK(completed);
    CHECK(result->error.empty());
    REQUIRE(result->candidateDocument != nullptr);
    CHECK(result->candidateDocument->valid());
    REQUIRE(result->startingDocument != nullptr);
    CHECK(result->startingDocument->valid());
    CHECK(result->before.valid);
    CHECK(result->after.valid);
    if (result->status == app::PrismFieldMatchStatus::Improved)
        CHECK(result->after.loss < result->before.loss);
    else
        CHECK(result->after.loss == doctest::Approx(result->before.loss));
    REQUIRE(initializationRenders.has_value());
    constexpr std::size_t maximumInitializationRenders = 4 * 2;
    constexpr std::size_t generations = 150;
    constexpr std::size_t population = 8;
    CHECK(*initializationRenders > 0);
    CHECK(*initializationRenders <= maximumInitializationRenders);
    CHECK_FALSE(result->refinementIncomplete);
    CHECK(result->renders == *initializationRenders + generations * population);
    CHECK(result->renders == calls);
}

TEST_CASE("PRISM native matcher matches exported fine features and ONNX")
{
    char* modelOverride = nullptr;
    char* probeOverride = nullptr;
    std::size_t modelLength = 0;
    std::size_t probeLength = 0;
    const auto modelError = _dupenv_s(
        &modelOverride, &modelLength, "SOLSTICE_PRISM_MATCH_MODEL");
    const auto probeError = _dupenv_s(
        &probeOverride, &probeLength, "SOLSTICE_PRISM_NATIVE_PROBE");
    const auto modelOptedIn = modelError == 0
        && modelOverride != nullptr && modelLength != 0;
    const auto probeOptedIn = probeError == 0
        && probeOverride != nullptr && probeLength != 0;
    std::free(modelOverride);
    std::free(probeOverride);
    if (! modelOptedIn && ! probeOptedIn)
        return;
    REQUIRE(modelError == 0);
    REQUIRE(probeError == 0);
    REQUIRE(modelOptedIn);
    REQUIRE(probeOptedIn);
    const auto model = app::findPrismJointModel({});
    const auto* expectedPath = std::getenv("SOLSTICE_PRISM_NATIVE_PROBE");
    REQUIRE(model.has_value());
    REQUIRE(expectedPath != nullptr);
    REQUIRE(std::strlen(expectedPath) != 0);
    std::ifstream stream(expectedPath, std::ios::binary);
    REQUIRE(stream.good());
    const std::string bytes {
        std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>()
    };
    const auto expected = juce::JSON::parse(bytes);
    const auto* expectedFeatures = expected["features"].getArray();
    const auto* expectedLogits = expected["class_logits"].getArray();
    REQUIRE(expectedFeatures != nullptr);
    REQUIRE(expectedLogits != nullptr);
    app::PrismRenderAudio audio {
        48000, 2, 168000, std::vector<float>(168000 * 2), {}
    };
    for (std::size_t frame = 0; frame < audio.frames; ++frame) {
        const auto time = static_cast<double>(frame) / 48000.0;
        audio.samples[frame * 2] = static_cast<float>(
            0.2 * std::sin(
                juce::MathConstants<double>::twoPi * 440.0 * time));
        audio.samples[frame * 2 + 1] = static_cast<float>(
            0.1 * std::sin(
                juce::MathConstants<double>::twoPi * 660.0 * time));
    }
    const auto actual = app::probePrismJointModel(*model, audio);
    REQUIRE(actual.has_value());
    REQUIRE(actual->features.size() == expectedFeatures->size());
    REQUIRE(actual->classLogits.size() == expectedLogits->size());
    double featureError = 0.0;
    std::size_t featureErrorIndex = 0;
    double featureSumError = 0.0;
    for (std::size_t index = 0; index < actual->features.size(); ++index) {
        const auto difference = static_cast<double>(
            actual->features[index]
            - static_cast<float>((*expectedFeatures)[static_cast<int>(index)]));
        featureSumError += difference;
        if (std::abs(difference) > featureError) {
            featureError = std::abs(difference);
            featureErrorIndex = index;
        }
    }
    INFO(
        "feature max index=", featureErrorIndex,
        " native=", actual->features[featureErrorIndex],
        " python=", static_cast<float>(
            (*expectedFeatures)[static_cast<int>(featureErrorIndex)]),
        " mean difference=", featureSumError / actual->features.size());
    CHECK(featureError < 5.0e-3);
    double logitError = 0.0;
    for (std::size_t index = 0; index < actual->classLogits.size(); ++index)
        logitError = std::max(
            logitError,
            static_cast<double>(std::abs(
                actual->classLogits[index]
                - static_cast<float>(
                    (*expectedLogits)[static_cast<int>(index)]))));
    CHECK(logitError < 6.0e-2);
}

TEST_CASE("PRISM pair match keeps no candidate after a cancel or a stale input")
{
    PairFixture fixture;
    const auto request = fixture.request();
    // Renders 1 and 2 are the start and renders 3 to 18 search Cut, so
    // render 21 is a trial of R for clip 1.
    constexpr std::size_t releaseRender = 21;

    std::size_t renders = 0;
    bool cancel = false;
    const auto cancelled = app::runPrismPairMatch(
        request,
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& render,
            const std::function<bool()>& stop) {
            if (++renders == releaseRender) {
                cancel = true;
            }
            return renderNative(document, render, stop);
        },
        [] { return true; },
        [&] { return cancel; });
    CHECK(renders == releaseRender);
    CHECK(cancelled.status == app::PrismFieldMatchStatus::Cancelled);
    CHECK(cancelled.candidateDocument == nullptr);
    CHECK(cancelled.changes.empty());

    renders = 0;
    bool current = true;
    const auto stale = app::runPrismPairMatch(
        request,
        [&](const preset::PresetDocument& document,
            const app::PrismRenderRequest& render,
            const std::function<bool()>& stop) {
            if (++renders == releaseRender) {
                current = false;
            }
            return renderNative(document, render, stop);
        },
        [&] { return current; });
    CHECK(renders == releaseRender);
    CHECK(stale.status == app::PrismFieldMatchStatus::Stale);
    CHECK(stale.candidateDocument == nullptr);
}
