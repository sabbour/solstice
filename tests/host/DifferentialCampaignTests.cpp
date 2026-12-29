#include "DifferentialCampaign.h"
#include "DifferentialArtifacts.h"
#include "SourceDifferentialCases.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>

namespace
{
std::size_t familyCount (differential::CaseFamily family)
{
    return static_cast<std::size_t> (std::count_if (
        differential::differentialManifest().begin(),
        differential::differentialManifest().end(),
        [family] (const auto& item) { return item.family == family; }));
}

differential::CaseResult completeEvidence (differential::CaseStatus status,
                                            const char* stage = "",
                                            const char* message = "")
{
    auto details = std::make_unique<juce::DynamicObject>();
    details->setProperty ("preset", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("assets", juce::Array<juce::var> {});
    details->setProperty ("midi", juce::Array<juce::var> {});
    details->setProperty ("audio", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("audioFiles", differential::emptyAudioEvidence());
    details->setProperty ("engines", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("referenceEngine", "Test reference");
    details->setProperty ("requested", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("readback", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("runs", juce::var (std::make_unique<juce::DynamicObject>().release()));
    details->setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
    return {status, stage, message, juce::var (details.release())};
}

differential::Features replayFeature (double level, std::uint64_t fingerprint)
{
    differential::Features feature;
    feature.silent = false;
    feature.fingerprint = fingerprint;
    feature.peak = 0.5;
    feature.paired["outputRmsDb"] = {level, 0.05};
    return feature;
}

differential::CaseResult replayResult (
    double equator2, double solstice, std::uint64_t offset,
    const juce::var& provenance)
{
    auto evidence = std::make_unique<juce::DynamicObject>();
    evidence->setProperty ("referenceEngine", "Synthetic reference 1");
    evidence->setProperty ("evidenceTag", "preserved");
    differential::CaseMeasurement measurement;
    measurement.equator2 = {
        replayFeature (equator2, offset + 1), replayFeature (equator2, offset + 2)};
    measurement.solstice = {
        replayFeature (solstice, offset + 3), replayFeature (solstice, offset + 4)};
    measurement.exactSolsticeRepeats = true;
    differential::CaseResult result {
        differential::CaseStatus::Blocked, {}, {},
        juce::var (evidence.release()), std::move (measurement), provenance};
    return result;
}
} // namespace

TEST_CASE("source matrix manifest separates the ten expected silence checks")
{
    const auto cases = differential::sourceCases (juce::File (SOLSTICE_SOURCE_DIR));
    REQUIRE(cases.size() == 150);
    std::set<std::string> silent;
    for (const auto& item : cases)
    {
        REQUIRE(item.sourceFixture);
        if (item.sourceFixture->expectedSilence)
            silent.insert (item.id);
    }
    const std::set<std::string> expected {
        "source-matrix/wavetable/Enabled/0", "source-matrix/wavetable/Level/0",
        "source-matrix/wavetable/Mute/1", "source-matrix/sampler/Sampler Start Offset/1",
        "source-matrix/wavetable/no-send/slot-1", "source-matrix/wavetable/no-send/slot-2",
        "source-matrix/wavetable/no-send/slot-3", "source-matrix/wavetable/no-send/slot-4",
        "source-matrix/wavetable/no-send/slot-5", "source-matrix/wavetable/no-send/slot-6"};
    CHECK(silent == expected);
    const auto find = [&] (const std::string& id) -> const differential::DifferentialCase&
    {
        const auto item = std::find_if (cases.begin(), cases.end(),
            [&] (const auto& item) { return item.id == id; });
        REQUIRE(item != cases.end());
        return *item;
    };
    CHECK(find ("source-matrix/wavetable/Enabled/1").controlCaseId.empty());
    CHECK(find ("source-matrix/wavetable/Level/0.5").controlCaseId.empty());
    CHECK(find ("source-matrix/wavetable/Level/1").controlCaseId
          == "source-matrix/wavetable/Level/0.5");
    CHECK(find ("source-matrix/wavetable/Mute/1").controlCaseId
          == "source-matrix/wavetable/Mute/0");
    CHECK(find ("source-matrix/sampler/Sampler Start Offset/1").controlCaseId
          == "source-matrix/sampler/Sampler Start Offset/0");
}

TEST_CASE("differential manifest covers every implemented sound family")
{
    using namespace differential;
    const auto& manifest = differentialManifest();
    CHECK(manifest.size() == 116);
    CHECK(familyCount (CaseFamily::Sources) == 6);
    CHECK(familyCount (CaseFamily::Filters) == 15);
    CHECK(familyCount (CaseFamily::Routing) == 6);
    CHECK(familyCount (CaseFamily::Effects) == 5);
    CHECK(familyCount (CaseFamily::Modulation) == 80);
    CHECK(familyCount (CaseFamily::Mpe) == 2);
    CHECK(familyCount (CaseFamily::Global) == 2);
    std::set<std::string> ids;
    for (const auto& item : manifest)
    {
        CAPTURE(item.id);
        CHECK(ids.insert (item.id).second);
        CHECK_FALSE(item.fieldIds.empty());
    }
    for (const auto& item : manifest)
        if (! item.controlCaseId.empty())
        {
            CAPTURE(item.id);
            CHECK(item.controlCaseId != item.id);
            CHECK(std::any_of (manifest.begin(), manifest.end(),
                [&] (const auto& other) { return other.id == item.controlCaseId; }));
        }
    CHECK(anchorCase().source == CaseSource::Wavetable);
    CHECK_FALSE(stochasticSource (CaseSource::Sine));
    CHECK_FALSE(stochasticSource (CaseSource::Wavetable));
    CHECK(stochasticSource (CaseSource::PinkNoise));
    CHECK(stochasticSource (CaseSource::Granular));
    const auto pink = std::find_if (manifest.begin(), manifest.end(),
        [] (const auto& item) { return item.id == "pink-noise-dry-strike"; });
    REQUIRE(pink != manifest.end());
    REQUIRE(pink->routes.size() == 1);
    CHECK(pink->routes.front().source == "Strike 1:0");
    CHECK(pink->parameters == std::vector<ParameterEdit> {{"Source 1 Noise Width", "0"}});
    const auto master = std::find_if (manifest.begin(), manifest.end(),
        [] (const auto& item) { return item.id == "global-master-level"; });
    REQUIRE(master != manifest.end());
    CHECK(master->controlCaseId.empty());
}

TEST_CASE("musical selection keeps four ordered asset-free sine gestures")
{
    constexpr std::array<std::string_view, 4> ids {{
        "musical-sine-pluck", "musical-sine-bass",
        "musical-sine-room-reverb-chord", "musical-sine-pad"
    }};
    const auto& manifest = differential::musicalManifest();
    REQUIRE(manifest.size() == ids.size());
    for (std::size_t index = 0; index < manifest.size(); ++index)
    {
        CAPTURE(ids[index]);
        const auto& item = manifest[index];
        CHECK(item.id == ids[index]);
        CHECK(item.source == differential::CaseSource::Wavetable);
        CHECK_FALSE(item.sourceFixture);
        CHECK_FALSE(item.controlCaseId.size());
        const auto midi = differential::fixedMidi (item.midi);
        const auto firstOff = std::find_if (
            midi.begin(), midi.end(),
            [] (const auto& event) { return event.message.isNoteOff(); });
        REQUIRE(firstOff != midi.end());
        CHECK(firstOff->sampleOffset > 32768);
    }
    CHECK(manifest[2].effect == differential::CaseEffect::RoomReverb);
}

TEST_CASE("#274 close pairs change one live route input")
{
    using namespace differential;
    const auto& manifest = differentialManifest();
    std::size_t activeCount = 0;
    const auto find = [&] (const std::string& id)
    {
        return std::find_if (manifest.begin(), manifest.end(),
            [&] (const auto& item) { return item.id == id; });
    };
    const auto parameter = [] (const DifferentialCase& item, const std::string& id)
    {
        return std::find_if (item.parameters.begin(), item.parameters.end(),
            [&] (const auto& edit) { return edit.id == id; });
    };
    for (const auto& active : manifest)
    {
        if (active.id.rfind ("modulation-274-", 0) != 0
            || active.id.rfind ("-active") != active.id.size() - 7)
            continue;
        ++activeCount;
        const auto control = find (active.controlCaseId);
        REQUIRE(control != manifest.end());
        REQUIRE_FALSE(active.routes.empty());
        REQUIRE_FALSE(control->routes.empty());
        CHECK(control->parameters == active.parameters);
        CHECK(control->routes.size() == active.routes.size());
        for (std::size_t index = 0; index < active.routes.size(); ++index)
        {
            CHECK(control->routes[index].source == active.routes[index].source);
            CHECK(control->routes[index].destination
                  == active.routes[index].destination);
            if (index != 0 || active.performance)
                CHECK(control->routes[index].weight == active.routes[index].weight);
        }

        if (active.performance)
        {
            REQUIRE(control->performance);
            CHECK(control->performance->macro1 == 0.0F);
            CHECK(control->performance->macro2 == 0.0F);
            CHECK(control->performance->macro3 == 0.0F);
            CHECK(control->performance->macro4 == 0.0F);
            CHECK(control->performance->macro5 == 0.0F);
            CHECK(control->routes.front().weight == active.routes.front().weight);
        }
        else
        {
            CHECK(control->routes.front().weight == "0");
        }
    }
    CHECK(activeCount == 11);

    const auto sourceLevel = find ("modulation-274-macro-source-level-active");
    REQUIRE(sourceLevel != manifest.end());
    CHECK(parameter (*sourceLevel, "Source 1 Level")->value == "0.25");
    const auto mathLevel = find ("modulation-274-press-math-level-active");
    REQUIRE(mathLevel != manifest.end());
    CHECK(parameter (*mathLevel, "Source 1 Level")->value == "0.25");
    const auto envelopeSustain =
        find ("modulation-274-macro-envelope-sustain-active");
    REQUIRE(envelopeSustain != manifest.end());
    CHECK(parameter (*envelopeSustain, "Envelope 4 Sustain")->value == "0.25");
    const auto multiLevel = find ("modulation-274-macro-multi-level-active");
    REQUIRE(multiLevel != manifest.end());
    CHECK(parameter (*multiLevel, "Multi-mod 1 Level")->value == "0.25");
    const auto release = find ("modulation-274-macro-amp-release-active");
    REQUIRE(release != manifest.end());
    CHECK(parameter (*release, "Amp Envelope Release")->value == "1");
    CHECK(release->routes.front().weight == "-0.75");
    const auto pressAttack = find ("modulation-274-press-amp-attack-active");
    REQUIRE(pressAttack != manifest.end());
    CHECK(pressAttack->routes.front().weight == "0.25");
}

TEST_CASE("#398 LFO Fade probe keeps one portable control set")
{
    using namespace differential;
    const auto& manifest = differentialManifest();
    std::vector<DifferentialCase> probe;
    std::copy_if (manifest.begin(), manifest.end(), std::back_inserter (probe),
        [] (const auto& item)
        {
            return item.id.rfind ("modulation-398-lfo-fade-", 0) == 0;
        });
    REQUIRE(probe.size() == 4);
    const auto& control = probe[0];
    const auto& anchor = probe[1];
    const auto& active = probe[2];
    const auto& weightControl = probe[3];
    CHECK(control.id == "modulation-398-lfo-fade-control");
    CHECK(anchor.id == "modulation-398-lfo-fade-static");
    CHECK(active.id == "modulation-398-lfo-fade-active");
    CHECK(weightControl.id == "modulation-398-lfo-fade-weight-control");
    for (const auto& item : probe)
    {
        CHECK(item.source == CaseSource::Sine);
        CHECK_FALSE(item.sourceFixture);
        CHECK(item.midi == MidiFixture::Velocity);
    }
    CHECK(control.routes.size() == 1);
    CHECK(anchor.routes == control.routes);
    REQUIRE(active.routes.size() == 2);
    CHECK(active.routes.front() == control.routes.front());
    CHECK(active.routes.back().source == "Macro:0");
    CHECK(active.routes.back().destination == "LFO 1:2");
    CHECK(active.controlCaseId == control.id);
    CHECK(anchor.controlCaseId == control.id);
    CHECK(weightControl.controlCaseId == control.id);
    CHECK(weightControl.routes.back().weight == "1");
    REQUIRE(weightControl.performance);
    CHECK(weightControl.performance->macro1 == 0.08F);
}

TEST_CASE("differential batch records every execution status")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {
        {"silence", CaseFamily::Sources, CaseSource::PinkNoise, CaseEffect::None,
         MidiFixture::Velocity, {"Field"}},
        {"mismatch", CaseFamily::Sources, CaseSource::PinkNoise, CaseEffect::None,
         MidiFixture::Velocity, {"Field"}},
        {"blocked", CaseFamily::Sources, CaseSource::PinkNoise, CaseEffect::None,
         MidiFixture::Velocity, {"Field"}}
    };
    const auto batch = executeBatch (manifest, [&] (const DifferentialCase& item)
    {
        if (item.id == "silence")
            return completeEvidence (CaseStatus::SilencePass);
        if (item.id == "mismatch")
            return completeEvidence (CaseStatus::Mismatch, "metric", "failed");
        return completeEvidence (CaseStatus::Blocked, "reference-load", "failed");
    });
    REQUIRE(batch.cases.size() == manifest.size());
    CHECK(batch.cases[0].result.status == CaseStatus::SilencePass);
    CHECK(batch.cases[1].result.status == CaseStatus::Mismatch);
    CHECK(batch.cases[2].result.status == CaseStatus::Blocked);
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    const auto* counts = evidence["statusCounts"].getDynamicObject();
    REQUIRE(counts != nullptr);
    for (const auto* name : {"silence-pass", "metric-pass", "audible-pass", "mismatch", "blocked"})
        CHECK(counts->hasProperty (name));
}

TEST_CASE("differential batch publishes completed cases and anchors")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {
        {"first", CaseFamily::Sources, CaseSource::PinkNoise},
        {"second", CaseFamily::Sources, CaseSource::PinkNoise},
        {"third", CaseFamily::Sources, CaseSource::PinkNoise}
    };
    std::vector<std::size_t> caseCounts, anchorCounts;
    const auto batch = executeBatch (
        manifest,
        [] (const auto&) { return completeEvidence (CaseStatus::SilencePass); },
        [&] (const BatchResult& completed)
        {
            caseCounts.push_back (completed.cases.size());
            anchorCounts.push_back (completed.anchors.size());
        });
    CHECK(caseCounts == std::vector<std::size_t> {0, 1, 2, 3, 3});
    CHECK(anchorCounts == std::vector<std::size_t> {1, 1, 1, 1, 2});
    CHECK(batch.cases.size() == manifest.size());
}

TEST_CASE("differential batch renders Studio Player after the first Equator2 anchor")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {
        {"first", CaseFamily::Sources, CaseSource::PinkNoise, CaseEffect::None,
         MidiFixture::Velocity, {"Field"}},
        {"global-master-level", CaseFamily::Global, CaseSource::PinkNoise,
         CaseEffect::None, MidiFixture::Velocity, {"Master Level"}}
    };
    std::vector<std::string> order;
    const auto batch = executeBatch (manifest, [&] (const DifferentialCase& item)
    {
        order.push_back (item.id);
        return completeEvidence (CaseStatus::MetricPass);
    });

    REQUIRE(order.size() == 4);
    CHECK(order[0] == anchorCase().id);
    CHECK(order[1] == "global-master-level");
    CHECK(order[2] == "first");
    CHECK(order[3] == anchorCase().id);
    REQUIRE(batch.cases.size() == manifest.size());
    CHECK(batch.cases[0].definition.id == "first");
    CHECK(batch.cases[1].definition.id == "global-master-level");
}

TEST_CASE("differential evidence enforces the scalar ledger schema")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {
        {"case", CaseFamily::Sources, CaseSource::PinkNoise, CaseEffect::None,
         MidiFixture::Velocity, {"Field A", "Field B"}}
    };
    auto batch = executeBatch (manifest, [] (const auto&)
    {
        return completeEvidence (CaseStatus::SilencePass);
    });
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    auto* report = evidence.getDynamicObject();
    REQUIRE(report != nullptr);
    report->setProperty ("schemaVersion", 1);
    CHECK_FALSE(validCampaignEvidence (evidence));
    report->setProperty ("schemaVersion", 2);
    auto* first = report->getProperty ("cases").getArray()->getReference (0).getDynamicObject();
    REQUIRE(first != nullptr);
    const auto fields = first->getProperty ("fieldIds");
    first->setProperty ("fieldIds", juce::Array<juce::var> {"Field A", "Field A"});
    CHECK_FALSE(validCampaignEvidence (evidence));
    first->setProperty ("fieldIds", juce::Array<juce::var> {});
    CHECK_FALSE(validCampaignEvidence (evidence));
    first->removeProperty ("fieldIds");
    CHECK_FALSE(validCampaignEvidence (evidence));
    first->setProperty ("fieldIds", fields);
    CHECK(validCampaignEvidence (evidence));
    first->removeProperty ("metrics");
    CHECK_FALSE(validCampaignEvidence (evidence));
    first->setProperty ("metrics", juce::var (std::make_unique<juce::DynamicObject>().release()));
    CHECK(validCampaignEvidence (evidence));
    first->removeProperty ("audioFiles");
    CHECK_FALSE(validCampaignEvidence (evidence));
}

TEST_CASE("differential batch continues after a case failure or blocker")
{
    using namespace differential;
    std::vector<std::string> executed;
    const auto batch = executeBatch (differentialManifest(), [&] (const DifferentialCase& item)
    {
        executed.push_back (item.id);
        if (item.id == "source-wavetable-digital")
            throw std::runtime_error ("asset unavailable");
        if (item.id == "filter-lp12")
            return completeEvidence (CaseStatus::Mismatch, "metric", "outputRms");
        return completeEvidence (CaseStatus::SilencePass);
    });
    // The master runs after the first anchor. Anchors keep the reported case positions.
    const auto caseCount = differentialManifest().size();
    const auto anchorCount = 2 + (caseCount - 1) / 10;
    CHECK(executed.size() == caseCount + anchorCount);
    CHECK(executed[0] == anchorCase().id);
    CHECK(executed[1] == "global-master-level");
    CHECK(executed[12] == anchorCase().id);
    CHECK(batch.anchors.size() == anchorCount);
    CHECK(batch.anchors[1].position == 10);
    CHECK(batch.anchors.back().position == differentialManifest().size());
    CHECK(batch.cases.back().definition.id == differentialManifest().back().id);
    CHECK(executed.back() == anchorCase().id);
    // The last case is the master, which already ran. A scheduled anchor
    // runs after the preset level when the case before the master ends a block of 10.
    const auto presetLevelEndsBlock = (caseCount - 1) % 10 == 0;
    CHECK(executed[executed.size() - (presetLevelEndsBlock ? 3 : 2)] == "global-preset-level");
    if (presetLevelEndsBlock)
        CHECK(executed[executed.size() - 2] == anchorCase().id);
    CHECK(batch.cases.front().result.status == CaseStatus::Blocked);
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    const auto* counts = evidence["statusCounts"].getDynamicObject();
    REQUIRE(counts != nullptr);
    CHECK(static_cast<int> (counts->getProperty ("mismatch")) == 1);
    CHECK(static_cast<int> (counts->getProperty ("blocked")) == 1);
}

TEST_CASE("source close keeps empty mismatches and genuine silence distinct")
{
    using namespace differential;
    const std::vector<std::string> ids {
        "silent-candidate", "silent-reference", "strict-pass",
        "close-pass", "outside-close", "empty-determinism", "audible-pass"};
    std::vector<DifferentialCase> manifest;
    for (const auto& id : ids)
        manifest.push_back ({id, CaseFamily::Sources, CaseSource::Wavetable,
                             CaseEffect::None, MidiFixture::Velocity, {"Field"}});
    manifest.back().controlCaseId = "strict-pass";
    const auto batch = executeBatch (manifest, [&] (const DifferentialCase& item)
    {
        auto result = replayResult (-12.0, -12.0, 1, {});
        if (item.id == anchorCase().id || item.id == "strict-pass")
            return result;
        auto& measurement = *result.measurement;
        if (item.id == "silent-candidate")
            measurement.solstice = {Features {}, Features {}};
        if (item.id == "silent-reference")
            measurement.equator2 = {Features {}, Features {}};
        if (item.id == "close-pass")
            measurement.solstice = {replayFeature (-8.0, 3), replayFeature (-8.0, 4)};
        if (item.id == "outside-close")
            measurement.solstice = {replayFeature (-7.9, 3), replayFeature (-7.9, 4)};
        if (item.id == "empty-determinism")
            measurement.exactSolsticeRepeats = false;
        if (item.id == "audible-pass")
        {
            measurement.equator2 = {replayFeature (-6.0, 1), replayFeature (-6.0, 2)};
            measurement.solstice = {replayFeature (-6.0, 3), replayFeature (-6.0, 4)};
        }
        return result;
    });

    REQUIRE(batch.cases.size() == ids.size());
    const auto check = [&] (std::size_t index, CaseStatus status, const char* strict,
                            bool close, std::size_t failedMetrics) -> const CaseResult&
    {
        const auto& result = batch.cases[index].result;
        CHECK(result.status == status);
        const auto* details = result.evidence.getDynamicObject();
        REQUIRE(details != nullptr);
        const auto* evidence = details->getProperty ("sourceClose").getDynamicObject();
        REQUIRE(evidence != nullptr);
        CHECK(static_cast<bool> (evidence->getProperty ("pass")) == close);
        CHECK(evidence->getProperty ("strictStatus").toString() == strict);
        const auto* metrics = evidence->getProperty ("metrics").getArray();
        REQUIRE(metrics != nullptr);
        CHECK(static_cast<std::size_t> (metrics->size()) == failedMetrics);
        return result;
    };
    const auto& silentCandidate = check (0, CaseStatus::Mismatch, "mismatch", false, 0);
    CHECK(silentCandidate.firstFailureStage == "silence");
    CHECK(silentCandidate.firstFailure == "Solstice is silent and Equator2 is audible.");
    const auto& silentReference = check (1, CaseStatus::Mismatch, "mismatch", false, 0);
    CHECK(silentReference.firstFailureStage == "silence");
    CHECK(silentReference.firstFailure == "Equator2 is silent and Solstice is audible.");
    check (2, CaseStatus::MetricPass, "metric-pass", true, 0);
    const auto& close = check (3, CaseStatus::MetricPass, "mismatch", true, 1);
    CHECK(close.firstFailureStage.empty());
    CHECK(close.firstFailure.empty());
    const auto& outside = check (4, CaseStatus::Mismatch, "mismatch", false, 1);
    CHECK(outside.firstFailureStage == "metric");
    CHECK(outside.firstFailure == "outputRmsDb");
    const auto& nonDeterministic = check (5, CaseStatus::Mismatch, "mismatch", false, 0);
    CHECK(nonDeterministic.firstFailureStage == "determinism");
    CHECK(nonDeterministic.firstFailure == "Solstice repeats are not sample-equal.");
    check (6, CaseStatus::AudiblePass, "metric-pass", true, 0);

    const std::vector<DifferentialCase> genericManifest {
        {"both-silent", CaseFamily::Effects, CaseSource::Wavetable}};
    const auto generic = executeBatch (genericManifest, [&] (const DifferentialCase& item)
    {
        auto result = replayResult (-12.0, -12.0, 1, {});
        if (item.id == "both-silent")
        {
            result.measurement->equator2 = {Features {}, Features {}};
            result.measurement->solstice = {Features {}, Features {}};
        }
        return result;
    });
    REQUIRE(generic.cases.size() == 1);
    const auto& silence = generic.cases.front().result;
    CHECK(silence.status == CaseStatus::SilencePass);
    CHECK(silence.firstFailureStage.empty());
    CHECK(silence.firstFailure.empty());
    const auto* genericEvidence = silence.evidence.getDynamicObject();
    REQUIRE(genericEvidence != nullptr);
    CHECK_FALSE(genericEvidence->hasProperty ("sourceClose"));
}

TEST_CASE("source matrix judgement inputs replay the same C++ batch after restart")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest;
    for (std::size_t index = 0; index < 11; ++index)
    {
        manifest.push_back ({
            "synthetic-" + std::to_string (index), CaseFamily::Sources,
            CaseSource::Wavetable, CaseEffect::None, MidiFixture::Velocity, {"Field"}});
        if (index == 1)
            manifest.back().controlCaseId = "synthetic-0";
    }
    auto provenanceObject = std::make_unique<juce::DynamicObject>();
    provenanceObject->setProperty ("sourceRevision", "synthetic-revision");
    provenanceObject->setProperty ("runId", "interrupted-run");
    const juce::var provenance (provenanceObject.release());
    constexpr auto fingerprint = "synthetic-manifest-fingerprint";
    const auto executor = [&] (const DifferentialCase& item)
    {
        if (item.id == anchorCase().id || item.id != "synthetic-1")
            return replayResult (-12.0, -12.0, 10, provenance);
        return replayResult (-6.0, -6.0, 20, provenance);
    };
    const auto direct = executeBatch (manifest, executor);

    BatchResult interrupted;
    interrupted.anchors.push_back ({0, replayResult (-12.0, -12.0, 10, provenance)});
    for (std::size_t index = 0; index < 2; ++index)
        interrupted.cases.push_back ({
            manifest[index], executor (manifest[index])});
    std::vector<juce::var> caseInputs;
    for (std::size_t index = 0; index < interrupted.cases.size(); ++index)
        caseInputs.push_back (caseJudgementInput (
            interrupted.cases[index], index, fingerprint, provenance));
    std::vector<juce::var> anchorInputs {
        anchorJudgementInput (interrupted.anchors.front(), 0, fingerprint, provenance)};

    const auto transfer = [&] (const juce::var& value)
    {
        return juce::JSON::parse (juce::JSON::toString (value, true));
    };
    BatchResult restarted;
    for (std::size_t index = 0; index < caseInputs.size(); ++index)
    {
        CompletedCase item;
        std::string error;
        REQUIRE(loadJudgementInput (
            transfer (caseInputs[index]), manifest[index], fingerprint, index, item, error));
        restarted.cases.push_back (std::move (item));
    }
    for (std::size_t index = 2; index < manifest.size(); ++index)
        restarted.cases.push_back ({manifest[index], executor (manifest[index])});
    AnchorRun first;
    std::string error;
    REQUIRE(loadAnchorJudgementInput (
        transfer (anchorInputs.front()), fingerprint, 0, 0, first, error));
    restarted.anchors.push_back (std::move (first));
    restarted.anchors.push_back (
        {10, replayResult (-12.0, -12.0, 30, provenance)});
    restarted.anchors.push_back (
        {11, replayResult (-12.0, -12.0, 40, provenance)});

    judgeBatch (restarted);
    CHECK(restarted.anchors[1].position == 10);
    CHECK(restarted.anchors[2].position == 11);
    CHECK(restarted.cases[1].result.status == CaseStatus::AudiblePass);
    CHECK(juce::JSON::toString (campaignEvidence (restarted), true)
          == juce::JSON::toString (campaignEvidence (direct), true));

    auto malformed = transfer (caseInputs.front());
    malformed.getDynamicObject()->setProperty ("fingerprint", "wrong");
    CompletedCase unused;
    CHECK_FALSE(loadJudgementInput (
        malformed, manifest.front(), fingerprint, 0, unused, error));
    CHECK(error.find ("fingerprint") != std::string::npos);
    CHECK_FALSE(loadJudgementInput (
        transfer (caseInputs.front()), manifest.front(), "wrong-source-fingerprint",
        0, unused, error));
    CHECK(error.find ("source fingerprint") != std::string::npos);
    auto missing = transfer (caseInputs.front());
    missing.getDynamicObject()->removeProperty ("payload");
    CHECK_FALSE(loadJudgementInput (
        missing, manifest.front(), fingerprint, 0, unused, error));
    CHECK(error.find ("fingerprint") != std::string::npos);
    CHECK_FALSE(loadJudgementInput (
        transfer (caseInputs.front()), manifest[1], fingerprint, 0, unused, error));
    CHECK(error.find ("wrong shard") != std::string::npos);
    auto wrongAnchor = transfer (anchorInputs.front());
    auto payload = wrongAnchor["payload"].toString().toStdString();
    auto body = juce::JSON::parse (juce::String (payload));
    body["input"].getDynamicObject()->setProperty ("position", 10);
    const auto changed = juce::JSON::toString (body).toStdString();
    wrongAnchor.getDynamicObject()->setProperty (
        "payload", juce::String (changed));
    wrongAnchor.getDynamicObject()->setProperty ("fingerprint",
        juce::String ("recalculated-wrong-anchor"));
    CHECK_FALSE(loadAnchorJudgementInput (
        wrongAnchor, fingerprint, 0, 0, first, error));
    CHECK(error.find ("fingerprint") != std::string::npos);
    CHECK_FALSE(loadAnchorJudgementInput (
        transfer (anchorInputs.front()), fingerprint, 0, 10, first, error));
    CHECK(error.find ("anchor") != std::string::npos);
    CHECK_FALSE(loadAnchorJudgementInput (
        juce::var {}, fingerprint, 0, 0, first, error));
    CHECK(error.find ("schema") != std::string::npos);
}

TEST_CASE("source recovery skips an exact prefix and judges all history once")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest;
    for (std::size_t index = 0; index < 11; ++index)
        manifest.push_back ({
            "resume-" + std::to_string (index), CaseFamily::Sources,
            CaseSource::Wavetable, CaseEffect::None, MidiFixture::Velocity, {"Field"}});
    auto provenance = juce::var (std::make_unique<juce::DynamicObject>().release());
    const auto executorResult = [&] (const DifferentialCase& item)
    {
        if (item.id == anchorCase().id)
            return replayResult (-12.0, -12.0, 1, provenance);
        return replayResult (-12.0, -12.0, 10, provenance);
    };
    BatchResult completed;
    completed.anchors.push_back ({0, executorResult (anchorCase())});
    completed.cases.push_back ({manifest[0], executorResult (manifest[0])});
    completed.cases.push_back ({manifest[1], executorResult (manifest[1])});
    std::size_t rerenders = 0;
    const auto resumed = executeRecoveredBatch (
        manifest, completed, [&] (const DifferentialCase& item)
        {
            ++rerenders;
            return executorResult (item);
        });
    CHECK(rerenders == 11);
    CHECK(resumed.cases.size() == manifest.size());
    CHECK(resumed.anchors.size() == 3);
    CHECK(std::all_of (
        resumed.cases.begin(), resumed.cases.end(),
        [] (const CompletedCase& item)
        {
            return item.result.status == CaseStatus::MetricPass;
        }));
    const auto direct = executeBatch (manifest, executorResult);
    CHECK(juce::JSON::toString (campaignEvidence (resumed), true)
          == juce::JSON::toString (campaignEvidence (direct), true));

    completed.anchors.front().result.measurement->equator2.front().silent = true;
    completed.anchors.front().result.measurement->equator2.front().paired.clear();
    completed.anchors.front().result.measurement->equator2.front().windows.clear();
    const auto blocked = executeRecoveredBatch (
        manifest, completed, executorResult);
    CHECK(std::all_of (
        blocked.cases.begin(), blocked.cases.end(),
        [] (const CompletedCase& item)
        {
            return item.result.status == CaseStatus::Blocked
                && item.result.firstFailureStage == "load-history";
        }));
}
