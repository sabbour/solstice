#include "EffectPreset.h"

#include <doctest/doctest.h>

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
