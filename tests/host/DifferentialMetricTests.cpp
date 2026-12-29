#include "DifferentialCampaign.h"
#include "DifferentialMetrics.h"

#include <doctest/doctest.h>

#include <functional>
#include <random>

namespace
{
using namespace differential;
using solstice::host::RenderResult;

constexpr std::size_t testFrames = 8 * analysisFrames;
constexpr FrameRange soft {analysisFrames, 4 * analysisFrames};
constexpr FrameRange loud {4 * analysisFrames, 7 * analysisFrames};

RenderResult makeRender (const std::function<double (std::size_t, int)>& sample)
{
    RenderResult render {{}, 48000, 2, testFrames, std::vector<float> (2 * testFrames)};
    for (std::size_t frame = 0; frame < testFrames; ++frame)
        for (int channel = 0; channel < 2; ++channel)
            render.interleavedSamples[2 * frame + static_cast<std::size_t> (channel)]
                = static_cast<float> (sample (frame, channel));
    return render;
}

Features features (const RenderResult& render)
{
    const auto measured = measure (render, 0, testFrames, soft, loud);
    REQUIRE(measured.has_value());
    return *measured;
}

// A 750 Hz tone with a 64-frame period. The right channel is half the left.
Features tone (std::size_t phaseFrames = 0, double gainDb = 0.0, bool firstBlockTransient = false)
{
    const auto gain = std::pow (10.0, gainDb / 20.0);
    return features (makeRender ([=] (std::size_t frame, int channel)
    {
        auto value = 0.5 * gain * std::sin (juce::MathConstants<double>::twoPi
                                            * static_cast<double> (frame + phaseFrames) / 64.0);
        if (firstBlockTransient && frame < 512)
            value += 0.3 * std::sin (juce::MathConstants<double>::twoPi * static_cast<double> (frame) / 8.0);
        return channel == 0 ? value : 0.5 * value;
    }));
}

Features noise (unsigned seed, double gainDb = 0.0)
{
    std::mt19937 generator (seed);
    std::normal_distribution<double> distribution (0.0, 0.1 * std::pow (10.0, gainDb / 20.0));
    std::vector<double> samples (2 * testFrames);
    for (auto& value : samples)
        value = distribution (generator);
    return features (makeRender ([&] (std::size_t frame, int channel)
    {
        return samples[2 * frame + static_cast<std::size_t> (channel)];
    }));
}

Features silence()
{
    return features (makeRender ([] (std::size_t, int) { return 0.0; }));
}

CaseMeasurement pair (std::vector<Features> equator2, std::vector<Features> solstice,
                      bool stochastic = false)
{
    return {std::move (equator2), std::move (solstice), true, stochastic, stochastic};
}
} // namespace

TEST_CASE("differential metrics measure level, octave bands, and onset")
{
    const auto measured = tone();
    CHECK_FALSE(measured.silent);
    CHECK(measured.paired.at ("outputRmsDb").value
          == doctest::Approx (levelDb (std::sqrt ((0.125 + 0.03125) / 2.0))).epsilon (1e-6));
    CHECK(measured.paired.at ("peakDb").value == doctest::Approx (levelDb (0.5)).epsilon (1e-6));
    // 750 Hz is bin 64, the first bin of band 6. Hann leakage puts bin 63 in band 5.
    CHECK(measured.paired.at ("band06Db").value > -2.0);
    CHECK(measured.paired.at ("band05Db").value < -5.0);
    CHECK(measured.paired.at ("band00Db").value < -60.0);
    CHECK(measured.paired.at ("onsetFrame").value == 0.0);
    CHECK(measured.paired.at ("onsetFrame").minimumTolerance == onsetHop);
    CHECK(measured.paired.count ("envelope07Db") == 1);
    CHECK(measured.windows.at ("softLevelDb").size() == 3);
    CHECK(measured.windows.at ("sideToMidDb").size() == 6);
    CHECK(silence().silent);
    CHECK(silence().paired.empty());

    auto late = makeRender ([] (std::size_t frame, int)
    {
        return frame >= 3000 ? 0.5 * std::sin (static_cast<double> (frame)) : 0.0;
    });
    const auto shifted = measure (late, 1000, testFrames - analysisFrames, soft, loud);
    REQUIRE(shifted.has_value());
    CHECK(shifted->paired.at ("onsetFrame").value == 1984.0);
}

TEST_CASE("differential shape metrics keep the original minus 80 dB floor")
{
    CHECK(level (1.0e-5, 1.0).value
          == doctest::Approx (-80.0).epsilon (1e-12));
    CHECK(relativeLevel (1.0e-5, 1.0).value
          == doctest::Approx (-80.0).epsilon (1e-12));
}

TEST_CASE("differential timeline exposes unequal pre-roll and aligns reported latency")
{
    const auto events = fixedMidi (MidiFixture::Velocity);
    const auto note = std::find_if (events.begin(), events.end(),
        [] (const auto& event) { return event.message.isNoteOn(); });
    REQUIRE(note != events.end());
    REQUIRE(note->sampleOffset == preRollFrames + 1024);
    juce::MPEZoneLayout layout;
    for (auto it = events.begin(); it != note; ++it)
    {
        REQUIRE(it->sampleOffset >= solstice::host::HostSession::blockSize);
        REQUIRE(it->sampleOffset < preRollFrames);
        layout.processNextMidiEvent (it->message);
    }
    CHECK(layout.getLowerZone().numMemberChannels == 15);
    CHECK(layout.getLowerZone().perNotePitchbendRange == 48);
    CHECK(layout.getLowerZone().masterPitchbendRange == 2);

    constexpr auto latency = 1U;
    const auto render = [&] (std::size_t delay)
    {
        return makeRender ([=] (std::size_t frame, int)
        {
            return frame >= note->sampleOffset + delay && frame < note->sampleOffset + delay + 5000
                ? 0.5 : 0.0;
        });
    };
    const auto native = render (0);
    const auto reference = render (latency);
    constexpr auto count = testFrames - 2 * analysisFrames;
    const auto analyze = [&] (const RenderResult& samples, std::size_t origin)
    {
        const auto measured = measure (samples, origin, count, soft, {loud.begin, count});
        REQUIRE(measured.has_value());
        return *measured;
    };
    const auto a = analyze (native, preRollFrames);
    const auto b = analyze (reference, preRollFrames + latency);
    CHECK(a.fingerprint == b.fingerprint);
    const auto asymmetric = analyze (reference, preRollFrames + latency - 512);
    CHECK(asymmetric.paired.at ("onsetFrame").value - a.paired.at ("onsetFrame").value == 512.0);
    CHECK(judgeCase (pair ({asymmetric, asymmetric}, {a, a}), {}, {}).status == CaseStatus::Mismatch);
    CHECK_FALSE(measure (reference, preRollFrames + latency, testFrames, soft, loud).has_value());
}

TEST_CASE("differential judgement passes a phase shift and an identical steady tone")
{
    const auto render = [] (double phase)
    {
        return features (makeRender ([=] (std::size_t frame, int channel)
        {
            constexpr double d4 = 293.6648;
            return (channel == 0 ? 0.5 : 0.25) * std::sin (phase
                + juce::MathConstants<double>::twoPi * d4 * static_cast<double> (frame) / 48000.0);
        }));
    };
    const auto a = render (0.0);
    const auto b = render (juce::MathConstants<double>::halfPi);
    CHECK(judgeCase (pair ({a, a}, {b, b}), {}, {}).status
          == CaseStatus::MetricPass);
    CHECK(judgeCase (pair ({a, a}, {a, a}), {}, {}).status
          == CaseStatus::MetricPass);
}

TEST_CASE("differential judgement fails a 0.2 dB level change")
{
    for (const auto gainDb : {0.0, -70.0})
    {
        const auto reference = tone (0, gainDb);
        const auto louder = tone (0, gainDb + 0.2);
        const auto judgement = judgeCase (pair ({reference, reference}, {louder, louder}), {}, {});
        CHECK(judgement.status == CaseStatus::Mismatch);
        CHECK(judgement.stage == "metric");
        const auto rms = std::find_if (judgement.metrics.begin(), judgement.metrics.end(),
            [] (const MetricResult& metric) { return metric.name == "outputRmsDb"; });
        REQUIRE(rms != judgement.metrics.end());
        CHECK(rms->difference() == doctest::Approx (0.2).epsilon (1e-3));
        CHECK_FALSE(rms->matches());
    }
}

TEST_CASE("differential tolerance absorbs an Equator2 first-load transient")
{
    // One repeat has a one-block transient. The repeat spread covers it.
    CHECK(judgeCase (pair ({tone (0, 0.0, true), tone()}, {tone(), tone()}), {}, {}).status
          == CaseStatus::MetricPass);

    // Every case repeat has the transient. Only the anchor load history covers it.
    const auto transient = pair ({tone (0, 0.0, true), tone (0, 0.0, true)}, {tone(), tone()});
    CHECK(judgeCase (transient, {}, {}).status == CaseStatus::Mismatch);
    const auto history = loadHistory ({tone (0, 0.0, true), tone(), tone()});
    CHECK(history.at ("peakDb") > 0.0);
    CHECK(judgeCase (transient, history, loadHistory ({tone(), tone()})).status
          == CaseStatus::MetricPass);
}

TEST_CASE("differential statistics accept a new noise sequence and fail a 0.5 dB change")
{
    const auto judged = judgeCase (
        pair ({noise (1), noise (2), noise (3)}, {noise (4), noise (5), noise (6)}, true), {}, {});
    CHECK(judged.status == CaseStatus::MetricPass);
    for (const auto& metric : judged.metrics)
        CHECK((metric.statistic || metric.name == "onsetFrame"));
    const auto level = std::find_if (judged.metrics.begin(), judged.metrics.end(),
        [] (const MetricResult& metric) { return metric.name == "softLevelDb"; });
    REQUIRE(level != judged.metrics.end());
    CHECK(level->equator2Samples == 3);
    CHECK(level->solsticeSamples == 3);

    const auto louder = judgeCase (
        pair ({noise (1), noise (2), noise (3)},
              {noise (4, 0.5), noise (5, 0.5), noise (6, 0.5)}, true),
        {}, {});
    CHECK(louder.status == CaseStatus::Mismatch);
    CHECK(louder.message == "loudLevelDb");
}

TEST_CASE("deterministic source windows do not claim statistical confidence")
{
    auto deterministic = pair ({tone(), tone()}, {tone(), tone()}, true);
    deterministic.independentStochasticRepeats = false;
    const auto judged = judgeCase (deterministic, {}, {});
    CHECK(judged.status == CaseStatus::MetricPass);
    REQUIRE_FALSE(judged.metrics.empty());
    for (const auto& metric : judged.metrics)
        CHECK_FALSE(metric.statistic);
}

TEST_CASE("differential judgement separates silence, determinism, and repeat blockers")
{
    CHECK(judgeCase (pair ({silence(), silence()}, {silence(), silence()}), {}, {}).status
          == CaseStatus::SilencePass);
    const auto silentReference = judgeCase (pair ({silence(), silence()}, {tone(), tone()}), {}, {});
    CHECK(silentReference.status == CaseStatus::Mismatch);
    CHECK(silentReference.stage == "silence");
    CHECK(judgeCase (pair ({silence(), tone()}, {tone(), tone()}), {}, {}).stage == "repeat-silence");
    auto nonDeterministic = pair ({tone(), tone()}, {tone(), tone()});
    std::vector renders {makeRender ([] (std::size_t, int) { return 0.5; })};
    renders.push_back (renders.front());
    CHECK(exactRepeats (renders));
    renders.back().interleavedSamples.front() = std::nextafter (0.5F, 1.0F);
    nonDeterministic.exactSolsticeRepeats = exactRepeats (renders);
    CHECK_FALSE(nonDeterministic.exactSolsticeRepeats);
    CHECK(judgeCase (nonDeterministic, {}, {}).stage == "determinism");
    CHECK(judgeCase (pair ({tone(), tone()}, {tone()}), {}, {}).stage == "repeat-policy");
    CHECK(judgeCase (
        pair ({noise (7), noise (7)}, {noise (8), noise (9)}, true), {}, {}).stage
          == "statistical-independence");
    CHECK(judgeCase (
        pair ({noise (7), noise (8)}, {noise (9), noise (9)}, true), {}, {}).stage
          == "statistical-independence");
}

TEST_CASE("differential audible change compares Equator2 case and control output")
{
    const auto quiet = pair ({tone(), tone()}, {tone(), tone()});
    const auto louder = pair ({tone (0, 6.0), tone (0, 6.0)}, {tone (0, 6.0), tone (0, 6.0)});
    CHECK_FALSE(audibleChange (quiet, quiet, {}).has_value());
    const auto change = audibleChange (louder, quiet, {});
    REQUIRE(change.has_value());
    CHECK(change->difference() > change->tolerance());
    CHECK(audibleChange (louder, pair ({silence(), silence()}, {silence(), silence()}), {})
          .value().name == "audibleSignal");
    CHECK_FALSE(audibleChange (louder, pair ({silence(), silence()}, {silence(), silence()}),
                               {}, false).has_value());
    CHECK_FALSE(audibleChange (pair ({silence(), silence()}, {silence(), silence()}),
                               louder, {}, false).has_value());
    CHECK_FALSE(audibleChange (louder, pair ({quiet.equator2.front(), silence()}, {}), {}).has_value());
}

TEST_CASE("source matrix separates expected silence from audible field evidence")
{
    const auto definition = [] (const std::string& id, bool expected, const std::string& control = "")
    {
        DifferentialCase item {id, CaseFamily::Sources, CaseSource::Wavetable,
                               CaseEffect::None, MidiFixture::Velocity, {"Field"}};
        item.sourceFixture.emplace();
        item.sourceFixture->expectedSilence = expected;
        item.controlCaseId = control;
        return item;
    };
    const auto measure = [] (bool reference, bool native)
    {
        return pair ({reference ? silence() : tone(), reference ? silence() : tone()},
                     {native ? silence() : tone(), native ? silence() : tone()});
    };
    const std::vector<DifferentialCase> manifest {
        definition ("source-matrix/expected", true),
        definition ("source-matrix/unexpected", false),
        definition ("source-matrix/reference-silent", false),
        definition ("source-matrix/native-silent", false),
        definition ("source-matrix/expected-audible", true),
        definition ("source-matrix/control", true),
        definition ("source-matrix/target", false, "source-matrix/control")
    };
    const auto batch = executeBatch (manifest, [&] (const DifferentialCase& item)
    {
        CaseResult result {CaseStatus::Blocked, {}, {}, {}, {}};
        if (item.id == anchorCase().id)
            result.measurement = measure (false, false);
        else if (item.id == "source-matrix/expected" || item.id == "source-matrix/control")
            result.measurement = measure (true, true);
        else if (item.id == "source-matrix/unexpected")
            result.measurement = measure (true, true);
        else if (item.id == "source-matrix/reference-silent")
            result.measurement = measure (true, false);
        else if (item.id == "source-matrix/native-silent")
            result.measurement = measure (false, true);
        else
            result.measurement = measure (false, false);
        return result;
    });
    const auto evidence = campaignEvidence (batch);
    const auto row = [&] (int index) { return evidence["cases"][index]; };
    CHECK(row (0)["status"].toString() == "silence-pass");
    CHECK(static_cast<bool> (row (0)["expectedSilence"]));
    CHECK_FALSE(row (0)["audibleChange"].isObject());
    for (int index = 1; index <= 4; ++index)
    {
        CHECK(row (index)["status"].toString() == "mismatch");
        CHECK(row (index)["firstFailure"]["stage"].toString() == "silence");
        CHECK_FALSE(static_cast<bool> (row (index)["sourceClose"]["pass"]));
    }
    CHECK_FALSE(static_cast<bool> (row (1)["expectedSilence"]));
    CHECK(row (6)["status"].toString() == "metric-pass");
    CHECK(row (6)["audibleChange"]["reason"].toString() == "The source matrix control is silent.");
    CHECK_FALSE(row (6)["audibleChange"]["metric"].isString());

    const auto ordinary = executeBatch ({DifferentialCase {"ordinary", CaseFamily::Sources}},
        [&] (const DifferentialCase& item)
        {
            CaseResult result {CaseStatus::Blocked, {}, {}, {}, {}};
            result.measurement = item.id == anchorCase().id
                ? measure (false, false) : measure (true, true);
            return result;
        });
    CHECK(ordinary.cases.front().result.status == CaseStatus::SilencePass);
    CHECK_FALSE(campaignEvidence (ordinary)["cases"][0]["expectedSilence"].isBool());
}

TEST_CASE("differential scalar evidence records every tolerance term")
{
    MetricResult metric;
    metric.name = "outputRmsDb";
    metric.equator2 = -10.0;
    metric.solstice = -10.5;
    metric.equator2Noise = 0.1;
    metric.solsticeNoise = 0.0;
    metric.equator2History = 0.05;
    metric.solsticeHistory = 0.0;
    metric.minimumTolerance = 0.001;
    CHECK(metric.tolerance() == doctest::Approx (0.151));
    CHECK_FALSE(metric.matches());
    const auto json = juce::JSON::parse (juce::JSON::toString (scalarEvidence (metric)));
    REQUIRE(json.getDynamicObject() != nullptr);
    CHECK(json["kind"].toString() == "paired");
    CHECK(static_cast<double> (json["equator2RepeatNoise"]) == doctest::Approx (0.1));
    CHECK(static_cast<double> (json["equator2LoadHistory"]) == doctest::Approx (0.05));
    CHECK(static_cast<double> (json["tolerance"]) == doctest::Approx (0.151));
    CHECK_FALSE(static_cast<bool> (json["matches"]));

    metric.statistic = true;
    metric.equator2Noise = 0.03;
    metric.solsticeNoise = 0.04;
    CHECK(metric.tolerance() == doctest::Approx (3.0 * 0.05 + 0.051));
}

TEST_CASE("differential batch judges cases with anchor history and control audibility")
{
    const auto definition = [] (std::string id, std::string control)
    {
        DifferentialCase item {std::move (id), CaseFamily::Routing, CaseSource::Wavetable,
                               CaseEffect::None, MidiFixture::Velocity, {"Field"}};
        item.controlCaseId = std::move (control);
        return item;
    };
    const std::vector<DifferentialCase> manifest {
        definition ("control", ""), definition ("louder", "control"),
        definition ("same", "control")
    };
    std::size_t anchorRuns = 0;
    const auto run = [&] (bool anchorsAudible)
    {
        anchorRuns = 0;
        return executeBatch (manifest, [&] (const DifferentialCase& item)
        {
            CaseResult result {CaseStatus::Blocked, {}, {}, {}, {}};
            if (item.id == anchorCase().id)
            {
                // Only the first anchor sees the Equator2 first-load transient.
                const auto first = anchorRuns++ == 0;
                result.measurement = first || anchorsAudible
                    ? pair ({tone (0, 0.0, first), tone()}, {tone(), tone()})
                    : pair ({silence(), silence()}, {silence(), silence()});
            }
            else if (item.id == "louder")
                result.measurement = pair ({tone (0, 6.0, true), tone (0, 6.0, true)},
                                           {tone (0, 6.0), tone (0, 6.0)});
            else
                result.measurement = pair ({tone(), tone()}, {tone(), tone()});
            return result;
        });
    };
    const auto batch = run (true);
    CHECK(anchorRuns == 2);
    CHECK(batch.equator2History.at ("peakDb") > 0.0);
    CHECK(batch.solsticeHistory.at ("peakDb") == 0.0);
    CHECK(batch.cases[0].result.status == CaseStatus::MetricPass);
    CHECK(batch.cases[1].result.status == CaseStatus::AudiblePass);
    CHECK(batch.cases[2].result.status == CaseStatus::MetricPass);
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    const auto* louder = evidence["cases"].getArray()->getReference (1).getDynamicObject();
    REQUIRE(louder != nullptr);
    CHECK(louder->getProperty ("metrics")["outputRmsDb"]["matches"]);
    CHECK(louder->getProperty ("audibleChange")["controlCaseId"].toString() == "control");
    CHECK(evidence["anchors"].getArray()->size() == 2);

    const auto silentAnchors = run (false);
    for (const auto& completed : silentAnchors.cases)
        CHECK(completed.result.firstFailureStage == "load-history");
}
