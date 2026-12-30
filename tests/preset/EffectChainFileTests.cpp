#include "EffectChainFile.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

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

using namespace solstice::preset;

std::string diagnosticText(const std::vector<Diagnostic>& diagnostics)
{
    std::string text;
    for (const auto& diagnostic : diagnostics)
        text += diagnostic.code + ": " + diagnostic.message + "\n";
    return text;
}

std::string fullPreset()
{
    return emitInitMpe("0123456789abcdef0123456789abcdef");
}

std::shared_ptr<const PresetDocument> applyTo(const std::shared_ptr<const PresetDocument>& document,
    const PlanResult& plan)
{
    INFO(diagnosticText(plan.diagnostics));
    REQUIRE(plan.valid());
    const auto result = apply(*document, plan.plan);
    INFO(diagnosticText(result.diagnostics));
    REQUIRE(result.valid());
    return result.document;
}

std::shared_ptr<const PresetDocument> target()
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planEffectType(*document, 1, EffectType::Compressor));
    document = applyTo(document, planEffectType(*document, 2, EffectType::Bitcrusher));
    document = applyTo(document, planEffectType(*document, 12, EffectType::Eq));
    document = applyTo(document, planParamValue(*document, "Effects Bypass", "1.0"));
    document = applyTo(document, planParamValue(*document, "Output to FX 1 Mixer Gain", "0.75"));
    document = applyTo(document, planParamValue(*document, "Effect Routing Feedback", "0.37"));
    document = applyTo(document, planModMatrixAdd(*document, "LFO 1:0", "Effect 1:68", "0.25"));
    // The full-preset lexer accepts double-quoted attributes, not standalone XML single quotes.
    const auto withUnknown = replace(*document->bytes(), "</EQUATOR_PRESET>",
        "  <Future flag=\"keep &amp; exact\"/>\r\n</EQUATOR_PRESET>");
    const auto parsed = parse(withUnknown);
    INFO(diagnosticText(parsed.diagnostics()));
    REQUIRE(parsed.valid());
    return parsed.document;
}

std::size_t routeIndex(const PresetDocument& document, const std::string& destination)
{
    const auto found = std::find_if(document.connections().begin(), document.connections().end(),
        [&](const ModMatrixConnection& route) { return route.destination == destination; });
    REQUIRE(found != document.connections().end());
    return static_cast<std::size_t>(found - document.connections().begin());
}

std::string routeBytes(const PresetDocument& document, const std::string& destination)
{
    const auto& route = document.connections()[routeIndex(document, destination)];
    return document.bytes()->substr(route.span.start, route.span.end - route.span.start);
}

const ParameterRecord& field(const PresetDocument& document, const std::string& id)
{
    const auto found = std::find_if(document.parameters().begin(), document.parameters().end(),
        [&](const ParameterRecord& record) { return record.id == id; });
    REQUIRE(found != document.parameters().end());
    return *found;
}

std::string typedSlot(std::size_t index, const std::string& category, int type, bool enabled,
    const std::string& parameters)
{
    return "  <EFFECT_SLOT" + std::to_string(index) + " category=\"" + category
        + "\" categoryId=\"" + std::to_string(type) + "\" enabled=\"" + (enabled ? "1" : "0")
        + "\" uuid=\"abcdef0123456789abcdef0123456789\">\r\n" + parameters
        + "  </EFFECT_SLOT" + std::to_string(index) + ">\r\n";
}

std::string setting(const std::string& name, int kind, int subIndex, const std::string& value)
{
    return "    <PARAM id=\"" + name + "\" pKind=\"" + std::to_string(kind)
        + "\" pSubIndex=\"" + std::to_string(subIndex) + "\" value=\"" + value + "\"/>\r\n";
}

std::string currentChain(const std::string& extra = "")
{
    std::string text = chain(typedSlot(0, "Compressor", 11, true,
        setting("Compressor Attack", 93, 0, "0.625") + setting("Compressor Dry / Wet", 99, 0, "0.375")),
        typedSlot(11, "EQ", 3, false, setting("EQ Gain 2", 78, 1, "-0.5")
            + setting("EQ Frequency 1", 77, 0, "0.25")));
    text = replace(text, "2.0.7", "2.0.11");
    text = replace(text, "routingKind=\"1\"", "routingKind=\"0\"");
    return replace(text, "</EQUATOR_EFFECT_CHAIN_PRESET>", extra + "</EQUATOR_EFFECT_CHAIN_PRESET>");
}

std::string compressorChain(const std::string& parameters)
{
    auto text = chain(typedSlot(0, "Compressor", 11, true, parameters));
    text = replace(text, "2.0.7", "2.0.11");
    return replace(text, "routingKind=\"1\"", "routingKind=\"0\"");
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

TEST_CASE("standalone effect chain load applies owned slots and preserves other bytes")
{
    const auto document = target();
    REQUIRE(static_cast<bool>(document));
    const auto original = *document->bytes();
    const auto chain = parseEffectChainFile(currentChain());
    REQUIRE(chain.valid());
    const auto plan = planEffectChainLoad(*document, chain);
    INFO(diagnosticText(plan.diagnostics));
    REQUIRE(plan.valid());
    const auto changed = applyTo(document, plan);
    const auto& bytes = *changed->bytes();
    CHECK(field(*changed, "Effect 1 Type").value.value == "11.0");
    CHECK(field(*changed, "Effect 1 Enabled").value.value == "1.0");
    CHECK(field(*changed, "Effect 1 Compressor Attack").value.value == "0.625");
    CHECK(field(*changed, "Effect 1 Compressor Dry / Wet").value.value == "0.375");
    CHECK(field(*changed, "Effect 2 Type").value.value == "0.0");
    CHECK(field(*changed, "Effect 2 Enabled").value.value == "0.0");
    CHECK(std::none_of(changed->parameters().begin(), changed->parameters().end(),
        [](const ParameterRecord& item) { return item.id == "Effect 2 Bitcrusher Drive"; }));
    CHECK(field(*changed, "Effect 12 Enabled").value.value == "0.0");
    CHECK(field(*changed, "Effect 12 EQ Gain 2").value.value == "-0.5");
    CHECK(field(*changed, "Effect 12 EQ Frequency 1").value.value == "0.25");
    CHECK(field(*changed, "Effect 12 EQ Gain 1").value.value == "0.0");
    for (const auto& id : {"Effects Bypass", "Output to FX 1 Mixer Gain", "Effect Routing Feedback",
        "Effect Routing Type", "Effect 3 Enabled"})
    {
        const auto& before = field(*document, id);
        CHECK(bytes.substr(before.span.start, before.span.end - before.span.start)
            == original.substr(before.span.start, before.span.end - before.span.start));
    }
    REQUIRE(changed->connections().size() == document->connections().size());
    for (const auto& route : document->connections())
        CHECK(routeBytes(*changed, route.destination) == routeBytes(*document, route.destination));
    CHECK(bytes.find("  <Future flag=\"keep &amp; exact\"/>\r\n") != std::string::npos);
    CHECK(changed->effectSlots()[1].categoryId.value == "0");
    CHECK(bytes.find("<EFFECT_SLOT1 uuid=\"\" categoryId=\"0\"") != std::string::npos);
    CHECK(bytes.find("abcdef0123456789abcdef0123456789") == std::string::npos);
    CHECK(original == *document->bytes());
    for (const auto& edit : plan.plan.edits)
        CHECK(edit.fieldId.find("Routing") == std::string::npos);
}

TEST_CASE("standalone effect chain load preserves disabled new-type settings and known aliases")
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    const auto chain = parseEffectChainFile(currentChain());
    const auto plan = planEffectChainLoad(*document, chain);
    INFO(diagnosticText(plan.diagnostics));
    REQUIRE(plan.valid());
    document = applyTo(document, plan);
    CHECK(field(*document, "Effect 1 Enabled").value.value == "1.0");
    CHECK(field(*document, "Effect 1 Compressor Attack").value.value == "0.625");
    CHECK(field(*document, "Effect 12 Enabled").value.value == "0.0");
    CHECK(field(*document, "Effect 12 EQ Gain 2").value.value == "-0.5");
    CHECK(field(*document, "Effect 12 EQ Gain 1").value.value == "0.0");

    const auto alias = parseEffectChainFile(replace(currentChain(),
        "Compressor Dry / Wet", "Compressor Mix"));
    const auto aliasPlan = planEffectChainLoad(*document, alias);
    REQUIRE(aliasPlan.valid());
    CHECK(aliasPlan.plan.edits.empty());
}

TEST_CASE("standalone effect chain load accepts the complete captured Compressor and EQ fields")
{
    const auto original = replace(fullPreset(), "</EQUATOR_PRESET>",
        "  <Future flag=\"keep &amp; exact\"/>\r\n</EQUATOR_PRESET>");
    const auto parsed = parse(original);
    INFO(diagnosticText(parsed.diagnostics()));
    REQUIRE(parsed.valid());
    const auto document = parsed.document;
    REQUIRE(static_cast<bool>(document));
    std::string compressor;
    for (const auto& entry : {
        std::pair<const char*, int>{"Attack", 93}, {"Release", 94}, {"Threshold", 95},
        {"Ratio", 96}, {"In Gain", 97}, {"Out Gain", 98}, {"Dry / Wet", 99},
    })
        compressor += setting("Compressor " + std::string(entry.first), entry.second, 0, "0.5");
    std::string eq;
    for (const auto& entry : {
        std::pair<const char*, int>{"Frequency", 77}, {"Gain", 78}, {"Q", 79},
    })
        for (int index = 0; index < 5; ++index)
            eq += setting("EQ " + std::string(entry.first) + " " + std::to_string(index + 1),
                entry.second, index, "0.5");
    auto source = chain(typedSlot(0, "Compressor", 11, true, compressor),
        typedSlot(11, "EQ", 3, false, eq));
    source = replace(source, "2.0.7", "2.0.11");
    source = replace(source, "routingKind=\"1\"", "routingKind=\"0\"");
    const auto plan = planEffectChainLoad(*document, parseEffectChainFile(source));
    INFO(diagnosticText(plan.diagnostics));
    REQUIRE(plan.valid());
    const auto changed = applyTo(document, plan);
    CHECK(field(*changed, "Effect 1 Compressor Out Gain").value.value == "0.5");
    CHECK(field(*changed, "Effect 12 EQ Q 5").value.value == "0.5");
    CHECK(field(*changed, "Effect 12 Enabled").value.value == "0.0");
    CHECK(changed->bytes()->find("  <Future flag=\"keep &amp; exact\"/>\r\n") != std::string::npos);
}

TEST_CASE("standalone effect chain load rejects unsupported fields and invalid routes atomically")
{
    auto document = target();
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planModMatrixAdd(*document, "LFO 2:0", "Effect 2:0", "0.5"));
    const auto original = *document->bytes();
    const auto badRoute = planEffectChainLoad(*document, parseEffectChainFile(currentChain()));
    CHECK_FALSE(badRoute.valid());
    REQUIRE_FALSE(badRoute.diagnostics.empty());
    CHECK(badRoute.diagnostics.front().code == "blocked-plan");
    CHECK(badRoute.diagnostics.front().message == "The type change invalidates a target modulation route.");
    CHECK(badRoute.plan.edits.empty());
    CHECK(*document->bytes() == original);

    document = applyTo(document, planModMatrixRemove(*document, routeIndex(*document, "Effect 2:0")));
    const auto before = *document->bytes();
    for (const auto& source : {
        replace(currentChain(), "pKind=\"78\"", "pKind=\"79\""),
        replace(currentChain(), "pSubIndex=\"1\"", "pSubIndex=\"2\""),
        replace(currentChain(), "EQ Gain 2", "Unknown"),
        replace(currentChain(), "value=\"-0.5\"", "value=\"-1.5\""),
        replace(currentChain(), "routingKind=\"0\"", "routingKind=\"2\""),
        replace(currentChain(), "category=\"EQ\"", "category=\"Bogus\""),
        replace(currentChain(), "2.0.11", "2.0.7"),
    })
    {
        const auto plan = planEffectChainLoad(*document, parseEffectChainFile(source));
        CHECK_FALSE(plan.valid());
        CHECK(plan.plan.edits.empty());
        CHECK(*document->bytes() == before);
    }
}

TEST_CASE("standalone effect chain load rejects a residual target field collision atomically")
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planParamAdd(*document, "Effect 1 Compressor Attack", "0.25"));
    const auto original = *document->bytes();
    const auto plan = planEffectChainLoad(*document, parseEffectChainFile(currentChain()));
    CHECK_FALSE(plan.valid());
    REQUIRE_FALSE(plan.diagnostics.empty());
    CHECK(plan.diagnostics.front().code == "blocked-plan");
    CHECK(plan.plan.edits.empty());
    CHECK(*document->bytes() == original);
}

TEST_CASE("standalone effect chain load normalizes equivalent stored exponents without changing no-op bytes")
{
    const auto source = compressorChain(setting("Compressor Attack", 93, 0, "5e-1")
        + setting("Compressor Dry / Wet", 99, 0, "5E-1"));
    const auto chain = parseEffectChainFile(source);
    REQUIRE(chain.valid());
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    const auto created = applyTo(document, planEffectChainLoad(*document, chain));
    CHECK(field(*created, "Effect 1 Compressor Attack").value.value == "0.5");
    CHECK(field(*created, "Effect 1 Compressor Dry / Wet").value.value == "0.5");
    CHECK(emitEffectChainFile(chain).value() == source);

    document = applyTo(created, planParamValue(*created, "Effect 1 Compressor Attack", "0.5000"));
    const auto original = *document->bytes();
    const auto same = planEffectChainLoad(*document, chain);
    REQUIRE(same.valid());
    CHECK(same.plan.edits.empty());
    CHECK(*applyTo(document, same)->bytes() == original);

    document = applyTo(document, planParamValue(*document, "Effect 1 Compressor Attack", "0.25"));
    document = applyTo(document, planEffectChainLoad(*document, chain));
    CHECK(field(*document, "Effect 1 Compressor Attack").value.value == "0.5");
    const auto missing = replace(*document->bytes(),
        "  <PARAM id=\"Effect 1 Compressor Attack\" value=\"0.5\"/>\r\n", "");
    document = parse(missing).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planEffectChainLoad(*document, chain));
    CHECK(field(*document, "Effect 1 Compressor Attack").value.value == "0.5");
}

TEST_CASE("standalone effect chain load preserves routes inactive for both effect types")
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planEffectType(*document, 1, EffectType::Chorus));
    document = applyTo(document, planModMatrixAdd(*document, "LFO 1:0", "Effect 1:13", "0.25"));
    document = applyTo(document, planEffectType(*document, 1, EffectType::Bitcrusher));
    const auto count = document->connections().size();
    CHECK(count == 11);
    const auto raw = routeBytes(*document, "Effect 1:13");
    const auto original = *document->bytes();
    const auto source = parseEffectChainFile(compressorChain(setting("Compressor Attack", 93, 0, "0.5")));
    const auto plan = planEffectChainLoad(*document, source);
    INFO(diagnosticText(plan.diagnostics));
    REQUIRE(plan.valid());
    document = applyTo(document, plan);
    REQUIRE(document->connections().size() == count);
    CHECK(routeBytes(*document, "Effect 1:13") == raw);
    for (const auto& route : document->connections())
        if (route.destination != "Effect 1:13")
            CHECK(routeBytes(*document, route.destination) == original.substr(
                route.span.start, route.span.end - route.span.start));

    document = applyTo(document, planEffectType(*document, 1, EffectType::Bitcrusher));
    document = applyTo(document, planModMatrixAdd(*document, "LFO 2:0", "Effect 1:0", "0.5"));
    const auto before = *document->bytes();
    const auto rejected = planEffectChainLoad(*document, source);
    CHECK_FALSE(rejected.valid());
    REQUIRE_FALSE(rejected.diagnostics.empty());
    CHECK(rejected.diagnostics.front().message == "The type change invalidates a target modulation route.");
    CHECK(rejected.plan.edits.empty());
    CHECK(*document->bytes() == before);
}

TEST_CASE("standalone effect chain export writes current slots, power and parameter identities")
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planEffectType(*document, 1, EffectType::Compressor));
    document = applyTo(document, planEffectType(*document, 12, EffectType::Eq));
    document = applyTo(document, planParamValue(*document, "Effect 12 Enabled", "0.0"));
    document = applyTo(document, planParamValue(*document, "Effect 1 Compressor Attack", "0.625"));
    document = applyTo(document, planParamValue(*document, "Effect 12 EQ Gain 2", "-0.5"));
    document = applyTo(document, planParamValue(*document, "Effect Routing Type", "2.0"));
    const auto text = emitEffectChain(*document, "abcdef0123456789abcdef0123456789");
    REQUIRE(text.has_value());
    const auto chain = parseEffectChainFile(*text);
    INFO(diagnosticText(chain.diagnostics));
    REQUIRE(chain.valid());
    CHECK(chain.version.value == "2.0.11");
    CHECK(chain.uuid.value == "abcdef0123456789abcdef0123456789");
    CHECK(chain.routingKind.value == "2");
    REQUIRE(chain.slots.size() == 12);
    CHECK(chain.slots[0].category.value == "Compressor");
    CHECK(chain.slots[0].enabled.value == "1");
    REQUIRE(chain.slots[0].parameters.size() == 7);
    CHECK(chain.slots[0].parameters[0].id.value == "Compressor Attack");
    CHECK(chain.slots[0].parameters[0].kind.value == "93");
    CHECK(chain.slots[0].parameters[0].value.value == "0.625");
    CHECK(chain.slots[1].category.value == "Empty");
    CHECK(chain.slots[1].parameters.empty());
    CHECK(chain.slots[11].enabled.value == "0");
    REQUIRE(chain.slots[11].parameters.size() == 15);
    CHECK(chain.slots[11].parameters[4].id.value == "EQ Gain 2");
    CHECK(chain.slots[11].parameters[4].kind.value == "78");
    CHECK(chain.slots[11].parameters[4].subIndex.value == "1");
    CHECK(chain.slots[11].parameters[4].value.value == "-0.5");
    CHECK(emitEffectChainFile(chain).value() == *text);
    CHECK_FALSE(emitEffectChain(*document, "invalid").has_value());

    auto target = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(target));
    target = applyTo(target, planParamValue(*target, "Effect Routing Type", "2.0"));
    target = applyTo(target, planEffectChainLoad(*target, chain));
    CHECK(field(*target, "Effect 1 Compressor Attack").value.value == "0.625");
    CHECK(field(*target, "Effect 12 Enabled").value.value == "0.0");
    CHECK(field(*target, "Effect 12 EQ Gain 2").value.value == "-0.5");
    CHECK(field(*target, "Effect Routing Type").value.value == "2.0");
}

TEST_CASE("standalone effect chain export rejects settings that matching-routing load rejects")
{
    auto document = parse(fullPreset()).document;
    REQUIRE(static_cast<bool>(document));
    document = applyTo(document, planEffectType(*document, 1, EffectType::Compressor));
    const auto uuid = "abcdef0123456789abcdef0123456789";
    document = applyTo(document, planParamValue(*document, "Effect 1 Compressor Attack", "1.25"));
    CHECK_FALSE(emitEffectChain(*document, uuid).has_value());
    const auto bad = parseEffectChainFile(compressorChain(setting("Compressor Attack", 93, 0, "1.25")));
    REQUIRE(bad.valid());
    CHECK_FALSE(planEffectChainLoad(*document, bad).valid());
    document = applyTo(document, planParamValue(*document, "Effect 1 Compressor Attack", "0.5"));
    document = applyTo(document, planEffectType(*document, 2, EffectType::Filter));
    document = applyTo(document, planParamValue(*document, "Effect 2 Filter Type", "7.5"));
    CHECK_FALSE(emitEffectChain(*document, uuid).has_value());
    document = applyTo(document, planParamValue(*document, "Effect 2 Filter Type", "7.0"));
    CHECK(emitEffectChain(*document, uuid).has_value());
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
