#include "DifferentialCampaign.h"
#include "DifferentialArtifacts.h"

#include <doctest/doctest.h>

#include <algorithm>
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
} // namespace

TEST_CASE("differential manifest covers every implemented sound family")
{
    using namespace differential;
    const auto& manifest = differentialManifest();
    CHECK(manifest.size() == 65);
    CHECK(familyCount (CaseFamily::Sources) == 6);
    CHECK(familyCount (CaseFamily::Filters) == 15);
    CHECK(familyCount (CaseFamily::Routing) == 6);
    CHECK(familyCount (CaseFamily::Effects) == 5);
    CHECK(familyCount (CaseFamily::Modulation) == 29);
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
    const auto anchorCount = 2 + differentialManifest().size() / 10;
    CHECK(executed.size() == differentialManifest().size() + anchorCount);
    CHECK(executed[0] == anchorCase().id);
    CHECK(executed[1] == "global-master-level");
    CHECK(executed[12] == anchorCase().id);
    CHECK(batch.anchors.size() == anchorCount);
    CHECK(batch.anchors[1].position == 10);
    CHECK(batch.anchors.back().position == differentialManifest().size());
    CHECK(batch.cases.back().definition.id == differentialManifest().back().id);
    CHECK(executed.back() == anchorCase().id);
    CHECK(executed[executed.size() - 2] == "global-preset-level");
    CHECK(batch.cases.front().result.status == CaseStatus::Blocked);
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    const auto* counts = evidence["statusCounts"].getDynamicObject();
    REQUIRE(counts != nullptr);
    CHECK(static_cast<int> (counts->getProperty ("mismatch")) == 1);
    CHECK(static_cast<int> (counts->getProperty ("blocked")) == 1);
}
