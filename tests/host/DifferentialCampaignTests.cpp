#include "DifferentialCampaign.h"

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
    details->setProperty ("engines", juce::var (std::make_unique<juce::DynamicObject>().release()));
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
    CHECK(manifest.size() == 42);
    CHECK(familyCount (CaseFamily::Sources) == 6);
    CHECK(familyCount (CaseFamily::Filters) == 15);
    CHECK(familyCount (CaseFamily::Routing) == 6);
    CHECK(familyCount (CaseFamily::Effects) == 5);
    CHECK(familyCount (CaseFamily::Modulation) == 6);
    CHECK(familyCount (CaseFamily::Mpe) == 2);
    CHECK(familyCount (CaseFamily::Global) == 2);
    std::set<std::string> ids;
    for (const auto& item : manifest)
    {
        CAPTURE(item.id);
        CHECK(ids.insert (item.id).second);
        CHECK_FALSE(item.fieldIds.empty());
    }
    const auto pink = std::find_if (manifest.begin(), manifest.end(),
        [] (const auto& item) { return item.id == "pink-noise-dry-strike"; });
    REQUIRE(pink != manifest.end());
    REQUIRE(pink->routes.size() == 1);
    CHECK(pink->routes.front().source == "Strike 1:0");
    CHECK(pink->parameters == std::vector<ParameterEdit> {{"Source 1 Noise Width", "0"}});
}

TEST_CASE("differential batch records every execution status")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {
        { "pass" }, { "mismatch" }, { "blocked" }
    };
    std::vector<CaseStatus> statuses {
        CaseStatus::Match, CaseStatus::Mismatch, CaseStatus::Blocked
    };
    std::size_t index = 0;
    const auto batch = executeBatch (manifest, [&] (const auto&)
    {
        const auto status = statuses[index++];
        return completeEvidence (status,
            status == CaseStatus::Match ? "" : "metric",
            status == CaseStatus::Match ? "" : "failed");
    });
    REQUIRE(batch.cases.size() == manifest.size());
    CHECK(batch.cases[0].result.status == CaseStatus::Match);
    CHECK(batch.cases[1].result.status == CaseStatus::Mismatch);
    CHECK(batch.cases[2].result.status == CaseStatus::Blocked);
    CHECK(validCampaignEvidence (campaignEvidence (batch)));
}

TEST_CASE("differential evidence enforces the scalar ledger schema")
{
    using namespace differential;
    std::vector<DifferentialCase> manifest {{ "case" }};
    auto batch = executeBatch (manifest, [] (const auto&)
    {
        return completeEvidence (CaseStatus::Match);
    });
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    auto* report = evidence.getDynamicObject();
    REQUIRE(report != nullptr);
    report->setProperty ("schemaVersion", 2);
    CHECK_FALSE(validCampaignEvidence (evidence));
    report->setProperty ("schemaVersion", 1);
    auto* first = report->getProperty ("cases").getArray()->getReference (0).getDynamicObject();
    REQUIRE(first != nullptr);
    first->removeProperty ("metrics");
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
        return completeEvidence (CaseStatus::Match);
    });
    CHECK(executed.size() == differentialManifest().size());
    CHECK(batch.cases.back().definition.id == differentialManifest().back().id);
    CHECK(executed.back() == differentialManifest().back().id);
    CHECK(batch.cases.front().result.status == CaseStatus::Blocked);
    const auto evidence = campaignEvidence (batch);
    CHECK(validCampaignEvidence (evidence));
    const auto* counts = evidence["statusCounts"].getDynamicObject();
    REQUIRE(counts != nullptr);
    CHECK(static_cast<int> (counts->getProperty ("mismatch")) == 1);
    CHECK(static_cast<int> (counts->getProperty ("blocked")) == 1);
}
