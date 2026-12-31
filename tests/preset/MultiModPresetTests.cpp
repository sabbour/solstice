#include "Preset.h"

#include <doctest/doctest.h>

#include <string>

namespace
{

std::string fixture()
{
    std::string bytes = "\xEF\xBB\xBF<?xml version='1.0' encoding='UTF-8'?>\r\n"
        "<!----><MULTI_MOD_PRESET version='synthetic' uuid='synthetic-uuid' snapMode='opaque' "
        "drawMode='future' gridSize='8' future='A &amp; B &gt; C'>\r\n";
    const char* ids[] = {"Mode", "Trigger", "Release", "Level", "BPM Sync", "Polarity",
        "Frequency", "Loop Start", "Loop End", "Sustain"};
    for (const auto* id : ids)
    {
        bytes += "  <PARAM id='";
        bytes += id;
        bytes += "' pKind='opaque-kind' pSubIndex='opaque-index' value='0.125' future='keep'/>\r\n";
    }
    bytes += "  <Future flag='preserve'><PARAM broken='opaque'/><Inner>café &#x41; &#65;</Inner></Future>\r\n"
        "  <CURVE_STATE future='preserve'>\r\n"
        "    <NODE x='0.0' y='0.0' coef='0.0' future='keep'/>\r\n"
        "    <NODE x='0.5' y='1.0' coef='-0.5'/>\r\n"
        "    <NODE x='0.5' y='0.25'/>\r\n"
        "    <NODE x='1.0' y='0.0'/>\r\n"
        "  </CURVE_STATE>\r\n</MULTI_MOD_PRESET>\r\n";
    return bytes;
}

std::string replace(std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find(before);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, before.size(), after);
    return text;
}

bool diagnostic(const solstice::preset::MultiModPreset& document, const std::string& code)
{
    return !document.diagnostics.empty() && document.diagnostics.front().code == code;
}

std::string settingsFixture(const std::string& version, int firstKind)
{
    const char* ids[] = {"Mode", "Trigger Enabled", "Release Enabled", "Level", "BPM Sync Enabled",
        "Polarity", "Frequency", "Loop Start Position", "Loop End Position", "Sustain Position"};
    const char* values[] = {"2", "1", "0", "0.75", "0", "1", "0.4999999701976776", "0.125", "0.875", "0.625"};
    std::string bytes = "<MULTI_MOD_PRESET uuid='synthetic' version='" + version + "'>";
    for (int i = 9; i >= 0; --i)
    {
        bytes += "<PARAM id='" + std::string(ids[i]) + "' pKind='" + std::to_string(firstKind + i)
            + "' pSubIndex='0' value='" + values[i] + "'/>";
    }
    return bytes + "<CURVE_STATE><NODE x='0' y='1'/><NODE x='1' y='0'/></CURVE_STATE></MULTI_MOD_PRESET>";
}

} // namespace

TEST_CASE("standalone Multi-mod loads both layouts, preserves unknown bytes and resizes one curve")
{
    using namespace solstice::preset;
    const auto original = replace(emitInitMpe("0123456789abcdef0123456789abcdef"),
        "<MM_INSTANCE2>", "<MM_INSTANCE2 future=\"keep\">");
    const auto source = parse(original);
    REQUIRE(source.valid());
    for (const auto& input : {settingsFixture("2.0.9", 210), settingsFixture("2.0.11", 216)})
    {
        const auto file = parseMultiModPreset(replace(input, "x='1' y='0'",
            "x='0.25' y='0.8' coef='-0.125'/><NODE x='0.25' y='1e-2'/><NODE x='1' y='0'"));
        const auto load = planMultiModLoad(*source.document, 2, file);
        REQUIRE(load.valid());
        const auto result = apply(*source.document, load.plan);
        REQUIRE(result.valid());
        const auto& bytes = *result.document->bytes();
        CHECK(bytes.find("<MM_INSTANCE2 future=\"keep\">") != std::string::npos);
        CHECK(bytes.substr(0, bytes.find("Multi-mod 2 Mode")) == original.substr(0, original.find("Multi-mod 2 Mode")));
        CHECK(bytes.substr(bytes.find("</MM_INSTANCE2>")) == original.substr(original.find("</MM_INSTANCE2>")));
        const auto saved = exportMultiModPreset(*result.document, 2);
        REQUIRE(saved);
        const auto parsed = parseMultiModPreset(*saved);
        REQUIRE(parsed.valid());
        REQUIRE(parsed.curve);
        REQUIRE(parsed.curve->points.size() == 4);
        CHECK(parsed.curve->points[1].coef->value == "-0.125");
        CHECK(parsed.curve->points[2].y.value == "0.01");
        REQUIRE(parsed.version->value == "2.0.11");
        CHECK(parsed.parameters.front().pKind.value == "216");
        CHECK(parsed.parameters.back().pKind.value == "225");
        const auto repeated = planMultiModLoad(*result.document, 2, parsed);
        REQUIRE(repeated.valid());
        CHECK(repeated.plan.edits.empty());
        const auto shrink = planMultiModLoad(*result.document, 2, parseMultiModPreset(input));
        REQUIRE(shrink.valid());
        const auto smaller = apply(*result.document, shrink.plan);
        REQUIRE(smaller.valid());
        CHECK(smaller.document->multiModCurves()[1].points.size() == 2);
    }
}

TEST_CASE("standalone Multi-mod rejects bad settings, oversized shapes and destructive node removal")
{
    using namespace solstice::preset;
    const auto original = emitInitMpe("0123456789abcdef0123456789abcdef");
    const auto source = parse(original);
    REQUIRE(source.valid());
    const auto input = settingsFixture("2.0.11", 216);
    std::string excess;
    for (int i = 0; i < 127; ++i)
        excess += "<NODE x='0.5' y='0'/>";
    for (const auto& invalid : {replace(input, "pKind='216'", "pKind='210'"),
             replace(input, "value='0.125'", "value='1'"), replace(input, "value='0.625'", "value='1.5'"),
             replace(input, "<NODE x='1'", excess + "<NODE x='1'")})
    {
        const auto plan = planMultiModLoad(*source.document, 1, parseMultiModPreset(invalid));
        CHECK_FALSE(plan.valid());
        CHECK(plan.plan.edits.empty());
    }
    const auto marked = parse(replace(original, "<NODE x=\"0.5\" y=\"1.0\" coef=\"0.0\"/>",
        "<NODE x=\"0.5\" y=\"1.0\" coef=\"0.0\" extra=\"keep\"/>"));
    REQUIRE(marked.valid());
    CHECK_FALSE(planMultiModLoad(*marked.document, 1, parseMultiModPreset(input)).valid());
    CHECK_FALSE(exportMultiModPreset(*source.document, 0));
}

TEST_CASE("standalone Multi-mod decodes both kind layouts in any parameter order")
{
    for (const auto& bytes : {settingsFixture("2.0.7", 210), settingsFixture("2.0.9", 210),
             settingsFixture("2.0.10", 216), settingsFixture("2.0.11", 216)})
    {
        const auto document = solstice::preset::parseMultiModPreset(bytes);
        const auto settings = solstice::preset::decodeMultiModSettings(document);
        REQUIRE(settings);
        CHECK(settings->mode == 2);
        CHECK(settings->triggerEnabled);
        CHECK_FALSE(settings->releaseEnabled);
        CHECK(settings->level == 0.75);
        CHECK_FALSE(settings->bpmSyncEnabled);
        CHECK(settings->bipolar);
        CHECK(settings->frequency == 0.4999999701976776);
        CHECK(settings->loopStartPosition == 0.125);
        CHECK(settings->loopEndPosition == 0.875);
        CHECK(settings->sustainPosition == 0.625);
        CHECK(solstice::preset::emitMultiModPreset(document) == bytes);
    }

    auto encoded = replace(settingsFixture("2.0.11", 216), "id='Mode'", "id='M&#111;de'");
    encoded = replace(encoded, "pKind='216'", "pKind='21&#54;'");
    encoded = replace(encoded, "pSubIndex='0'", "pSubIndex='&#48;'");
    encoded = replace(encoded, "value='2'", "value='&#50;'");
    const auto settings = solstice::preset::decodeMultiModSettings(solstice::preset::parseMultiModPreset(encoded));
    REQUIRE(settings);
    CHECK(settings->mode == 2);
}

TEST_CASE("standalone Multi-mod keeps unsupported settings opaque without partial decoding")
{
    const auto bytes = settingsFixture("2.0.11", 216);
    const auto opaque = [](const std::string& input) {
        const auto document = solstice::preset::parseMultiModPreset(input);
        REQUIRE(document.valid());
        CHECK_FALSE(solstice::preset::decodeMultiModSettings(document));
        CHECK(solstice::preset::emitMultiModPreset(document) == input);
    };
    opaque(settingsFixture("2.0.8", 210));
    opaque(settingsFixture("2.0.9", 216));
    opaque(replace(bytes, "pKind='216'", "pKind='210'"));
    opaque(replace(bytes, "pSubIndex='0'", "pSubIndex='1'"));
    opaque(replace(bytes, "id='Level'", "id='Future'"));
    opaque(replace(bytes, "<CURVE_STATE>", "<PARAM id='Extra' pKind='226' pSubIndex='0' value='0'/><CURVE_STATE>"));
    opaque(replace(bytes, "value='2'", "value='5'"));
    opaque(replace(bytes, "value='1'", "value='0.5'"));
    opaque(replace(bytes, "value='0.75'", "value='1.01'"));
    opaque(replace(bytes, "value='0.125'", "value='-0.1'"));
    CHECK_FALSE(solstice::preset::decodeMultiModSettings(solstice::preset::parseMultiModPreset(bytes + "bad")));
}

TEST_CASE("standalone Multi-mod parses and emits exact synthetic bytes")
{
    const auto bytes = fixture();
    const auto document = solstice::preset::parseMultiModPreset(bytes);
    REQUIRE(document.valid());
    CHECK(document.bytes == bytes);
    REQUIRE(document.root);
    CHECK(document.root->start == bytes.find("<MULTI_MOD_PRESET"));
    CHECK(document.root->end == bytes.find("</MULTI_MOD_PRESET>") + 19);
    REQUIRE(document.uuid);
    REQUIRE(document.version);
    CHECK(document.uuid->value == "synthetic-uuid");
    CHECK(document.version->value == "synthetic");
    REQUIRE(document.snapMode);
    REQUIRE(document.drawMode);
    REQUIRE(document.gridSize);
    CHECK(document.snapMode->value == "opaque");
    CHECK(document.drawMode->value == "future");
    CHECK(document.gridSize->value == "8");
    REQUIRE(document.parameters.size() == 10);
    CHECK(document.parameters[0].id.value == "Mode");
    CHECK(document.parameters[9].id.value == "Sustain");
    CHECK(document.parameters[0].pKind.value == "opaque-kind");
    CHECK(document.parameters[0].pSubIndex.value == "opaque-index");
    CHECK(document.parameters[0].value.value == "0.125");
    CHECK(bytes.substr(document.parameters[0].value.valueSpan.start, 5) == "0.125");
    REQUIRE(document.curve);
    REQUIRE(document.curve->points.size() == 4);
    REQUIRE(document.curve->points[1].coef);
    CHECK(document.curve->points[1].coef->value == "-0.5");
    CHECK_FALSE(document.curve->points[2].coef);
    CHECK(document.curve->points[1].x.value == document.curve->points[2].x.value);
    const auto emitted = solstice::preset::emitMultiModPreset(document);
    REQUIRE(emitted);
    CHECK(*emitted == bytes);
    const auto again = solstice::preset::parseMultiModPreset(*emitted);
    REQUIRE(again.valid());
    CHECK(again.bytes == bytes);
}

TEST_CASE("standalone Multi-mod keeps unknown records and optional attributes opaque")
{
    auto bytes = fixture();
    bytes = replace(bytes, " snapMode='opaque' drawMode='future' gridSize='8'", "");
    bytes = replace(bytes, "<CURVE_STATE future='preserve'>",
        "<CURVE_STATE snapMode='curve' drawMode='future' gridSize='9' future='preserve'>");
    bytes = replace(bytes, "<Future flag='preserve'>",
        "<PARAM id='Future' pKind='new' pSubIndex='new' value='-2e-3' unknown='keep'/>\r\n  <Future flag='preserve'>");
    bytes = replace(bytes, "<NODE x='1.0' y='0.0'/>", "<NODE x='1.0' y='0.0'></NODE>");
    bytes = replace(bytes, "<Inner>café &#x41; &#65;</Inner>", "<Inner><![CDATA[café < &]]> &#x41; &#65;</Inner>");
    bytes = replace(bytes, "value='0.125' future='keep'/>", "value='0.125' future='keep'></PARAM>");
    bytes = replace(bytes, "<!---->", "<!----><?xml-stylesheet opaque='keep'?>");
    const auto document = solstice::preset::parseMultiModPreset(bytes);
    REQUIRE(document.valid());
    CHECK_FALSE(document.snapMode);
    REQUIRE(document.curve);
    REQUIRE(document.curve->snapMode);
    REQUIRE(document.curve->drawMode);
    REQUIRE(document.curve->gridSize);
    CHECK(document.curve->snapMode->value == "curve");
    CHECK(document.curve->drawMode->value == "future");
    CHECK(document.curve->gridSize->value == "9");
    REQUIRE(document.parameters.size() == 11);
    CHECK(document.parameters[10].value.value == "-2e-3");
    CHECK(solstice::preset::emitMultiModPreset(document) == bytes);

    const auto missing = solstice::preset::parseMultiModPreset(
        replace(bytes, " snapMode='curve' drawMode='future' gridSize='9'", ""));
    REQUIRE(missing.valid());
    CHECK_FALSE(missing.curve->snapMode);
    CHECK_FALSE(missing.curve->drawMode);
    CHECK_FALSE(missing.curve->gridSize);

    const auto noBom = solstice::preset::parseMultiModPreset(bytes.substr(3));
    REQUIRE(noBom.valid());
    CHECK(solstice::preset::emitMultiModPreset(noBom) == bytes.substr(3));
}

TEST_CASE("standalone Multi-mod validates complete XML declarations and preserves unknown instructions")
{
    const auto bytes = fixture();
    const std::string original = "<?xml version='1.0' encoding='UTF-8'?>";
    const auto parse = [&](const std::string& declaration) {
        return solstice::preset::parseMultiModPreset(replace(bytes, original, declaration));
    };
    const char* valid[] = {
        "<?xml version='1.0'?>",
        "<?xml version=\"1.0\" encoding=\"utf-8\" standalone=\"yes\"?>",
        "<?xml version='1.1' standalone='no' ?>",
        "<?xml-stylesheet bogus?>",
        "<?future arbitrary content < & unquoted ?>",
    };
    for (const auto* declaration : valid)
    {
        const auto input = replace(bytes, original, declaration);
        const auto document = parse(declaration);
        REQUIRE(document.valid());
        CHECK(solstice::preset::emitMultiModPreset(document) == input);
    }
    const char* invalid[] = {
        "<?xml version='1.0' bogus?>",
        "<?xml version='1.0' encoding=bogus?>",
        "<?xml version='1.0' encoding='UTF-8' bogus?>",
        "<?xml version='1.0' encoding='UTF-8' standalone='yes' bogus?>",
        "<?xml version='1.0' encoding='UTF-8' encoding='UTF-8'?>",
        "<?xml version='1.0' standalone='no' encoding='UTF-8'?>",
        "<?xml version='1.0' standalone='YES'?>",
        "<?xml version='1.0' standalone=''?>",
        "<?xml version='1.0' encoding=''?>",
        "<?xml version='1.0' encoding='UTF 8'?>",
        "<?xml version='1.0' encoding='UTF-16'?>",
        "<?xml version='1.0' encoding='utf-16le'?>",
        "<?xml version='1.0' encoding='ISO-8859-1'?>",
        "<?xml version='1.0' encoding='future-8'?>",
        "<?xml version='1.0' encoding='&amp;'?>",
        "<?xml version='1.0' version='1.0'?>",
        "<?xml version='1.0'encoding='UTF-8'?>",
        "<?xml version='1.0' trailing='unknown'?>",
        "<?xml version='1.0' /?>",
        "<?xml version='1.0' >?>",
        "<?xml version='1.0' ?><?xml version='1.0'?>",
    };
    for (const auto* declaration : invalid)
    {
        const auto input = replace(bytes, original, declaration);
        const auto document = parse(declaration);
        CHECK_FALSE(document.valid());
        CHECK(diagnostic(document, "malformed-tag"));
        CHECK(document.bytes == input);
        CHECK_FALSE(solstice::preset::emitMultiModPreset(document));
    }
    const auto late = solstice::preset::parseMultiModPreset(
        replace(bytes, "<!---->", "<!----><?xml version='1.0'?>"));
    CHECK_FALSE(late.valid());
    CHECK(diagnostic(late, "malformed-tag"));
    const auto leading = solstice::preset::parseMultiModPreset(
        replace(bytes, original, " " + original));
    CHECK_FALSE(leading.valid());
    CHECK(diagnostic(leading, "malformed-tag"));
}

TEST_CASE("standalone Multi-mod decodes numeric entities without changing spans or bytes")
{
    auto bytes = fixture();
    bytes = replace(bytes, "value='0.125'", "value='&#48;&#x2e;&#49;&#50;&#53;'");
    bytes = replace(bytes, "x='0.5' y='1.0' coef='-0.5'",
        "x='&#x30;&#46;&#53;' y='&#49;' coef='&#45;&#x30;&#46;&#53;'");
    bytes = replace(bytes, "x='0.5' y='0.25'", "x='&#48;&#x2E;&#53;' y='0.25'");
    bytes = replace(bytes, "x='1.0' y='0.0'", "x='&#49;' y='0.0'");
    const auto document = solstice::preset::parseMultiModPreset(bytes);
    REQUIRE(document.valid());
    REQUIRE(document.parameters.size() == 10);
    const auto& value = document.parameters[0].value;
    CHECK(value.value == "&#48;&#x2e;&#49;&#50;&#53;");
    CHECK(value.valueSpan.start == bytes.find("&#48;&#x2e;&#49;&#50;&#53;"));
    CHECK(bytes.substr(value.valueSpan.start, value.valueSpan.end - value.valueSpan.start) == value.value);
    REQUIRE(document.curve);
    REQUIRE(document.curve->points.size() == 4);
    CHECK(document.curve->points[1].x.value == "&#x30;&#46;&#53;");
    CHECK(document.curve->points[1].y.value == "&#49;");
    REQUIRE(document.curve->points[1].coef);
    CHECK(document.curve->points[1].coef->value == "&#45;&#x30;&#46;&#53;");
    CHECK(solstice::preset::emitMultiModPreset(document) == bytes);

    for (const auto* invalid : {"&amp;", "&#x20;", "&#x2B;", "&#0;"})
    {
        const auto input = replace(bytes, "&#48;&#x2e;&#49;&#50;&#53;", invalid);
        const auto parsed = solstice::preset::parseMultiModPreset(input);
        CHECK_FALSE(parsed.valid());
        CHECK(diagnostic(parsed, std::string(invalid) == "&#0;" ? "malformed-tag" : "invalid-number"));
        CHECK(parsed.bytes == input);
        CHECK_FALSE(solstice::preset::emitMultiModPreset(parsed));
    }
}

TEST_CASE("standalone Multi-mod compares decoded parameter identities")
{
    const auto bytes = fixture();
    const auto duplicate = [&](const std::string& input, const std::string& secondId) {
        const auto document = solstice::preset::parseMultiModPreset(input);
        CHECK_FALSE(document.valid());
        CHECK(diagnostic(document, "duplicate-param"));
        REQUIRE_FALSE(document.diagnostics.empty());
        CHECK(document.diagnostics.front().offset == input.find(secondId) + 4);
        CHECK(document.bytes == input);
        CHECK_FALSE(solstice::preset::emitMultiModPreset(document));
    };
    duplicate(replace(replace(bytes, "id='Mode'", "id='M&#111;de'"),
        "id='Trigger'", "id='Mo&#x64;e'"), "id='Mo&#x64;e'");
    duplicate(replace(replace(bytes, "id='Mode'", "id='A&amp;B'"),
        "id='Trigger'", "id='A&#38;B'"), "id='A&#38;B'");
    duplicate(replace(replace(bytes, "id='Mode'", "id='caf\u00E9'"),
        "id='Trigger'", "id='caf&#xE9;'"), "id='caf&#xE9;'");
    duplicate(replace(replace(bytes, "id='Mode'", "id='A B'"),
        "id='Trigger'", "id='A&#32;B'"), "id='A&#32;B'");
    duplicate(replace(replace(bytes, "id='Mode'", "id='A\tB'"),
        "id='Trigger'", "id='A&#32;B'"), "id='A&#32;B'");
    auto fields = replace(bytes, "id='Trigger'", "id='M&#111;de'");
    fields = replace(fields, "<PARAM id='M&#111;de' pKind='opaque-kind' pSubIndex='opaque-index'",
        "<PARAM id='M&#111;de' pKind='opaque&#45;kind' pSubIndex='opaque&#45;index'");
    duplicate(fields, "id='M&#111;de'");

    auto distinct = replace(bytes, "id='Trigger'", "id='M&#111;de'");
    distinct = replace(distinct, "<PARAM id='M&#111;de' pKind='opaque-kind'",
        "<PARAM id='M&#111;de' pKind='other'");
    const auto distinctDocument = solstice::preset::parseMultiModPreset(distinct);
    REQUIRE(distinctDocument.valid());
    CHECK(distinctDocument.parameters[1].id.value == "M&#111;de");
    CHECK(solstice::preset::emitMultiModPreset(distinctDocument) == distinct);
}

TEST_CASE("standalone Multi-mod accepts only XML name characters at each position")
{
    const auto bytes = fixture();
    const auto valid = replace(bytes, "<Future flag='preserve'>",
        "<\xC3\x80\xC2\xB7\xCC\x81 A\xC2\xB7\xCC\x81='keep'/><Future flag='preserve'>");
    const auto parsed = solstice::preset::parseMultiModPreset(valid);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::emitMultiModPreset(parsed) == valid);
    const char* invalid[] = {
        "<\xC2\xB7""bad/>",
        "<A \xC2\xB7""bad='keep'/>",
        "<\xCC\x81""bad/>",
        "<?\xC2\xB7""bad?>",
    };
    for (const auto* tag : invalid)
    {
        const auto input = replace(bytes, "<!---->", tag);
        const auto document = solstice::preset::parseMultiModPreset(input);
        CHECK_FALSE(document.valid());
        CHECK(diagnostic(document, "malformed-tag"));
        CHECK(document.bytes == input);
    }
}

TEST_CASE("standalone Multi-mod rejects malformed input without emitting it")
{
    const auto bytes = fixture();
    const auto invalid = [&](std::string input, const std::string& code) {
        const auto parsed = solstice::preset::parseMultiModPreset(input);
        CHECK_FALSE(parsed.valid());
        CHECK(diagnostic(parsed, code));
        CHECK(parsed.bytes == input);
        CHECK_FALSE(solstice::preset::emitMultiModPreset(parsed));
    };
    invalid(replace(bytes, "MULTI_MOD_PRESET", "EQUATOR_PRESET"), "invalid-root");
    invalid(replace(bytes, " uuid='synthetic-uuid'", ""), "missing-attribute");
    invalid(replace(bytes, " version='synthetic'", ""), "missing-attribute");
    invalid(replace(bytes, " pKind='opaque-kind'", ""), "missing-attribute");
    invalid(replace(bytes, " pSubIndex='opaque-index'", ""), "missing-attribute");
    invalid(replace(bytes, " value='0.125'", ""), "missing-attribute");
    invalid(replace(bytes, "value='0.125'", "value='NaN'"), "invalid-number");
    invalid(replace(bytes, "value='0.125'", "value='1e99999'"), "invalid-number");
    invalid(replace(bytes, "pKind='opaque-kind'", "pKind='opaque-kind' pKind='again'"), "malformed-tag");
    invalid(replace(bytes, "id='Mode'", "id='Trigger'"), "duplicate-param");
    invalid(replace(bytes, "  <PARAM id='Mode' pKind='opaque-kind' pSubIndex='opaque-index' value='0.125' future='keep'/>\r\n", ""),
        "invalid-param-count");
    invalid(replace(bytes, "<CURVE_STATE future='preserve'>", "<WRONG future='preserve'>"), "unbalanced-tag");
    invalid(replace(replace(bytes, "<CURVE_STATE future='preserve'>", "<WRONG future='preserve'>"),
        "</CURVE_STATE>", "</WRONG>"), "missing-curve");
    invalid(replace(bytes, "</CURVE_STATE>", "</CURVE_STATE><CURVE_STATE/>"), "duplicate-curve");
    invalid(replace(bytes, "<NODE x='0.5' y='1.0' coef='-0.5'/>\r\n    <NODE x='0.5' y='0.25'/>\r\n    <NODE x='1.0' y='0.0'/>", ""),
        "invalid-multi-mod-node");
    invalid(replace(bytes, "x='0.5' y='1.0'", "x='0.5'"), "missing-attribute");
    invalid(replace(bytes, "y='1.0'", "y='1.1'"), "invalid-multi-mod-node");
    invalid(replace(bytes, "coef='-0.5'", "coef='-1.1'"), "invalid-multi-mod-node");
    invalid(replace(bytes, "x='0.5' y='0.25'", "x='0.25' y='0.25'"), "invalid-multi-mod-node");
    invalid(replace(bytes, "x='0.5' y='0.25'", "x='broken' y='0.25'"), "invalid-number");
    invalid(replace(bytes, "coef='-0.5'", "coef=''"), "invalid-number");
    invalid(replace(bytes, "</MULTI_MOD_PRESET>", ""), "unclosed-tag");
    invalid(replace(bytes, "future='keep'", "future='&missing;'"), "malformed-tag");
    invalid(replace(bytes, "future='keep'", "future='bad<value'"), "malformed-tag");
    invalid(bytes + "garbage", "invalid-root");
    invalid(replace(bytes, "café", std::string("caf") + static_cast<char>(0xFF)), "invalid-utf8");
    invalid(replace(bytes, "<!---->", "<!-- bad -- comment -->"), "malformed-tag");
    invalid(replace(bytes, "<!---->", "<!DOCTYPE MULTI_MOD_PRESET>"), "malformed-tag");
    invalid(replace(bytes, "<?xml version='1.0' encoding='UTF-8'?>", "<?xml?>"), "malformed-tag");
    invalid(replace(bytes, "<?xml version='1.0' encoding='UTF-8'?>", "<?xml wrong='1.0'?>"), "malformed-tag");
    invalid(replace(bytes, "<!---->", "<? bad?>"), "malformed-tag");
    CHECK_FALSE(solstice::preset::emitMultiModPreset({}));
}
