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
