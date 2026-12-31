#include <doctest/doctest.h>

#include "PluginState.h"
#include "Preset.h"

#include <algorithm>
#include <string>

constexpr std::size_t routesAndGestures = 36 + 1;

TEST_CASE("project state keeps each Smart Chord gesture and opens version 9 with all gestures off")
{
    using namespace solstice::plugin;
    using namespace solstice::synth;
    PluginState state;
    state.performanceConfig.chords = dreamySmartChords();
    state.performanceConfig.routes[0][1] = {ArpSource::Press1, -24, true};
    for (const auto field : {&ChordGestures::press, &ChordGestures::glide, &ChordGestures::slide,
                             &ChordGestures::strike, &ChordGestures::lift})
    {
        auto& gestures = state.performanceConfig.chords.gestures;
        gestures = {};
        gestures.*field = true;
        auto bytes = encodePluginState (state);
        REQUIRE_FALSE(bytes.empty());
        const auto decoded = decodePluginState (bytes.data(), bytes.size());
        REQUIRE(decoded.valid());
        CHECK(samePerformanceConfig (state.performanceConfig, decoded.state.performanceConfig));
        bytes.back() |= 0x20;
        CHECK_FALSE(decodePluginState (bytes.data(), bytes.size()).valid());
        bytes.pop_back();
        CHECK_FALSE(decodePluginState (bytes.data(), bytes.size()).valid());
        bytes[4] = 9;
        const auto legacy = decodePluginState (bytes.data(), bytes.size());
        REQUIRE(legacy.valid());
        gestures = {};
        CHECK(samePerformanceConfig (state.performanceConfig, legacy.state.performanceConfig));
    }
}

TEST_CASE("Dreamy restores the edited sound and gesture switches")
{
    using namespace solstice;
    const auto dreamy = preset::makeDreamyPreset();
    REQUIRE(dreamy.get() != nullptr);
    const auto edited = preset::apply(*dreamy, preset::planParamValue(*dreamy, "Source 1 Level", "0.42").plan);
    REQUIRE(edited.valid());
    plugin::PluginState state;
    state.requestedPreset = state.acceptedPreset = *edited.document->bytes();
    state.performanceConfig.chords = synth::dreamySmartChords();
    state.performanceConfig.chords.gestures.glide = false;
    const auto bytes = plugin::encodePluginState(state);
    const auto decoded = plugin::decodePluginState(bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.requestedPreset == state.requestedPreset);
    CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    CHECK(synth::samePerformanceConfig(decoded.state.performanceConfig, state.performanceConfig));
}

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

TEST_CASE("pattern routes keep the two sound payloads and restore signed amounts and bypass per layer")
{
    using namespace solstice::plugin;
    using solstice::synth::ArpSource;
    PluginState state;
    state.requestedPreset = std::string ("a\0b", 3);
    state.acceptedPreset = "opaque\r\n\xff";
    auto& routes = state.performanceConfig.routes;
    routes[0][0] = {ArpSource::MultiMod1, 1, false};
    routes[0][1] = {ArpSource::MultiMod1, 25, false};
    routes[1][1] = {ArpSource::Press4, -99, true};
    routes[1][2] = {ArpSource::Lfo5, 32, false};
    routes[2][3] = {ArpSource::Math4, -32, false};
    const auto bytes = encodePluginState (state);
    const auto decoded = decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.performanceConfig.routes == routes);
    CHECK(decoded.state.requestedPreset == state.requestedPreset);
    CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    CHECK(encodePluginState (decoded.state) == bytes);

    routes[1][1] = {};
    const auto removed = encodePluginState (state);
    const auto restored = decodePluginState (removed.data(), removed.size());
    REQUIRE(restored.valid());
    CHECK(restored.state.performanceConfig.routes == routes);
    CHECK(restored.state.requestedPreset == state.requestedPreset);
    CHECK(restored.state.acceptedPreset == state.acceptedPreset);
}

TEST_CASE("pattern routes reject invalid source IDs, signed amounts, bypass flags and extra bytes")
{
    using namespace solstice::plugin;
    PluginState state;
    state.performanceConfig.routes[0][0] = {solstice::synth::ArpSource::Lfo1, 16, true};
    const auto bytes = encodePluginState (state);
    const auto rejects = [&] (std::size_t offset, std::uint8_t value)
    {
        auto bad = bytes;
        bad[bad.size() - routesAndGestures + offset] = value;
        CHECK(decodePluginState (bad.data(), bad.size()).status == PluginStateDecode::Status::Corrupt);
    };
    rejects (0, 16);
    rejects (0, 0);
    rejects (1, 17);
    rejects (1, 239); // -17
    rejects (2, 2);
    rejects (35, 1); // An empty route cannot have bypass on.
    auto extra = bytes;
    extra.push_back (0);
    CHECK_FALSE(decodePluginState (extra.data(), extra.size()).valid());
    state.performanceConfig.routes[0][0].amount = -257;
    CHECK_THROWS(static_cast<void> (encodePluginState (state)));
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
    bytes[4] = static_cast<std::uint8_t> (solstice::plugin::stateFormatVersion + 1);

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
    CHECK(decoded.version == 10);
    CHECK(decoded.state.document.path == state.document.path);
    CHECK(
        decoded.state.document.source
        == solstice::plugin::PluginDocumentSource::UserFile);
    CHECK(decoded.state.document.savedDigest == state.document.savedDigest);
    CHECK(decoded.state.document.editorScale == 0.91F);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);

    auto changed = bytes;
    changed[changed.size() - routesAndGestures - 108] = 'g';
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

TEST_CASE("plugin state restores all performance settings without pad contacts")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    auto& config = state.performanceConfig;
    config.chords.enabled = true;
    config.chords.root = 11;
    config.chords.scale = solstice::synth::PerformanceScale::Major;
    for (std::size_t i = 0; i < config.chords.shapes.size(); ++i)
        config.chords.shapes[i] = static_cast<solstice::synth::ChordShape> (i % 8);
    config.chords.shapes[0] = solstice::synth::ChordShape::DoubleFifth;
    config.chords.bass = false;
    config.chords.invert = true;
    config.chords.strum = -100;
    config.chords.subdivision = 0;
    config.arpeggiator = true;
    config.patternId = 255;
    for (std::size_t i = 0; i < config.layers.size(); ++i)
    {
        auto& layer = config.layers[i];
        layer.hits = static_cast<int> (i + 12);
        layer.offset = static_cast<int> (i + 1);
        layer.rate = 128;
        layer.feel = solstice::synth::ArpFeel::Dotted;
        layer.fineSubdivision = i == 0 ? -1 : static_cast<int> (i);
        layer.octaves = static_cast<int> (i + 2);
        layer.order = i == 1 ? solstice::synth::ArpOrder::ChordRepeat : solstice::synth::ArpOrder::Random;
        layer.gate = 100;
    }
    config.swing = 75;
    config.hold = true;
    config.sync = false;
    config.freeBeatMs = 2000;
    config.audioEffects = true;
    for (std::size_t i = 0; i < config.pads.size(); ++i)
    {
        auto& pad = config.pads[i];
        pad.x = static_cast<float> (i) / 4.0F;
        pad.y = 1.0F - pad.x;
        pad.hold = i % 2 == 0;
        pad.contact = true;
    }
    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto decoded = solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    auto saved = config;
    for (auto& pad : saved.pads)
        pad.contact = false;
    CHECK(solstice::synth::samePerformanceConfig (decoded.state.performanceConfig, saved));
    // The 92-byte performance record precedes the 13 tuning, clock and MIDI bytes.
    const auto record = bytes.size() - routesAndGestures - 13 - 92;
    CHECK(bytes[record + 3] == 8);
    CHECK(bytes[record + 27] == 7);
    CHECK(bytes[record + 35] == 8);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);
    auto bad = bytes;
    bad[bad.size() - routesAndGestures - 11] = 12;
    CHECK_FALSE(solstice::plugin::decodePluginState (bad.data(), bad.size()).valid());
    bad = bytes;
    bad[bad.size() - routesAndGestures - 107] = 0;
    CHECK_FALSE(solstice::plugin::decodePluginState (bad.data(), bad.size()).valid());
    bad = bytes;
    bad.pop_back();
    CHECK_FALSE(solstice::plugin::decodePluginState (bad.data(), bad.size()).valid());
    config.chords.shapes[11] = static_cast<solstice::synth::ChordShape> (9);
    CHECK_THROWS(static_cast<void> (solstice::plugin::encodePluginState (state)));
    config.chords.shapes[11] = solstice::synth::ChordShape::Off;
    config.layers[1].order = static_cast<solstice::synth::ArpOrder> (9);
    CHECK_THROWS(static_cast<void> (solstice::plugin::encodePluginState (state)));
    config.layers[1].order = solstice::synth::ArpOrder::ChordRepeat;
    config.chords.strum = 101;
    CHECK_THROWS(static_cast<void> (solstice::plugin::encodePluginState (state)));
}

TEST_CASE("plugin state rejects invalid clocks and restores version 6 with the DAW clock")
{
    using namespace solstice::plugin;
    PluginState state;
    state.clock = {false, 101.75F};
    auto bytes = encodePluginState (state);
    const auto decoded = decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK_FALSE(decoded.state.clock.external);
    CHECK(decoded.state.clock.userBpm == 101.75F);
    bytes[bytes.size() - routesAndGestures - 10] = 2;
    CHECK_FALSE(decodePluginState (bytes.data(), bytes.size()).valid());
    bytes[bytes.size() - routesAndGestures - 10] = 1;
    bytes[bytes.size() - routesAndGestures - 6] = 0;
    CHECK_FALSE(decodePluginState (bytes.data(), bytes.size()).valid());
    bytes.resize (bytes.size() - routesAndGestures - 10);
    bytes[4] = 6;
    const auto older = decodePluginState (bytes.data(), bytes.size());
    REQUIRE(older.valid());
    CHECK(older.state.clock.external);
    CHECK(older.state.clock.userBpm == 120.0F);
}

// Remove gestures, routes, note settings, clock and Arp start to restore the 91-byte record of versions 3 to 5.
std::vector<std::uint8_t> versionFiveFrame (std::vector<std::uint8_t> bytes)
{
    bytes.resize (bytes.size() - routesAndGestures - 10);
    bytes.erase (bytes.end() - 4);
    bytes[bytes.size() - 96] = 91;
    bytes[4] = 5;
    return bytes;
}

TEST_CASE("project versions 1 through 8 restore empty pattern routes")
{
    using namespace solstice::plugin;
    PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    state.performanceConfig.layers[2].hits = 13;
    state.performanceConfig.routes[2][2] = {solstice::synth::ArpSource::Lfo2, -5, false};
    const auto current = encodePluginState (state);
    const solstice::synth::PerformanceConfig defaults;
    for (std::uint8_t version = 1; version <= 8; ++version)
    {
        CAPTURE(version);
        auto bytes = current;
        if (version <= 2)
            bytes.resize (52 + state.requestedPreset.size() + state.acceptedPreset.size() + (version == 2 ? 12 : 0));
        else if (version <= 5)
        {
            bytes = versionFiveFrame (bytes);
            bytes.resize (bytes.size() - (version == 3 ? 3 : version == 4 ? 2 : 0));
        }
        else
            bytes.resize (bytes.size() - routesAndGestures - (version == 6 ? 10 : version == 7 ? 5 : 0));
        bytes[4] = version;
        const auto decoded = decodePluginState (bytes.data(), bytes.size());
        REQUIRE(decoded.valid());
        CHECK(decoded.state.performanceConfig.routes == defaults.routes);
        CHECK(decoded.state.performanceConfig.layers[2].hits == (version >= 3 ? 13 : 0));
        CHECK(decoded.state.requestedPreset == state.requestedPreset);
        CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    }
}

TEST_CASE("a saved Free beat keeps its exact milliseconds across project versions")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    state.performanceConfig.sync = false;
    state.performanceConfig.freeBeatMs = 731;
    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto legacy = versionFiveFrame (bytes);
    const auto decoded = solstice::plugin::decodePluginState (legacy.data(), legacy.size());
    REQUIRE(decoded.valid());
    CHECK_FALSE(decoded.state.performanceConfig.sync);
    CHECK(decoded.state.performanceConfig.freeBeatMs == 731);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);
}

TEST_CASE("plugin version 2 restores default performance settings")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "requested";
    state.acceptedPreset = "accepted";
    auto bytes = solstice::plugin::encodePluginState (state);
    bytes.resize (bytes.size() - routesAndGestures - 107);
    bytes[4] = 2;
    const auto decoded = solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.version == 2);
    CHECK(solstice::synth::samePerformanceConfig (decoded.state.performanceConfig, {}));
}
TEST_CASE("plugin state stores tuning and migrates version 4 Quarter tones")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "<preset>requested\r\nopaque</preset>";
    state.acceptedPreset = "<preset>accepted</preset>";
    state.quarterTones = true;
    auto bytes = solstice::plugin::encodePluginState (state);
    REQUIRE(bytes[4] == 10);
    REQUIRE(bytes[bytes.size() - routesAndGestures - 13] == 1);
    const auto decoded = solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.version == 10);
    CHECK(decoded.state.quarterTones);
    CHECK(decoded.state.requestedPreset == state.requestedPreset);
    CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);

    // A version 4 frame stores one switch byte after the performance block.
    auto legacy = versionFiveFrame (bytes);
    legacy.resize (legacy.size() - 3);
    legacy.push_back (1);
    legacy[4] = 4;
    const auto older = solstice::plugin::decodePluginState (legacy.data(), legacy.size());
    REQUIRE(older.valid());
    CHECK(older.version == 4);
    CHECK(older.state.quarterTones);
    CHECK(older.state.tuningMode == solstice::synth::TuningMode::QuarterToneKeys);
    CHECK(older.state.requestedPreset == state.requestedPreset);

    legacy.back() = 0;
    const auto standard = solstice::plugin::decodePluginState (
        legacy.data(), legacy.size());
    REQUIRE(standard.valid());
    CHECK_FALSE(standard.state.quarterTones);
    CHECK(standard.state.tuningMode == solstice::synth::TuningMode::Standard);

    auto invalid = bytes;
    invalid[invalid.size() - routesAndGestures - 11] = 12;
    CHECK(solstice::plugin::decodePluginState (invalid.data(), invalid.size()).status
          == solstice::plugin::PluginStateDecode::Status::Corrupt);
    auto missing = bytes;
    missing.pop_back();
    CHECK_FALSE(solstice::plugin::decodePluginState (missing.data(), missing.size()).valid());
}

TEST_CASE("plugin state stores Bayati and tonic without changing preset bytes")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "<opaque requested>\r\n";
    state.acceptedPreset = "<opaque accepted>";
    state.tuningMode = solstice::synth::TuningMode::Maqam;
    state.maqamProfile = solstice::synth::MaqamProfile::BayatiNahawand;
    state.maqamTonic = 11;
    const auto bytes = solstice::plugin::encodePluginState (state);
    const auto decoded =
        solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.tuningMode == state.tuningMode);
    CHECK(decoded.state.maqamProfile == state.maqamProfile);
    CHECK(decoded.state.maqamTonic == state.maqamTonic);
    CHECK(decoded.state.requestedPreset == state.requestedPreset);
    CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);
}

TEST_CASE("plugin state stores every new Maqam profile and rejects an unknown ID")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "<opaque requested>\r\n";
    state.acceptedPreset = "<opaque accepted>";
    state.tuningMode = solstice::synth::TuningMode::Maqam;
    state.maqamTonic = 11;
    for (const auto profile : {
             solstice::synth::MaqamProfile::HijazRast,
             solstice::synth::MaqamProfile::Suznak,
             solstice::synth::MaqamProfile::BayatiRast,
             solstice::synth::MaqamProfile::Nairuz})
    {
        state.maqamProfile = profile;
        const auto bytes = solstice::plugin::encodePluginState (state);
        const auto decoded =
            solstice::plugin::decodePluginState (bytes.data(), bytes.size());
        REQUIRE(decoded.valid());
        CHECK(decoded.state.maqamProfile == profile);
        CHECK(decoded.state.maqamTonic == 11);
        CHECK(decoded.state.requestedPreset == state.requestedPreset);
        CHECK(decoded.state.acceptedPreset == state.acceptedPreset);
        CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);
    }

    auto invalid = solstice::plugin::encodePluginState (state);
    invalid[invalid.size() - routesAndGestures - 12] = 6;
    CHECK(solstice::plugin::decodePluginState (
              invalid.data(), invalid.size()).status
          == solstice::plugin::PluginStateDecode::Status::Corrupt);
}

TEST_CASE("plugin state stores Arp start and older states restore Key press")
{
    solstice::plugin::PluginState state;
    state.requestedPreset = "<opaque requested>\r\n";
    state.acceptedPreset = "<opaque accepted>";
    state.performanceConfig.arpeggiator = true;
    state.performanceConfig.arpStart = solstice::synth::ArpStart::DawGrid;
    const auto bytes = solstice::plugin::encodePluginState (state);
    REQUIRE(bytes[4] == 10);
    REQUIRE(bytes[bytes.size() - routesAndGestures - 14] == 1);
    const auto decoded = solstice::plugin::decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.performanceConfig.arpStart == solstice::synth::ArpStart::DawGrid);
    CHECK(solstice::synth::samePerformanceConfig (decoded.state.performanceConfig, state.performanceConfig));
    CHECK(solstice::plugin::encodePluginState (decoded.state) == bytes);

    const auto legacy = versionFiveFrame (bytes);
    const auto older = solstice::plugin::decodePluginState (legacy.data(), legacy.size());
    REQUIRE(older.valid());
    CHECK(older.version == 5);
    CHECK(older.state.performanceConfig.arpeggiator);
    CHECK(older.state.performanceConfig.arpStart == solstice::synth::ArpStart::KeyPress);
    CHECK(older.state.requestedPreset == state.requestedPreset);

    auto invalid = bytes;
    invalid[invalid.size() - routesAndGestures - 14] = 2;
    CHECK(solstice::plugin::decodePluginState (invalid.data(), invalid.size()).status
          == solstice::plugin::PluginStateDecode::Status::Corrupt);
    auto mixed = legacy;
    mixed[4] = 6;
    CHECK_FALSE(solstice::plugin::decodePluginState (mixed.data(), mixed.size()).valid());
}

TEST_CASE("plugin state rejects unknown bend choices and opens version 7 with note defaults")
{
    using namespace solstice::plugin;
    PluginState state;
    state.mpe = {PluginMpeMode::Standard, 9, {16, 96, 0, 36}, true};
    auto bytes = encodePluginState (state);
    auto decoded = decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.mpe.standardUpperZone);
    CHECK(decoded.state.mpe.notes.standardChannel == 16);
    bytes[bytes.size() - routesAndGestures - 2] = 13;
    CHECK_FALSE(decodePluginState (bytes.data(), bytes.size()).valid());
    bytes.resize (bytes.size() - routesAndGestures - 5);
    bytes[4] = 7;
    decoded = decodePluginState (bytes.data(), bytes.size());
    REQUIRE(decoded.valid());
    CHECK(decoded.state.mpe.mode == PluginMpeMode::Standard);
    CHECK(decoded.state.mpe.notes.standardChannel == 0);
    CHECK(decoded.state.mpe.notes.standardBend == 2);
    CHECK(decoded.state.mpe.notes.memberBend == 48);
    CHECK(decoded.state.mpe.notes.globalBend == 12);
}