#include "CurveFile.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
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

std::string fixture()
{
    std::ifstream stream(std::string(SOLSTICE_SOURCE_DIR) + "/test-data/equator2-2.0.11/init-mpe.equatorpreset",
        std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string replaceCurve(std::string bytes, const std::string& name, const std::string& content)
{
    const auto parsed = solstice::preset::parse(bytes);
    REQUIRE(parsed.valid());
    const auto& curves = parsed.document->expressionCurves();
    const auto found = std::find_if(curves.begin(), curves.end(),
        [&](const auto& curve) { return curve.name == name; });
    REQUIRE(found != curves.end());
    const auto span = found->curveStateSpan;
    bytes.replace(span.start, span.end - span.start, content);
    return bytes;
}

const solstice::preset::ExpressionCurve& curve(const solstice::preset::PresetDocument& document,
    const std::string& name)
{
    const auto& curves = document.expressionCurves();
    const auto found = std::find_if(curves.begin(), curves.end(),
        [&](const auto& item) { return item.name == name; });
    REQUIRE(found != curves.end());
    return *found;
}

std::string expressionFile(const std::string& nodes, const std::string& category = "5D",
    const std::string& version = "2.0.11")
{
    return "<EQUATOR_CURVE_PRESET category='" + category + "' version='" + version + "'>" + nodes
        + "</EQUATOR_CURVE_PRESET>";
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
    REQUIRE(document.category.has_value());
    REQUIRE(document.version.has_value());
    CHECK(document.category->value == "5D");
    CHECK(document.version->value == "future");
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

TEST_CASE("expression curve file saves selected nodes and applies same-domain shapes losslessly")
{
    using namespace solstice::preset;
    const auto source = replaceCurve(fixture(), "STRIKE0",
        "<CURVE_STATE>\r\n"
        "      <NODE x=\"0.00\" y=\"0.25\" coef=\"-0.500\"/>\r\n"
        "      <NODE x=\"0.50\" y=\"0.75\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.00\" y=\"1.00\"/>\r\n"
        "    </CURVE_STATE>");
    const auto parsed = parse(source);
    REQUIRE(parsed.valid());
    const auto saved = emitExpressionCurveFile(*parsed.document, "STRIKE0");
    REQUIRE(saved.has_value());
    const auto file = parseCurveFile(*saved);
    REQUIRE(file.valid());
    CHECK(file.category->value == "5D");
    CHECK(file.version->value == "2.0.11");
    CHECK(saved->find("uuid=\"") != std::string::npos);
    REQUIRE(file.nodes.size() == 3);
    CHECK(file.nodes[0].x.value == "0.00");
    CHECK(file.nodes[0].coef->value == "-0.500");
    CHECK_FALSE(file.nodes[2].coef.has_value());
    CHECK(emitCurveFile(file) == saved);

    const auto base = parse(fixture());
    REQUIRE(base.valid());
    const auto planned = planExpressionCurveFileApply(*base.document, "PRESS0", file);
    REQUIRE(planned.valid());
    const auto changed = apply(*base.document, planned.plan);
    REQUIRE(changed.valid());
    CHECK(*changed.document->bytes() == replaceCurve(fixture(), "PRESS0",
        "<CURVE_STATE>\r\n"
        "      <NODE x=\"0.00\" y=\"0.25\" coef=\"-0.500\"/>\r\n"
        "      <NODE x=\"0.50\" y=\"0.75\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.00\" y=\"1.00\"/>\r\n"
        "    </CURVE_STATE>"));
    CHECK(curve(*changed.document, "STRIKE0").points.empty());
    const auto repeated = planExpressionCurveFileApply(*changed.document, "PRESS0", file);
    REQUIRE(repeated.valid());
    CHECK(repeated.plan.edits.empty());
    CHECK(*apply(*changed.document, repeated.plan).document->bytes() == *changed.document->bytes());

    const auto glide = parse(replaceCurve(fixture(), "GLIDE0", "<CURVE_STATE>\r\n"
        "      <NODE x=\"-1.0\" y=\"-0.5\" coef=\"0.25\"/>\r\n"
        "      <NODE x=\"0.0\" y=\"0.5\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
        "    </CURVE_STATE>"));
    REQUIRE(glide.valid());
    const auto glideFile = emitExpressionCurveFile(*glide.document, "GLIDE0");
    REQUIRE(glideFile.has_value());
    const auto glidePlan = planExpressionCurveFileApply(*glide.document, "GLIDE0", parseCurveFile(*glideFile));
    REQUIRE(glidePlan.valid());
    CHECK(glidePlan.plan.edits.empty());
    const auto nonnegative = parseCurveFile(expressionFile(
        "<NODE x='0' y='0.25'/><NODE x='1' y='0.75'/>"));
    CHECK_FALSE(planExpressionCurveFileApply(*base.document, "GLIDE0", nonnegative).valid());
    const auto knownGlide = planExpressionCurveFileApply(*base.document, "GLIDE0", nonnegative, "GLIDE0");
    REQUIRE(knownGlide.valid());
    CHECK(apply(*base.document, knownGlide.plan).valid());
    const auto slidePlan = planExpressionCurveFileApply(*base.document, "SLIDE0", parseCurveFile(*glideFile));
    REQUIRE(slidePlan.valid());
    CHECK(apply(*base.document, slidePlan.plan).valid());
}

TEST_CASE("expression curve file applies only the measured Strike to Glide mapping")
{
    using namespace solstice::preset;
    const auto parsed = parse(fixture());
    REQUIRE(parsed.valid());
    const auto file = parseCurveFile(expressionFile(
        "<NODE x='0' y='0' coef='-0.375'/><NODE x='1' y='1'/>"));
    REQUIRE(file.valid());
    const auto plan = planExpressionCurveFileApply(*parsed.document, "GLIDE0", file);
    REQUIRE(plan.valid());
    const auto changed = apply(*parsed.document, plan.plan);
    REQUIRE(changed.valid());
    const auto& points = curve(*changed.document, "GLIDE0").points;
    REQUIRE(points.size() == 3);
    CHECK(points[0].x.value == "-1.0");
    CHECK(points[0].y.value == "-1.0");
    CHECK(points[0].coef->value == "-0.375");
    CHECK(points[1].x.value == "0.0");
    CHECK(points[1].y.value == "0.0");
    CHECK(points[1].coef->value == "0.0");
    CHECK(points[2].x.value == "1.0");
    CHECK(points[2].y.value == "1.0");
    CHECK_FALSE(points[2].coef.has_value());
    CHECK(curve(*changed.document, "STRIKE0").points.empty());
    CHECK(planExpressionCurveFileApply(*changed.document, "GLIDE0", file).plan.edits.empty());
    CHECK(planExpressionCurveFileApply(*changed.document, "GLIDE0", file, "STRIKE0").plan.edits.empty());

    const auto empty = parse(replaceCurve(fixture(), "GLIDE0", "<CURVE_STATE/>"));
    REQUIRE(empty.valid());
    const auto expanded = apply(*empty.document, planExpressionCurveFileApply(*empty.document, "GLIDE0", file).plan);
    REQUIRE(expanded.valid());
    CHECK(curve(*expanded.document, "GLIDE0").points.size() == 3);

    for (const auto& nodes : {
        "<NODE x='0' y='0'/><NODE x='1' y='1'/>",
        "<NODE x='0' y='0' coef='0'/><NODE x='1' y='1'/>",
        "<NODE x='0' y='0.25' coef='0.5'/><NODE x='1' y='1'/>",
        "<NODE x='0' y='0' coef='0.5'/><NODE x='1' y='1' coef='0'/>",
        "<NODE x='0' y='0' coef='0.5'/><NODE x='0.5' y='0.5'/><NODE x='1' y='1'/>"})
    {
        const auto invalid = planExpressionCurveFileApply(*parsed.document, "GLIDE0",
            parseCurveFile(expressionFile(nodes)));
        CHECK_FALSE(invalid.valid());
        CHECK(invalid.plan.edits.empty());
        CHECK(*parsed.document->bytes() == fixture());
    }
    const auto bipolar = parseCurveFile(expressionFile(
        "<NODE x='-1' y='-1'/><NODE x='1' y='1'/>"));
    CHECK_FALSE(planExpressionCurveFileApply(*parsed.document, "STRIKE0", bipolar).valid());
    CHECK_FALSE(planExpressionCurveFileApply(*parsed.document, "SLIDE1", file).valid());
    CHECK_FALSE(planExpressionCurveFileApply(*parsed.document, "GLIDE0", file, "PRESS0").valid());
}

TEST_CASE("expression curve file separates stored Slide domain from selected mode")
{
    using namespace solstice::preset;
    const auto base = parse(fixture());
    REQUIRE(base.valid());
    const auto mode = planParamValue(*base.document, "Slide Absolute To Relative Mode Enabled", "0.0");
    REQUIRE(mode.valid());
    const auto absolute = apply(*base.document, mode.plan);
    REQUIRE(absolute.valid());
    const auto& stored = curve(*absolute.document, "SLIDE0").points;
    REQUIRE(stored.size() == 3);
    CHECK(stored[0].x.value == "-1.0");
    CHECK(stored[1].x.value == "0.0");
    CHECK(stored[2].x.value == "1.0");

    const auto saved = emitExpressionCurveFile(*absolute.document, "SLIDE0");
    REQUIRE(saved.has_value());
    const auto savedFile = parseCurveFile(*saved);
    REQUIRE(savedFile.valid());
    REQUIRE(savedFile.nodes.size() == 3);
    CHECK(savedFile.nodes[0].x.value == "-1.0");
    CHECK(savedFile.nodes[0].y.value == "-1.0");
    CHECK(savedFile.nodes[1].x.value == "0.0");
    CHECK(savedFile.nodes[1].y.value == "0.0");
    CHECK(savedFile.nodes[2].x.value == "1.0");
    CHECK(savedFile.nodes[2].y.value == "1.0");

    const auto incoming = parseCurveFile(expressionFile(
        "<NODE x='0' y='0'/><NODE x='1' y='1'/>"));
    REQUIRE(incoming.valid());
    const auto plan = planExpressionCurveFileApply(*absolute.document, "SLIDE0", incoming);
    REQUIRE(plan.valid());
    const auto changed = apply(*absolute.document, plan.plan);
    REQUIRE(changed.valid());
    const auto& result = curve(*changed.document, "SLIDE0").points;
    REQUIRE(result.size() == 2);
    CHECK(result[0].x.value == "0.0");
    CHECK(result[0].y.value == "0.0");
    CHECK(result[1].x.value == "1.0");
    CHECK(result[1].y.value == "1.0");
    CHECK(*changed.document->bytes() == replaceCurve(*absolute.document->bytes(), "SLIDE0",
        "<CURVE_STATE>\r\n"
        "      <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\r\n"
        "      <NODE x=\"1.0\" y=\"1.0\"/>\r\n"
        "    </CURVE_STATE>"));
    CHECK(planExpressionCurveFileApply(*changed.document, "SLIDE0", incoming).plan.edits.empty());
    const auto wrongMode = planExpressionCurveFileApply(*absolute.document, "SLIDE0", savedFile);
    CHECK_FALSE(wrongMode.valid());
    CHECK(wrongMode.plan.edits.empty());

    const auto relativeMode = planParamValue(*changed.document, "Slide Absolute To Relative Mode Enabled", "1.0");
    REQUIRE(relativeMode.valid());
    const auto relative = apply(*changed.document, relativeMode.plan);
    REQUIRE(relative.valid());
    const auto absoluteExport = emitExpressionCurveFile(*relative.document, "SLIDE0");
    REQUIRE(absoluteExport.has_value());
    const auto absoluteFile = parseCurveFile(*absoluteExport);
    REQUIRE(absoluteFile.valid());
    REQUIRE(absoluteFile.nodes.size() == 2);
    CHECK(absoluteFile.nodes[0].x.value == "0.0");
    const auto relativeImport = planExpressionCurveFileApply(*relative.document, "SLIDE0", savedFile);
    REQUIRE(relativeImport.valid());
    const auto restored = apply(*relative.document, relativeImport.plan);
    REQUIRE(restored.valid());
    CHECK(curve(*restored.document, "SLIDE0").points[0].x.value == "-1.0");
    CHECK_FALSE(planExpressionCurveFileApply(*relative.document, "SLIDE0", absoluteFile).valid());
}

TEST_CASE("expression curve file rejects invalid shapes metadata and unsafe targets atomically")
{
    using namespace solstice::preset;
    const auto parsed = parse(fixture());
    REQUIRE(parsed.valid());
    const auto valid = parseCurveFile(expressionFile("<NODE x='0' y='0'/><NODE x='1' y='1'/>"));
    for (const auto& input : {
        expressionFile("<NODE x='0' y='0'/><NODE x='1' y='1'/>", "Transfer Curve"),
        expressionFile("<NODE x='0' y='0'/><NODE x='1' y='1'/>", "5D", "future"),
        wrap("<NODE x='0' y='0'/><NODE x='1' y='1'/>"),
        expressionFile(""),
        expressionFile("<NODE x='0' y='0'/>"),
        expressionFile("<NODE x='0' y='0'/><NODE x='0.5' y='1.1'/><NODE x='1' y='1'/>"),
        expressionFile("<NODE x='0.5' y='0'/><NODE x='0.4' y='1'/>"),
        expressionFile("<NODE x='0' y='0' coef='2'/><NODE x='1' y='1'/>"),
        expressionFile("<NODE x='0' y='0'/><NODE x='bad' y='1'/>")})
    {
        const auto plan = planExpressionCurveFileApply(*parsed.document, "STRIKE0", parseCurveFile(input));
        CHECK_FALSE(plan.valid());
        CHECK(plan.plan.edits.empty());
        CHECK(*parsed.document->bytes() == fixture());
    }
    CHECK_FALSE(planExpressionCurveFileApply(*parsed.document, "STRIKE4", valid).valid());
    CHECK_FALSE(planExpressionCurveFileApply(*parsed.document, "UNKNOWN0", valid).valid());
    const auto unknown = parse(replaceCurve(fixture(), "STRIKE0",
        "<CURVE_STATE>\r\n      <NODE x=\"0\" y=\"0\"/><FUTURE/>\r\n"
        "      <NODE x=\"1\" y=\"1\"/>\r\n    </CURVE_STATE>"));
    REQUIRE(unknown.valid());
    const auto blocked = planExpressionCurveFileApply(*unknown.document, "STRIKE0", valid);
    CHECK_FALSE(blocked.valid());
    CHECK(blocked.plan.edits.empty());
    CHECK_FALSE(emitExpressionCurveFile(*unknown.document, "STRIKE0").has_value());
    const auto changed = apply(*parsed.document, planExpressionCurveFileApply(*parsed.document, "STRIKE0", valid).plan);
    REQUIRE(changed.valid());
    CHECK(curve(*changed.document, "STRIKE0").points.size() == 2);
    CHECK(planExpressionCurveFileApply(*changed.document, "STRIKE0", valid).plan.edits.empty());
}
