#include "schema/ControlCatalog.h"

#include <doctest/doctest.h>

#include <ostream> // Doctest needs the stream operator to print std::string_view.
#include <set>
#include <string_view>

namespace
{
using namespace solstice::ui;

bool endsWith(std::string_view value, std::string_view suffix)
{
    return value.size() >= suffix.size()
        && value.substr(value.size() - suffix.size()) == suffix;
}
} // namespace

TEST_CASE("Control catalog preserves the schema inventory and section order")
{
    const auto& catalog = controlCatalog();
    REQUIRE(catalog.size() == 458);
    CHECK(catalog.front().schemaId == "FMEnabled");
    CHECK(catalog[4].schemaId == "Octave Shift");
    CHECK(catalog[5].schemaId == "Source 1 Type");
    CHECK(catalog.back().schemaId == "Effects Bypass");

    std::set<std::string_view> ids;
    std::set<std::string_view> sections;
    for (const auto& spec : catalog)
    {
        CHECK(ids.insert(spec.schemaId).second);
        sections.insert(spec.section);
    }
    CHECK(sections.size() == 39);
    CHECK(controlsInSection("Source 1").size() == 42);
}

TEST_CASE("Control catalog keeps fixture values inside each range")
{
    for (const auto& spec : controlCatalog())
    {
        CAPTURE(spec.schemaId);
        CHECK(spec.fixtureValue >= spec.minimum);
        CHECK(spec.fixtureValue <= spec.maximum);
        if (spec.kind == ControlKind::Stepper)
        {
            const auto integer = static_cast<int>(spec.fixtureValue);
            CHECK(spec.fixtureValue == integer);
        }
        if (spec.fixtureValue < -1.0 || spec.fixtureValue > 1.0)
            CHECK(spec.kind == ControlKind::Stepper);
    }
}

TEST_CASE("Control catalog marks only toggle ranges as known")
{
    for (const auto& spec : controlCatalog())
    {
        CAPTURE(spec.schemaId);
        if (spec.kind == ControlKind::Toggle)
        {
            CHECK(spec.minimum == 0.0);
            CHECK(spec.maximum == 1.0);
            CHECK(spec.rangeKnown);
        }
        else
        {
            CHECK_FALSE(spec.rangeKnown);
        }
    }
}

TEST_CASE("Control catalog hides sampler and granular fields")
{
    for (const auto& spec : controlCatalog())
    {
        if (spec.schemaId.find("Sampler") != std::string_view::npos
            || spec.schemaId.find("Granular") != std::string_view::npos)
        {
            CAPTURE(spec.schemaId);
            CHECK(spec.placement == ControlPlacement::Hidden);
            CHECK(spec.editability == Editability::ReadOnly);
        }
    }
}

TEST_CASE("Control catalog uses toggle suffixes")
{
    for (const auto& spec : controlCatalog())
    {
        if (endsWith(spec.schemaId, "Enabled")
            || endsWith(spec.schemaId, "Mute")
            || endsWith(spec.schemaId, "Solo"))
            CHECK(spec.kind == ControlKind::Toggle);
    }
}

TEST_CASE("Control catalog handles known and unknown lookups")
{
    const auto* control = findControl("Voice Count");
    REQUIRE(control != nullptr);
    CHECK(control->kind == ControlKind::Stepper);
    CHECK(control->fixtureValue == 16.0);
    CHECK(control->section == "Global");
    CHECK(control->label == "Voice Count");
    CHECK(control->fixtureText == "16.0");
    CHECK(findControl("Unknown control") == nullptr);
    CHECK(controlsInSection("Unknown section").empty());
}

TEST_CASE("Control catalog labels fields from their matrix section")
{
    const auto* control = findControl("Source 1 Filter Cutoff");
    REQUIRE(control != nullptr);
    CHECK(control->section == "Source 1");
    CHECK(control->label == "Filter Cutoff");

    control = findControl("Filter Routing Type");
    REQUIRE(control != nullptr);
    CHECK(control->section == "Global");
    CHECK(control->label == "Filter Routing Type");
}
