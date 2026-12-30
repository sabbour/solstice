#include "EffectPreset.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>

namespace
{

std::string fixture()
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
        "<EQUATOR_EFFECT_PRESET version=\"2.0.11\" uuid=\"synthetic-effect\" category=\"Bitcrusher\" categoryId=\"1\" extra='a &amp; b'>\r\n"
        "  <!-- synthetic, not an Equator2 export -->\r\n"
        "  <PARAM id=\"synthetic-drive\" value=\"0.7500\" pKind=\"synthetic-kind\" pSubIndex=\"0\" unknown=\"keep\"/>\r\n"
        "  <Future flag='yes'><PARAM id='opaque' value='not-a-number'/></Future>\r\n"
        "  <PARAM pSubIndex=\"1\" pKind=\"synthetic-kind\" value=\"-0.0e+0\" id=\"synthetic-mix\"/>\r\n"
        "</EQUATOR_EFFECT_PRESET>\r\n";
}

std::string replace(std::string text, const std::string& before, const std::string& after)
{
    const auto offset = text.find(before);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, before.size(), after);
    return text;
}

void rejects(const std::string& text, const std::string& code)
{
    const auto result = solstice::preset::parseEffectPreset(text);
    CHECK_FALSE(result.valid());
    CHECK_FALSE(result.effect.has_value());
    REQUIRE(result.diagnostics.size() == 1);
    CHECK(result.diagnostics.front().code == code);
    CHECK(result.diagnostics.front().offset <= text.size());
}

using namespace solstice::preset;

std::shared_ptr<const PresetDocument> edited(const std::shared_ptr<const PresetDocument>& document,
    const PlanResult& plan)
{
    REQUIRE(plan.valid());
    const auto result = apply(*document, plan.plan);
    REQUIRE(result.valid());
    return result.document;
}

std::shared_ptr<const PresetDocument> full()
{
    const auto parsed = parse(emitInitMpe("0123456789abcdef0123456789abcdef"));
    REQUIRE(parsed.valid());
    return parsed.document;
}

} // namespace

TEST_CASE("single-effect codec preserves source bytes and direct parameter order")
{
    const auto text = fixture();
    const auto parsed = solstice::preset::parseEffectPreset(text);
    REQUIRE(parsed.valid());
    const auto& effect = *parsed.effect;
    CHECK(effect.version == "2.0.11");
    CHECK(effect.uuid == "synthetic-effect");
    CHECK(effect.category == "Bitcrusher");
    CHECK(effect.categoryId == 1);
    CHECK(effect.categoryIdText == "1");
    REQUIRE(effect.parameters.size() == 2);
    CHECK(effect.parameters[0].id == "synthetic-drive");
    CHECK(effect.parameters[0].value == "0.7500");
    CHECK(effect.parameters[0].pKind == "synthetic-kind");
    CHECK(effect.parameters[0].pSubIndex == "0");
    CHECK(effect.parameters[1].id == "synthetic-mix");
    CHECK(effect.parameters[1].value == "-0.0e+0");
    CHECK(effect.parameters[1].pSubIndex == "1");
    CHECK(solstice::preset::emitEffectPreset(effect) == text);
    CHECK(solstice::preset::emitEffectPreset(*solstice::preset::parseEffectPreset(
        solstice::preset::emitEffectPreset(effect)).effect) == text);
}

TEST_CASE("single-effect codec keeps XML spelling, unknown data and UTF-8")
{
    auto text = fixture();
    text = replace(text, "category=\"Bitcrusher\" categoryId=\"1\"", "category='Chorus &amp; &#65;' categoryId='004'");
    text = replace(text, "synthetic-drive", "synthetic-&#x64;rive");
    text = replace(text, "<Future flag='yes'>", "<Future flag='yes'>caf\xc3\xa9 &amp; <![CDATA[<opaque>]]>");
    text = replace(text, "unknown=\"keep\"", "unknown=\"keep\" \xc3\xa9=\"keep\"");
    text = replace(text, "</Future>", "<\xc3\xa9/></Future><![CDATA[unknown root data]]>");
    text = "\xef\xbb\xbf" + text;
    const auto parsed = solstice::preset::parseEffectPreset(text);
    REQUIRE(parsed.valid());
    CHECK(parsed.effect->category == "Chorus & A");
    CHECK(parsed.effect->categoryId == 4);
    CHECK(parsed.effect->categoryIdText == "004");
    CHECK(parsed.effect->parameters[0].id == "synthetic-drive");
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == text);
}

TEST_CASE("single-effect codec permits an absent declaration and empty setting list")
{
    const std::string text = "<EQUATOR_EFFECT_PRESET version='2.0.11' uuid='synthetic' category='Chorus' categoryId='4'/>";
    const auto parsed = solstice::preset::parseEffectPreset(text);
    REQUIRE(parsed.valid());
    CHECK(parsed.effect->parameters.empty());
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == text);
}

TEST_CASE("single-effect codec enforces XML declaration order and literal values")
{
    const auto text = fixture();
    const auto valid = replace(text, "version=\"1.0\" encoding=\"UTF-8\"",
        "version = '1.0' encoding = 'utf-8' standalone = 'yes'");
    const auto parsed = solstice::preset::parseEffectPreset(valid);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == valid);
    rejects(replace(text, "version=\"1.0\" encoding=\"UTF-8\"", "encoding=\"UTF-8\" version=\"1.0\""),
        "invalid-declaration");
    rejects(replace(text, "version=\"1.0\" encoding=\"UTF-8\"", "version=\"1.0\" standalone=\"yes\" encoding=\"UTF-8\""),
        "invalid-declaration");
    rejects(replace(text, "version=\"1.0\" encoding=\"UTF-8\"", "version=\"1.0\" standalone=\"yes\" extra=\"no\""),
        "invalid-declaration");
    rejects(replace(text, "version=\"1.0\"", "version=\"&#49;.0\""), "invalid-declaration");
    rejects(replace(text, "encoding=\"UTF-8\"", "encoding=\"UTF-&#56;\""), "invalid-declaration");
    rejects(replace(text, "encoding=\"UTF-8\"", "encoding=\"UTF-8\" standalone=\"&#121;es\""),
        "invalid-declaration");
    rejects(replace(text, "<?xml version", "<?xmlversion"), "invalid-instruction");
    rejects(replace(text, "<?xml version", "<?xml?><?xml version"), "invalid-declaration");
}

TEST_CASE("single-effect codec validates processing instruction delimiters and exact bytes")
{
    const auto text = fixture();
    const auto valid = replace(text, "<!-- synthetic", "<?p?><?q ?extra?><?r data?more?><!-- synthetic");
    const auto parsed = solstice::preset::parseEffectPreset(valid);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == valid);
    rejects(replace(text, "<!-- synthetic", "<?p?extra?><!-- synthetic"), "invalid-instruction");
    rejects(replace(text, "<!-- synthetic", "<?p?extra><!-- synthetic"), "invalid-instruction");
}

TEST_CASE("single-effect codec permits paired empty parameters without rewriting bytes")
{
    const auto text = fixture();
    for (const auto& content : {"", " \t\r\n"})
    {
        const auto paired = replace(text, "unknown=\"keep\"/>",
            std::string("unknown=\"keep\">") + content + "</PARAM>");
        const auto parsed = solstice::preset::parseEffectPreset(paired);
        REQUIRE(parsed.valid());
        REQUIRE(parsed.effect->parameters.size() == 2);
        CHECK(parsed.effect->parameters[0].id == "synthetic-drive");
        CHECK(parsed.effect->parameters[1].id == "synthetic-mix");
        CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == paired);
    }
    rejects(replace(text, "unknown=\"keep\"/>", "unknown=\"keep\">text</PARAM>"), "invalid-param");
    rejects(replace(text, "unknown=\"keep\"/>", "unknown=\"keep\"><Future/></PARAM>"), "invalid-param");
    rejects(replace(text, "unknown=\"keep\"/>", "unknown=\"keep\"><![CDATA[]]></PARAM>"), "invalid-param");
}

TEST_CASE("single-effect codec rejects literal U+FFFE and U+FFFF in opaque content")
{
    const auto text = fixture();
    const auto valid = replace(text, "<Future flag='yes'>", "<Future flag='yes'>\xef\xbf\xbd");
    const auto parsed = solstice::preset::parseEffectPreset(valid);
    REQUIRE(parsed.valid());
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == valid);
    for (const auto& character : {"\xef\xbf\xbe", "\xef\xbf\xbf"})
    {
        const auto invalid = replace(text, "<Future flag='yes'>", std::string("<Future flag='yes'>") + character);
        const auto rejected = solstice::preset::parseEffectPreset(invalid);
        REQUIRE_FALSE(rejected.valid());
        REQUIRE(rejected.diagnostics.size() == 1);
        CHECK(rejected.diagnostics.front().code == "invalid-utf8");
        CHECK(rejected.diagnostics.front().offset == invalid.find(character));
    }
}

TEST_CASE("single-effect codec compares XML-normalized parameter identities")
{
    const auto text = fixture();
    for (const auto& spelling : {"A\tB", "A\nB", "A\rB", "A\r\nB", "A&#32;B", "A&#x20;B"})
    {
        auto duplicate = replace(text, "synthetic-drive", spelling);
        duplicate = replace(duplicate, "synthetic-mix", "A B");
        const auto rejected = solstice::preset::parseEffectPreset(duplicate);
        REQUIRE_FALSE(rejected.valid());
        REQUIRE(rejected.diagnostics.size() == 1);
        CHECK(rejected.diagnostics.front().code == "duplicate-param");
        CHECK(rejected.diagnostics.front().offset == duplicate.find("A B"));

        auto reverse = replace(text, "synthetic-drive", "A B");
        reverse = replace(reverse, "synthetic-mix", spelling);
        rejects(reverse, "duplicate-param");
    }
    auto duplicate = replace(text, "synthetic-drive", "A&#9;B");
    duplicate = replace(duplicate, "synthetic-mix", "A&#x9;B");
    rejects(duplicate, "duplicate-param");
}

TEST_CASE("single-effect codec preserves literal and referenced whitespace distinctions and bytes")
{
    const auto text = fixture();
    for (const auto& spelling : {"A\tB", "A\nB", "A\rB", "A\r\nB"})
    {
        const auto normalized = replace(text, "synthetic-drive", spelling);
        const auto parsed = solstice::preset::parseEffectPreset(normalized);
        REQUIRE(parsed.valid());
        CHECK(parsed.effect->parameters[0].id == "A B");
        CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == normalized);
    }

    auto distinct = replace(text, "synthetic-drive", "A\tB");
    distinct = replace(distinct, "synthetic-mix", "A&#9;B");
    const auto parsed = solstice::preset::parseEffectPreset(distinct);
    REQUIRE(parsed.valid());
    REQUIRE(parsed.effect->parameters.size() == 2);
    CHECK(parsed.effect->parameters[0].id == "A B");
    CHECK(parsed.effect->parameters[1].id == "A\tB");
    CHECK(solstice::preset::emitEffectPreset(*parsed.effect) == distinct);

    auto multiple = replace(text, "synthetic-drive", "A\t\tB");
    multiple = replace(multiple, "synthetic-mix", "A B");
    const auto separate = solstice::preset::parseEffectPreset(multiple);
    REQUIRE(separate.valid());
    CHECK(separate.effect->parameters[0].id == "A  B");
    CHECK(solstice::preset::emitEffectPreset(*separate.effect) == multiple);
}

TEST_CASE("single-effect codec rejects wrong roots and invalid structure")
{
    rejects(replace(fixture(), "EQUATOR_EFFECT_PRESET", "EQUATOR_PRESET"), "invalid-root");
    rejects(replace(fixture(), "</EQUATOR_EFFECT_PRESET>", "</Wrong>"), "invalid-tag");
    rejects(replace(fixture(), "</EQUATOR_EFFECT_PRESET>", ""), "invalid-root");
    rejects(replace(fixture(), "<Future flag='yes'>", "<Future flag='yes' flag='no'>"), "invalid-attribute");
    rejects(replace(fixture(), " version=\"2.0.11\"", ""), "invalid-root");
    rejects(replace(fixture(), "version=\"2.0.11\"", "version=\"2.0.10\""), "unsupported-version");
    rejects(replace(fixture(), "uuid=\"synthetic-effect\"", "uuid=\"\""), "invalid-root");
    rejects(replace(fixture(), "categoryId=\"1\"", "categoryId=\"-1\""), "invalid-category-id");
    rejects(replace(fixture(), "categoryId=\"1\"", "categoryId=\"4294967296\""), "invalid-category-id");
    rejects(fixture() + "<Other/>", "invalid-root");
    rejects(replace(fixture(), " unknown=\"keep\"", " unknown=\"keep\" unknown=\"again\""), "invalid-attribute");
    rejects(replace(fixture(), "<!-- synthetic, not an Equator2 export -->", "<!-- bad -- comment -->"), "invalid-comment");
}

TEST_CASE("single-effect codec rejects malformed parameters and text")
{
    rejects(replace(fixture(), " pKind=\"synthetic-kind\"", ""), "invalid-param");
    rejects(replace(fixture(), " pSubIndex=\"0\"", " pSubIndex=\"\""), "invalid-param");
    rejects(replace(fixture(), "value=\"0.7500\"", "value=\"NaN\""), "invalid-number");
    rejects(replace(fixture(), "value=\"0.7500\"", "value=\"1e999\""), "invalid-number");
    rejects(replace(fixture(), "value=\"0.7500\"", "value=\"&bad;\""), "invalid-attribute");
    rejects(replace(fixture(), "synthetic-mix", "synthetic-drive"), "duplicate-param");
    rejects(replace(fixture(), "  <Future", "  text <Future"), "invalid-text");
    rejects(replace(fixture(), "encoding=\"UTF-8\"", "encoding=\"ASCII\""), "invalid-encoding");
    rejects(replace(fixture(), "<?xml version=\"1.0\"", "<?xml version=\"2.0\""), "invalid-declaration");
    rejects(replace(fixture(), "synthetic-drive", std::string("bad\0id", 6)), "invalid-utf8");
    rejects(replace(fixture(), "synthetic-drive", "\xc3\x28"), "invalid-utf8");
}

TEST_CASE("single-effect export writes only the selected Compressor settings and no power")
{
    auto document = full();
    document = edited(document, planEffectType(*document, 1, EffectType::Bitcrusher));
    document = edited(document, planEffectType(*document, 2, EffectType::Compressor));
    document = edited(document, planParamValue(*document, "Effect 2 Enabled", "0.0"));
    document = edited(document, planParamValue(*document, "Effect 2 Compressor Attack", "0.625"));
    document = edited(document, planParamValue(*document, "Effect 2 Compressor Dry / Wet", "0.375"));
    document = edited(document, planParamValue(*document, "Effect 1 Bitcrusher Drive", "0.75"));
    const auto original = *document->bytes();
    const auto uuid = "abcdef0123456789abcdef0123456789";
    const auto text = emitEffectPreset(*document, 2, uuid);
    REQUIRE(text.has_value());
    const auto parsed = parseEffectPreset(*text);
    REQUIRE(parsed.valid());
    CHECK(parsed.effect->version == "2.0.11");
    CHECK(parsed.effect->uuid == uuid);
    CHECK(parsed.effect->category == "Compressor");
    CHECK(parsed.effect->categoryId == 11);
    REQUIRE(parsed.effect->parameters.size() == 7);
    CHECK(parsed.effect->parameters[0].id == "Compressor Attack");
    CHECK(parsed.effect->parameters[0].value == "0.625");
    CHECK(parsed.effect->parameters[0].pKind == "93");
    CHECK(parsed.effect->parameters[0].pSubIndex == "0");
    CHECK(parsed.effect->parameters[6].id == "Compressor Dry / Wet");
    CHECK(parsed.effect->parameters[6].value == "0.375");
    CHECK(parsed.effect->parameters[6].pKind == "99");
    CHECK(text->find("Bitcrusher") == std::string::npos);
    CHECK(text->find("enabled") == std::string::npos);
    CHECK(text->find("Effect 2") == std::string::npos);
    CHECK(text->find("EFFECT_CHAIN") == std::string::npos);
    CHECK(text->find("routingKind") == std::string::npos);
    CHECK(text->find("\n") != std::string::npos);
    CHECK(text->find('\n', 0) == text->find("\r\n") + 1);
    CHECK(std::count(text->begin(), text->end(), '\n') == std::count(text->begin(), text->end(), '\r'));
    CHECK(emitEffectPreset(*parsed.effect) == *text);
    CHECK(*document->bytes() == original);
    CHECK_FALSE(emitEffectPreset(*document, 2, "invalid").has_value());
    CHECK_FALSE(emitEffectPreset(*document, 2, "ABCDEF0123456789ABCDEF0123456789").has_value());
    CHECK_FALSE(emitEffectPreset(*document, 0, uuid).has_value());
    CHECK_FALSE(emitEffectPreset(*document, 13, uuid).has_value());
    CHECK_FALSE(emitEffectPreset(*document, 3, uuid).has_value());
}

TEST_CASE("single-effect export shares known type and parameter identities and exact defaults")
{
    const auto uuid = "abcdef0123456789abcdef0123456789";
    for (int index = 1; index <= 16; ++index)
    {
        const auto type = static_cast<EffectType>(index);
        auto document = full();
        document = edited(document, planEffectType(*document, 12, type));
        const auto text = emitEffectPreset(*document, 12, uuid);
        REQUIRE(text.has_value());
        const auto parsed = parseEffectPreset(*text);
        REQUIRE(parsed.valid());
        CHECK(parsed.effect->categoryId == static_cast<unsigned int>(index));
        CHECK(parsed.effect->parameters.size() == effectSettings(type).size());
        if (type == EffectType::Bitcrusher)
        {
            CHECK(parsed.effect->category == "Bitcrusher");
            CHECK(parsed.effect->parameters[0].pKind == "15");
        }
        if (type == EffectType::Chorus)
        {
            CHECK(parsed.effect->category == "Chorus");
            CHECK(parsed.effect->parameters[0].pKind == "28");
        }
        if (type == EffectType::SimpleDelay)
        {
            CHECK(parsed.effect->parameters[1].id == "Delay Left Feedback");
            CHECK(parsed.effect->parameters[1].pKind == "47");
            CHECK(parsed.effect->parameters[5].id == "Delay Right Wet");
            CHECK(parsed.effect->parameters[5].pKind == "51");
        }
        if (type == EffectType::Eq)
        {
            CHECK(parsed.effect->parameters[4].id == "EQ Gain 2");
            CHECK(parsed.effect->parameters[4].pKind == "78");
            CHECK(parsed.effect->parameters[4].pSubIndex == "1");
        }
    }
    auto document = full();
    document = edited(document, planEffectType(*document, 1, EffectType::Compressor));
    const auto missing = replace(*document->bytes(),
        "  <PARAM id=\"Effect 1 Compressor Attack\" value=\"0.2000666856765747\"/>\r\n", "");
    const auto parsed = parse(missing);
    REQUIRE(parsed.valid());
    const auto text = emitEffectPreset(*parsed.document, 1, uuid);
    REQUIRE(text.has_value());
    const auto effect = parseEffectPreset(*text);
    REQUIRE(effect.valid());
    REQUIRE_FALSE(effect.effect->parameters.empty());
    CHECK(effect.effect->parameters[0].value == "0.2000666856765747");
}

TEST_CASE("single-effect export rejects selected invalid state and ignores invalid neighbor settings")
{
    const auto uuid = "abcdef0123456789abcdef0123456789";
    auto document = full();
    document = edited(document, planEffectType(*document, 1, EffectType::Compressor));
    document = edited(document, planEffectType(*document, 2, EffectType::Filter));
    document = edited(document, planParamValue(*document, "Effect 2 Filter Type", "7.5"));
    CHECK(emitEffectPreset(*document, 1, uuid).has_value());
    CHECK_FALSE(emitEffectPreset(*document, 2, uuid).has_value());
    document = edited(document, planParamValue(*document, "Effect 1 Compressor Attack", "1.25"));
    CHECK_FALSE(emitEffectPreset(*document, 1, uuid).has_value());
    document = edited(document, planParamValue(*document, "Effect 1 Compressor Attack", "0.5"));
    CHECK(emitEffectPreset(*document, 1, uuid).has_value());
    document = edited(document, planParamValue(*document, "Effect 1 Enabled", "2.0"));
    CHECK_FALSE(emitEffectPreset(*document, 1, uuid).has_value());
    document = edited(document, planParamValue(*document, "Effect 1 Enabled", "1.0"));
    const auto mismatch = replace(*document->bytes(), "categoryId=\"11\"", "categoryId=\"4\"");
    const auto parsed = parse(mismatch);
    REQUIRE(parsed.valid());
    CHECK_FALSE(emitEffectPreset(*parsed.document, 1, uuid).has_value());
}

TEST_CASE("single-effect load applies same-type settings atomically and leaves target power exact")
{
    const auto uuid = "abcdef0123456789abcdef0123456789";
    auto source = full();
    source = edited(source, planEffectType(*source, 1, EffectType::Compressor));
    source = edited(source, planParamValue(*source, "Effect 1 Compressor Attack", "0.625"));
    const auto text = emitEffectPreset(*source, 1, uuid);
    REQUIRE(text.has_value());
    const auto file = parseEffectPreset(*text);
    REQUIRE(file.valid());

    auto target = full();
    target = edited(target, planEffectType(*target, 2, EffectType::Compressor));
    target = edited(target, planParamValue(*target, "Effect 2 Enabled", "0.000"));
    target = edited(target, planEffectType(*target, 3, EffectType::Chorus));
    const auto before = *target->bytes();
    const auto plan = planEffectPresetLoad(*target, 2, *file.effect);
    REQUIRE(plan.valid());
    REQUIRE(plan.plan.edits.size() == 1);
    CHECK(plan.plan.edits[0].fieldId == "PARAM.Effect 2 Compressor Attack.value");
    target = edited(target, plan);
    CHECK(target->bytes()->find("id=\"Effect 2 Enabled\" value=\"0.000\"") != std::string::npos);
    CHECK(target->bytes()->find("id=\"Effect 2 Compressor Attack\" value=\"0.625\"") != std::string::npos);
    const auto noOp = planEffectPresetLoad(*target, 2, *file.effect);
    REQUIRE(noOp.valid());
    CHECK(noOp.plan.edits.empty());
    const auto unchanged = *target->bytes();
    for (const auto slot : {0U, 1U, 3U, 13U})
    {
        const auto rejected = planEffectPresetLoad(*target, slot, *file.effect);
        CHECK_FALSE(rejected.valid());
        CHECK(rejected.plan.edits.empty());
    }
    auto invalid = *file.effect;
    invalid.parameters[0].pKind = "94";
    CHECK_FALSE(planEffectPresetLoad(*target, 2, invalid).valid());
    invalid = *file.effect;
    invalid.parameters[0].value = "1.25";
    CHECK_FALSE(planEffectPresetLoad(*target, 2, invalid).valid());
    invalid = *file.effect;
    invalid.parameters[0].id = "Unknown";
    CHECK_FALSE(planEffectPresetLoad(*target, 2, invalid).valid());
    invalid = *file.effect;
    invalid.parameters.clear();
    CHECK_FALSE(planEffectPresetLoad(*target, 2, invalid).valid());
    CHECK(*target->bytes() == unchanged);
    CHECK(before != unchanged);
}
