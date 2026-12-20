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
    CHECK(manifest.size() == 69);
    CHECK(familyCount (CaseFamily::Sources) == 6);
    CHECK(familyCount (CaseFamily::Filters) == 15);
    CHECK(familyCount (CaseFamily::Routing) == 6);
    CHECK(familyCount (CaseFamily::Effects) == 5);
    CHECK(familyCount (CaseFamily::Modulation) == 33);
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
