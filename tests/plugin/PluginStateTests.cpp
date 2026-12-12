#include <doctest/doctest.h>

#include "PluginState.h"

#include <algorithm>
#include <string>

TEST_CASE("plugin state round trips exact preset bytes and controls")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "<preset>requested\r\nopaque</preset>";
    state.requestedPreset.push_back ('\0');
    state.requestedPreset += "binary";
    state.acceptedPreset = "<preset>accepted\nopaque</preset>";
    state.performance = {0.1F, 0.2F, 0.3F, 0.4F, 0.5F, 0.6F};
    state.mpe = {solstice::plugin::PluginMpeMode::Upper, 7};

    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto decoded =
        solstice::plugin::decodePluginState (
            bytes.data(), bytes.size());

    REQUIRE(decoded.valid());
    CHECK(decoded.state.requestedPreset == state.requestedPreset);
    CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    CHECK(decoded.state.performance == state.performance);
    CHECK(
        decoded.state.mpe.mode
        == solstice::plugin::PluginMpeMode::Upper);
    CHECK(decoded.state.mpe.memberChannels == 7);
}

TEST_CASE("plugin state rejects corrupt lengths and values")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    auto bytes = solstice::plugin::encodePluginState (state);
    bytes[8] = 0xFF;
    CHECK_FALSE(
        solstice::plugin::decodePluginState (
            bytes.data(), bytes.size()).valid());

    bytes = solstice::plugin::encodePluginState (state);
    bytes[24] = 0x00;
    bytes[25] = 0x00;
    bytes[26] = 0xC0;
    bytes[27] = 0x7F;
    CHECK_FALSE(
        solstice::plugin::decodePluginState (
            bytes.data(), bytes.size()).valid());
}

TEST_CASE("plugin state preserves a framed unknown version")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    auto bytes = solstice::plugin::encodePluginState (state);
    bytes[4] = 3;

    const auto decoded =
        solstice::plugin::decodePluginState (
            bytes.data(), bytes.size());

    CHECK(
        decoded.status
        == solstice::plugin::PluginStateDecode::Status::UnsupportedVersion);
    CHECK(decoded.opaque == bytes);
    CHECK_FALSE(decoded.error.empty());
}

TEST_CASE("plugin state round trips the editor document")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    state.document.path = "C:\\Users\\Ana\\Presets\\Gl\xC3\xBC\x63k.equatorpreset";
    state.document.source = solstice::plugin::PluginDocumentSource::UserFile;
    state.document.savedDigest = std::string (64, 'A');
    state.document.editorScale = 0.91F;

    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto decoded =
        solstice::plugin::decodePluginState (bytes.data(), bytes.size());

    REQUIRE(decoded.valid());
    CHECK(decoded.version == 2);
    CHECK(decoded.state.document.path == state.document.path);
    CHECK(
        decoded.state.document.source
        == solstice::plugin::PluginDocumentSource::UserFile);
    CHECK(decoded.state.document.savedDigest == state.document.savedDigest);
    CHECK(decoded.state.document.editorScale == 0.91F);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);

    auto changed = bytes;
    changed.back() = 'g';
    CHECK_FALSE(
        solstice::plugin::decodePluginState (
            changed.data(), changed.size()).valid());
    changed = bytes;
    changed.pop_back();
    CHECK_FALSE(
        solstice::plugin::decodePluginState (
            changed.data(), changed.size()).valid());

    state.document.editorScale = 0.5F;
    CHECK_THROWS(static_cast<void> (solstice::plugin::encodePluginState (state)));
}

TEST_CASE("plugin state rejects a document path that is not valid UTF-8")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    state.document.source = solstice::plugin::PluginDocumentSource::UserFile;

    const std::string prefix = "C:\\Presets\\";
    const std::string suffix = ".equatorpreset";
    struct Case
    {
        const char* name;
        std::string text;
    };
    const Case cases[] {
        {"overlong", prefix + "\xC0\xAF" + suffix},
        {"overlong three bytes", prefix + "\xE0\x80\xAF" + suffix},
        {"surrogate", prefix + "\xED\xA0\x80" + suffix},
        {"truncated", prefix + "Pad\xE2\x82"},
        {"invalid continuation", prefix + "\xE2\x28\xA1" + suffix},
        {"NUL byte", prefix + std::string ("a\0b", 3) + suffix},
    };
    for (const auto& item : cases)
    {
        CAPTURE(item.name);
        state.document.path = item.text;
        const auto bytes = solstice::plugin::encodePluginState (state);
        const auto decoded =
            solstice::plugin::decodePluginState (bytes.data(), bytes.size());
        CHECK(
            decoded.status
            == solstice::plugin::PluginStateDecode::Status::Corrupt);
        CHECK(decoded.state.document.path.empty());
    }

    state.document.path = prefix + "Caf\xC3\xA9 \xE2\x9C\x93 \xF0\x9F\x8E\xB9" + suffix;
    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto decoded =
        solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.document.path == state.document.path);
}

TEST_CASE("plugin state decodes a version 1 frame with a default document")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    auto bytes = solstice::plugin::encodePluginState (state);
    bytes.resize (52 + state.requestedPreset.size() + state.acceptedPreset.size());
    bytes[4] = 1;

    const auto decoded =
        solstice::plugin::decodePluginState (bytes.data(), bytes.size());

    REQUIRE(decoded.valid());
    CHECK(decoded.version == 1);
    CHECK(decoded.state.requestedPreset == "requested");
    CHECK(decoded.state.document.path.empty());
    CHECK(decoded.state.document.savedDigest.empty());
    CHECK(
        decoded.state.document.editorScale
        == solstice::plugin::defaultEditorScale);
}