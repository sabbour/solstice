#include "Preset.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace
{

std::string readFixture()
{
    std::ifstream stream(
        std::string(SOLSTICE_SOURCE_DIR) + "/test-data/equator2-2.0.11/init-mpe.equatorpreset",
        std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string replaceOnce(std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find(before);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, before.size(), after);
    return text;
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

void checkSingleSpanDiff(const std::string& before, const std::string& after, const solstice::preset::Edit& edit)
{
    CHECK(after.substr(0, edit.start) == before.substr(0, edit.start));
    CHECK(after.substr(edit.start + edit.replacement.size())
        == before.substr(edit.end));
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
        CHECK(hasDiagnostic(solstice::preset::parse(replaceOnce(fixture, "value=\"0\"/>", "value=\"1e2\"/>")), "invalid-number"));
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
