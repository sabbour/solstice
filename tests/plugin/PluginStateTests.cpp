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
    bytes[4] = 2;

    const auto decoded =
        solstice::plugin::decodePluginState (
            bytes.data(), bytes.size());

    CHECK(
        decoded.status
        == solstice::plugin::PluginStateDecode::Status::UnsupportedVersion);
    CHECK(decoded.opaque == bytes);
    CHECK_FALSE(decoded.error.empty());
}
