#include "Preset.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <string>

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
