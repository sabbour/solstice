#include "CurveFile.h"

#include <doctest/doctest.h>

#include <string>

namespace
{

std::string wrap(const std::string& body)
{
    return "<EQUATOR_CURVE_PRESET>" + body + "</EQUATOR_CURVE_PRESET>";
}

void rejects(const std::string& input, const std::string& code)
{
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE_FALSE(document.valid());
    REQUIRE_FALSE(document.diagnostics.empty());
    CHECK(document.diagnostics.front().code == code);
    CHECK(document.diagnostics.front().offset <= input.size());
    CHECK_FALSE(solstice::preset::emitCurveFile(document).has_value());
}

} // namespace

TEST_CASE("curve file preserves exact bytes and reads ordered direct nodes")
{
    const std::string input =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
        "<!-- synthetic -->\r\n"
        "<EQUATOR_CURVE_PRESET uuid=\"synthetic\" version=\"future\" category=\"5D\" extra='a &amp; b'>\r\n"
        "  <NODE y='-1.0' x='0.00' coef='-0.250' extra='keep'/>\r\n"
        "  <UNKNOWN name='caf\xc3\xa9'><INNER>opaque &amp; text</INNER></UNKNOWN>\r\n"
        "  <NODE x=\"0.50\" y=\"0.75\" coef=\"0\" />\r\n"
        "  <NODE x=\"0.50\" y=\"0.875\" />\r\n"
        "  <NODE x=\"1.0\" y=\"1.0\"></NODE>\r\n"
        "</EQUATOR_CURVE_PRESET>\r\n";
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    REQUIRE(document.nodes.size() == 4);
    CHECK(document.nodes[0].x.value == "0.00");
    CHECK(document.nodes[0].y.value == "-1.0");
    REQUIRE(document.nodes[0].coef.has_value());
    CHECK(document.nodes[0].coef->value == "-0.250");
    REQUIRE(document.nodes[1].coef.has_value());
    CHECK(document.nodes[1].coef->value == "0");
    CHECK_FALSE(document.nodes[2].coef.has_value());
    CHECK_FALSE(document.nodes[3].coef.has_value());
    CHECK(document.nodes[2].y.value == "0.875");
    CHECK(document.bytes.substr(document.nodes[0].span.start,
        document.nodes[0].span.end - document.nodes[0].span.start)
        == "<NODE y='-1.0' x='0.00' coef='-0.250' extra='keep'/>");
    CHECK(document.bytes.substr(document.nodes[3].span.start,
        document.nodes[3].span.end - document.nodes[3].span.start)
        == "<NODE x=\"1.0\" y=\"1.0\"></NODE>");
    CHECK(document.bytes.substr(document.nodes[0].x.valueSpan.start,
        document.nodes[0].x.valueSpan.end - document.nodes[0].x.valueSpan.start) == "0.00");
    const auto output = solstice::preset::emitCurveFile(document);
    REQUIRE(output.has_value());
    CHECK(*output == input);
    CHECK(solstice::preset::parseCurveFile(*output).valid());
}

TEST_CASE("transfer and expression curves share the same node-only codec")
{
    const auto input = wrap("<NODE x='-1' y='-0.5' coef='0.25'/><NODE x='1' y='1'/>");
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    REQUIRE(document.nodes.size() == 2);
    CHECK(document.nodes[0].x.value == "-1");
    CHECK(document.nodes[0].y.value == "-0.5");
    REQUIRE(document.nodes[0].coef.has_value());
    CHECK(document.nodes[0].coef->value == "0.25");
    CHECK(solstice::preset::emitCurveFile(document) == input);
}

TEST_CASE("curve file preserves unknown data in a paired node")
{
    const auto input = wrap("<NODE x='0' y='1'><FUTURE>opaque &amp; data</FUTURE></NODE>");
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    REQUIRE(document.nodes.size() == 1);
    CHECK(document.nodes[0].span.start == input.find("<NODE"));
    CHECK(document.nodes[0].span.end == input.find("</NODE>") + 7);
    CHECK(solstice::preset::emitCurveFile(document) == input);
}

TEST_CASE("curve file preserves opaque nested nodes and validates XML name characters")
{
    const auto input = wrap(
        "<Future><NODE/><NODE x='not a number'/><CURVE_STATE><NODE/></CURVE_STATE>"
        "<EQUATOR_CURVE_PRESET/></Future>"
        "<\xC3\xA9 a\xC2\xB7" "b='keep' a\xCC\x81='also'><NODE/></\xC3\xA9>"
        "<\xF0\x90\x80\x80/>"
        "<NODE x='0' y='1'/>");
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    REQUIRE(document.nodes.size() == 1);
    CHECK(document.nodes[0].x.value == "0");
    CHECK(solstice::preset::emitCurveFile(document) == input);
    rejects(wrap("<\xC2\xB7" "Future/>"), "malformed-tag");
    rejects(wrap("<Future \xC2\xB7name='bad'/>"), "malformed-tag");
    rejects(wrap("<NODE x='0' y='1'><NODE/></NODE>"), "invalid-structure");
}

TEST_CASE("curve file decodes known numeric entities without changing their source bytes")
{
    const auto input = wrap("<NODE x='&#45;0&#46;5' y='&#x31;.0' coef='&#48;'/>");
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    REQUIRE(document.nodes.size() == 1);
    CHECK(document.nodes[0].x.value == "-0.5");
    CHECK(document.nodes[0].y.value == "1.0");
    REQUIRE(document.nodes[0].coef.has_value());
    CHECK(document.nodes[0].coef->value == "0");
    const auto& span = document.nodes[0].x.valueSpan;
    CHECK(document.bytes.substr(span.start, span.end - span.start) == "&#45;0&#46;5");
    CHECK(solstice::preset::emitCurveFile(document) == input);
    rejects(wrap("<NODE x='&amp;' y='0'/>"), "invalid-number");
    rejects(wrap("<NODE x='&#xD800;' y='0'/>"), "malformed-tag");
}

TEST_CASE("curve file validates XML declaration values and order")
{
    for (const auto& declaration : {
             "<?xml version='bad'?>", "<?xml version='1.0junk'?>", "<?xml version='1.'?>",
             "<?xml version='1.0 '?>", "<?xml version='1.0' standalone='true'?>",
             "<?xml version='1.0' standalone=''?>", "<?xml version='1.0' encoding='UTF 8'?>",
             "<?xml version='1.0' encoding='-UTF-8'?>", "<?xml version='1.0' encoding='UTF&#45;8'?>",
             "<?xml version='1.0' unexpected='x'?>", "<?xml version='1.0' version='1.0'?>",
             "<?xml encoding='UTF-8' version='1.0'?>", "<?xml standalone='yes' version='1.0'?>",
             "<?xml version='1.0' standalone='yes' encoding='UTF-8'?>"})
        rejects(std::string(declaration) + "<EQUATOR_CURVE_PRESET/>", "malformed-instruction");
    rejects("<?bad!?><EQUATOR_CURVE_PRESET/>", "malformed-instruction");
    const std::string valid =
        "<?xml version='1.0' encoding='UTF8' standalone='no'?><EQUATOR_CURVE_PRESET/>";
    const auto document = solstice::preset::parseCurveFile(valid);
    REQUIRE(document.valid());
    CHECK(solstice::preset::emitCurveFile(document) == valid);
}

TEST_CASE("curve file accepts an empty root and preserves unknown bytes without inferred metadata")
{
    const solstice::preset::CurveFileDocument empty;
    CHECK_FALSE(empty.valid());
    CHECK_FALSE(solstice::preset::emitCurveFile(empty).has_value());
    const std::string input =
        "\xEF\xBB\xBF<?xml version='1.0' encoding='utf-8' standalone='yes'?>\n"
        "<?future option?>\n<EQUATOR_CURVE_PRESET future='&quot;'><UNKNOWN><![CDATA[< & >]]></UNKNOWN></EQUATOR_CURVE_PRESET>";
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE(document.valid());
    CHECK(document.nodes.empty());
    CHECK(solstice::preset::emitCurveFile(document) == input);
    CHECK(solstice::preset::parseCurveFile("<EQUATOR_CURVE_PRESET/>").valid());
}

TEST_CASE("curve file rejects missing and malformed structure without emission")
{
    rejects("", "missing-root");
    rejects("<EQUATOR_PRESET/>", "invalid-root");
    rejects("<EQUATOR_CURVE_PRESET>", "unbalanced-root");
    rejects("<EQUATOR_CURVE_PRESET/><EQUATOR_CURVE_PRESET/>", "duplicate-root");
    rejects("<EQUATOR_CURVE_PRESET><NODE x='0' y='0'></OTHER></EQUATOR_CURVE_PRESET>", "unbalanced-tag");
    rejects(wrap("<CURVE_STATE><NODE x='0' y='0'/></CURVE_STATE>"), "invalid-structure");
    rejects(wrap("<EQUATOR_CURVE_PRESET/>"), "invalid-structure");
    rejects(wrap("<NODE y='0'/>"), "invalid-node");
    rejects(wrap("<NODE x='0'/>"), "invalid-node");
    rejects(wrap("<NODE x='0' y='0' x='1'/>"), "malformed-tag");
    rejects(wrap("<NODE x='0' y='0'/><BROKEN"), "malformed-tag");
    rejects(wrap("<NODE x='0' y='0'/>bad"), "unexpected-text");
    rejects("bad<EQUATOR_CURVE_PRESET/>", "unexpected-text");
    rejects(wrap("<![CDATA[bad]]>"), "unexpected-text");
    rejects(wrap("<UNKNOWN><![CDATA[unterminated</UNKNOWN>"), "malformed-text");
    rejects(wrap("<UNKNOWN>bad &future;</UNKNOWN>"), "malformed-text");
    rejects(wrap("<UNKNOWN attr='&broken;'/>"), "malformed-tag");
    rejects(wrap("<UNKNOWN attr='bad < value'/>"), "malformed-tag");
    rejects(wrap("<UNKNOWN attr='1'attr='2'/>"), "malformed-tag");
    rejects(wrap("<UNKNOWN / >"), "malformed-tag");
    rejects(wrap("<!-- invalid -- comment -->"), "malformed-comment");
    rejects(wrap("<!DOCTYPE EQUATOR_CURVE_PRESET>"), "unsupported-declaration");
    rejects("<?xml version='1.0' encoding='ASCII'?><EQUATOR_CURVE_PRESET/>", "invalid-encoding");
    rejects("<?xml?><EQUATOR_CURVE_PRESET/>", "malformed-instruction");
    rejects("<EQUATOR_CURVE_PRESET/><?xml version='1.0'?>", "malformed-instruction");
    const auto invalidUtf8 = std::string("<EQUATOR_CURVE_PRESET>\xC3\x28</EQUATOR_CURVE_PRESET>");
    rejects(invalidUtf8, "invalid-encoding");
    CHECK(solstice::preset::parseCurveFile(invalidUtf8).diagnostics.front().offset == std::string("<EQUATOR_CURVE_PRESET>").size());
    rejects(std::string("<EQUATOR_CURVE_PRESET>") + '\0' + "</EQUATOR_CURVE_PRESET>", "invalid-encoding");
}

TEST_CASE("curve file validates known decimal tokens and reports source offsets")
{
    for (const auto& bad : {"", "-", "1.", "NaN", "+1", "1e2", " 0", "0 "})
    {
        rejects(wrap("<NODE x='" + std::string(bad) + "' y='0'/>"), "invalid-number");
        rejects(wrap("<NODE x='0' y='" + std::string(bad) + "'/>"), "invalid-number");
        rejects(wrap("<NODE x='0' y='0' coef='" + std::string(bad) + "'/>"), "invalid-number");
    }
    const auto input = wrap("<NODE x='0' y='0'/><NODE x='0.5' y='bad'/>");
    const auto document = solstice::preset::parseCurveFile(input);
    REQUIRE_FALSE(document.valid());
    CHECK(document.diagnostics.front().offset == input.find("bad"));
    CHECK(document.nodes.size() == 1);
    CHECK_FALSE(solstice::preset::emitCurveFile(document).has_value());
}
