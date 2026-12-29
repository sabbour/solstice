#include "EffectChainFile.h"

#include <doctest/doctest.h>

#include <string>

namespace
{

std::string slot(std::size_t index)
{
    return "  <EFFECT_SLOT" + std::to_string(index)
        + " category=\"Empty\" categoryId=\"0\" enabled=\"0\"/>\r\n";
}

std::string chain(std::string first = "", std::string last = "", std::string rootAttributes = "",
    std::string extra = "")
{
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
        "<EQUATOR_EFFECT_CHAIN_PRESET version=\"2.0.7\" uuid=\"0123456789abcdef0123456789abcdef\" routingKind=\"1\""
        + rootAttributes + ">\r\n";
    for (std::size_t i = 0; i < 12; ++i)
        text += i == 0 && !first.empty() ? first : i == 11 && !last.empty() ? last : slot(i);
    return text + extra + "</EQUATOR_EFFECT_CHAIN_PRESET>\r\n";
}

std::string populated(std::size_t index, const std::string& parameters, const std::string& attributes = "")
{
    return "  <EFFECT_SLOT" + std::to_string(index) + " category=\"Bitcrusher\" categoryId=\"1\" enabled=\"0\""
        + attributes + ">\r\n" + parameters + "  </EFFECT_SLOT" + std::to_string(index) + ">\r\n";
}

std::string param(const std::string& id = "Drive", const std::string& value = "0.2500")
{
    return "    <PARAM id=\"" + id + "\" pKind=\"2\" pSubIndex=\"0\" value=\"" + value + "\"/>\r\n";
}

std::string replace(std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find(before);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, before.size(), after);
    return text;
}

void rejects(const std::string& bytes, const std::string& code)
{
    const auto parsed = solstice::preset::parseEffectChainFile(bytes);
    CHECK_FALSE(parsed.valid());
    REQUIRE_FALSE(parsed.diagnostics.empty());
    CHECK(parsed.diagnostics.front().code == code);
    CHECK(parsed.diagnostics.front().offset <= bytes.size());
    CHECK_FALSE(solstice::preset::emitEffectChainFile(parsed).has_value());
}

} // namespace

TEST_CASE("standalone effect chain emits all source bytes and exposes exact spans")
{
    const std::string unknown = "  <Future flag='A &amp; B'><Child data='x > y'/></Future>\r\n";
    const std::string slotUnknown = "    <Future value='opaque &quot; text'/>\r\n";
    const auto source = chain(populated(0, param() + slotUnknown, " uuid=\"abcdef0123456789abcdef0123456789\""),
        populated(11, param("Tone", "-1e-2")), " future='yes'", unknown);
    const auto parsed = solstice::preset::parseEffectChainFile(source);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.slots.size() == 12);
    CHECK(parsed.version.value == "2.0.7");
    CHECK(parsed.routingKind.value == "1");
    CHECK(parsed.slots[0].uuid->value == "abcdef0123456789abcdef0123456789");
    CHECK(parsed.slots[0].enabled.value == "0");
    REQUIRE(parsed.slots[0].parameters.size() == 1);
    CHECK(parsed.slots[0].parameters[0].id.value == "Drive");
    CHECK(parsed.slots[0].parameters[0].kind.value == "2");
    CHECK(parsed.slots[0].parameters[0].subIndex.value == "0");
    CHECK(parsed.slots[0].parameters[0].value.value == "0.2500");
    CHECK(parsed.slots[1].category.value == "Empty");
    CHECK_FALSE(parsed.slots[1].uuid.has_value());
    CHECK(parsed.slots[11].index == 11);
    CHECK(parsed.slots[11].parameters[0].value.value == "-1e-2");
    const auto& span = parsed.slots[0].parameters[0].value.valueSpan;
    CHECK(source.substr(span.start, span.end - span.start) == "0.2500");
    CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);
    CHECK(solstice::preset::parseEffectChainFile(solstice::preset::emitEffectChainFile(parsed).value()).valid());
}

TEST_CASE("standalone effect chain keeps explicit empty slots and independent versions and routing tokens")
{
    auto source = chain();
    source = replace(source, "2.0.7", "9.8.7");
    source = replace(source, "routingKind=\"1\"", "routingKind=\"37\"");
    const auto parsed = solstice::preset::parseEffectChainFile(source);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.slots.size() == 12);
    for (std::size_t i = 0; i < 12; ++i)
    {
        CHECK(parsed.slots[i].index == i);
        CHECK(parsed.slots[i].categoryId.value == "0");
        CHECK(parsed.slots[i].enabled.value == "0");
        CHECK(parsed.slots[i].parameters.empty());
    }
    CHECK(parsed.version.value == "9.8.7");
    CHECK(parsed.routingKind.value == "37");
    CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);

    const auto bom = std::string("\xEF\xBB\xBF") + chain();
    const auto withBom = solstice::preset::parseEffectChainFile(bom);
    REQUIRE(withBom.valid());
    CHECK(solstice::preset::emitEffectChainFile(withBom).value() == bom);
    const auto noDeclaration = chain().substr(chain().find('\n') + 1);
    CHECK(solstice::preset::parseEffectChainFile(noDeclaration).valid());
}

TEST_CASE("standalone effect chain rejects malformed structure and field values")
{
    const auto source = chain();
    rejects(replace(source, "EQUATOR_EFFECT_CHAIN_PRESET", "EQUATOR_PRESET"), "invalid-root");
    rejects(replace(source, " version=\"2.0.7\"", ""), "missing-attribute");
    rejects(replace(source, "2.0.7", "2..7"), "invalid-attribute");
    rejects(replace(source, "0123456789abcdef0123456789abcdef", "bad"), "invalid-attribute");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=\"bad\""), "invalid-attribute");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=\"1\" routingKind=\"0\""), "duplicate-attribute");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=1"), "invalid-xml");
    rejects(replace(source, "categoryId=\"0\"", "categoryId=\"-1\""), "invalid-attribute");
    rejects(replace(source, "enabled=\"0\"", "enabled=\"2\""), "invalid-attribute");
    rejects(replace(source, "category=\"Empty\"", "category=\"Bitcrusher\""), "invalid-slot");
    rejects(replace(source, "EFFECT_SLOT1", "EFFECT_SLOT2"), "invalid-slot");
    rejects(replace(source, slot(11), ""), "invalid-slot");
    rejects(replace(source, "</EQUATOR_EFFECT_CHAIN_PRESET>", "</WRONG>"), "unbalanced-tag");
    rejects(replace(source, "</EQUATOR_EFFECT_CHAIN_PRESET>", ""), "unclosed-tag");
    rejects(source + "<OTHER/>", "invalid-root");
    rejects(replace(source, "</EQUATOR_EFFECT_CHAIN_PRESET>", "<!DOCTYPE OTHER></EQUATOR_EFFECT_CHAIN_PRESET>"), "invalid-xml");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=\"1\" extra=\"&missing;\""), "invalid-xml");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=\"1\" extra=\"<\""), "invalid-xml");
    rejects(replace(source, "UTF-8", "UTF-16"), "invalid-xml");
    rejects(replace(source, "routingKind=\"1\"", "routingKind=\"1\" extra=\"\xFF\""), "invalid-encoding");
    rejects(chain("", "", "", param()), "invalid-slot");
    rejects(chain(populated(0, slot(1))), "invalid-slot");
}

TEST_CASE("standalone effect chain validates parameters without imposing effect or routing behavior")
{
    const auto valid = chain(populated(0, param("Drive") + param("Tone", "0.0")));
    const auto parsed = solstice::preset::parseEffectChainFile(valid);
    REQUIRE(parsed.valid());
    CHECK(parsed.slots[0].parameters.size() == 2);
    rejects(chain(populated(0, param("Drive") + param("Drive"))), "duplicate-param");
    rejects(chain(populated(0, param("Effect 1 Drive"))), "invalid-attribute");
    rejects(chain(populated(0, param("Drive", "1e+"))), "invalid-number");
    rejects(chain(populated(0, param("Drive", "NaN"))), "invalid-number");
    rejects(chain(populated(0, replace(param(), "pKind=\"2\"", "pKind=\"-1\""))), "invalid-attribute");
    rejects(chain(populated(0, replace(param(), "pSubIndex=\"0\"", "pSubIndex=\"x\""))), "invalid-attribute");
    rejects(chain(populated(0, replace(param(), " id=\"Drive\"", ""))), "missing-attribute");
    rejects(chain(populated(0, "<PARAM id='Drive' pKind='2' pSubIndex='0' value='0'><Child/></PARAM>")), "invalid-slot");
    rejects(chain(replace(slot(0), "/>", ">" + param() + "</EFFECT_SLOT0>")), "invalid-slot");
    const auto distinct = chain(populated(0, param() + replace(param(), "pSubIndex=\"0\"", "pSubIndex=\"1\"")));
    CHECK(solstice::preset::parseEffectChainFile(distinct).valid());
}

TEST_CASE("standalone XML declarations enforce their grammar and preserve the original spelling")
{
    for (const auto& declaration : {
        "<?xml version='1.0' encoding='uTf-8' standalone='yes'?>",
        "<?xml version='1.0' standalone='no'?>",
        "<?xml version='1.0' encoding='utf-8'?>",
        "<?xml version='1.0'?>"})
    {
        const auto source = replace(chain(), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>", declaration);
        const auto parsed = solstice::preset::parseEffectChainFile(source);
        REQUIRE(parsed.valid());
        CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);
    }
    for (const auto& declaration : {
        "<?xml version='1.0' standalone='maybe'?>",
        "<?xml version='1.0' extra='yes'?>",
        "<?xml version='1.0' encoding='UTF-8' extra='yes'?>",
        "<?xml version='1.0' standalone='yes' encoding='UTF-8'?>",
        "<?xml encoding='UTF-8' version='1.0'?>",
        "<?xml version='1.0' version='1.0'?>",
        "<?xml version='1.0' standalone='&#121;es'?>",
        "<?xml version='1.0' encoding='UTF&#45;8'?>",
        "<?xml version='1&#46;0'?>",
        "<?xml standalone='yes'?>",
        "<?xmlversion='1.0'?>",
        "<?XML?>",
        "<?Xml version='1.0'?>",
        "<?xML?>"})
    {
        const auto source = replace(chain(), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>", declaration);
        const auto parsed = solstice::preset::parseEffectChainFile(source);
        CHECK_FALSE(parsed.valid());
        CHECK_FALSE(solstice::preset::emitEffectChainFile(parsed).has_value());
    }
    const auto source = replace(chain(), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>",
        "<?xml-stylesheet href='future'?>");
    const auto parsed = solstice::preset::parseEffectChainFile(source);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);
}

TEST_CASE("standalone XML entities decode for field comparisons and retain original spans")
{
    const auto source = chain(populated(0,
        param("Dr&#105;ve", "&#48;.&#53;") + param("A&#x20;B", "0")),
        "", " future='A &amp; B'");
    const auto parsed = solstice::preset::parseEffectChainFile(source);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.slots[0].parameters.size() == 2);
    const auto& drive = parsed.slots[0].parameters[0];
    CHECK(drive.id.value == "Drive");
    CHECK(drive.value.value == "0.5");
    CHECK(source.substr(drive.id.valueSpan.start, drive.id.valueSpan.end - drive.id.valueSpan.start) == "Dr&#105;ve");
    CHECK(source.substr(drive.value.valueSpan.start, drive.value.valueSpan.end - drive.value.valueSpan.start)
        == "&#48;.&#53;");
    CHECK(parsed.slots[0].parameters[1].id.value == "A B");
    CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);
    rejects(chain(populated(0, param("Drive") + param("Dr&#105;ve"))), "duplicate-param");
    rejects(chain(populated(0, param("A B") + param("A&#x20;B"))), "duplicate-param");
    rejects(chain(populated(0, param() + replace(param(), "pKind=\"2\"", "pKind=\"&#50;\""))), "duplicate-param");
    rejects(chain(populated(0, param("Effect&#32;1&#32;Drive"))), "invalid-attribute");

    const auto empty = replace(chain(), "category=\"Empty\"", "category=\"Em&#112;ty\"");
    const auto emptyParsed = solstice::preset::parseEffectChainFile(empty);
    REQUIRE(emptyParsed.valid());
    CHECK(emptyParsed.slots[0].category.value == "Empty");
    CHECK(solstice::preset::emitEffectChainFile(emptyParsed).value() == empty);

    const auto longReference = "&#00000000000000000000000000000000000000000000000000000065;"
        "&#x00000000000000000000000000000000000000000000000000000042;";
    const auto longSource = chain(populated(0, param(longReference)));
    const auto longParsed = solstice::preset::parseEffectChainFile(longSource);
    REQUIRE(longParsed.valid());
    CHECK(longParsed.slots[0].parameters[0].id.value == "AB");
    CHECK(solstice::preset::emitEffectChainFile(longParsed).value() == longSource);
    rejects(chain(populated(0, param("&#0;"))), "invalid-xml");
    rejects(chain(populated(0, param("&#xD800;"))), "invalid-xml");
    rejects(chain(populated(0, param("&#1114112;"))), "invalid-xml");

    const auto whitespace = chain(populated(0, param("A\tB") + param("A&#x9;B")));
    const auto whitespaceParsed = solstice::preset::parseEffectChainFile(whitespace);
    REQUIRE(whitespaceParsed.valid());
    CHECK(whitespaceParsed.slots[0].parameters[0].id.value == "A B");
    CHECK(whitespaceParsed.slots[0].parameters[1].id.value == "A\tB");
    CHECK(solstice::preset::emitEffectChainFile(whitespaceParsed).value() == whitespace);
}

TEST_CASE("standalone XML names and opaque text preserve extensions without accepting malformed XML")
{
    const std::string color = "  <EFFECT_SLOT_COLOR value='a &amp; b'>opaque ]]&gt; text</EFFECT_SLOT_COLOR>\r\n";
    const std::string names = "  <\xC3\x89\xC2\xB7 x\xC2\xB7='v'><\xF0\x90\x80\x80/></\xC3\x89\xC2\xB7>\r\n";
    const auto source = chain(replace(slot(0), "/>", ">" + color + "</EFFECT_SLOT0>"),
        populated(11, color), "", color + names);
    const auto parsed = solstice::preset::parseEffectChainFile(source);
    REQUIRE(parsed.valid());
    CHECK(parsed.slots.size() == 12);
    CHECK(solstice::preset::emitEffectChainFile(parsed).value() == source);

    const auto badStart = chain("", "", "", "  <\xC2\xB7/>\r\n");
    rejects(badStart, "invalid-xml");
    const auto badAttribute = chain("", "", " \xC2\xB7='x'");
    rejects(badAttribute, "invalid-xml");
    const auto badPi = replace(chain(), "<?xml version=\"1.0\" encoding=\"UTF-8\"?>", "<?\xC2\xB7?>");
    rejects(badPi, "invalid-xml");
    rejects(chain("", "", "", "  <Future>opaque ]]> text</Future>\r\n"), "invalid-xml");
    const auto cdata = chain("", "", "", "  <Future><![CDATA[opaque ]] text]]></Future>\r\n");
    const auto cdataParsed = solstice::preset::parseEffectChainFile(cdata);
    REQUIRE(cdataParsed.valid());
    CHECK(solstice::preset::emitEffectChainFile(cdataParsed).value() == cdata);
}
