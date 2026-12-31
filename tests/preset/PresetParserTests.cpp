#include "Preset.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace
{

#include "../../src/preset/RouteIndexes.inc"

std::string readFixture()
{
    std::ifstream stream(
        std::string(SOLSTICE_SOURCE_DIR) + "/test-data/equator2-2.0.11/init-mpe.equatorpreset",
        std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string readEvidence(const std::string& path)
{
    std::ifstream stream(
        std::string(SOLSTICE_SOURCE_DIR) + "/test-data/equator2-2.0.11/evidence/" + path,
        std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string withoutUuid(std::string text)
{
    const auto start = text.find("uuid=\"");
    REQUIRE(start != std::string::npos);
    const auto value = start + 6;
    REQUIRE(text.size() >= value + 32);
    text.replace(value, 32, 32, '0');
    return text;
}

std::string replaceOnce(std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find(before);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, before.size(), after);
    return text;
}

const solstice::preset::ParameterRecord* findParameter(
    const solstice::preset::PresetDocument& document, const std::string& id)
{
    const auto found = std::find_if(document.parameters().begin(), document.parameters().end(),
        [&id](const auto& record) { return record.id == id; });
    return found == document.parameters().end() ? nullptr : &*found;
}

bool hasDiagnostic(const solstice::preset::ParseResult& result, const std::string& code)
{
    for (const auto& diagnostic : result.diagnostics())
        if (diagnostic.code == code)
            return true;
    return false;
}

bool hasDiagnostic(const solstice::preset::ApplyResult& result, const std::string& code)
{
    for (const auto& diagnostic : result.diagnostics)
        if (diagnostic.code == code)
            return true;
    return false;
}

bool hasDiagnostic(const solstice::preset::PlanResult& result, const std::string& code)
{
    for (const auto& diagnostic : result.diagnostics)
        if (diagnostic.code == code)
            return true;
    return false;
}

solstice::preset::ApplyResult applyPlan(
    const std::shared_ptr<const solstice::preset::PresetDocument>& document,
    const solstice::preset::PlanResult& plan)
{
    std::string errors;
    for (const auto& item : plan.diagnostics)
        errors += item.code + ": " + item.message + "\n";
    INFO(errors);
    REQUIRE(plan.valid());
    return solstice::preset::apply(*document, plan.plan);
}

void checkSingleSpanDiff(const std::string& before, const std::string& after, const solstice::preset::Edit& edit)
{
    CHECK(after.substr(0, edit.start) == before.substr(0, edit.start));
    CHECK(after.substr(edit.start + edit.replacement.size())
        == before.substr(edit.end));
}

TEST_CASE("Macro names replace only a direct name field and leave all assignments unchanged")
{
    using namespace solstice::preset;
    const auto original = readFixture();
    const auto parsed = parse(original);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.document->macroNames().size() == 5);
    for (std::size_t i = 0; i < 5; ++i)
    {
        const auto result = applyPlan(parsed.document, planMacroName(*parsed.document, i, u8"Höhe <&> \"A\""));
        REQUIRE(result.valid());
        const auto& old = parsed.document->macroNames()[i];
        REQUIRE(old.index == i);
        REQUIRE(old.value);
        auto expected = original;
        expected.replace(old.value->valueSpan.start, old.value->value.size(), u8"Höhe &lt;&amp;&gt; &quot;A&quot;");
        CHECK(*result.document->bytes() == expected);
    }

    const auto blockIt = std::find_if(parsed.document->blocks().begin(), parsed.document->blocks().end(),
                                     [](const auto& item) { return item.name == "MacroDescriptions"; });
    REQUIRE(blockIt != parsed.document->blocks().end());
    const auto span = blockIt->span;
    for (const std::string block : { "", "<MacroDescriptions future=\"yes\"/>",
                                    "<MacroDescriptions><Future><MacroDescription:4 Value=\"Nested\"/></Future></MacroDescriptions>" })
    {
        auto bytes = original;
        bytes.replace(span.start, span.end - span.start, block);
        const auto missing = parse(bytes);
        REQUIRE(missing.valid());
        const auto result = applyPlan(missing.document, planMacroName(*missing.document, 4, "Air"));
        REQUIRE(result.valid());
        REQUIRE(result.document->macroNames().size() == 1);
        REQUIRE(result.document->macroNames().front().value);
        CHECK(result.document->macroNames().front().value->value == "Air");
        CHECK(result.document->macroNames().front().index == 4);
        if (block.find("Nested") != std::string::npos)
            CHECK(result.document->bytes()->find("<Future><MacroDescription:4 Value=\"Nested\"/></Future>") != std::string::npos);
    }
    const auto duplicate = parse(replaceOnce(original, "</MacroDescriptions>",
                                             "<MacroDescription:0 Value=\"Other\"/></MacroDescriptions>"));
    REQUIRE(duplicate.valid());
    CHECK_FALSE(planMacroName(*duplicate.document, 0, "Air").valid());
    const auto alternate = parse(replaceOnce(original, "Value=\"Macro 1\"", "Value=\"Air&apos;s\""));
    REQUIRE(alternate.valid());
    const auto noChange = planMacroName(*alternate.document, 0, "Air's");
    REQUIRE(noChange.valid());
    CHECK(noChange.plan.edits.empty());
}

std::string replaceRouteCurve(std::string bytes, std::size_t route, const std::string& content)
{
    const auto parsed = solstice::preset::parse(bytes);
    REQUIRE(parsed.valid());
    REQUIRE(route < parsed.document->connections().size());
    const auto span = parsed.document->connections()[route].span;
    const auto open = bytes.find("<CURVE_STATE", span.start);
    REQUIRE(open < span.end);
    const auto close = bytes.find("</CURVE_STATE>", open);
    const auto self = bytes.find("/>", open);
    const auto end = close < span.end ? close + 14 : self + 2;
    REQUIRE(end <= span.end);
    bytes.replace(open, end - open, content);
    return bytes;
}

} // namespace

TEST_CASE("parser reads exact preset structure")
{
    const auto fixture = readFixture();
    const auto result = solstice::preset::parse(fixture);

    REQUIRE(result.valid());
    CHECK(result.document->bytes() != nullptr);
    CHECK(*result.document->bytes() == fixture);
    CHECK(result.document->revision() == 0);
    CHECK(result.document->version().value == "2.0.11");
    CHECK(result.document->uuid().value == "848d262d8ecb4782b64c0cf785589366");
    CHECK(result.document->parameters().size() == 458);
    CHECK(result.document->connections().size() == 10);
    CHECK(result.document->connections()[0].nodes.size() == 2);
    CHECK(result.document->blocks().size() == 493);
    CHECK(result.document->blocks()[0].name == "MODMATRIX");
}

TEST_CASE("full preset keeps processing instructions opaque without standalone XML validation")
{
    const auto bytes = replaceOnce(readFixture(),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>", "<?xml version=\"1.0\" bogus?>");
    const auto parsed = solstice::preset::parse(bytes);
    REQUIRE(parsed.valid());
    CHECK(*parsed.document->bytes() == bytes);
    CHECK(parsed.document->version().value == "2.0.11");
}

TEST_CASE("parser exposes Keytracking and Multi-mod data without changing bytes")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.document->keytrackingCurves().size() == 4);

    const auto keytracking = [&] (std::size_t curve) -> const solstice::preset::KeytrackingCurve&
    {
        const auto found = std::find_if(
            parsed.document->keytrackingCurves().begin(),
            parsed.document->keytrackingCurves().end(),
            [curve] (const auto& item) { return item.curve == curve; });
        REQUIRE(found != parsed.document->keytrackingCurves().end());
        return *found;
    };
    CHECK(keytracking(1).mode.value == "0");
    CHECK(keytracking(2).mode.value == "2");
    CHECK(keytracking(1).points.size() == 2);
    CHECK(keytracking(1).points[1].amount.value == "1.0");
    CHECK(keytracking(1).span.end > keytracking(1).span.start);

    REQUIRE(parsed.document->multiModCurves().size() == 2);
    CHECK(parsed.document->multiModCurves()[0].instance == 1);
    REQUIRE(parsed.document->multiModCurves()[0].points.size() == 3);
    CHECK(parsed.document->multiModCurves()[0].points[1].x.value == "0.5");
    CHECK(parsed.document->multiModCurves()[0].points[2].coef == std::nullopt);
    REQUIRE(parsed.document->multiModReferences().size() == 2);
    CHECK(parsed.document->multiModReferences()[1].instance == 2);
    CHECK(parsed.document->multiModReferences()[1].modified.value == "0");
    CHECK(*parsed.document->bytes() == fixture);
}

TEST_CASE("wavetable slots come from direct children of the top-level wavetable block")
{
    using namespace solstice::preset;
    const auto baseline = parse(readFixture());
    REQUIRE(baseline.valid());
    REQUIRE(baseline.document->wavetableSlots().size() == 6);
    const std::string nested = "<Future><SLOT0 id=\"nested\"/><SLOT1/></Future>";
    const std::string opaque = "<Future><WAVETABlE><SLOT0 id=\"opaque\"/></WAVETABlE></Future>";
    const auto fixture = replaceOnce(*baseline.document->bytes(), "</WAVETABlE>",
        nested + "\r\n  </WAVETABlE>\r\n  " + opaque);
    const auto parsed = parse(fixture);
    REQUIRE(parsed.valid());
    CHECK(*parsed.document->bytes() == fixture);
    const auto& slots = parsed.document->wavetableSlots();
    REQUIRE(slots.size() == 6);
    CHECK(slots[0].id.value == baseline.document->wavetableSlots()[0].id.value);

    const auto edited = applyPlan(parsed.document, planWavetableChoice(*parsed.document, 1, "new-id", "New"));
    REQUIRE(edited.valid());
    CHECK(edited.document->wavetableSlots()[0].id.value == "new-id");
    CHECK(edited.document->bytes()->find(nested) != std::string::npos);
    CHECK(edited.document->bytes()->find(opaque) != std::string::npos);
}

TEST_CASE("parser reports document validation errors")
{
    const auto fixture = readFixture();

    SUBCASE("invalid version")
    {
        CHECK(hasDiagnostic(solstice::preset::parse(replaceOnce(fixture, "2.0.11", "2.0.10")), "invalid-version"));
    }
    SUBCASE("invalid uuid")
    {
        CHECK(hasDiagnostic(solstice::preset::parse(replaceOnce(fixture, "848d262d8ecb4782b64c0cf785589366", "848D262D8ECb4782B64C0CF785589366")), "invalid-uuid"));
    }
    SUBCASE("duplicate parameter")
    {
        const auto duplicate = replaceOnce(fixture, "<PARAM id=\"FMEnabled\" value=\"0\"/>",
            "<PARAM id=\"FMEnabled\" value=\"0\"/>\r\n  <PARAM id=\"FMEnabled\" value=\"0\"/>");
        CHECK(hasDiagnostic(solstice::preset::parse(duplicate), "duplicate-param"));
    }
    SUBCASE("bad number")
    {
        CHECK(hasDiagnostic(solstice::preset::parse(replaceOnce(fixture, "value=\"0\"/>", "value=\"1e+\"/>")), "invalid-number"));
    }
    SUBCASE("missing required block")
    {
        auto missing = replaceOnce(fixture, "  <MacroValues/>\r\n", "");
        CHECK(hasDiagnostic(solstice::preset::parse(missing), "missing-block"));
    }
    SUBCASE("unbalanced required block")
    {
        auto unbalanced = replaceOnce(fixture, "</WAVETABlE>", "");
        const auto result = solstice::preset::parse(unbalanced);
        CHECK(hasDiagnostic(result, "unclosed-tag"));
        CHECK(hasDiagnostic(result, "unbalanced-root"));
    }
}

TEST_CASE("stored numbers accept finite exponents and keep their exact tokens")
{
    const auto validToken = [](std::string source, const std::string& version)
    {
        source = replaceOnce(source, "version=\"2.0.11\"",
            "version=\"" + version + "\"");
        source = replaceOnce(source, "<PARAM id=\"FMEnabled\" value=\"0\"/>",
            "<PARAM id=\"FMEnabled\" value=\"1e+0\"/>");
        const auto weight = source.find(" weight=\"");
        REQUIRE(weight != std::string::npos);
        const auto valueStart = source.find('"', weight) + 1U;
        const auto valueEnd = source.find('"', valueStart);
        REQUIRE(valueEnd != std::string::npos);
        source.replace(valueStart, valueEnd - valueStart, "-5E-1");
        const auto parsed = solstice::preset::parse(source);
        REQUIRE(parsed.document);
        CHECK_FALSE(hasDiagnostic(parsed, "invalid-number"));

        const auto document = [&]() -> std::shared_ptr<const solstice::preset::PresetDocument> {
            if (version == "2.0.11")
            {
                REQUIRE(parsed.valid());
                return parsed.document;
            }
            const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
            REQUIRE(upgraded.valid());
            return upgraded.document;
        }();
        CHECK(document->bytes()->find("value=\"1e+0\"") != std::string::npos);
        CHECK(document->bytes()->find("weight=\"-5E-1\"") != std::string::npos);

        const auto plan = solstice::preset::planParamValue(
            *document, "FMEnabled", "1.0");
        REQUIRE(plan.valid());
        CHECK(plan.plan.edits.empty());
        const auto reapplied = solstice::preset::apply(*document, plan.plan);
        REQUIRE(reapplied.valid());
        CHECK(*reapplied.document->bytes() == *document->bytes());
    };

    for (const std::string& version :
         {"2.0.6", "2.0.7", "2.0.8", "2.0.9", "2.0.10", "2.0.11"})
    {
        INFO(version);
        validToken(readFixture(), version);
    }

    for (const char* token : {
             "", "+1", ".5", "1.", "1e", "1e+", "1,5", "0x10",
             "NaN", "inf", "2e3x", "1e9999", "1e-9999"})
    {
        INFO(token);
        CHECK_FALSE(solstice::preset::parseStoredNumber(token).has_value());
        const auto bad = replaceOnce(readFixture(),
            "<PARAM id=\"FMEnabled\" value=\"0\"/>",
            "<PARAM id=\"FMEnabled\" value=\"" + std::string(token) + "\"/>");
        CHECK(hasDiagnostic(solstice::preset::parse(bad), "invalid-number"));
    }
    const auto negativeZero = solstice::preset::parseStoredNumber("-0e+99");
    REQUIRE(negativeZero.has_value());
    CHECK(std::signbit(*negativeZero));
    CHECK(solstice::preset::parseStoredNumber("0e+9999").has_value());
}

TEST_CASE("parser requires complete route and Expression curve records")
{
    const auto fixture = readFixture();
    const std::string route =
        "    <CONNECTION source=\"Lift 1:0\" dest=\"No Modulation:0\" weight=\"0.5\">\r\n"
        "      <CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
        "      </CURVE_STATE>\r\n"
        "    </CONNECTION>\r\n";
    const auto addRoute = [&fixture] (const std::string& value)
    {
        return replaceOnce(fixture, "  </MODMATRIX>", value + "  </MODMATRIX>");
    };

    const auto complete = solstice::preset::parse(addRoute(route));
    REQUIRE(complete.valid());
    CHECK(complete.document->connections().back().destination == "No Modulation:0");

    const auto missingDestination = solstice::preset::parse(
        addRoute(replaceOnce(route, " dest=\"No Modulation:0\"", "")));
    CHECK(hasDiagnostic(missingDestination, "invalid-connection"));
    const auto missingRouteY = solstice::preset::parse(
        addRoute(replaceOnce(route, " x=\"0.0\" y=\"0.0\"", " x=\"0.0\"")));
    CHECK(hasDiagnostic(missingRouteY, "invalid-node"));
    const auto emptyCoefficient = solstice::preset::parse(
        addRoute(replaceOnce(route, "coef=\"0.0\"", "coef=\"\"")));
    CHECK(hasDiagnostic(emptyCoefficient, "invalid-number"));
    auto withoutWrapper = replaceOnce(route, "      <CURVE_STATE>\r\n", "");
    withoutWrapper = replaceOnce(withoutWrapper, "      </CURVE_STATE>\r\n", "");
    const auto missingWrapper = solstice::preset::parse(addRoute(withoutWrapper));
    CHECK(hasDiagnostic(missingWrapper, "invalid-connection"));
    const auto duplicateWrapper = solstice::preset::parse(addRoute(
        replaceOnce(route, "      <CURVE_STATE>\r\n",
            "      <CURVE_STATE/>\r\n      <CURVE_STATE>\r\n")));
    CHECK(hasDiagnostic(duplicateWrapper, "invalid-connection"));

    const auto expressionY = solstice::preset::parse(replaceOnce(fixture,
        "  <GLIDE0>\r\n"
        "    <CURVE_STATE>\r\n"
        "      <NODE x=\"-1.0\" y=\"-1.0\" coef=\"0.0\"/>",
        "  <GLIDE0>\r\n"
        "    <CURVE_STATE>\r\n"
        "      <NODE x=\"-1.0\" coef=\"0.0\"/>"));
    CHECK(hasDiagnostic(expressionY, "invalid-expression-node"));
}

TEST_CASE("upgrade preserves complete route bytes with repeated X and unknown attributes")
{
    const std::string route =
        "    <CONNECTION opaque=\"keep\" source=\"Lift 1:0\" dest=\"No Modulation:0\" weight=\"0.5\">\r\n"
        "      <CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"1.0\" coef=\"-0.25\" opaque=\"keep\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"0.0\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"1.0\" coef=\"0.75\"/>\r\n"
        "      </CURVE_STATE>\r\n"
        "    </CONNECTION>\r\n";
    auto source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.9\"");
    source = replaceOnce(source, "  </MODMATRIX>", route + "  </MODMATRIX>");
    const auto parsed = solstice::preset::parse(std::move(source));
    REQUIRE(parsed.document);
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(upgraded.document->bytes()->find(route) != std::string::npos);
    REQUIRE_FALSE(upgraded.document->connections().empty());
    CHECK(upgraded.document->connections().back().nodes.size() == 3);
    CHECK(upgraded.document->connections().back().nodes[1].coef == std::nullopt);
    CHECK(upgraded.document->connections().back().inherited);

    const auto edit = solstice::preset::planModMatrixWeight(
        *upgraded.document, upgraded.document->connections().size() - 1, "0.75");
    const auto weighted = applyPlan(upgraded.document, edit);
    REQUIRE(weighted.valid());
    CHECK(weighted.document->bytes()->find(
        replaceOnce(route, "weight=\"0.5\"", "weight=\"0.75\"")) != std::string::npos);
    const auto unrelated = solstice::preset::planParamValue(
        *upgraded.document, "Source 1 Level", "0.5");
    const auto changed = applyPlan(upgraded.document, unrelated);
    REQUIRE(changed.valid());
    CHECK(changed.document->bytes()->find(route) != std::string::npos);
}

TEST_CASE("playable accepts complete documents from older preset formats")
{
    const auto fixture = readFixture();

    SUBCASE("valid current format")
    {
        const auto parsed = solstice::preset::parse(fixture);
        REQUIRE(parsed.valid());
        CHECK(solstice::preset::playable(*parsed.document));
    }
    SUBCASE("older format with optional root and block differences")
    {
        auto old = replaceOnce(fixture, "2.0.11", "2.0.9");
        old = replaceOnce(old, " description=\"\"", "");
        old = replaceOnce(old, "  <MacroValues/>\r\n", "");
        const auto parsed = solstice::preset::parse(std::move(old));
        CHECK_FALSE(parsed.valid());
        CHECK(solstice::preset::playable(*parsed.document));
    }
    SUBCASE("old format without a preset type")
    {
        auto old = replaceOnce(fixture, "2.0.11", "1.9.0");
        old = replaceOnce(old, "Uncategorized,5D", "Uncategorized");
        const auto parsed = solstice::preset::parse(std::move(old));
        CHECK_FALSE(parsed.valid());
        CHECK(solstice::preset::playable(*parsed.document));
    }
}

TEST_CASE("playable rejects incomplete or damaged documents")
{
    const auto fixture = readFixture();
    const std::vector<std::string> badDocuments = {
        "",
        "<NOT_A_PRESET/>",
        replaceOnce(fixture, "</EQUATOR_PRESET>", ""),
        replaceOnce(
            replaceOnce(fixture, "2.0.11", "2.0.9"),
            "</EQUATOR_PRESET>",
            "</EQUATOR_PRESET><EQUATOR_PRESET version=\"2.0.9\"/>"),
        replaceOnce(
            replaceOnce(fixture, "2.0.11", "2.0.9"),
            "848d262d8ecb4782b64c0cf785589366",
            ""),
    };

    for (const auto& bytes : badDocuments)
        CHECK_FALSE(solstice::preset::playable(*solstice::preset::parse(bytes).document));

    const auto duplicate = replaceOnce(
        fixture,
        "<PARAM id=\"FMEnabled\" value=\"0\"/>",
        "<PARAM id=\"FMEnabled\" value=\"0\"/>\r\n  <PARAM id=\"FMEnabled\" value=\"0\"/>");
    CHECK_FALSE(solstice::preset::playable(*solstice::preset::parse(duplicate).document));
}

TEST_CASE("empty plan preserves bytes and increments revision")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());

    const auto applied = solstice::preset::apply(*parsed.document, {parsed.document->revision(), {}});

    REQUIRE(applied.valid());
    CHECK(*applied.document->bytes() == fixture);
    CHECK(applied.document->revision() == 1);
}

TEST_CASE("parameter edit changes only its value span")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planParamValue(*parsed.document, "FMEnabled", "1.25");
    REQUIRE(plan.valid());

    const auto applied = solstice::preset::apply(*parsed.document, plan.plan);

    REQUIRE(applied.valid());
    checkSingleSpanDiff(fixture, *applied.document->bytes(), plan.plan.edits[0]);
}

TEST_CASE("parameter add inserts one PARAM line before the root close tag")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planParamAdd(*parsed.document, "Test Added Field", "0.25");
    REQUIRE(plan.valid());
    REQUIRE(plan.plan.edits.size() == 1);
    CHECK(plan.plan.edits[0].start == plan.plan.edits[0].end);

    const auto applied = solstice::preset::apply(*parsed.document, plan.plan);
    REQUIRE(applied.valid());
    const auto& bytes = *applied.document->bytes();
    const auto& added = plan.plan.edits[0].replacement;
    CHECK(added.find("<PARAM id=\"Test Added Field\" value=\"0.25\"/>") != std::string::npos);
    CHECK(bytes.substr(0, plan.plan.edits[0].start) == fixture.substr(0, plan.plan.edits[0].start));
    CHECK(bytes.substr(plan.plan.edits[0].start + added.size()) == fixture.substr(plan.plan.edits[0].start));
    const auto reparsed = solstice::preset::parse(bytes);
    REQUIRE(reparsed.valid());
    CHECK(std::any_of(reparsed.document->parameters().begin(), reparsed.document->parameters().end(),
        [](const auto& parameter) {
            return parameter.id == "Test Added Field" && parameter.value.value == "0.25";
        }));

    CHECK_FALSE(solstice::preset::planParamAdd(*parsed.document, "FMEnabled", "1.0").valid());
    CHECK_FALSE(solstice::preset::planParamAdd(*parsed.document, "New Field", "1e2").valid());
    CHECK_FALSE(solstice::preset::planParamAdd(*parsed.document, "New\"Field", "1.0").valid());
}

TEST_CASE("apply rejects stale mismatched and overlapping plans")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planParamValue(*parsed.document, "FMEnabled", "1.0");
    REQUIRE(plan.valid());

    SUBCASE("stale revision")
    {
        const auto first = solstice::preset::apply(*parsed.document, plan.plan);
        REQUIRE(first.valid());
        const auto stale = solstice::preset::apply(*first.document, plan.plan);
        CHECK(hasDiagnostic(stale, "stale-revision"));
    }
    SUBCASE("expected original")
    {
        auto mismatch = plan.plan;
        mismatch.edits[0].expectedOriginal = "wrong";
        CHECK(hasDiagnostic(solstice::preset::apply(*parsed.document, mismatch), "expected-original"));
    }
    SUBCASE("overlap")
    {
        auto overlap = plan.plan;
        overlap.edits.push_back(overlap.edits.front());
        CHECK(hasDiagnostic(solstice::preset::apply(*parsed.document, overlap), "overlap"));
    }
    SUBCASE("two insertions at one offset")
    {
        const solstice::preset::Edit insertion{
            0, 0, "", "test.first", "",
        };
        CHECK(hasDiagnostic(solstice::preset::apply(*parsed.document, {
            parsed.document->revision(), {insertion, insertion},
        }), "overlap"));
    }
}

TEST_CASE("planners reject invalid values")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());

    CHECK_FALSE(solstice::preset::planParamValue(*parsed.document, "FMEnabled", "1e2").valid());
    CHECK_FALSE(solstice::preset::planRootUuid(*parsed.document, "ABC").valid());
    for (const char* value : {"a\"b", "a&b", "a<b", "a\rb", "a\nb"})
    {
        CHECK_FALSE(solstice::preset::planRootTags(*parsed.document, value).valid());
        CHECK_FALSE(solstice::preset::planRootDescription(*parsed.document, value).valid());
    }
}

TEST_CASE("modmatrix planners own one numeric span")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());

    const auto weight = solstice::preset::planModMatrixWeight(*parsed.document, 0, "-0.5");
    REQUIRE(weight.valid());
    const auto weightApplied = solstice::preset::apply(*parsed.document, weight.plan);
    REQUIRE(weightApplied.valid());
    checkSingleSpanDiff(fixture, *weightApplied.document->bytes(), weight.plan.edits[0]);

    const auto node = solstice::preset::planModMatrixNodeCoef(*parsed.document, 0, 1, "0.25");
    REQUIRE(node.valid());
    const auto nodeApplied = solstice::preset::apply(*parsed.document, node.plan);
    REQUIRE(nodeApplied.valid());
    checkSingleSpanDiff(fixture, *nodeApplied.document->bytes(), node.plan.edits[0]);
}

TEST_CASE("save as changes only uuid")
{
    const auto fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planRootUuid(
        *parsed.document, "00000000000000000000000000000001");
    REQUIRE(plan.valid());

    const auto saved = solstice::preset::apply(*parsed.document, plan.plan);

    REQUIRE(saved.valid());
    CHECK(saved.document->uuid().value == "00000000000000000000000000000001");
    checkSingleSpanDiff(fixture, *saved.document->bytes(), plan.plan.edits[0]);
}

TEST_CASE("fixed source produces lowercase uuids")
{
    class FixedSource final : public solstice::preset::RandomSource
    {
    public:
        std::uint32_t nextUInt32() override
        {
            return values[index++];
        }

    private:
        std::vector<std::uint32_t> values = {0, 1, 0xabcdef, 0xffffffff};
        std::size_t index = 0;
    } source;

    CHECK(solstice::preset::newPresetUuid(source)
        == "000000000000000100abcdefffffffff");
}

TEST_CASE("deterministic parameter edits remain span exact")
{
    auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    std::mt19937 random(8765);
    for (int iteration = 0; iteration < 200; ++iteration)
    {
        const auto& parameters = parsed.document->parameters();
        const auto index = static_cast<std::size_t>(random() % parameters.size());
        const std::string replacement = std::to_string(random() % 10000) + ".0";
        const auto plan = solstice::preset::planParamValue(
            *parsed.document, parameters[index].id, replacement);
        REQUIRE(plan.valid());
        const std::string before = *parsed.document->bytes();
        const auto applied = solstice::preset::apply(*parsed.document, plan.plan);
        REQUIRE(applied.valid());
        checkSingleSpanDiff(before, *applied.document->bytes(), plan.plan.edits[0]);
        parsed = {std::move(applied.document)};
    }
}

TEST_CASE("canonical emitter reconstructs the exact baseline")
{
    const auto fixture = readFixture();
    const auto emitted = solstice::preset::emitCanonical(
        solstice::preset::baseline(), "848d262d8ecb4782b64c0cf785589366");

    CHECK(emitted == fixture);
    CHECK(solstice::preset::parse(emitted).valid());
}

TEST_CASE("new preset changes only the uuid span")
{
    class FixedSource final : public solstice::preset::RandomSource
    {
    public:
        std::uint32_t nextUInt32() override
        {
            return 0;
        }
    } source;

    const auto fixture = solstice::preset::parse(readFixture());
    REQUIRE(fixture.valid());
    const auto uuid = solstice::preset::newPresetUuid(source);
    const auto emitted = solstice::preset::emitCanonical(solstice::preset::baseline(), uuid);
    const auto parsed = solstice::preset::parse(emitted);
    REQUIRE(parsed.valid());
    CHECK(parsed.document->uuid().value == uuid);
    CHECK(uuid != fixture.document->uuid().value);

    CHECK(emitted.substr(0, parsed.document->uuid().valueSpan.start)
        == fixture.document->bytes()->substr(0, fixture.document->uuid().valueSpan.start));
    CHECK(emitted.substr(parsed.document->uuid().valueSpan.end)
        == fixture.document->bytes()->substr(fixture.document->uuid().valueSpan.end));
}

TEST_CASE("compiled schema parameter order matches the fixture")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    const auto& generated = solstice::preset::baseline().parameters;
    REQUIRE(generated.size() == 458);
    REQUIRE(generated.size() == parsed.document->parameters().size());

    for (std::size_t index = 0; index < generated.size(); ++index)
    {
        CHECK(generated[index].id == parsed.document->parameters()[index].id);
        CHECK(generated[index].defaultToken == parsed.document->parameters()[index].value.value);
    }
}

TEST_CASE("emitter rejects malformed uuid")
{
    CHECK_THROWS_WITH(
        solstice::preset::emitCanonical(solstice::preset::baseline(), "not-a-uuid"),
        "uuid must be 32 lowercase hexadecimal characters");
}

TEST_CASE("effect type planner matches native fixture bytes")
{
    const auto before = solstice::preset::parse(
        readEvidence("mpe-init-effect-types/00-start.equatorpreset"));
    REQUIRE(before.valid());
    const auto plan = solstice::preset::planEffectType(
        *before.document, 1, solstice::preset::EffectType::Bitcrusher);
    const auto applied = applyPlan(before.document, plan);
    REQUIRE(applied.valid());
    CHECK(withoutUuid(*applied.document->bytes())
        == withoutUuid(readEvidence("mpe-init-effect-types/a01-slot1-bitcrusher.equatorpreset")));

    const auto loaded = solstice::preset::parse(
        readEvidence("mpe-init-effect-types/a12-slot12-model-delay.equatorpreset"));
    REQUIRE(loaded.valid());
    const auto changed = applyPlan(loaded.document, solstice::preset::planEffectType(
        *loaded.document, 1, solstice::preset::EffectType::GrainDelay));
    REQUIRE(changed.valid());
    CHECK(withoutUuid(*changed.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-effect-types/a13-slot1-bitcrusher-to-grain-delay.equatorpreset")));
}

TEST_CASE("every proven effect type matches its native fixture bytes")
{
    struct Transition
    {
        const char* before;
        const char* after;
        std::size_t slot;
        solstice::preset::EffectType type;
    };
    const std::vector<Transition> transitions = {
        {"00-start", "a01-slot1-bitcrusher", 1, solstice::preset::EffectType::Bitcrusher},
        {"a01-slot1-bitcrusher", "a02-slot2-compressor", 2, solstice::preset::EffectType::Compressor},
        {"a02-slot2-compressor", "a03-slot3-noise-gate", 3, solstice::preset::EffectType::NoiseGate},
        {"a03-slot3-noise-gate", "a04-slot4-simple-dist", 4, solstice::preset::EffectType::SimpleDist},
        {"a04-slot4-simple-dist", "a05-slot5-model-dist", 5, solstice::preset::EffectType::ModelDist},
        {"a05-slot5-model-dist", "a06-slot6-eq", 6, solstice::preset::EffectType::Eq},
        {"a06-slot6-eq", "a07-slot7-filter", 7, solstice::preset::EffectType::Filter},
        {"a07-slot7-filter", "a08-slot8-chorus", 8, solstice::preset::EffectType::Chorus},
        {"a08-slot8-chorus", "a09-slot9-flanger", 9, solstice::preset::EffectType::Flanger},
        {"a09-slot9-flanger", "a10-slot10-phaser", 10, solstice::preset::EffectType::Phaser},
        {"a10-slot10-phaser", "a11-slot11-simple-delay", 11, solstice::preset::EffectType::SimpleDelay},
        {"a11-slot11-simple-delay", "a12-slot12-model-delay", 12, solstice::preset::EffectType::ModelDelay},
        {"00-start", "b00-slot5-bitcrusher", 5, solstice::preset::EffectType::Bitcrusher},
        {"b00-slot5-bitcrusher", "b01-slot1-grain-delay", 1, solstice::preset::EffectType::GrainDelay},
        {"b01-slot1-grain-delay", "b02-slot2-room-reverb", 2, solstice::preset::EffectType::RoomReverb},
        {"b02-slot2-room-reverb", "b03-slot3-big-reverb", 3, solstice::preset::EffectType::BigReverb},
        {"b03-slot3-big-reverb", "b04-slot4-utility-gain", 4, solstice::preset::EffectType::UtilityGain},
        {"a13-slot1-bitcrusher-to-grain-delay", "a14-slot2-compressor-to-empty", 2,
            solstice::preset::EffectType::Empty},
        {"a14-slot2-compressor-to-empty", "a15-slot2-empty-to-compressor", 2,
            solstice::preset::EffectType::Compressor},
    };
    for (const auto& transition : transitions)
    {
        const auto before = solstice::preset::parse(readEvidence(
            "mpe-init-effect-types/" + std::string(transition.before) + ".equatorpreset"));
        REQUIRE(before.valid());
        const auto after = applyPlan(before.document, solstice::preset::planEffectType(
            *before.document, transition.slot, transition.type));
        REQUIRE(after.valid());
        CHECK(withoutUuid(*after.document->bytes())
            == withoutUuid(readEvidence(
                "mpe-init-effect-types/" + std::string(transition.after) + ".equatorpreset")));
    }
}

TEST_CASE("effect move and swap match native fixture bytes")
{
    const auto moveBefore = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m09-chorus-power-off.equatorpreset"));
    REQUIRE(moveBefore.valid());
    const auto moved = applyPlan(moveBefore.document,
        solstice::preset::planEffectMove(*moveBefore.document, 1, 3));
    REQUIRE(moved.valid());
    CHECK(withoutUuid(*moved.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-effect-moves/m10-move-slot1-to-empty-slot3.equatorpreset")));

    const auto swapBefore = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m11-chorus-on-phaser-off.equatorpreset"));
    REQUIRE(swapBefore.valid());
    const auto swapped = applyPlan(swapBefore.document,
        solstice::preset::planEffectMove(*swapBefore.document, 2, 7));
    REQUIRE(swapped.valid());
    CHECK(withoutUuid(*swapped.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-effect-moves/m12-swap-slot2-with-slot7.equatorpreset")));

    const std::string noChainModified = replaceOnce(
        *swapBefore.document->bytes(), " modified=\"1\">", ">");
    const auto parsedWithoutModified = solstice::preset::parse(noChainModified);
    REQUIRE(parsedWithoutModified.valid());
    const auto marked = applyPlan(parsedWithoutModified.document,
        solstice::preset::planEffectMove(*parsedWithoutModified.document, 2, 7));
    REQUIRE(marked.valid());
    CHECK(marked.document->effectChain()->modified.has_value());
    CHECK(marked.document->effectChain()->modified->value == "1");
}

TEST_CASE("route plans preserve native insertion order and first and last removal")
{
    const auto before = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m06-slot7-phaser.equatorpreset"));
    REQUIRE(before.valid());
    const auto added = applyPlan(before.document, solstice::preset::planModMatrixAdd(
        *before.document, "LFO 1:0", "Effect 1:0"));
    REQUIRE(added.valid());
    CHECK(withoutUuid(*added.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-effect-moves/m07-route-add-lfo1-bitcrusher-drive.equatorpreset")));

    const auto second = solstice::preset::planModMatrixAdd(
        *added.document, "LFO 2:0", "Effect 2:13");
    const auto secondApplied = applyPlan(added.document, second);
    REQUIRE(secondApplied.valid());
    CHECK(withoutUuid(*secondApplied.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-effect-moves/m08-route-add-lfo2-chorus-depth.equatorpreset")));

    auto current = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m13-route-remove-lfo1-bitcrusher-drive.equatorpreset"));
    REQUIRE(current.valid());
    const auto firstRemoved = applyPlan(current.document,
        solstice::preset::planModMatrixRemove(*current.document, 0));
    REQUIRE(firstRemoved.valid());
    const auto lastRemoved = applyPlan(firstRemoved.document,
        solstice::preset::planModMatrixRemove(
            *firstRemoved.document, firstRemoved.document->connections().size() - 1));
    REQUIRE(lastRemoved.valid());
    CHECK(lastRemoved.document->connections().size() + 2 == current.document->connections().size());
}

TEST_CASE("route add writes its weight in one edit and rejects weights out of range")
{
    const auto before = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m06-slot7-phaser.equatorpreset"));
    REQUIRE(before.valid());
    const auto plan = solstice::preset::planModMatrixAdd(
        *before.document, "Press 2:0", "Filter 1:0", "-0.25");
    REQUIRE(plan.valid());
    CHECK(plan.plan.edits.size() == 1);
    const auto added = applyPlan(before.document, plan);
    REQUIRE(added.valid());
    const auto& routes = added.document->connections();
    const auto route = std::find_if(routes.begin(), routes.end(), [](const auto& connection)
        { return connection.source == "Press 2:0" && connection.destination == "Filter 1:0"; });
    REQUIRE(route != routes.end());
    CHECK(added.document->bytes()->find("source=\"Press 2:0\" dest=\"Filter 1:0\" weight=\"-0.25\"")
        != std::string::npos);
    CHECK(hasDiagnostic(solstice::preset::planModMatrixAdd(
        *before.document, "Press 2:0", "Filter 1:0", "2.5"), "invalid-number"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixAdd(
        *before.document, "Press 2:0", "Filter 1:0", "half"), "invalid-number"));
}

TEST_CASE("route add preserves existing destinations without a structural rank")
{
    const auto source = replaceOnce(readFixture(), "dest=\"Amp Envelope:4\"", "dest=\"Envelope 3:0\"");
    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planModMatrixAdd(
        *parsed.document, "Envelope 2:0", "Filter 1:0", "0.3");
    REQUIRE(plan.valid());
    const auto added = applyPlan(parsed.document, plan);
    REQUIRE(added.valid());
    CHECK(added.document->bytes()->find("dest=\"Envelope 3:0\"") != std::string::npos);
    CHECK(added.document->bytes()->find("dest=\"Filter 1:0\" weight=\"0.3\"") != std::string::npos);
}

TEST_CASE("route planner blocks unproven destinations and settings")
{
    const auto parsed = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m06-slot7-phaser.equatorpreset"));
    REQUIRE(parsed.valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Filter 1 Cutoff:0").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Effect 1:13").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Effect 7:102").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Effect 1:01").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Effect 3:0").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Amp Envelope:7").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Math 1:5").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Multi-mod 1:2").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Source 1:27").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Source 2:0").valid());
    // Only the Glidetracking connection of the Pitch Bend or Glide switch reaches Source 2 to 6 Coarse.
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "Source 2:1").valid());
    CHECK(solstice::preset::planModMatrixAdd(
        *parsed.document, "Glidetracking:0", "Source 6:1").valid());
    CHECK_FALSE(solstice::preset::planModMatrixAdd(
        *parsed.document, "Glidetracking:0", "Source 7:1").valid());
    CHECK(hasDiagnostic(solstice::preset::apply(*parsed.document,
        {parsed.document->revision() + 1, {}}), "stale-revision"));
}

TEST_CASE("route planners accept every proven destination")
{
    const auto firstTypes = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/a-effect-types-1-to-12.equatorpreset"));
    const auto lastTypes = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/b-effect-types-13-to-16.equatorpreset"));
    REQUIRE(firstTypes.valid());
    REQUIRE(lastTypes.valid());
    CHECK(std::size(provenEffectRoutes) == 121);
    for (const auto& route : provenEffectRoutes)
    {
        const auto* document = route.type <= 12 ? firstTypes.document.get() : lastTypes.document.get();
        const std::size_t slot = route.type <= 12
            ? static_cast<std::size_t>(route.type)
            : static_cast<std::size_t>(route.type - 12);
        const std::string destination = "Effect " + std::to_string(slot) + ":"
            + std::to_string(route.index);
        INFO(destination);
        CHECK(solstice::preset::planModMatrixAdd(
            *document, "LFO 1:0", destination).valid());
        CHECK(solstice::preset::planEffectMove(
            *document, slot, slot == 12 ? 11 : 12).valid());
    }

    const auto other = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/d-other-destinations.equatorpreset"));
    REQUIRE(other.valid());
    CHECK(std::size(provenRoutes) == 90);
    for (const auto& route : provenRoutes)
    {
        INFO(std::string(route.destination));
        CHECK(solstice::preset::planModMatrixAdd(
            *other.document, "LFO 1:0", std::string(route.destination)).valid());
    }
}

TEST_CASE("route destinations map to their PARAM records and the MOD MATRIX amount scale")
{
    using solstice::preset::routeDestinationField;
    const auto hasParameter = [](const solstice::preset::PresetDocument& document, const std::string& id)
    {
        return std::any_of(document.parameters().begin(), document.parameters().end(),
            [&id](const auto& record) { return record.id == id; });
    };

    const auto firstTypes = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/a-effect-types-1-to-12.equatorpreset"));
    const auto lastTypes = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/b-effect-types-13-to-16.equatorpreset"));
    REQUIRE(firstTypes.valid());
    REQUIRE(lastTypes.valid());
    for (const auto& route : provenEffectRoutes)
    {
        const auto* document = route.type <= 12 ? firstTypes.document.get() : lastTypes.document.get();
        const auto slot = route.type <= 12 ? route.type : route.type - 12;
        const auto destination = "Effect " + std::to_string(slot) + ":" + std::to_string(route.index);
        INFO(destination);
        const auto field = routeDestinationField(destination);
        REQUIRE(field.has_value());
        CHECK(hasParameter(*document, field->field));
        CHECK(field->amountScale == (route.half ? 0.5 : 1.0));
    }

    const auto other = solstice::preset::parse(readEvidence(
        "mpe-init-route-indexes/d-other-destinations.equatorpreset"));
    REQUIRE(other.valid());
    const auto init = solstice::preset::parse(readFixture());
    REQUIRE(init.valid());
    for (const auto& route : provenRoutes)
    {
        INFO(std::string(route.destination));
        const auto field = routeDestinationField(route.destination);
        REQUIRE(field.has_value());
        INFO(field->field);
        // Source 1 is a Wavetable source in the evidence file. The Init preset has a Granular, a Sampler, and a
        // Noise source, so the type settings are present on another source number.
        auto found = hasParameter(*other.document, field->field);
        for (int source = 2; !found && source <= 6 && field->field.rfind("Source 1 ", 0) == 0; ++source)
            found = hasParameter(*init.document, "Source " + std::to_string(source) + field->field.substr(8));
        CHECK(found);
        CHECK(field->amountScale == (route.half ? 0.5 : 1.0));
    }

    // The same index names the same setting in another instance.
    CHECK(routeDestinationField("Source 2:3")->field == "Source 2 Pan");
    CHECK(routeDestinationField("Source 2:3")->amountScale == 0.5);
    CHECK(routeDestinationField("Source 3:4")->field == "Source 3 Wavetable Position");
    CHECK(routeDestinationField("Filter 2:5")->field == "Filter 2 Comb Feedback");
    CHECK(routeDestinationField("Filter 2 Mixer Gain:2")->field == "Input 2 to Dry Mixer Gain");
    CHECK(routeDestinationField("Source 4 Mixer Gain:1")->field == "Source 4 to Filter 2 Mixer Gain");
    CHECK(routeDestinationField("Effect 7:119")->field == "Effect 7 Utility Pan");
    CHECK(routeDestinationField("FX Routing Gain:0")->field == "Effect Routing Feedback");
    for (const auto* unknown : { "Math 1:5", "Multi-mod 1:2", "Source 1:27", "Effect 1:102", "Effect 1:122",
                                 "Source 01:1", "Source 1:", "Bogus 1:0", "Source 1:x" })
    {
        INFO(unknown);
        CHECK_FALSE(routeDestinationField(unknown).has_value());
    }
}

TEST_CASE("setting removal keeps routes and returns warnings")
{
    const auto effect = solstice::preset::parse(readEvidence(
        "mpe-init-dangling-routes/r01-slot1-slot2-chorus-routes.equatorpreset"));
    REQUIRE(effect.valid());
    const auto type = solstice::preset::planEffectType(
        *effect.document, 1, solstice::preset::EffectType::Bitcrusher);
    REQUIRE(type.valid());
    REQUIRE(type.warnings.size() == 1);
    CHECK(type.warnings[0].code == "missing-destination");
    CHECK(type.warnings[0].fields[0] == "LFO 1:0 -> Effect 1:13");
    const auto changed = applyPlan(effect.document, type);
    REQUIRE(changed.valid());
    CHECK(withoutUuid(*changed.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-dangling-routes/r02-slot1-chorus-to-bitcrusher.equatorpreset")));

    const auto emptyPlan = solstice::preset::planEffectType(
        *changed.document, 2, solstice::preset::EffectType::Empty);
    REQUIRE(emptyPlan.valid());
    REQUIRE(emptyPlan.warnings.size() == 1);
    CHECK(emptyPlan.warnings[0].code == "missing-destination");
    const auto empty = applyPlan(changed.document, emptyPlan);
    REQUIRE(empty.valid());
    CHECK(withoutUuid(*empty.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-dangling-routes/r03-slot2-chorus-to-empty.equatorpreset")));

    const auto routed = applyPlan(empty.document, solstice::preset::planModMatrixAdd(
        *empty.document, "LFO 1:0", "Source 1:4"));
    REQUIRE(routed.valid());
    CHECK(withoutUuid(*routed.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-dangling-routes/r04-route-add-lfo1-source1-wavetable-position.equatorpreset")));

    const auto source = solstice::preset::parse(*routed.document->bytes());
    REQUIRE(source.valid());
    const auto sourceType = solstice::preset::planSourceType(
        *source.document, 1, solstice::preset::SourceType::Noise);
    REQUIRE(sourceType.valid());
    REQUIRE(sourceType.warnings.size() == 2);
    CHECK(sourceType.warnings[1].code == "missing-destination");
    CHECK(sourceType.warnings[1].fields[0] == "LFO 1:0 -> Source 1:4");
    const auto noise = applyPlan(source.document, sourceType);
    REQUIRE(noise.valid());
    CHECK(withoutUuid(*noise.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-dangling-routes/r05-source1-wavetable-to-noise.equatorpreset")));

    const std::string invalidIndexBytes = replaceOnce(readFixture(),
        "dest=\"Source 1:1\"", "dest=\"Source 1:not-an-index\"");
    const auto invalidIndex = solstice::preset::parse(invalidIndexBytes);
    REQUIRE(invalidIndex.valid());
    CHECK(solstice::preset::planSourceType(
        *invalidIndex.document, 1, solstice::preset::SourceType::Noise).valid());
}

TEST_CASE("structural planners refuse unknown owned record attributes")
{
    const std::string file = readEvidence(
        "mpe-init-effect-types/a01-slot1-bitcrusher.equatorpreset");
    const auto unknownParam = solstice::preset::parse(replaceOnce(file,
        "<PARAM id=\"Effect 1 Bitcrusher Drive\" value=\"0.0\"/>",
        "<PARAM id=\"Effect 1 Bitcrusher Drive\" value=\"0.0\" opaque=\"keep\"/>"));
    REQUIRE(unknownParam.valid());
    CHECK_FALSE(solstice::preset::planEffectType(
        *unknownParam.document, 1, solstice::preset::EffectType::Chorus).valid());

    const std::string routeBytes = replaceOnce(readFixture(),
        "<CONNECTION source=\"Strike 1:0\"",
        "<CONNECTION source=\"Strike 1:0\" opaque=\"keep\"");
    const auto unknownRoute = solstice::preset::parse(routeBytes);
    REQUIRE(unknownRoute.valid());
    CHECK_FALSE(solstice::preset::planModMatrixRemove(
        *unknownRoute.document, 0).valid());
}

TEST_CASE("route add works at both MODMATRIX boundaries")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    const auto firstRemoved = applyPlan(parsed.document,
        solstice::preset::planModMatrixRemove(*parsed.document, 0));
    REQUIRE(firstRemoved.valid());
    const auto firstAdded = applyPlan(firstRemoved.document, solstice::preset::planModMatrixAdd(
        *firstRemoved.document, "LFO 1:0", "Amp Envelope:4"));
    REQUIRE(firstAdded.valid());
    CHECK(firstAdded.document->connections().front().destination == "Amp Envelope:4");

    const auto lastAdded = applyPlan(parsed.document, solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 1:0", "FX Routing Gain:0"));
    REQUIRE(lastAdded.valid());
    CHECK(lastAdded.document->connections().back().destination == "FX Routing Gain:0");
}

TEST_CASE("route removal refuses unknown connection bytes")
{
    const std::string before = readFixture();
    const auto bytes = replaceOnce(before, "<CONNECTION source=\"Strike 1:0\"",
        "<CONNECTION opaque=\"keep\" source=\"Strike 1:0\"");
    const auto parsed = solstice::preset::parse(bytes);
    REQUIRE(parsed.valid());
    CHECK_FALSE(solstice::preset::planModMatrixRemove(*parsed.document, 0).valid());
}

TEST_CASE("source switch matches native defaults and returns reset warning")
{
    const auto wavetable = solstice::preset::parse(
        readEvidence("mpe-init-sources/w01-source1-wavetable-choice.equatorpreset"));
    REQUIRE(wavetable.valid());
    const auto toNoisePlan = solstice::preset::planSourceType(
        *wavetable.document, 1, solstice::preset::SourceType::Noise);
    REQUIRE(toNoisePlan.valid());
    REQUIRE(toNoisePlan.warnings.size() == 1);
    CHECK(toNoisePlan.warnings[0].code == "settings-reset");
    CHECK(std::find(toNoisePlan.warnings[0].fields.begin(), toNoisePlan.warnings[0].fields.end(),
        "Source 1 Wavetable Position") != toNoisePlan.warnings[0].fields.end());
    const auto noise = applyPlan(wavetable.document, toNoisePlan);
    REQUIRE(noise.valid());
    CHECK(withoutUuid(*noise.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-sources/s01-source1-wavetable-to-noise.equatorpreset")));

    const auto backPlan = solstice::preset::planSourceType(
        *noise.document, 1, solstice::preset::SourceType::Wavetable);
    const auto back = applyPlan(noise.document, backPlan);
    REQUIRE(back.valid());
    CHECK(withoutUuid(*back.document->bytes())
        == withoutUuid(readEvidence(
            "mpe-init-sources/s02-source1-noise-to-wavetable.equatorpreset")));
}

TEST_CASE("wavetable and Keytracking plans match native fixture bytes")
{
    const auto routeFile = solstice::preset::parse(
        readEvidence("mpe-init-effect-moves/m13-route-remove-lfo1-bitcrusher-drive.equatorpreset"));
    REQUIRE(routeFile.valid());
    const auto wavetable = applyPlan(routeFile.document, solstice::preset::planWavetableChoice(
        *routeFile.document, 1, "0b4c845e23f54619b4c94fee7c823a28", "Digi Wow"));
    REQUIRE(wavetable.valid());
    CHECK(withoutUuid(*wavetable.document->bytes())
        == withoutUuid(readEvidence("mpe-init-sources/w01-source1-wavetable-choice.equatorpreset")));

    const auto source = solstice::preset::parse(
        readEvidence("mpe-init-sources/s02-source1-noise-to-wavetable.equatorpreset"));
    REQUIRE(source.valid());
    const auto added = applyPlan(source.document, solstice::preset::planKeytrackingPointAdd(
        *source.document, 1, "0.460317462682724", "0.4745762646198273"));
    REQUIRE(added.valid());
    CHECK(withoutUuid(*added.document->bytes())
        == withoutUuid(readEvidence("mpe-init-keytracking/k01-add-point.equatorpreset")));
    const auto moved = applyPlan(added.document, solstice::preset::planKeytrackingPointMove(
        *added.document, 1, 1, "0.4976657330989838", "0.7288135886192322"));
    REQUIRE(moved.valid());
    CHECK(withoutUuid(*moved.document->bytes())
        == withoutUuid(readEvidence("mpe-init-keytracking/k02-move-point.equatorpreset")));
}

TEST_CASE("structural parsers preserve mixed and optional layout")
{
    auto bytes = readFixture();
    bytes = replaceOnce(bytes, "<SAMPLER>", "<SAMPLER>");
    bytes = replaceOnce(bytes,
        "  <SAMPLER>\r\n",
        "  <UNSUPPORTED bytes=\"keep > exactly\"/>\r\n  <SAMPLER>\r\n");
    const auto parsed = solstice::preset::parse(std::move(bytes));
    REQUIRE(parsed.valid());
    const auto route = solstice::preset::planModMatrixAdd(
        *parsed.document, "LFO 3:0", "Source 1:2");
    REQUIRE(route.valid());
    const auto edited = solstice::preset::apply(*parsed.document, route.plan);
    REQUIRE(edited.valid());
    CHECK(edited.document->bytes()->find(
        "<UNSUPPORTED bytes=\"keep > exactly\"/>") != std::string::npos);

    auto optional = solstice::preset::parse(readFixture());
    REQUIRE(optional.valid());
    const auto sampler = std::find_if(optional.document->blocks().begin(), optional.document->blocks().end(),
        [](const solstice::preset::TopLevelBlock& block) { return block.name == "SAMPLER"; });
    REQUIRE(sampler != optional.document->blocks().end());
    const auto noSamplerText = readFixture().erase(
        sampler->span.start, sampler->span.end - sampler->span.start);
    const auto noSampler = solstice::preset::parse(noSamplerText);
    REQUIRE(noSampler.valid());
    const auto roundTrip = solstice::preset::apply(
        *noSampler.document, {noSampler.document->revision(), {}});
    REQUIRE(roundTrip.valid());
    CHECK(*roundTrip.document->bytes() == noSamplerText);
}

TEST_CASE("structural grammar variants preserve no-edit bytes")
{
    struct Variant
    {
        const char* name;
        std::string bytes;
    };
    const std::string fixture = readFixture();
    const auto wavetableSlotName = fixture.find(" name=\"Digital\"");
    REQUIRE(wavetableSlotName != std::string::npos);
    std::string noWavetableName = fixture;
    noWavetableName.erase(wavetableSlotName, std::string(" name=\"Digital\"").size());
    std::string withEffectModified = replaceOnce(
        fixture, "<EFFECT_CHAIN>", "<EFFECT_CHAIN modified=\"0\">");
    const std::vector<Variant> variants = {
        {"wavetable slot without name", std::move(noWavetableName)},
        {"effect chain without modified", fixture},
        {"effect chain with modified", std::move(withEffectModified)},
    };
    for (const auto& variant : variants)
    {
        INFO(variant.name);
        const auto parsed = solstice::preset::parse(variant.bytes);
        REQUIRE(parsed.valid());
        const auto applied = solstice::preset::apply(
            *parsed.document, {parsed.document->revision(), {}});
        REQUIRE(applied.valid());
        CHECK(*applied.document->bytes() == variant.bytes);
    }
}

TEST_CASE("Keytracking add blocks a duplicate pitch")
{
    const auto parsed = solstice::preset::parse(readEvidence(
        "mpe-init-sources/s02-source1-noise-to-wavetable.equatorpreset"));
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planKeytrackingPointAdd(
        *parsed.document, 1, "0.0", "0.5");
    CHECK_FALSE(plan.valid());
    CHECK(hasDiagnostic(plan, "blocked-plan"));
}

TEST_CASE("structural removal refuses records that share a line with unknown bytes")
{
    const std::string file = readEvidence(
        "mpe-init-effect-types/a01-slot1-bitcrusher.equatorpreset");
    const std::string mixed = replaceOnce(file,
        "  <PARAM id=\"Effect 1 Bitcrusher Drive\" value=\"0.0\"/>\r\n",
        "  <UNKNOWN/><PARAM id=\"Effect 1 Bitcrusher Drive\" value=\"0.0\"/>\r\n");
    const auto parsed = solstice::preset::parse(mixed);
    REQUIRE(parsed.valid());
    const auto plan = solstice::preset::planEffectType(
        *parsed.document, 1, solstice::preset::EffectType::Chorus);
    CHECK_FALSE(plan.valid());
}

TEST_CASE("upgradeTo2011 converts 2.0.10 and preserves wavetable and modmatrix bytes")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.10\"");
    source = replaceOnce(source, " name=\"Digital\"", "");
    const auto parsed = solstice::preset::parse(source);
    REQUIRE_FALSE(parsed.valid());
    CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));

    const auto first = solstice::preset::upgradeTo2011(*parsed.document);
    const auto second = solstice::preset::upgradeTo2011(*parsed.document);

    REQUIRE(first.valid());
    REQUIRE(second.valid());
    CHECK(*first.document->bytes() == *second.document->bytes());
    CHECK(first.document->version().value == "2.0.11");
    CHECK(first.document->uuid().value == "848d262d8ecb4782b64c0cf785589366");
    CHECK(first.document->wavetableSlots().size() == 6);
    CHECK_FALSE(first.document->wavetableSlots()[0].name.has_value());
    CHECK(solstice::preset::playable(*first.document));
}

TEST_CASE("upgradeTo2011 converts 2.0.9 and preserves opaque spans and flags")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.9\"");
    source = replaceOnce(source, "\r\n                description=\"\"", " soundDialIndex=\"3\"");
    source = replaceOnce(source, "  <PARAM id=\"Effects Bypass\" value=\"0.0\"/>\r\n", "");
    source = replaceOnce(source,
        "  <SAMPLER>\r\n",
        "  <RISEControllerSensitivities glide=\"0.5\"/>\r\n  <SAMPLER>\r\n");
    source = replaceOnce(source,
        "<PARAM id=\"Modulation Legacy Mode\" value=\"0.0\"/>",
        "<PARAM id=\"Modulation Legacy Mode\" value=\"1.0\"/>");
    source = replaceOnce(source,
        "<PARAM id=\"Slide Absolute To Relative Mode Enabled\" value=\"1.0\"/>",
        "<PARAM id=\"Slide Absolute To Relative Mode Enabled\" value=\"0.0\"/>");

    const auto parsed = solstice::preset::parse(source);
    REQUIRE_FALSE(parsed.valid());
    CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));

    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(upgraded.document->version().value == "2.0.11");
    CHECK(upgraded.document->description().value.empty());
    CHECK(upgraded.document->bytes()->find("soundDialIndex=\"3\"") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<RISEControllerSensitivities glide=\"0.5\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<PARAM id=\"Modulation Legacy Mode\" value=\"1.0\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<PARAM id=\"Slide Absolute To Relative Mode Enabled\" value=\"0.0\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<PARAM id=\"Effects Bypass\" value=\"0.0\"/>") != std::string::npos);
}

TEST_CASE("upgradeTo2011 converts 2.0.7 and 2.0.8 presets")
{
    for (const char* version : {"2.0.7", "2.0.8"})
    {
        INFO(version);
        std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", std::string("version=\"") + version + "\"");
        source = replaceOnce(source, "  <PARAM id=\"Effects Bypass\" value=\"0.0\"/>\r\n", "");
        source = replaceOnce(source,
            "<PARAM id=\"Source 1 Wavetable Pulse Width\" value=\"0.25\"/>",
            "<PARAM id=\"Source 1 Oscillator Pulse Width\" value=\"0.25\"/>");

        const auto parsed = solstice::preset::parse(source);
        REQUIRE_FALSE(parsed.valid());
        CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));

        const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE(upgraded.valid());
        CHECK(upgraded.document->version().value == "2.0.11");
        CHECK(upgraded.document->bytes()->find("<PARAM id=\"Source 1 Oscillator Pulse Width\" value=\"0.25\"/>") != std::string::npos);
        CHECK(upgraded.document->bytes()->find("<PARAM id=\"Effects Bypass\" value=\"0.0\"/>") != std::string::npos);
    }
}

TEST_CASE("upgradeTo2011 copies older Reverb2 settings to Big Reverb IDs and keeps stored Big Reverb records")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.8\"");
    source = replaceOnce(source, "  <PARAM id=\"Effects Bypass\" value=\"0.0\"/>\r\n", "");
    const std::string older =
        "  <PARAM id=\"Effect 12 Reverb2 Mix\" value=\"0.0\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Room Size\" value=\"0.2147727161645889\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Decay\" value=\"0.37\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Density\" value=\"0.04\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Damping Gain\" value=\"0.9\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Damping Frequency\" value=\"0.63\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Pre Delay\" value=\"0.2\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Early Gain\" value=\"0.49\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Late Gain\" value=\"0.0\"/>\r\n"
        "  <PARAM id=\"Effect 12 Reverb2 Stereo Width\" value=\"0.74\"/>\r\n"
        "  <PARAM id=\"Effect 3 Reverb2 Mix\" value=\"0.7\"/>\r\n"
        "  <PARAM id=\"Effect 3 Big Reverb Dry / Wet\" value=\"0.25\"/>\r\n"
        "  <PARAM id=\"Effect 4 Reverb2 Unknown\" value=\"0.5\"/>\r\n";
    source = replaceOnce(source, "</EQUATOR_PRESET>", older + "</EQUATOR_PRESET>");

    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document != nullptr);
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    const auto again = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(again.valid());
    CHECK(*again.document->bytes() == *upgraded.document->bytes());

    std::map<std::string, std::vector<std::string>> values;
    for (const auto& param : upgraded.document->parameters())
        values[param.id].push_back(param.value.value);
    const std::pair<const char*, const char*> expected[] = {
        {"Effect 12 Big Reverb Dry / Wet", "0.0"},
        {"Effect 12 Big Reverb Room Size", "0.2147727161645889"},
        {"Effect 12 Big Reverb Decay", "0.37"},
        {"Effect 12 Big Reverb Density", "0.04"},
        {"Effect 12 Big Reverb Damping Gain", "0.9"},
        {"Effect 12 Big Reverb Damping Frequency", "0.63"},
        {"Effect 12 Big Reverb Pre Delay", "0.2"},
        {"Effect 12 Big Reverb Early Gain", "0.49"},
        {"Effect 12 Big Reverb Late Gain", "0.0"},
        {"Effect 12 Big Reverb Stereo Width", "0.74"},
        {"Effect 3 Big Reverb Dry / Wet", "0.25"},
        {"Effect 12 Reverb2 Mix", "0.0"},
        {"Effect 3 Reverb2 Mix", "0.7"},
        {"Effect 4 Reverb2 Unknown", "0.5"},
    };
    for (const auto& [id, value] : expected)
    {
        INFO(id);
        REQUIRE(values[id].size() == 1);
        CHECK(values[id][0] == value);
    }
    CHECK(values.count("Effect 4 Big Reverb Unknown") == 0);
    CHECK(upgraded.document->bytes()->find(older) != std::string::npos);
}

TEST_CASE("upgradeTo2011 maps every reviewed source, effect and modulation alias")
{
    const auto check = [](const char* version, const std::string& oldId,
        const std::string& currentId)
    {
        INFO(version);
        INFO(oldId);
        std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"",
            std::string("version=\"") + version + "\"");
        const std::string current = "<PARAM id=\"" + currentId + "\"";
        const auto start = source.find(current);
        if (start != std::string::npos)
        {
            const auto line = source.rfind("  ", start);
            const auto end = source.find("\r\n", start);
            REQUIRE(line != std::string::npos);
            REQUIRE(end != std::string::npos);
            source.erase(line, end + 2U - line);
        }
        source = replaceOnce(source, "</EQUATOR_PRESET>",
            "  <PARAM id=\"" + oldId + "\" value=\"0.375\"/>\r\n</EQUATOR_PRESET>");

        const auto parsed = solstice::preset::parse(source);
        REQUIRE(parsed.document);
        const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE(upgraded.valid());
        const auto values = upgraded.document->parameters();
        const auto old = std::find_if(values.begin(), values.end(),
            [&oldId](const auto& value) { return value.id == oldId; });
        const auto currentValue = std::find_if(values.begin(), values.end(),
            [&currentId](const auto& value) { return value.id == currentId; });
        REQUIRE(old != values.end());
        REQUIRE(currentValue != values.end());
        CHECK(old->value.value == "0.375");
        const bool scaledUnison =
            currentId.find(" Wavetable Unison") != std::string::npos;
        CHECK(currentValue->value.value
            == (scaledUnison ? "0.166666666667" : "0.375"));
    };

    for (const char* version : {"2.0.6", "2.0.7", "2.0.8"})
    {
        const std::pair<const char*, const char*> sourceAliases[] {
            {"Oscillator Pulse Width", "Wavetable Pulse Width"},
            {"Oscillator Detune", "Wavetable Detune"},
            {"Oscillator Symmetry", "Wavetable Symmetry"},
            {"Oscillator Stereo Spread", "Wavetable Stereo Spread"},
            {"Oscillator Unison", "Wavetable Unison"},
            {"Oscillator Wavetable Position", "Wavetable Position"},
            {"Oscillator Wavetable Morph", "Wavetable Morph"},
        };
        const std::pair<const char*, const char*> effectAliases[] {
            {"Bitcrusher Blend", "Bitcrusher Dry / Wet"},
            {"Chorus Wet", "Chorus Dry / Wet"},
            {"Chorus Width", "Chorus Stereo Width"},
            {"Compressor Mix", "Compressor Dry / Wet"},
            {"Delay2 Drive", "Model Delay Drive"},
            {"Delay2 Feedback", "Model Delay Feedback"},
            {"Delay2 HPF Frequency", "Model Delay HPF Frequency"},
            {"Delay2 Input Gain", "Model Delay Input Gain"},
            {"Delay2 LPF Frequency", "Model Delay LPF Frequency"},
            {"Delay2 Mix", "Model Delay Dry / Wet"},
            {"Delay2 Model", "Model Delay Model"},
            {"Delay2 Ping Pong Enabled", "Model Delay Ping Pong Enabled"},
            {"Delay2 Slew", "Model Delay Slew"},
            {"Delay2 Tone", "Model Delay Tone"},
            {"Delay2 Width", "Model Delay Width"},
            {"Delay2 XFeedback", "Model Delay Crossover"},
            {"Distortion Bass", "Simple Distortion Bass"},
            {"Distortion Bite", "Simple Distortion Bite"},
            {"Distortion Blend", "Simple Distortion Dry / Wet"},
            {"Distortion Drive", "Simple Distortion Drive"},
            {"Distortion Fuzz", "Simple Distortion Fuzz"},
            {"Distortion Level", "Simple Distortion Level"},
            {"Distortion Tone", "Simple Distortion Tone"},
            {"Distortion 2 Drive", "Model Distortion Drive"},
            {"Distortion 2 High Cut", "Model Distortion High Cut"},
            {"Distortion 2 Input Gain", "Model Distortion Input Gain"},
            {"Distortion 2 Kind", "Model Distortion Kind"},
            {"Distortion 2 Low Cut", "Model Distortion Low Cut"},
            {"Distortion 2 Mix", "Model Distortion Dry / Wet"},
            {"Distortion 2 Output Gain", "Model Distortion Output Gain"},
            {"Reverb Damping", "Room Reverb Damping"},
            {"Reverb Pre Delay", "Room Reverb Delay"},
            {"Reverb Size", "Room Reverb Size"},
            {"Reverb Wet", "Room Reverb Dry / Wet"},
            {"Reverb2 Room Size", "Big Reverb Room Size"},
            {"Reverb2 Decay", "Big Reverb Decay"},
            {"Reverb2 Density", "Big Reverb Density"},
            {"Reverb2 Damping Gain", "Big Reverb Damping Gain"},
            {"Reverb2 Damping Frequency", "Big Reverb Damping Frequency"},
            {"Reverb2 Pre Delay", "Big Reverb Pre Delay"},
            {"Reverb2 Early Gain", "Big Reverb Early Gain"},
            {"Reverb2 Late Gain", "Big Reverb Late Gain"},
            {"Reverb2 Stereo Width", "Big Reverb Stereo Width"},
            {"Reverb2 Mix", "Big Reverb Dry / Wet"},
        };
        for (const auto& [older, current] : sourceAliases)
            check(version, "Source 1 " + std::string(older),
                "Source 1 " + std::string(current));
        for (const auto& [older, current] : effectAliases)
            check(version, "Effect 1 " + std::string(older),
                "Effect 1 " + std::string(current));
    }

    for (const char* version : {"2.0.6", "2.0.7", "2.0.8", "2.0.9"})
        for (const char* suffix : {"Mode", "Quantise Resolution", "Source 1 Amount",
            "Source 2 Amount", "Scale Factor", "Lag Amount"})
            check(version, "Modifier 1 " + std::string(suffix),
                "Math 1 " + std::string(suffix));
}

TEST_CASE("upgradeTo2011 gives current IDs priority and keeps absent legacy fields absent")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.8\"");
    const auto insert = source.find("</EQUATOR_PRESET>");
    REQUIRE(insert != std::string::npos);
    source.insert(insert,
        "  <PARAM id=\"Source 1 Oscillator Detune\" value=\"0.9\"/>\r\n"
        "  <PARAM id=\"Effect 1 Compressor Mix\" value=\"0.1\"/>\r\n");
    auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document);
    auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());

    const auto value = [](const solstice::preset::PresetDocument& document,
        const std::string& id)
    {
        const auto found = std::find_if(document.parameters().begin(),
            document.parameters().end(),
            [&id](const auto& parameter) { return parameter.id == id; });
        return found == document.parameters().end()
            ? std::string {} : found->value.value;
    };
    CHECK(value(*upgraded.document, "Source 1 Wavetable Detune") == "0.1000000014901161");
    CHECK(value(*upgraded.document, "Effect 1 Compressor Dry / Wet") == "0.1");

    source = replaceOnce(source,
        "<PARAM id=\"Source 1 Wavetable Detune\" value=\"0.1000000014901161\"/>",
        "<PARAM id=\"Source 1 Wavetable Detune\" value=\"invalid\"/>");
    parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document);
    upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    CHECK_FALSE(upgraded.valid());
    CHECK(std::any_of(upgraded.diagnostics.begin(), upgraded.diagnostics.end(),
        [](const auto& diagnostic) { return diagnostic.code == "invalid-number"; }));
}

TEST_CASE("upgradeTo2011 materializes proven 2.0.6 and 2.0.7 absence defaults")
{
    struct Default
    {
        int slot;
        int type;
        const char* id;
        const char* oldValue;
    };
    const std::array<Default, 27> defaults {{
        {2, 2, "Simple Distortion Bite", "0.0"},
        {2, 2, "Simple Distortion Drive", "0.5"},
        {2, 2, "Simple Distortion Fuzz", "0.6"},
        {2, 2, "Simple Distortion Level", "0.2"},
        {4, 4, "Chorus Dry / Wet", "0.5"},
        {6, 6, "Model Delay Slew", "0.0"},
        {6, 6, "Model Delay Tone", "0.1"},
        {6, 6, "Model Delay Width", "0.0"},
        {8, 8, "Room Reverb Damping", "0.5"},
        {8, 8, "Room Reverb Delay", "0.0"},
        {8, 8, "Room Reverb Size", "0.5"},
        {8, 8, "Room Reverb Dry / Wet", "0.5"},
        {9, 9, "Big Reverb Decay", "0.5"},
        {9, 9, "Big Reverb Density", "0.5"},
        {9, 9, "Big Reverb Damping Gain", "0.5"},
        {9, 9, "Big Reverb Damping Frequency", "0.5"},
        {9, 9, "Big Reverb Pre Delay", "0.5"},
        {9, 9, "Big Reverb Early Gain", "0.5"},
        {9, 9, "Big Reverb Late Gain", "0.5"},
        {9, 9, "Big Reverb Stereo Width", "0.5"},
        {9, 9, "Big Reverb Dry / Wet", "0.5"},
        {11, 11, "Compressor Dry / Wet", "0.5"},
        {12, 12, "Model Distortion Drive", "0.1"},
        {12, 12, "Model Distortion Input Gain", "1.0"},
        {12, 12, "Model Distortion Kind", "0.0"},
        {12, 12, "Model Distortion Dry / Wet", "0.5"},
        {12, 12, "Model Distortion Output Gain", "0.7"},
    }};
    for (const char* version : {"2.0.6", "2.0.7", "2.0.8"})
        for (const auto& item : defaults)
        {
            INFO(version);
            INFO(item.id);
            std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"",
                std::string("version=\"") + version + "\"");
            source = replaceOnce(source,
                "<PARAM id=\"Effect " + std::to_string(item.slot) + " Type\" value=\"0.0\"/>",
                "<PARAM id=\"Effect " + std::to_string(item.slot) + " Type\" value=\""
                    + std::to_string(item.type) + "\"/>");
            const auto parsed = solstice::preset::parse(source);
            REQUIRE(parsed.document);
            const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
            REQUIRE(upgraded.valid());
            const auto id = "Effect " + std::to_string(item.slot) + " " + item.id;
            const auto found = std::find_if(upgraded.document->parameters().begin(),
                upgraded.document->parameters().end(),
                [&id](const auto& parameter) { return parameter.id == id; });
            if (std::string(version) == "2.0.8")
                CHECK(found == upgraded.document->parameters().end());
            else
            {
                REQUIRE(found != upgraded.document->parameters().end());
                CHECK(found->value.value == item.oldValue);
            }
        }
}

TEST_CASE("older oscillator and effect settings keep their slot and explicit dry mix")
{
    const std::string older =
        "  <PARAM id=\"Source 6 Oscillator Unison\" value=\"0.45\"/>\r\n"
        "  <PARAM id=\"Source 6 Oscillator Stereo Spread\" value=\"0.65\"/>\r\n"
        "  <PARAM id=\"Source 6 Oscillator Unknown\" value=\"0.8\"/>\r\n"
        "  <PARAM id=\"Effect 10 Delay2 Mix\" value=\"0.25\"/>\r\n"
        "  <PARAM id=\"Effect 10 Delay2 XFeedback\" value=\"0.27\"/>\r\n"
        "  <PARAM id=\"Effect 10 Model Delay Crossover\" value=\"0.5\"/>\r\n"
        "  <PARAM id=\"Effect 1 Distortion 2 Mix\" value=\"0.0\"/>\r\n";
    auto source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.6\"");
    source = replaceOnce(source, "</EQUATOR_PRESET>", older + "</EQUATOR_PRESET>");
    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document);
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(*parsed.document->bytes() == source);
    const auto& bytes = *upgraded.document->bytes();
    CHECK(bytes.find(older) != std::string::npos);
    CHECK(bytes.find("Source 6 Wavetable Unison\" value=\"0.200000000000\"") != std::string::npos);
    CHECK(bytes.find("Source 6 Wavetable Stereo Spread\" value=\"0.65\"") != std::string::npos);
    CHECK(bytes.find("Source 6 Wavetable Unknown") == std::string::npos);
    CHECK(bytes.find("Effect 10 Model Delay Dry / Wet\" value=\"0.25\"") != std::string::npos);
    CHECK(bytes.find("Effect 10 Model Delay Crossover\" value=\"0.27\"") == std::string::npos);
    CHECK(bytes.find("Effect 1 Model Distortion Dry / Wet\" value=\"0.0\"") != std::string::npos);
}

TEST_CASE("upgradeTo2011 keeps the last approved Math record")
{
    const auto upgrade = [](std::string source, const std::string& id,
        const std::string& firstValue, const std::string& lastValue)
    {
        const auto start = source.find("<PARAM id=\"" + id + "\"");
        REQUIRE(start != std::string::npos);
        const auto valueStart = source.find("value=\"", start) + 7U;
        const auto valueEnd = source.find('"', valueStart);
        REQUIRE(valueStart >= 7U);
        REQUIRE(valueEnd != std::string::npos);
        source.replace(valueStart, valueEnd - valueStart, firstValue);
        const auto lineEnd = source.find("\r\n", valueStart);
        REQUIRE(lineEnd != std::string::npos);
        source.insert(lineEnd + 2U,
            "  <PARAM id=\"" + id + "\" value=\"" + lastValue + "\"/>\r\n");
        const auto parsed = solstice::preset::parse(source);
        REQUIRE(parsed.document);
        const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
        std::string errors;
        for (const auto& diagnostic : upgraded.diagnostics)
            errors += diagnostic.code + ": " + diagnostic.message + "\n";
        REQUIRE_MESSAGE(upgraded.valid(), errors);
        CHECK(*parsed.document->bytes() == source);
        const auto count = std::count_if(
            upgraded.document->parameters().begin(), upgraded.document->parameters().end(),
            [&id](const auto& record) { return record.id == id; });
        CHECK(count == 1);
        const auto winner = std::find_if(
            upgraded.document->parameters().begin(), upgraded.document->parameters().end(),
            [&id](const auto& record) { return record.id == id; });
        REQUIRE(winner != upgraded.document->parameters().end());
        CHECK(winner->value.value == lastValue);
    };

    for (const std::string& version : {"2.0.6", "2.0.9"})
    {
        for (std::size_t lane = 1; lane <= 4; ++lane)
        {
            INFO(version);
            INFO(lane);
            upgrade(replaceOnce(readFixture(), "version=\"2.0.11\"",
                    "version=\"" + version + "\""),
                "Math " + std::to_string(lane) + " Quantise Resolution",
                "0.25", "0.0");
        }
    }
    for (const std::string& id : {
             "Math 1 Mode", "Math 1 Lag Amount", "Math 1 Source 1 Amount"})
        upgrade(replaceOnce(readFixture(), "version=\"2.0.11\"",
            "version=\"2.0.9\""), id, "0.25", "0.0");
}

TEST_CASE("upgradeTo2011 rejects unsupported Math collisions")
{
    const std::string id = "Math 1 Quantise Resolution";
    auto source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.9\"");
    const auto line = "<PARAM id=\"" + id + "\"";
    const auto start = source.find(line);
    REQUIRE(start != std::string::npos);
    const auto end = source.find("\r\n", start);
    REQUIRE(end != std::string::npos);
    const std::string second =
        "  <PARAM id=\"" + id + "\" value=\"0.0\"/>\r\n";
    source.insert(end + 2U, second);

    SUBCASE("third record")
    {
        source.insert(end + 2U, second);
        const auto parsed = solstice::preset::parse(source);
        const auto rejected = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "duplicate-param");
    }
    SUBCASE("invalid winner")
    {
        source = replaceOnce(source, second,
            "  <PARAM id=\"" + id + "\" value=\"1e-9999\"/>\r\n");
        const auto parsed = solstice::preset::parse(source);
        const auto rejected = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "invalid-number");
    }
    SUBCASE("extra attribute")
    {
        source = replaceOnce(source,
            "<PARAM id=\"" + id + "\" value=\"0.0\"/>",
            "<PARAM id=\"" + id + "\" value=\"0.0\" note=\"unknown\"/>");
        const auto parsed = solstice::preset::parse(source);
        const auto rejected = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "invalid-param");
    }
    SUBCASE("unknown text on the removed line")
    {
        source = replaceOnce(source, "  " + line, "  <UNKNOWN/> " + line);
        const auto parsed = solstice::preset::parse(source);
        const auto rejected = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "unsupported-structure");
    }
    SUBCASE("nested lookalike stays opaque")
    {
        const auto nested = "  <UNKNOWN><PARAM id=\"" + id
            + "\" value=\"1.0\"/></UNKNOWN>\r\n";
        source = replaceOnce(source, second, nested);
        const auto parsed = solstice::preset::parse(source);
        REQUIRE_FALSE(parsed.valid());
        CHECK(std::none_of(parsed.diagnostics().begin(), parsed.diagnostics().end(),
            [](const auto& diagnostic) { return diagnostic.code == "duplicate-param"; }));
        const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE(upgraded.valid());
        CHECK(upgraded.document->bytes()->find(nested) != std::string::npos);
    }
    SUBCASE("unlisted ID")
    {
        auto unlisted = replaceOnce(readFixture(), "version=\"2.0.11\"",
            "version=\"2.0.9\"");
        const auto level = unlisted.find("<PARAM id=\"Source 1 Level\"");
        REQUIRE(level != std::string::npos);
        const auto levelEnd = unlisted.find("\r\n", level);
        REQUIRE(levelEnd != std::string::npos);
        unlisted.insert(levelEnd + 2U,
            "  <PARAM id=\"Source 1 Level\" value=\"0.5\"/>\r\n");
        const auto parsed = solstice::preset::parse(std::move(unlisted));
        const auto rejected = solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "duplicate-param");
    }
}

std::string emptyEffectValues()
{
    auto source = replaceOnce(readFixture(), "version=\"2.0.11\"",
        "version=\"2.0.9\"");
    source = replaceOnce(source,
        "<PARAM id=\"Effect 1 Type\" value=\"0.0\"/>",
        "<PARAM id=\"Effect 1 Chorus Speed\" value=\"\"/>\r\n"
        "  <PARAM id=\"Effect 1 Type\" value=\"4.0\"/>\r\n"
        "  <PARAM id=\"Effect 1 Chorus Stereo Width\" value=\"\"/>");
    source = replaceOnce(source,
        "<PARAM id=\"Effect 6 Enabled\" value=\"0.0\"/>",
        "<PARAM id=\"Effect 6 Enabled\" value=\"\"/>");
    source = replaceOnce(source,
        "<PARAM id=\"Effect 10 Type\" value=\"0.0\"/>",
        "<PARAM id=\"Effect 10 Type\" value=\"7.0\"/>");
    return replaceOnce(source, "</EQUATOR_PRESET>",
        "  <PARAM id=\"Effect 10 Grain Delay Feedback\" value=\"\"/>\r\n"
        "</EQUATOR_PRESET>");
}

TEST_CASE("upgradeTo2011 fills approved empty effect values in 2.0.9")
{
    const auto source = emptyEffectValues();
    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document);
    CHECK(hasDiagnostic(parsed, "invalid-number"));
    CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));

    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(*parsed.document->bytes() == source);
    const std::map<std::string, std::string> expected {
        {"Effect 1 Chorus Speed", "0.300000011920929"},
        {"Effect 1 Chorus Stereo Width", "0.5"},
        {"Effect 6 Enabled", "0.0"},
        {"Effect 10 Grain Delay Feedback", "0.1500000059604645"},
    };
    for (const auto& [id, value] : expected)
    {
        const auto found = std::find_if(
            upgraded.document->parameters().begin(),
            upgraded.document->parameters().end(),
            [&id](const auto& record) { return record.id == id; });
        REQUIRE(found != upgraded.document->parameters().end());
        CHECK(found->value.value == value);
    }
    const auto zero = replaceOnce(source,
        "<PARAM id=\"Effect 6 Enabled\" value=\"\"/>",
        "<PARAM id=\"Effect 6 Enabled\" value=\"0.0\"/>");
    const auto explicitZero = solstice::preset::parse(zero);
    const auto zeroUpgrade =
        solstice::preset::upgradeTo2011(*explicitZero.document);
    REQUIRE(zeroUpgrade.valid());
    CHECK(zeroUpgrade.document->bytes()->find(
        "<PARAM id=\"Effect 6 Enabled\" value=\"0.0\"/>") != std::string::npos);
}

TEST_CASE("upgradeTo2011 rejects empty values outside the approved shape")
{
    SUBCASE("wrong format")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            emptyEffectValues(), "version=\"2.0.9\"", "version=\"2.0.10\""));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("missing type")
    {
        const auto source = replaceOnce(emptyEffectValues(),
            "  <PARAM id=\"Effect 1 Type\" value=\"4.0\"/>\r\n", "");
        const auto parsed = solstice::preset::parse(source);
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("wrong type")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            emptyEffectValues(),
            "<PARAM id=\"Effect 1 Type\" value=\"4.0\"/>",
            "<PARAM id=\"Effect 1 Type\" value=\"3.0\"/>"));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("space")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            emptyEffectValues(), "Chorus Speed\" value=\"\"",
            "Chorus Speed\" value=\" \""));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("missing value attribute")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            emptyEffectValues(),
            "<PARAM id=\"Effect 1 Chorus Speed\" value=\"\"/>",
            "<PARAM id=\"Effect 1 Chorus Speed\"/>"));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("extra attribute")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            emptyEffectValues(),
            "<PARAM id=\"Effect 1 Chorus Speed\" value=\"\"/>",
            "<PARAM id=\"Effect 1 Chorus Speed\" value=\"\" note=\"unknown\"/>"));
        const auto rejected =
            solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "invalid-param");
    }
    SUBCASE("unlisted ID")
    {
        const auto source = replaceOnce(emptyEffectValues(),
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Source 1 Level\" value=\"\"/>\r\n</EQUATOR_PRESET>");
        const auto parsed = solstice::preset::parse(source);
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
}

std::vector<std::string> templatePlaceholders()
{
    std::vector<std::string> ids {"Lift Mapping Coef"};
    for (const char* dimension : {"Pressure", "Strike", "Lift", "Pitch Bend"})
        for (const char* index : {"2", "3", "4"})
            ids.push_back(std::string(dimension) + " Mapping Coef " + index);
    return ids;
}

std::string templatePreset()
{
    std::string records;
    auto ids = templatePlaceholders();
    std::reverse(ids.begin(), ids.end());
    for (const auto& id : ids)
        records += "  <PARAM id=\"" + id + "\"/>\r\n";
    return replaceOnce(readFixture(), "</EQUATOR_PRESET>",
        records + "</EQUATOR_PRESET>");
}

TEST_CASE("parser preserves the complete FM Pluck template placeholder set")
{
    const auto source = templatePreset();
    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.document->placeholders().size() == 13);
    CHECK(*parsed.document->bytes() == source);
    for (const auto& id : templatePlaceholders())
    {
        INFO(id);
        CHECK(std::find(parsed.document->placeholders().begin(),
            parsed.document->placeholders().end(), id)
            != parsed.document->placeholders().end());
        CHECK_FALSE(solstice::preset::planParamAdd(
            *parsed.document, id, "0.0").valid());
        CHECK_FALSE(solstice::preset::planParamValue(
            *parsed.document, id, "0.0").valid());
    }

    const auto plan = solstice::preset::planParamValue(
        *parsed.document, "FMEnabled", "1.0");
    REQUIRE(plan.valid());
    const auto edited = solstice::preset::apply(*parsed.document, plan.plan);
    REQUIRE(edited.valid());
    for (const auto& id : templatePlaceholders())
        CHECK(edited.document->bytes()->find("<PARAM id=\"" + id + "\"/>")
            != std::string::npos);
}

std::string samplerOffsetPairs(const std::string& firstValue,
    const std::string& secondValue)
{
    auto source = replaceOnce(readFixture(), "version=\"2.0.11\"",
        "version=\"2.0.9\"");
    source = replaceOnce(source,
        "<PARAM id=\"Source 4 Sampler Start Offset\" value=\"0.0\"/>",
        "<PARAM id=\"Source 4 Sampler Start Offset\" value=\""
            + firstValue + "\"/>\r\n"
        "  <PARAM id=\"Source 4 Sampler Start Offset\" value=\""
            + secondValue + "\"/>");
    return replaceOnce(source, "</EQUATOR_PRESET>",
        "  <PARAM id=\"Source 3 Sampler Start Offset\" value=\""
            + firstValue + "\"/>\r\n"
        "  <PARAM id=\"Source 3 Sampler Start Offset\" value=\""
            + secondValue + "\"/>\r\n"
        "</EQUATOR_PRESET>");
}

TEST_CASE("upgradeTo2011 keeps the last equal sampler offset pair")
{
    const auto source = samplerOffsetPairs("0", "0.0");
    const auto parsed = solstice::preset::parse(source);
    REQUIRE(parsed.document);
    CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));
    const auto instruments = parsed.document->samplerInstruments();
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(*parsed.document->bytes() == source);
    for (const std::size_t sourceNumber : {3, 4})
    {
        const auto id = "Source " + std::to_string(sourceNumber)
            + " Sampler Start Offset";
        const auto matches = std::count_if(
            upgraded.document->parameters().begin(),
            upgraded.document->parameters().end(),
            [&id](const auto& record) { return record.id == id; });
        CHECK(matches == 1);
        const auto found = std::find_if(
            upgraded.document->parameters().begin(),
            upgraded.document->parameters().end(),
            [&id](const auto& record) { return record.id == id; });
        REQUIRE(found != upgraded.document->parameters().end());
        CHECK(found->value.value == "0.0");
    }
    CHECK(upgraded.document->samplerInstruments().size() == instruments.size());
    for (std::size_t index = 0; index < instruments.size(); ++index)
    {
        CHECK(upgraded.document->samplerInstruments()[index].uuid.value
            == instruments[index].uuid.value);
        CHECK(upgraded.document->samplerInstruments()[index].name.value
            == instruments[index].name.value);
    }
}

TEST_CASE("upgradeTo2011 removes the exact redundant Dark Choir effect chain")
{
    auto source = samplerOffsetPairs("0.0", "0.0");
    const auto close = source.find("  </EFFECT_CHAIN>");
    REQUIRE(close != std::string::npos);
    const auto end = source.find("\r\n", close);
    REQUIRE(end != std::string::npos);
    source.insert(end + 2U, "  <EFFECT_CHAIN/>\r\n");
    const auto parsed = solstice::preset::parse(source);
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    const auto count = std::count_if(
        upgraded.document->blocks().begin(), upgraded.document->blocks().end(),
        [](const auto& block) { return block.name == "EFFECT_CHAIN"; });
    CHECK(count == 1);
    CHECK(upgraded.document->effectSlots().size() == 12);
    CHECK(upgraded.document->bytes()->find("<EFFECT_CHAIN/>") == std::string::npos);

    const auto malformed = replaceOnce(source,
        "<EFFECT_CHAIN/>", "<EFFECT_CHAIN modified=\"0\"/>");
    const auto rejected = solstice::preset::parse(malformed);
    CHECK_FALSE(solstice::preset::upgradeTo2011(*rejected.document).valid());
}

TEST_CASE("upgradeTo2011 rejects unsupported sampler offset collisions")
{
    SUBCASE("different values")
    {
        const auto parsed = solstice::preset::parse(
            samplerOffsetPairs("0.0", "0.5"));
        const auto rejected =
            solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "duplicate-param");
    }
    SUBCASE("third record")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            samplerOffsetPairs("0.0", "0.0"),
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Source 3 Sampler Start Offset\" value=\"0\"/>\r\n"
            "</EQUATOR_PRESET>"));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("other source")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            samplerOffsetPairs("0.0", "0.0"),
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Source 5 Sampler Start Offset\" value=\"0\"/>\r\n"
            "  <PARAM id=\"Source 5 Sampler Start Offset\" value=\"0.0\"/>\r\n"
            "</EQUATOR_PRESET>"));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("wrong version")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            samplerOffsetPairs("0.0", "0.0"),
            "version=\"2.0.9\"", "version=\"2.0.10\""));
        CHECK_FALSE(solstice::preset::upgradeTo2011(*parsed.document).valid());
    }
    SUBCASE("malformed value")
    {
        const auto parsed = solstice::preset::parse(
            samplerOffsetPairs("0.0", "1e-9999"));
        const auto rejected =
            solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "invalid-number");
    }
    SUBCASE("extra attribute")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(
            samplerOffsetPairs("0.0", "0.0"),
            "<PARAM id=\"Source 3 Sampler Start Offset\" value=\"0.0\"/>",
            "<PARAM id=\"Source 3 Sampler Start Offset\" value=\"0.0\" note=\"x\"/>"));
        const auto rejected =
            solstice::preset::upgradeTo2011(*parsed.document);
        REQUIRE_FALSE(rejected.valid());
        CHECK(rejected.diagnostics.front().code == "invalid-param");
    }
}

TEST_CASE("parser rejects malformed template placeholder sets")
{
    const auto complete = templatePreset();
    SUBCASE("partial set")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "  <PARAM id=\"Lift Mapping Coef\"/>\r\n", ""));
        CHECK(hasDiagnostic(parsed, "invalid-param"));
    }
    SUBCASE("repeated placeholder")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Lift Mapping Coef\"/>\r\n</EQUATOR_PRESET>"));
        CHECK(hasDiagnostic(parsed, "duplicate-param"));
    }
    SUBCASE("valued collision")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Lift Mapping Coef\" value=\"0.5\"/>\r\n</EQUATOR_PRESET>"));
        CHECK(hasDiagnostic(parsed, "duplicate-param"));
    }
    SUBCASE("extra attribute")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "<PARAM id=\"Lift Mapping Coef\"/>",
            "<PARAM id=\"Lift Mapping Coef\" note=\"unknown\"/>"));
        CHECK(hasDiagnostic(parsed, "invalid-param"));
    }
    SUBCASE("empty value")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "<PARAM id=\"Lift Mapping Coef\"/>",
            "<PARAM id=\"Lift Mapping Coef\" value=\"\"/>"));
        CHECK(hasDiagnostic(parsed, "invalid-number"));
    }
    SUBCASE("wrong version")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "version=\"2.0.11\"", "version=\"2.0.9\""));
        CHECK(hasDiagnostic(parsed, "invalid-param"));
    }
    SUBCASE("unrelated ID")
    {
        const auto parsed = solstice::preset::parse(replaceOnce(readFixture(),
            "</EQUATOR_PRESET>",
            "  <PARAM id=\"Unknown Coef\"/>\r\n</EQUATOR_PRESET>"));
        CHECK(hasDiagnostic(parsed, "invalid-param"));
    }
    SUBCASE("nested lookalike")
    {
        const std::string nested =
            "  <UNKNOWN><PARAM id=\"Unknown Coef\"/></UNKNOWN>\r\n";
        const auto parsed = solstice::preset::parse(replaceOnce(complete,
            "</EQUATOR_PRESET>", nested + "</EQUATOR_PRESET>"));
        REQUIRE(parsed.valid());
        CHECK(parsed.document->bytes()->find(nested) != std::string::npos);
    }
}

TEST_CASE("upgradeTo2011 converts 2.0.6 with missing multi-mod blocks and effect slot attributes")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.6\"");
    source = replaceOnce(source, "  <PARAM id=\"Effects Bypass\" value=\"0.0\"/>\r\n", "");
    const std::size_t mm1 = source.find("  <MM_INSTANCE1>");
    const std::size_t closeRoot = source.rfind("</EQUATOR_PRESET>");
    REQUIRE(mm1 != std::string::npos);
    REQUIRE(closeRoot != std::string::npos);
    source.replace(mm1, closeRoot - mm1, "  <RAMP_1 mode=\"0\"/>\r\n  <RAMP_2 mode=\"0\"/>\r\n");
    source = replaceOnce(source,
        "<EFFECT_SLOT0 uuid=\"\" categoryId=\"0\" modified=\"0\"/>",
        "<EFFECT_SLOT0 uuid=\"11111111111111111111111111111111\"/>");

    const auto parsed = solstice::preset::parse(source);
    REQUIRE_FALSE(parsed.valid());
    CHECK(solstice::preset::canUpgradeTo2011(*parsed.document));

    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(upgraded.document->version().value == "2.0.11");
    CHECK(upgraded.document->effectSlots().size() == 12);
    CHECK(upgraded.document->bytes()->find("<EFFECT_SLOT0 uuid=\"11111111111111111111111111111111\" categoryId=\"0\" modified=\"0\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<RAMP_1 mode=\"0\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<RAMP_2 mode=\"0\"/>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<MM_INSTANCE1>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<MM_INSTANCE2>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<MULTI_MOD>") != std::string::npos);
    CHECK(upgraded.document->bytes()->find("<PARAM id=\"Effects Bypass\" value=\"0.0\"/>") != std::string::npos);
}

TEST_CASE("upgradeTo2011 copies each 2.0.6 RAMP shape into its Multi-mod instance")
{
    std::string source = replaceOnce(readFixture(), "version=\"2.0.11\"", "version=\"2.0.6\"");
    const std::size_t mm1 = source.find("  <MM_INSTANCE1>");
    const std::size_t closeRoot = source.rfind("</EQUATOR_PRESET>");
    REQUIRE(mm1 != std::string::npos);
    REQUIRE(closeRoot != std::string::npos);
    const std::string ramp2 =
        "  <RAMP_2>\r\n    <CURVE_STATE>\r\n"
        "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
        "    </CURVE_STATE>\r\n  </RAMP_2>\r\n";
    const std::string ramp1 =
        "  <RAMP_1>\r\n    <CURVE_STATE>\r\n"
        "      <NODE x=\"0.0\" y=\"1.0\" coef=\"-0.5\"/>\r\n"
        "      <NODE x=\"0.56\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.0\" y=\"0.0\"/>\r\n"
        "    </CURVE_STATE>\r\n  </RAMP_1>\r\n";
    source.replace(mm1, closeRoot - mm1, ramp2 + ramp1);

    const auto upgraded = solstice::preset::upgradeTo2011(*solstice::preset::parse(source).document);
    REQUIRE(upgraded.valid());
    CHECK(upgraded.document->bytes()->find(ramp2 + ramp1) != std::string::npos);
    const auto& curves = upgraded.document->multiModCurves();
    REQUIRE(curves.size() == 2);
    for (const auto& curve : curves)
    {
        if (curve.instance == 1)
        {
            REQUIRE(curve.points.size() == 3);
            CHECK(curve.points[0].y.value == "1.0");
            CHECK(curve.points[1].x.value == "0.56");
        }
        else
        {
            CHECK(curve.instance == 2);
            REQUIRE(curve.points.size() == 2);
            CHECK(curve.points[1].y.value == "1.0");
        }
    }
}

TEST_CASE("upgradeTo2011 and editors preserve multi-node routes byte for byte")
{
    const std::string multiNodeRoute =
        "    <CONNECTION source=\"LFO 1:0\" dest=\"Effect 1:0\" weight=\"0.5\">\r\n"
        "      <CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"0.35\" y=\"0.8\" coef=\"-0.25\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>\r\n"
        "    </CONNECTION>\r\n";
    std::string source = readEvidence("mpe-init-effect-types/a01-slot1-bitcrusher.equatorpreset");
    source = replaceOnce(source, "version=\"2.0.11\"", "version=\"2.0.9\"");
    source = replaceOnce(source, "  <PARAM id=\"Effects Bypass\" value=\"0.0\"/>\r\n", "");
    source = replaceOnce(source, "  </MODMATRIX>", multiNodeRoute + "  </MODMATRIX>");

    const auto parsed = solstice::preset::parse(source);
    REQUIRE_FALSE(parsed.valid());
    const auto upgraded = solstice::preset::upgradeTo2011(*parsed.document);
    REQUIRE(upgraded.valid());
    CHECK(upgraded.document->bytes()->find(multiNodeRoute) != std::string::npos);

    const std::size_t multiIndex = upgraded.document->connections().size() - 1;
    REQUIRE(upgraded.document->connections()[multiIndex].nodes.size() == 3);

    // Direct removal of a >2-node route is blocked.
    const auto directRemove = solstice::preset::planModMatrixRemove(*upgraded.document, multiIndex);
    CHECK_FALSE(directRemove.valid());
    CHECK(hasDiagnostic(directRemove, "blocked-plan"));

    // Changing the targeted effect type keeps the >2-node route byte-for-byte.
    const auto effectChange = solstice::preset::planEffectType(
        *upgraded.document, 1, solstice::preset::EffectType::Chorus);
    REQUIRE(effectChange.valid());
    REQUIRE(effectChange.warnings.size() == 1);
    CHECK(effectChange.warnings[0].code == "missing-destination");
    const auto afterEffectChange = solstice::preset::apply(*upgraded.document, effectChange.plan);
    REQUIRE(afterEffectChange.valid());
    CHECK(afterEffectChange.document->bytes()->find(multiNodeRoute) != std::string::npos);

    // Unrelated edits preserve the >2-node route byte-for-byte.
    const auto paramEdit = solstice::preset::planParamValue(*afterEffectChange.document, "FMEnabled", "1.0");
    REQUIRE(paramEdit.valid());
    const auto afterParamEdit = solstice::preset::apply(*afterEffectChange.document, paramEdit.plan);
    REQUIRE(afterParamEdit.valid());
    CHECK(afterParamEdit.document->bytes()->find(multiNodeRoute) != std::string::npos);
}

TEST_CASE("the parser reads Equator 1 records without changing the source bytes")
{
    const std::string bytes =
        "<?xml version=\"1.0\"?>\r\n"
        "<EQUATOR_PRESET version=\"1.9.4\" uuid=\"00000000000000000000000000000042\" tags=\"fixture\">\r\n"
        "  <MODMATRIX>\r\n"
        "    <CONNECTION source=\"LFO 1:0\" dest=\"Oscillator Level:1\" weight=\"-0.5\" mapping=\"0.25\"/>\r\n"
        "  </MODMATRIX>\r\n"
        "  <PARAM id=\"OSC 1Level\" value=\"0.75\"/>\r\n"
        "  <PARAM id=\"Lift Mapping Coef 2\"/>\r\n"
        "  <KEYTRACKING mode=\"3\"><NODE pitch=\"0\" amount=\"1\"/></KEYTRACKING>\r\n"
        "  <BEND0><Point X=\"-1\" Y=\"-1\" Coefficient=\"0.25\"/><Point X=\"1\" Y=\"1\"/></BEND0>\r\n"
        "  <SAMPLER><Module_0><Instrument Name=\"Fixture\" UUID=\"11111111-2222-3333-4444-555555555555\"/></Module_0></SAMPLER>\r\n"
        "  <MacroValues><Macro:0 Value=\"0.6\"/></MacroValues>\r\n"
        "</EQUATOR_PRESET>\r\n";

    const auto parsed = solstice::preset::parse(bytes);
    REQUIRE(parsed.document);
    CHECK_FALSE(parsed.valid());
    CHECK(solstice::preset::playable(*parsed.document));
    REQUIRE(parsed.diagnostics().size() == 1);
    CHECK(parsed.diagnostics().front().code == "invalid-version");
    CHECK(*parsed.document->bytes() == bytes);
    const std::array<solstice::preset::SourceType, 6> types {
        solstice::preset::SourceType::Wavetable, solstice::preset::SourceType::Wavetable,
        solstice::preset::SourceType::Wavetable, solstice::preset::SourceType::Sampler,
        solstice::preset::SourceType::Sampler, solstice::preset::SourceType::Noise};
    const std::array<std::string_view, 6> prefixes { "OSC 1", "OSC 2", "OSC 3", "Sampler 1", "Sampler 2", "Noise" };
    for (int source = 1; source <= 6; ++source)
    {
        CHECK(solstice::preset::equator1SourceType(source) == types[static_cast<std::size_t>(source - 1)]);
        CHECK(solstice::preset::equator1SourcePrefix(source) == prefixes[static_cast<std::size_t>(source - 1)]);
    }
    CHECK_FALSE(solstice::preset::equator1SourceType(0));
    CHECK_FALSE(solstice::preset::equator1SourceType(7));
    CHECK_FALSE(solstice::preset::equator1SourcePrefix(0));
    CHECK_FALSE(solstice::preset::equator1SourcePrefix(7));
    REQUIRE(parsed.document->connections().size() == 1);
    CHECK(parsed.document->connections()[0].nodes.empty());
    REQUIRE(parsed.document->connections()[0].mapping);
    CHECK(parsed.document->connections()[0].mapping->value == "0.25");
    CHECK(parsed.document->placeholders().size() == 1);
    REQUIRE(parsed.document->samplerInstruments().size() == 1);
    CHECK(parsed.document->samplerInstruments()[0].source == 3);
    REQUIRE(parsed.document->legacyMacroValues().size() == 1);
    CHECK(parsed.document->legacyMacroValues()[0].index == 0);
    CHECK(parsed.document->legacyMacroValues()[0].value.value == "0.6");
    REQUIRE(parsed.document->expressionCurves().size() == 1);
    CHECK(parsed.document->expressionCurves()[0].name == "GLIDE0");
    CHECK(parsed.document->expressionCurves()[0].points.size() == 2);
    REQUIRE(parsed.document->keytrackingCurves().size() == 1);
    CHECK(parsed.document->keytrackingCurves()[0].curve == 1);
    for (const char* version : {
             "1.9.0", "1.9.1", "1.9.3", "1.9.4", "1.9.6",
             "1.9.7", "1.10.2", "1.11.0", "1.12.1"})
    {
        INFO(version);
        const auto versioned = solstice::preset::parse(replaceOnce(
            bytes, "version=\"1.9.4\"", "version=\""
                + std::string(version) + "\""));
        CHECK(solstice::preset::playable(*versioned.document));
    }
    const auto missingMapping = solstice::preset::parse(
        replaceOnce(bytes, " mapping=\"0.25\"", ""));
    CHECK(std::any_of(
        missingMapping.diagnostics().begin(),
        missingMapping.diagnostics().end(),
        [] (const solstice::preset::Diagnostic& diagnostic)
        { return diagnostic.code == "invalid-connection"; }));
}

TEST_CASE("upgradeTo2011 rejects unsupported versions and malformed structures")
{
    const std::string fixture = readFixture();

    for (const char* version : {"1.9.0", "1.12.1", "2.0.5", "2.0.11", ""})
    {
        INFO(version);
        const auto parsed = solstice::preset::parse(
            replaceOnce(fixture, "version=\"2.0.11\"", std::string("version=\"") + version + "\""));
        CHECK_FALSE(solstice::preset::canUpgradeTo2011(*parsed.document));
        const auto result = solstice::preset::upgradeTo2011(*parsed.document);
        CHECK_FALSE(result.valid());
        CHECK(result.document == nullptr);
        CHECK_FALSE(result.diagnostics.empty());
        CHECK(result.diagnostics[0].code == "unsupported-version");
    }

    SUBCASE("duplicate EFFECT_CHAIN")
    {
        const std::string dup = replaceOnce(
            replaceOnce(fixture, "version=\"2.0.11\"", "version=\"2.0.9\""),
            "  <EFFECT_CHAIN>",
            "  <EFFECT_CHAIN/>\r\n  <EFFECT_CHAIN>");
        const auto parsed = solstice::preset::parse(dup);
        CHECK_FALSE(solstice::preset::canUpgradeTo2011(*parsed.document));
        const auto result = solstice::preset::upgradeTo2011(*parsed.document);
        CHECK_FALSE(result.valid());
        CHECK(result.diagnostics[0].code == "unsupported-structure");
    }

    SUBCASE("missing required block in 2.0.9")
    {
        const std::string missingBlock = replaceOnce(
            replaceOnce(fixture, "version=\"2.0.11\"", "version=\"2.0.9\""),
            "  <MacroValues/>\r\n",
            "");
        const auto parsed = solstice::preset::parse(missingBlock);
        CHECK_FALSE(solstice::preset::canUpgradeTo2011(*parsed.document));
        const auto result = solstice::preset::upgradeTo2011(*parsed.document);
        CHECK_FALSE(result.valid());
        CHECK(result.diagnostics[0].code == "missing-block");
    }

    SUBCASE("malformed tag")
    {
        const std::string malformed = replaceOnce(
            replaceOnce(fixture, "version=\"2.0.11\"", "version=\"2.0.9\""),
            "<MacroValues/>",
            "<MacroValues");
        const auto parsed = solstice::preset::parse(malformed);
        CHECK_FALSE(solstice::preset::canUpgradeTo2011(*parsed.document));
        const auto result = solstice::preset::upgradeTo2011(*parsed.document);
        CHECK_FALSE(result.valid());
    }
}

TEST_CASE("source structures expose sampler and Expression byte spans")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    REQUIRE(parsed.document->samplerInstruments().size() == 6);
    CHECK(parsed.document->samplerInstruments()[2].source == 2);
    CHECK(parsed.document->samplerInstruments()[2].uuid.value
        == "818b302d-dcb9-420d-a70f-1b5bc78559b5");
    CHECK(parsed.document->bytes()->substr(
        parsed.document->samplerInstruments()[2].uuid.valueSpan.start,
        parsed.document->samplerInstruments()[2].uuid.valueSpan.end
            - parsed.document->samplerInstruments()[2].uuid.valueSpan.start)
        == parsed.document->samplerInstruments()[2].uuid.value);
    CHECK(parsed.document->samplerInstruments()[2].name.value == "Granular - Textures");

    REQUIRE(parsed.document->expressionCurves().size() == 20);
    const auto strike = std::find_if(parsed.document->expressionCurves().begin(),
        parsed.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "STRIKE0"; });
    const auto glide = std::find_if(parsed.document->expressionCurves().begin(),
        parsed.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "GLIDE0"; });
    REQUIRE(strike != parsed.document->expressionCurves().end());
    REQUIRE(glide != parsed.document->expressionCurves().end());
    CHECK(strike->points.empty());
    REQUIRE(glide->points.size() == 3);
    CHECK(glide->points[0].x.value == "-1.0");
    CHECK(glide->points[1].coef.has_value());
    CHECK_FALSE(glide->points[2].coef.has_value());
    CHECK(parsed.document->bytes()->substr(glide->points[1].span.start,
        glide->points[1].span.end - glide->points[1].span.start).find(
            "<NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>") != std::string::npos);

    std::string nested = replaceOnce(readFixture(),
        "  <GLIDE0>\r\n    <CURVE_STATE>",
        "  <GLIDE0>\r\n    <OPAQUE>\r\n      <CURVE_STATE>");
    nested = replaceOnce(nested,
        "    </CURVE_STATE>\r\n  </GLIDE0>",
        "      </CURVE_STATE>\r\n    </OPAQUE>\r\n  </GLIDE0>");
    const auto nestedParsed = solstice::preset::parse(std::move(nested));
    REQUIRE(nestedParsed.valid());
    const auto nestedGlide = std::find_if(nestedParsed.document->expressionCurves().begin(),
        nestedParsed.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "GLIDE0"; });
    REQUIRE(nestedGlide != nestedParsed.document->expressionCurves().end());
    CHECK(nestedGlide->points.empty());
}

TEST_CASE("planSourceType writes proven Wavetable and Noise defaults")
{
    struct Expected
    {
        solstice::preset::SourceType type;
        const char* token;
        std::vector<std::pair<const char*, const char*>> defaults;
        std::vector<const char*> removed;
    };
    const std::vector<Expected> steps = {
        {solstice::preset::SourceType::Noise, "2.0", {
            {"Noise Type", "1.0"},
            {"Noise Density", "1.0"},
            {"Noise Width", "0.5"},
        }, {"Wavetable Position", "Wavetable Morph"}},
        {solstice::preset::SourceType::Wavetable, "0.0", {
            {"Wavetable Position", "0.0"},
            {"Wavetable Morph", "1.0"},
            {"Wavetable Pulse Width", "0.25"},
            {"Wavetable Symmetry", "0.0"},
            {"Wavetable Unison", "0.0"},
            {"Wavetable Detune", "0.1000000014901161"},
            {"Wavetable Stereo Spread", "0.0"},
            {"FM Modulator 1", "0.0"},
            {"FM Source Amount 1", "0.0"},
            {"FM Modulator 2", "0.0"},
            {"FM Source Amount 2", "0.0"},
            {"Ring Mod Source", "0.0"},
            {"Ring Mod Amount", "0.0"},
        }, {"Noise Type", "Noise Density", "Noise Width"}},
    };

    auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    const auto blockText = [document](const std::string& name) {
        const auto block = std::find_if(document->blocks().begin(), document->blocks().end(),
            [&name](const auto& item) { return item.name == name; });
        REQUIRE(block != document->blocks().end());
        return document->bytes()->substr(block->span.start, block->span.end - block->span.start);
    };
    const std::string wavetable = blockText("WAVETABlE");
    const std::string sampler = blockText("SAMPLER");

    for (const auto& expected : steps)
    {
        const auto plan = solstice::preset::planSourceType(*document, 1, expected.type);
        REQUIRE(plan.valid());
        REQUIRE_FALSE(plan.warnings.empty());
        CHECK(plan.warnings[0].code == "settings-reset");
        const auto changed = applyPlan(document, plan);
        REQUIRE(changed.valid());
        document = changed.document;
        const auto* type = findParameter(*document, "Source 1 Type");
        REQUIRE(type != nullptr);
        CHECK(type->value.value == expected.token);
        for (const auto& item : expected.defaults)
        {
            const auto* record = findParameter(*document, std::string("Source 1 ") + item.first);
            REQUIRE(record != nullptr);
            CHECK(record->value.value == item.second);
        }
        for (const auto* removed : expected.removed)
            CHECK(findParameter(*document, std::string("Source 1 ") + removed) == nullptr);
        CHECK(document->bytes()->find(wavetable) != std::string::npos);
        CHECK(document->bytes()->find(sampler) != std::string::npos);
    }
}

TEST_CASE("source type plans match every Equator2 transition between the four types")
{
    // Each step is one Equator2 source type gesture on Source 1. The chain covers each ordered pair of types.
    const char* wavetable = "mpe-init-sources/s02-source1-noise-to-wavetable.equatorpreset";
    const char* sampler = "mpe-init-sources/t01-source1-wavetable-to-sampler.equatorpreset";
    const char* noise = "mpe-init-sources/t02-source1-sampler-to-noise.equatorpreset";
    const char* granular = "mpe-init-sources/t03-source1-noise-to-granular.equatorpreset";
    using solstice::preset::SourceType;
    const std::vector<std::pair<SourceType, const char*>> chain = {
        {SourceType::Sampler, sampler}, {SourceType::Noise, noise}, {SourceType::Granular, granular},
        {SourceType::Wavetable, wavetable}, {SourceType::Granular, granular}, {SourceType::Sampler, sampler},
        {SourceType::Granular, granular}, {SourceType::Noise, noise}, {SourceType::Sampler, sampler},
        {SourceType::Wavetable, wavetable},
    };

    auto parsed = solstice::preset::parse(readEvidence(wavetable));
    REQUIRE(parsed.valid());
    auto document = parsed.document;
    for (const auto& [type, expected] : chain)
    {
        CAPTURE(expected);
        const auto plan = solstice::preset::planSourceType(*document, 1, type);
        REQUIRE(plan.valid());
        REQUIRE(plan.warnings.size() == 1);
        CHECK(plan.warnings[0].code == "settings-reset");
        const auto changed = applyPlan(document, plan);
        REQUIRE(changed.valid());
        document = changed.document;
        CHECK(*document->bytes() == readEvidence(expected));
    }
}

TEST_CASE("source dangling-route warnings follow target type indexes")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    const auto withRoute = applyPlan(parsed.document,
        solstice::preset::planModMatrixAdd(*parsed.document, "LFO 1:0", "Source 1:26"));
    REQUIRE(withRoute.valid());

    const auto sampler = solstice::preset::planSourceType(
        *withRoute.document, 1, solstice::preset::SourceType::Sampler);
    REQUIRE(sampler.valid());
    CHECK(sampler.warnings.size() == 1);

    const auto granular = solstice::preset::planSourceType(
        *withRoute.document, 1, solstice::preset::SourceType::Granular);
    REQUIRE(granular.valid());
    REQUIRE(granular.warnings.size() == 2);
    CHECK(granular.warnings[1].code == "missing-destination");
    CHECK(granular.warnings[1].fields == std::vector<std::string>{"LFO 1:0 -> Source 1:26"});
}

TEST_CASE("source type plans reuse target records and require sample instruments")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());

    std::string stale = replaceOnce(readFixture(),
        "</EQUATOR_PRESET>",
        "  <PARAM id=\"Source 1 Noise Type\" value=\"0.5\"/>\r\n"
        "</EQUATOR_PRESET>");
    const auto staleParsed = solstice::preset::parse(std::move(stale));
    REQUIRE(staleParsed.valid());
    const auto plan = solstice::preset::planSourceType(
        *staleParsed.document, 1, solstice::preset::SourceType::Noise);
    REQUIRE(plan.valid());
    const auto changed = applyPlan(staleParsed.document, plan);
    REQUIRE(changed.valid());
    std::size_t count = 0;
    for (const auto& record : changed.document->parameters())
    {
        if (record.id == "Source 1 Noise Type")
        {
            ++count;
            CHECK(record.value.value == "1.0");
        }
    }
    CHECK(count == 1);

    const std::string samplerModule =
        "    <MODULE0>\r\n"
        "      <INSTRUMENT uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\" name=\"Nylon Guitar\"/>\r\n"
        "    </MODULE0>\r\n";
    const auto noInstrument = solstice::preset::parse(
        replaceOnce(readFixture(), samplerModule, ""));
    REQUIRE(noInstrument.valid());
    CHECK_FALSE(solstice::preset::planSourceType(
        *noInstrument.document, 1, solstice::preset::SourceType::Sampler).valid());
    CHECK_FALSE(solstice::preset::planSourceType(
        *noInstrument.document, 1, solstice::preset::SourceType::Granular).valid());

    const auto invalidUuid = solstice::preset::parse(replaceOnce(readFixture(),
        "uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\"",
        "uuid=\"cb273f52b8b04a0baf1fbeb53bfba576\""));
    REQUIRE(invalidUuid.valid());
    const auto invalidUuidPlan = solstice::preset::planSourceType(
        *invalidUuid.document, 1, solstice::preset::SourceType::Sampler);
    CHECK_FALSE(invalidUuidPlan.valid());
    REQUIRE_FALSE(invalidUuidPlan.diagnostics.empty());
    CHECK(invalidUuidPlan.diagnostics[0].message
        == "The source needs one selected sampler instrument with a hyphenated UUID.");

    const std::string opaqueTarget = replaceOnce(readFixture(),
        "</EQUATOR_PRESET>",
        "  <PARAM id=\"Source 1 Noise Type\" value=\"0.5\" opaque=\"keep\"/>\r\n"
        "</EQUATOR_PRESET>");
    const auto opaqueParsed = solstice::preset::parse(std::move(opaqueTarget));
    REQUIRE(opaqueParsed.valid());
    CHECK_FALSE(solstice::preset::planSourceType(
        *opaqueParsed.document, 1, solstice::preset::SourceType::Noise).valid());

    const auto sharedRoot = solstice::preset::parse(replaceOnce(readFixture(),
        "</EQUATOR_PRESET>",
        "</EQUATOR_PRESET><OPAQUE/>"));
    REQUIRE(sharedRoot.valid());
    CHECK_FALSE(solstice::preset::planSourceType(
        *sharedRoot.document, 1, solstice::preset::SourceType::Noise).valid());
}

TEST_CASE("sampler instrument choice replaces only proven spans")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    const std::string uuid = "11111111-2222-3333-4444-555555555555";
    const auto plan = solstice::preset::planSamplerInstrumentChoice(
        *parsed.document, 3, uuid, "Selected Texture");
    REQUIRE(plan.valid());
    REQUIRE(plan.plan.edits.size() == 2);
    const auto changed = applyPlan(parsed.document, plan);
    REQUIRE(changed.valid());
    REQUIRE(changed.document->samplerInstruments().size() == 6);
    CHECK(changed.document->samplerInstruments()[2].uuid.value == uuid);
    CHECK(changed.document->samplerInstruments()[2].name.value == "Selected Texture");

    const auto samplerBlock = std::find_if(parsed.document->blocks().begin(),
        parsed.document->blocks().end(),
        [](const auto& block) { return block.name == "SAMPLER"; });
    REQUIRE(samplerBlock != parsed.document->blocks().end());
    std::string withoutSampler = *parsed.document->bytes();
    withoutSampler.erase(samplerBlock->span.start, samplerBlock->span.end - samplerBlock->span.start);
    const auto missing = solstice::preset::parse(withoutSampler);
    REQUIRE(missing.valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *missing.document, 2, uuid, "Missing Block").valid());

    std::string opaqueInstrument = replaceOnce(readFixture(),
        "      <INSTRUMENT uuid=\"818b302d-dcb9-420d-a70f-1b5bc78559b5\" name=\"Granular - Textures\"/>",
        "      <INSTRUMENT opaque=\"keep\" uuid=\"818b302d-dcb9-420d-a70f-1b5bc78559b5\" name=\"Granular - Textures\"/>");
    const auto unknown = solstice::preset::parse(std::move(opaqueInstrument));
    REQUIRE(unknown.valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *unknown.document, 3, uuid, "Still Exact").valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *unknown.document, 3, "not-a-uuid", "Name").valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *parsed.document, 3, uuid, std::string("bad\0name", 8)).valid());

    std::string sharedLine = replaceOnce(readFixture(),
        "      <INSTRUMENT uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\" name=\"Nylon Guitar\"/>",
        "      <INSTRUMENT uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\" name=\"Nylon Guitar\"/><OPAQUE/>");
    const auto shared = solstice::preset::parse(std::move(sharedLine));
    REQUIRE(shared.valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *shared.document, 1, uuid, "Shared").valid());

    std::string opaqueChild = replaceOnce(readFixture(),
        "    <MODULE0>\r\n",
        "    <MODULE0>\r\n      <OPAQUE/>\r\n");
    const auto opaque = solstice::preset::parse(std::move(opaqueChild));
    REQUIRE(opaque.valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *opaque.document, 1, uuid, "Opaque").valid());

    const std::string module0 =
        "    <MODULE0>\r\n"
        "      <INSTRUMENT uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\" name=\"Nylon Guitar\"/>\r\n"
        "    </MODULE0>\r\n";
    const std::string module1 =
        "    <MODULE1>\r\n"
        "      <INSTRUMENT uuid=\"cb273f52-b8b0-4a0b-af1f-beb53bfba576\" name=\"Nylon Guitar\"/>\r\n"
        "    </MODULE1>\r\n";
    const auto outOfOrder = solstice::preset::parse(
        replaceOnce(readFixture(), module0 + module1, module1 + module0));
    REQUIRE(outOfOrder.valid());
    CHECK(solstice::preset::planSamplerInstrumentChoice(
        *outOfOrder.document, 1, uuid, "Out Of Order").valid());

    const auto duplicateModule = solstice::preset::parse(replaceOnce(
        readFixture(), "</SAMPLER>", module0 + "  </SAMPLER>"));
    REQUIRE(duplicateModule.valid());
    CHECK_FALSE(solstice::preset::planSamplerInstrumentChoice(
        *duplicateModule.document, 1, uuid, "Duplicate").valid());
}

TEST_CASE("Expression point plans move add and remove only interior points")
{
    const auto parsed = solstice::preset::parse(readFixture());
    REQUIRE(parsed.valid());
    const auto moved = applyPlan(parsed.document,
        solstice::preset::planExpressionPointMove(
            *parsed.document, "GLIDE0", 1, "0.1", "0.2"));
    REQUIRE(moved.valid());
    const auto movedCurve = std::find_if(moved.document->expressionCurves().begin(),
        moved.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "GLIDE0"; });
    REQUIRE(movedCurve != moved.document->expressionCurves().end());
    CHECK(movedCurve->points[1].x.value == "0.1");
    CHECK(movedCurve->points[1].y.value == "0.2");
    REQUIRE(movedCurve->points[1].coef.has_value());
    CHECK(movedCurve->points[1].coef->value == "0.0");
    CHECK_FALSE(solstice::preset::planExpressionPointMove(
        *parsed.document, "GLIDE0", 0, "0.0", "0.0").valid());
    CHECK_FALSE(solstice::preset::planExpressionPointMove(
        *parsed.document, "GLIDE0", 2, "0.9", "0.9").valid());
    CHECK_FALSE(solstice::preset::planExpressionPointMove(
        *parsed.document, "GLIDE0", 1, "-1.0", "0.0").valid());

    const auto added = applyPlan(moved.document,
        solstice::preset::planExpressionPointAdd(
            *moved.document, "GLIDE0", "0.5", "0.6"));
    REQUIRE(added.valid());
    const auto addedCurve = std::find_if(added.document->expressionCurves().begin(),
        added.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "GLIDE0"; });
    REQUIRE(addedCurve != added.document->expressionCurves().end());
    REQUIRE(addedCurve->points.size() == 4);
    CHECK(addedCurve->points[2].x.value == "0.5");
    REQUIRE(addedCurve->points[2].coef.has_value());
    CHECK(addedCurve->points[2].coef->value == "0.0");
    CHECK_FALSE(addedCurve->points.back().coef.has_value());

    const auto removed = applyPlan(added.document,
        solstice::preset::planExpressionPointRemove(
            *added.document, "GLIDE0", 2));
    REQUIRE(removed.valid());
    CHECK(removed.document->bytes()->find("<NODE x=\"0.5\" y=\"0.6\" coef=\"0.0\"/>")
        == std::string::npos);
    CHECK_FALSE(solstice::preset::planExpressionPointRemove(
        *added.document, "GLIDE0", 0).valid());
    CHECK_FALSE(solstice::preset::planExpressionPointRemove(
        *added.document, "GLIDE0", 3).valid());

    const auto first = applyPlan(parsed.document,
        solstice::preset::planExpressionPointAdd(
            *parsed.document, "STRIKE0", "0.4", "0.7"));
    REQUIRE(first.valid());
    const auto strike = std::find_if(first.document->expressionCurves().begin(),
        first.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "STRIKE0"; });
    REQUIRE(strike != first.document->expressionCurves().end());
    REQUIRE(strike->points.size() == 3);
    CHECK(strike->points[0].x.value == "0.0");
    CHECK(strike->points[1].x.value == "0.4");
    CHECK(strike->points[2].x.value == "1.0");
    CHECK_FALSE(solstice::preset::planExpressionPointAdd(
        *parsed.document, "STRIKE0", "0.0", "0.5").valid());

    const std::string unknownNode = replaceOnce(readFixture(),
        "<NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n      <NODE x=\"1.0\" y=\"1.0\"/>",
        "<NODE x=\"0.0\" y=\"0.0\" opaque=\"keep\" coef=\"0.0\"/>\r\n      <NODE x=\"1.0\" y=\"1.0\"/>");
    const auto unknown = solstice::preset::parse(std::move(unknownNode));
    REQUIRE(unknown.valid());
    CHECK_FALSE(solstice::preset::planExpressionPointRemove(
        *unknown.document, "GLIDE0", 1).valid());

    const std::string sharedNode = replaceOnce(readFixture(),
        "  <GLIDE0>\r\n"
        "    <CURVE_STATE>\r\n"
        "      <NODE x=\"-1.0\" y=\"-1.0\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n",
        "  <GLIDE0>\r\n"
        "    <CURVE_STATE>\r\n"
        "      <NODE x=\"-1.0\" y=\"-1.0\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/><OPAQUE/>\r\n");
    const auto shared = solstice::preset::parse(sharedNode);
    REQUIRE(shared.valid());
    const auto sharedGlide = std::find_if(shared.document->expressionCurves().begin(),
        shared.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "GLIDE0"; });
    REQUIRE(sharedGlide != shared.document->expressionCurves().end());
    CHECK(shared.document->bytes()->substr(sharedGlide->span.start,
        sharedGlide->span.end - sharedGlide->span.start).find("<OPAQUE/>")
        != std::string::npos);
    CHECK_FALSE(solstice::preset::planExpressionPointMove(
        *shared.document, "GLIDE0", 1, "0.2", "0.3").valid());
    CHECK_FALSE(solstice::preset::planExpressionPointAdd(
        *shared.document, "GLIDE0", "0.5", "0.6").valid());
    CHECK_FALSE(solstice::preset::planExpressionPointRemove(
        *shared.document, "GLIDE0", 1).valid());

    const std::string opaqueChild = replaceOnce(readFixture(),
        "  <GLIDE0>\r\n    <CURVE_STATE>\r\n",
        "  <GLIDE0>\r\n    <OPAQUE/>\r\n    <CURVE_STATE>\r\n");
    const auto opaque = solstice::preset::parse(opaqueChild);
    REQUIRE(opaque.valid());
    CHECK_FALSE(solstice::preset::planExpressionPointAdd(
        *opaque.document, "GLIDE0", "0.5", "0.6").valid());
    CHECK_FALSE(solstice::preset::planExpressionPointRemove(
        *opaque.document, "GLIDE0", 1).valid());
}

TEST_CASE("Expression bend plans change only the outgoing coef of one point")
{
    const std::string fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());

    const auto replaced = solstice::preset::planExpressionPointCoef(*parsed.document, "GLIDE0", 0, "0.5");
    REQUIRE(replaced.valid());
    REQUIRE(replaced.plan.edits.size() == 1);
    const auto replacedApplied = solstice::preset::apply(*parsed.document, replaced.plan);
    REQUIRE(replacedApplied.valid());
    checkSingleSpanDiff(fixture, *replacedApplied.document->bytes(), replaced.plan.edits[0]);
    CHECK(replacedApplied.document->bytes()->find("<NODE x=\"-1.0\" y=\"-1.0\" coef=\"0.5\"/>")
        != std::string::npos);

    CHECK(solstice::preset::planExpressionPointCoef(*parsed.document, "GLIDE0", 1, "0.0").plan.edits.empty());
    CHECK(hasDiagnostic(solstice::preset::planExpressionPointCoef(*parsed.document, "GLIDE0", 2, "0.5"),
        "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planExpressionPointCoef(*parsed.document, "GLIDE0", 0, "1.5"),
        "invalid-number"));

    const std::string withoutCoef = replaceOnce(fixture,
        "<NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n      <NODE x=\"1.0\" y=\"1.0\"/>",
        "<NODE x=\"0.0\" y=\"0.0\"/>\r\n      <NODE x=\"1.0\" y=\"1.0\"/>");
    const auto absent = solstice::preset::parse(withoutCoef);
    REQUIRE(absent.valid());
    CHECK(solstice::preset::planExpressionPointCoef(*absent.document, "GLIDE0", 1, "0.0").plan.edits.empty());
    const auto inserted = applyPlan(absent.document,
        solstice::preset::planExpressionPointCoef(*absent.document, "GLIDE0", 1, "-0.25"));
    REQUIRE(inserted.valid());
    CHECK(*inserted.document->bytes() == replaceOnce(withoutCoef,
        "<NODE x=\"0.0\" y=\"0.0\"/>", "<NODE x=\"0.0\" y=\"0.0\" coef=\"-0.25\"/>"));

    CHECK(solstice::preset::planExpressionPointCoef(*parsed.document, "STRIKE0", 0, "0.0").plan.edits.empty());
    const auto expanded = applyPlan(parsed.document,
        solstice::preset::planExpressionPointCoef(*parsed.document, "STRIKE0", 0, "0.5"));
    REQUIRE(expanded.valid());
    const auto strike = std::find_if(expanded.document->expressionCurves().begin(),
        expanded.document->expressionCurves().end(),
        [](const auto& curve) { return curve.name == "STRIKE0"; });
    REQUIRE(strike != expanded.document->expressionCurves().end());
    REQUIRE(strike->points.size() == 2);
    REQUIRE(strike->points[0].coef.has_value());
    CHECK(strike->points[0].coef->value == "0.5");
    CHECK_FALSE(strike->points[1].coef.has_value());

    auto full = parsed.document;
    for (int index = 0; index < 13; ++index)
    {
        const auto next = applyPlan(full, solstice::preset::planExpressionPointAdd(
            *full, "GLIDE0", "0." + std::to_string(10 + index * 5), "0.0"));
        REQUIRE(next.valid());
        full = next.document;
    }
    CHECK(hasDiagnostic(solstice::preset::planExpressionPointAdd(*full, "GLIDE0", "0.99", "0.0"),
        "blocked-plan"));
}

TEST_CASE("route curve plans bend add and remove owned node spans")
{
    const std::string fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());

    CHECK(solstice::preset::planModMatrixNodeCoef(*parsed.document, 2, 0, "0.0").plan.edits.empty());
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeCoef(*parsed.document, 0, 0, "-1.5"),
        "invalid-number"));
    const std::string withoutCoef = replaceOnce(fixture,
        "weight=\"0.7909091114997864\">\r\n      <CURVE_STATE>\r\n        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>",
        "weight=\"0.7909091114997864\">\r\n      <CURVE_STATE>\r\n        <NODE x=\"0.0\" y=\"0.0\"/>");
    const auto absent = solstice::preset::parse(withoutCoef);
    REQUIRE(absent.valid());
    CHECK(solstice::preset::planModMatrixNodeCoef(*absent.document, 0, 0, "0.0").plan.edits.empty());
    const auto inserted = applyPlan(absent.document,
        solstice::preset::planModMatrixNodeCoef(*absent.document, 0, 0, "0.5"));
    REQUIRE(inserted.valid());
    CHECK(*inserted.document->bytes() == replaceOnce(withoutCoef,
        "<CURVE_STATE>\r\n        <NODE x=\"0.0\" y=\"0.0\"/>",
        "<CURVE_STATE>\r\n        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.5\"/>"));

    const auto added = applyPlan(parsed.document,
        solstice::preset::planModMatrixNodeAdd(*parsed.document, 0, "0.5", "0.25"));
    REQUIRE(added.valid());
    CHECK(*added.document->bytes() == replaceOnce(fixture,
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>",
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"0.25\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeAdd(*parsed.document, 0, "0.0", "0.5"),
        "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeAdd(*parsed.document, 0, "1.5", "0.5"),
        "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixRemove(*added.document, 0), "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeRemove(*added.document, 0, 0), "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeRemove(*added.document, 0, 2), "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeRemove(*parsed.document, 0, 1), "blocked-plan"));

    const auto bent = applyPlan(added.document,
        solstice::preset::planModMatrixNodeCoef(*added.document, 0, 1, "-0.5"));
    REQUIRE(bent.valid());
    CHECK(bent.document->connections()[0].nodes[1].coef->value == "-0.5");

    const auto removed = applyPlan(added.document,
        solstice::preset::planModMatrixNodeRemove(*added.document, 0, 1));
    REQUIRE(removed.valid());
    CHECK(*removed.document->bytes() == fixture);

    auto full = parsed.document;
    for (int index = 0; index < 14; ++index)
    {
        const auto next = applyPlan(full, solstice::preset::planModMatrixNodeAdd(
            *full, 0, "0." + std::to_string(10 + index * 5), "0.5"));
        REQUIRE(next.valid());
        full = next.document;
    }
    REQUIRE(full->connections()[0].nodes.size() == 16);
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeAdd(*full, 0, "0.99", "0.5"), "blocked-plan"));

    const auto shared = solstice::preset::parse(replaceOnce(fixture,
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>",
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/><NODE x=\"0.5\" y=\"0.5\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>"));
    REQUIRE(shared.valid());
    CHECK(hasDiagnostic(solstice::preset::planModMatrixNodeRemove(*shared.document, 0, 1), "blocked-plan"));
}

TEST_CASE("route curve reset writes the straight line and keeps other bytes")
{
    const std::string fixture = readFixture();
    const auto parsed = solstice::preset::parse(fixture);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::planModMatrixCurveReset(*parsed.document, 0).plan.edits.empty());

    auto changed = applyPlan(parsed.document,
        solstice::preset::planModMatrixNodeAdd(*parsed.document, 0, "0.5", "0.25"));
    REQUIRE(changed.valid());
    changed = applyPlan(changed.document,
        solstice::preset::planModMatrixNodeAdd(*changed.document, 0, "0.75", "0.5"));
    REQUIRE(changed.valid());
    changed = applyPlan(changed.document,
        solstice::preset::planModMatrixNodeCoef(*changed.document, 0, 0, "0.5"));
    REQUIRE(changed.valid());
    changed = applyPlan(changed.document,
        solstice::preset::planModMatrixNodeY(*changed.document, 0, 3, "0.75"));
    REQUIRE(changed.valid());
    REQUIRE(changed.document->connections()[0].nodes.size() == 4);

    const auto reset = applyPlan(changed.document,
        solstice::preset::planModMatrixCurveReset(*changed.document, 0));
    REQUIRE(reset.valid());
    CHECK(*reset.document->bytes() == fixture);

    const auto unknown = solstice::preset::parse(replaceOnce(fixture,
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>",
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n        <FOO/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>"));
    REQUIRE(unknown.valid());
    CHECK(hasDiagnostic(solstice::preset::planModMatrixCurveReset(*unknown.document, 0), "blocked-plan"));
    CHECK(hasDiagnostic(solstice::preset::planModMatrixCurveReset(
        *parsed.document, parsed.document->connections().size()), "missing-field"));
}

TEST_CASE("selected route curve replacement preserves unrelated bytes and repeats as a no-op")
{
    using namespace solstice::preset;
    const auto fixture = readFixture();
    const auto parsed = parse(fixture);
    REQUIRE(parsed.valid());
    const std::vector<ModMatrixCurvePoint> points{
        {"0", "0.25", "0.5"}, {"0.5", "0.75", "-0.25"}, {"0.5", "0.125", "0.75"},
        {"1", "0.5", std::nullopt},
    };
    const auto selected = 2;
    const auto plan = planModMatrixCurveReplace(*parsed.document, selected, points);
    REQUIRE(plan.valid());
    REQUIRE_FALSE(plan.plan.edits.empty());
    const auto changed = applyPlan(parsed.document, plan);
    REQUIRE(changed.valid());
    const auto& nodes = changed.document->connections()[selected].nodes;
    REQUIRE(nodes.size() == 4);
    CHECK(nodes[0].x.value == "0.0");
    CHECK(nodes[0].y.value == "0.25");
    CHECK(nodes[0].coef->value == "0.5");
    CHECK(nodes[1].coef->value == "-0.25");
    CHECK(nodes[2].x.value == "0.5");
    CHECK(nodes[2].coef->value == "0.75");
    CHECK(nodes[3].x.value == "1.0");
    CHECK(nodes[3].y.value == "0.5");
    CHECK(nodes[3].coef->value == "0.0");
    const std::string expectedCurve = "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.25\" coef=\"0.5\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"0.75\" coef=\"-0.25\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"0.125\" coef=\"0.75\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"0.5\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>";
    CHECK(*changed.document->bytes() == replaceRouteCurve(fixture, selected, expectedCurve));
    for (std::size_t i = 0; i < parsed.document->connections().size(); ++i)
    {
        const auto& before = parsed.document->connections()[i];
        const auto& after = changed.document->connections()[i];
        CHECK(before.source == after.source);
        CHECK(before.destination == after.destination);
        CHECK(before.weight.value == after.weight.value);
        if (i != selected)
            CHECK(parsed.document->bytes()->substr(before.span.start, before.span.end - before.span.start)
                == changed.document->bytes()->substr(after.span.start, after.span.end - after.span.start));
    }
    CHECK(planModMatrixCurveReplace(*changed.document, selected, points).plan.edits.empty());
    const auto unchanged = applyPlan(changed.document, planModMatrixCurveReplace(*changed.document, selected, points));
    REQUIRE(unchanged.valid());
    CHECK(*unchanged.document->bytes() == *changed.document->bytes());
    CHECK(hasDiagnostic(apply(*changed.document, plan.plan), "stale-revision"));

    const auto shorter = applyPlan(changed.document, planModMatrixCurveReplace(
        *changed.document, selected, {{"0", "0.25", "0.5"}, {"1", "0.5", "0.0"}}));
    REQUIRE(shorter.valid());
    CHECK(shorter.document->connections()[selected].nodes.size() == 2);
    CHECK(*shorter.document->bytes() == replaceRouteCurve(fixture, selected,
        "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.25\" coef=\"0.5\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"0.5\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>"));
    const auto reset = applyPlan(shorter.document, planModMatrixCurveReplace(
        *shorter.document, selected, {{"0.0", "0.0", "0.0"}, {"1.0", "1.0", "0.0"}}));
    REQUIRE(reset.valid());
    CHECK(*reset.document->bytes() == replaceRouteCurve(fixture, selected, "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>"));
}

TEST_CASE("route curve replacement validates synthetic points and rejects unsafe targets")
{
    using namespace solstice::preset;
    const auto fixture = readFixture();
    const auto parsed = parse(fixture);
    REQUIRE(parsed.valid());
    const std::vector<ModMatrixCurvePoint> linear{{"0", "0", "0"}, {"1", "1", "0"}};
    CHECK(planModMatrixCurveReplace(*parsed.document, 0, linear).plan.edits.empty());
    const std::vector<std::vector<ModMatrixCurvePoint>> invalid{
        {}, {{"0", "0", "0"}}, {{"0", "0", ""}, {"1", "1", "0"}},
        {{"0", "0", "0"}, {"1e0", "1", "0"}}, {{"0", "0", "0"}, {"1.00000000000000001", "1", "0"}},
        {{"0", "0", "0"}, {"1", "-0.00000000000000001", "0"}},
        {{"0", "0", "0"}, {"1", "1", "-1.00000000000000001"}},
        {{"0.5", "0", "0"}, {"0.49999999999999999", "1", "0"}},
        {{"0", "0", "0"}, {"1", "1", "NaN"}},
    };
    for (const auto& points : invalid)
    {
        const auto plan = planModMatrixCurveReplace(*parsed.document, 0, points);
        CHECK(hasDiagnostic(plan, "invalid-number"));
        CHECK(plan.plan.edits.empty());
    }
    std::vector<ModMatrixCurvePoint> full(17, {"0.5", "0.5", "0"});
    CHECK(hasDiagnostic(planModMatrixCurveReplace(*parsed.document, 0, full), "invalid-number"));
    full.resize(16);
    const auto accepted = applyPlan(parsed.document, planModMatrixCurveReplace(*parsed.document, 0, full));
    REQUIRE(accepted.valid());
    CHECK(accepted.document->connections()[0].nodes.size() == 16);

    CHECK(hasDiagnostic(planModMatrixCurveReplace(*parsed.document, parsed.document->connections().size(), linear),
        "missing-field"));
    const auto unknown = replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n        <FOO/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n      </CURVE_STATE>");
    const auto unknownAttribute = replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" mystery=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n      </CURVE_STATE>");
    const auto unknownWrapper = replaceRouteCurve(fixture, 1, "<CURVE_STATE mystery=\"0\">\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n      </CURVE_STATE>");
    const auto invalidTarget = replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.5\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"0.25\" y=\"1.0\" coef=\"0.0\"/>\r\n      </CURVE_STATE>");
    for (const auto& bytes : {unknown, unknownAttribute, unknownWrapper, invalidTarget})
    {
        const auto target = parse(bytes);
        REQUIRE(target.valid());
        const auto plan = planModMatrixCurveReplace(*target.document, 1, linear);
        CHECK(hasDiagnostic(plan, "blocked-plan"));
        CHECK(plan.plan.edits.empty());
        CHECK(*target.document->bytes() == bytes);
        CHECK(planModMatrixCurveReplace(*target.document, 0, linear).valid());
    }
    const auto shared = replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "        <NODE x=\"0.5\" y=\"0.5\" coef=\"0.0\"/><NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\r\n"
        "      </CURVE_STATE>");
    const auto sharedTarget = parse(shared);
    REQUIRE(sharedTarget.valid());
    CHECK(hasDiagnostic(planModMatrixCurveReplace(*sharedTarget.document, 1, linear), "blocked-plan"));

    const auto empty = parse(replaceRouteCurve(fixture, 1, "<CURVE_STATE/>"));
    REQUIRE(empty.valid());
    const auto expanded = applyPlan(empty.document, planModMatrixCurveReplace(*empty.document, 1, linear));
    REQUIRE(expanded.valid());
    CHECK(expanded.document->connections()[1].nodes.size() == 2);
    CHECK(planModMatrixCurveReplace(*expanded.document, 1, linear).plan.edits.empty());

    const auto absent = parse(replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE y=\"0.0\" x=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\"/>\r\n      </CURVE_STATE>"));
    REQUIRE(absent.valid());
    CHECK(planModMatrixCurveReplace(*absent.document, 1, linear).plan.edits.empty());
    const auto bent = applyPlan(absent.document, planModMatrixCurveReplace(*absent.document, 1,
        {{"0", "0", "0.5"}, {"1", "1", "-0.25"}}));
    REQUIRE(bent.valid());
    CHECK(*bent.document->bytes() == replaceRouteCurve(fixture, 1, "<CURVE_STATE>\r\n"
        "        <NODE y=\"0.0\" coef=\"0.5\" x=\"0.0\"/>\r\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"-0.25\"/>\r\n      </CURVE_STATE>"));
}

