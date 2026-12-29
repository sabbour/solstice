#include <doctest/doctest.h>

#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetReload.h"
#include "PresetStateAdapter.h"
#include "../../tools/vst3-probe/RawStateWait.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

namespace
{
using solstice::host::PluginStateBlob;
using solstice::host::PresetReload;
using solstice::host::PresetReloadAction;

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

PluginStateBlob playerState (const int synthGraphNodeId = 5)
{
    juce::ValueTree player ("RoliStudioPlayer");
    juce::ValueTree graph ("PluginGraph");
    graph.appendChild (
        juce::ValueTree ("MidiInspector")
            .setProperty ("graphNodeId", 1, nullptr),
        nullptr);
    graph.appendChild (
        juce::ValueTree ("Equator")
            .setProperty ("graphNodeId", synthGraphNodeId, nullptr)
            .setProperty ("presetUid", "old", nullptr),
        nullptr);
    player.appendChild (graph, nullptr);

    juce::MemoryOutputStream chunk;
    player.writeToStream (chunk);
    chunk.writeString ("tail");

    juce::MemoryOutputStream component;
    component.write ("VstW", 4);
    component.writeIntBigEndian (8);
    component.writeIntBigEndian (1);
    component.writeIntBigEndian (0);
    component.write ("CcnK", 4);
    component.writeIntBigEndian (
        static_cast<int> (0xB0 - 0x18 + chunk.getDataSize()));
    component.write ("FBCh", 4);
    component.writeIntBigEndian (2);
    component.write ("RSMe", 4);
    component.writeIntBigEndian (1);
    component.writeIntBigEndian (0);
    component.writeRepeatedByte (0, 128);
    component.writeIntBigEndian (
        static_cast<int> (chunk.getDataSize()));
    component.write (chunk.getData(), chunk.getDataSize());

    const auto xml =
        ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
         "<VST3PluginState><IComponent>"
         + component.getMemoryBlock().toBase64Encoding()
         + "</IComponent></VST3PluginState>")
            .toStdString();
    juce::MemoryOutputStream blob;
    blob.writeInt (0x21324356);
    blob.writeInt (static_cast<int> (xml.size()));
    blob.write (xml.data(), xml.size());
    blob.writeByte (0);

    const auto* data = static_cast<const std::byte*> (blob.getData());
    return {{data, data + blob.getDataSize()}, {}};
}

PluginStateBlob playerStateWithBadEquator2State (
    const int synthGraphNodeId = 5,
    const bool wrongCoreType = false)
{
    juce::MemoryBlock badData;
    if (wrongCoreType)
    {
        juce::MemoryOutputStream stream;
        const std::uint8_t header[] = {0x20, 0x00, 0x47, 0xFF};
        stream.write (header, sizeof (header));
        stream.writeString ("malformed-modern-core");
        juce::ValueTree wrongCore ("WrongCoreState");
        wrongCore.writeToStream (stream);
        badData = stream.getMemoryBlock();
    }
    else
    {
        const std::uint8_t badBytes[] = {0x01, 0x02, 0x03, 0x04, 0x05};
        badData.append (badBytes, sizeof (badBytes));
    }

    juce::ValueTree player ("RoliStudioPlayer");
    juce::ValueTree graph ("PluginGraph");
    graph.appendChild (
        juce::ValueTree ("MidiInspector")
            .setProperty ("graphNodeId", 1, nullptr),
        nullptr);
    graph.appendChild (
        juce::ValueTree ("Equator2")
            .setProperty ("graphNodeId", synthGraphNodeId, nullptr)
            .setProperty ("stateData", badData.toBase64Encoding(), nullptr),
        nullptr);
    player.appendChild (graph, nullptr);

    juce::MemoryOutputStream chunk;
    player.writeToStream (chunk);

    juce::MemoryOutputStream component;
    component.write ("VstW", 4);
    component.writeIntBigEndian (8);
    component.writeIntBigEndian (1);
    component.writeIntBigEndian (0);
    component.write ("CcnK", 4);
    component.writeIntBigEndian (
        static_cast<int> (0xB0 - 0x18 + chunk.getDataSize()));
    component.write ("FBCh", 4);
    component.writeIntBigEndian (2);
    component.write ("RSMe", 4);
    component.writeIntBigEndian (1);
    component.writeIntBigEndian (0);
    component.writeRepeatedByte (0, 128);
    component.writeIntBigEndian (
        static_cast<int> (chunk.getDataSize()));
    component.write (chunk.getData(), chunk.getDataSize());

    const auto xml =
        ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n"
         "<VST3PluginState><IComponent>"
         + component.getMemoryBlock().toBase64Encoding()
         + "</IComponent></VST3PluginState>")
            .toStdString();
    juce::MemoryOutputStream blob;
    blob.writeInt (0x21324356);
    blob.writeInt (static_cast<int> (xml.size()));
    blob.write (xml.data(), xml.size());
    blob.writeByte (0);

    const auto* data = static_cast<const std::byte*> (blob.getData());
    return {{data, data + blob.getDataSize()}, {}};
}

std::shared_ptr<const solstice::preset::PresetDocument> preset (
    const std::string& uuid)
{
    const auto bytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto parsed = solstice::preset::parse (bytes);
    REQUIRE(parsed.valid());
    const auto plan =
        solstice::preset::planRootUuid (*parsed.document, uuid);
    REQUIRE(plan.valid());
    const auto edited =
        solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE(edited.valid());
    return edited.document;
}

std::shared_ptr<const solstice::preset::PresetDocument> legacyPreset (
    const std::string& uuid)
{
    auto bytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto versionStart = bytes.find ("version=\"2.0.11\"");
    REQUIRE(versionStart != std::string::npos);
    bytes.replace (
        versionStart, std::string_view ("version=\"2.0.11\"").size(),
        "version=\"1.9.6\"");
    const auto parsed = solstice::preset::parse (bytes);
    REQUIRE(parsed.document);
    const auto plan =
        solstice::preset::planRootUuid (*parsed.document, uuid);
    REQUIRE(plan.valid());
    const auto edited =
        solstice::preset::apply (*parsed.document, plan.plan);
    REQUIRE(edited.document);
    return edited.document;
}

PluginStateBlob stateWith (
    const solstice::preset::PresetDocument& document,
    const PluginStateBlob& current)
{
    const auto state =
        solstice::host::PresetStateAdapter::build (document, current);
    REQUIRE(state.ok());
    return state;
}

std::shared_ptr<const solstice::preset::PresetDocument> withUnisonConnection (
    const solstice::preset::PresetDocument& document,
    const std::string& weight,
    std::size_t& connectionIndex)
{
    auto bytes = *document.bytes();
    connectionIndex = document.connections().size();
    const auto endMatrix = bytes.find ("</MODMATRIX>");
    REQUIRE(endMatrix != std::string::npos);
    bytes.insert (
        endMatrix,
        "    <CONNECTION source=\"Amp Envelope:0\" "
        "dest=\"Source 1:7\" weight=\"" + weight + "\">\n"
        "      <CURVE_STATE>\n"
        "        <NODE x=\"0.0\" y=\"0.0\" coef=\"0.0\"/>\n"
        "        <NODE x=\"1.0\" y=\"1.0\" coef=\"0.0\"/>\n"
        "      </CURVE_STATE>\n"
        "    </CONNECTION>\n");
    const auto parsed = solstice::preset::parse (bytes);
    REQUIRE(parsed.valid());
    return parsed.document;
}

void advanceUnsettled (PresetReload& reload,
                       const PluginStateBlob& readback)
{
    for (int poll = 0;
         poll < solstice::host::presetReloadMaximumPolls - 1;
         ++poll)
        CHECK(reload.onReadback (readback).kind
              == PresetReloadAction::Kind::Poll);
}
} // namespace

TEST_CASE("raw VST3 restore waits for UUID and all expected preset fields")
{
    solstice::host::LoadedPreset expected;
    expected.engineNode = "Equator2";
    expected.uuid = "expected";
    expected.version = "2.0.16";
    expected.values = {{"PARAM.Effect Routing Type.value", "2.0"},
                       {"PARAM.Source 1 Level.value", "0.5"}};
    auto actual = expected;
    actual.values["PARAM.Effect Routing Type.value"] = "1.0";
    CHECK(solstice::host::rawStateMatches (expected, actual));
    actual.values.erase ("PARAM.Source 1 Level.value");
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
    actual = expected;
    actual.uuid.clear();
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
    actual = expected;
    actual.engineNode = "Equator";
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
    actual = expected;
    actual.version = "2.0.11";
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
    actual = expected;
    actual.error = "transient";
    actual.transient = true;
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
    actual = expected;
    expected.values.clear();
    CHECK_FALSE(solstice::host::rawStateMatches (expected, actual));
}

TEST_CASE("preset reload completes on the first matching readback")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto current = playerState();
    PresetReload reload;
    const auto set = reload.start (
        7, *document, current, 0);
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);
    CHECK(set.revision == 7);

    const auto done = reload.onReadback (set.state);
    CHECK(done.kind == PresetReloadAction::Kind::Done);
    CHECK(done.revision == 7);
    CHECK(done.state.bytes == set.state.bytes);
}

TEST_CASE("preset reload matches same-uuid edit values")
{
    const auto oldDocument = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto plan = solstice::preset::planParamValue (
        *oldDocument, "Preset Level", "0.2");
    REQUIRE(plan.valid());
    const auto applied =
        solstice::preset::apply (*oldDocument, plan.plan);
    REQUIRE(applied.valid());

    PresetReload reload;
    const auto set = reload.start (
        8,
        *applied.document,
        playerState(),
        0,
        {{"PARAM.Preset Level.value", "0.2"}});
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    const auto oldReadback =
        stateWith (*oldDocument, playerState());
    CHECK(reload.onReadback (oldReadback).kind
          == PresetReloadAction::Kind::Poll);
    const auto done = reload.onReadback (set.state);
    CHECK(done.kind == PresetReloadAction::Kind::Done);
    CHECK(done.state.bytes == set.state.bytes);
}

TEST_CASE("preset reload compares a scaled Studio Player value")
{
    const auto written = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto plan = solstice::preset::planParamValue (
        *written, "Source 1 Wavetable Unison", "1.0");
    REQUIRE(plan.valid());
    const auto applied =
        solstice::preset::apply (*written, plan.plan);
    REQUIRE(applied.valid());

    const auto scaledPlan = solstice::preset::planParamValue (
        *written,
        "Source 1 Wavetable Unison",
        "0.4444444477558136");
    REQUIRE(scaledPlan.valid());
    const auto scaled =
        solstice::preset::apply (*written, scaledPlan.plan);
    REQUIRE(scaled.valid());

    PresetReload reload;
    const auto set = reload.start (
        12,
        *applied.document,
        playerState(),
        0,
        {{"PARAM.Source 1 Wavetable Unison.value",
          "1.0",
          4.0 / 9.0}});
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    CHECK(reload.onReadback(stateWith(*written, playerState())).kind
          == PresetReloadAction::Kind::Poll);
    const auto done =
        reload.onReadback(stateWith(*scaled.document, playerState()));
    CHECK(done.kind == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload compares a scaled Studio Player route weight")
{
    const auto base = preset (
        "848d262d8ecb4782b64c0cf785589366");
    std::size_t connectionIndex = 0;
    const auto written =
        withUnisonConnection (*base, "0.9", connectionIndex);
    const auto scaled =
        withUnisonConnection (*base, "0.4", connectionIndex);

    PresetReload reload;
    const auto field =
        "MODMATRIX.connection." + std::to_string(connectionIndex)
        + ".weight";
    const auto set = reload.start (
        13,
        *written,
        playerState(),
        0,
        {{field, "0.9", 4.0 / 9.0}});
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    CHECK(reload.onReadback(
              stateWith(*written, playerState())).kind
          == PresetReloadAction::Kind::Poll);
    const auto done =
        reload.onReadback(stateWith(*scaled, playerState()));
    CHECK(done.kind == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload accepts float-widened readback and rejects different values")
{
    const auto written = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto widenedPlan = solstice::preset::planParamValue (
        *written, "Preset Level", "0.4444444477558136");
    REQUIRE(widenedPlan.valid());
    const auto widened =
        solstice::preset::apply (*written, widenedPlan.plan);
    REQUIRE(widened.valid());

    const auto differentPlan = solstice::preset::planParamValue (
        *written, "Preset Level", "0.5");
    REQUIRE(differentPlan.valid());
    const auto different =
        solstice::preset::apply (*written, differentPlan.plan);
    REQUIRE(different.valid());

    PresetReload reload;
    const auto set = reload.start (
        14,
        *widened.document,
        playerState(),
        0,
        {{"PARAM.Preset Level.value", "0.4444444444444444"}});
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    CHECK(reload.onReadback(stateWith(*different.document, playerState())).kind
          == PresetReloadAction::Kind::Poll);
    const auto done =
        reload.onReadback(stateWith(*widened.document, playerState()));
    CHECK(done.kind == PresetReloadAction::Kind::Done);
    CHECK(done.mismatches.empty());
}

TEST_CASE("preset reload completes with mismatches when uuid matches after three attempts")
{
    const auto base = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto expectedPlan = solstice::preset::planParamValue (
        *base, "Preset Level", "0.2");
    REQUIRE(expectedPlan.valid());
    const auto expectedDoc =
        solstice::preset::apply (*base, expectedPlan.plan);
    REQUIRE(expectedDoc.valid());

    const auto actualPlan = solstice::preset::planParamValue (
        *base, "Preset Level", "0.8");
    REQUIRE(actualPlan.valid());
    const auto actualDoc =
        solstice::preset::apply (*base, actualPlan.plan);
    REQUIRE(actualDoc.valid());

    const auto actualReadback = stateWith(*actualDoc.document, playerState());
    PresetReload reload;
    REQUIRE(reload.start (
                15,
                *expectedDoc.document,
                playerState(),
                0,
                {{"PARAM.Preset Level.value", "0.2"}})
                .kind
            == PresetReloadAction::Kind::SetState);

    for (int attempt = 1;
         attempt < solstice::host::presetReloadMaximumAttempts;
         ++attempt)
    {
        advanceUnsettled (reload, actualReadback);
        CHECK(reload.onReadback (actualReadback).kind
              == PresetReloadAction::Kind::SetState);
    }
    advanceUnsettled (reload, actualReadback);
    const auto done = reload.onReadback (actualReadback);
    CHECK(done.kind == PresetReloadAction::Kind::Done);
    REQUIRE(done.mismatches.size() == 1);
    CHECK(done.mismatches[0].id == "PARAM.Preset Level.value");
    CHECK(done.mismatches[0].expected == "0.2");
    CHECK(done.mismatches[0].readback == "0.8");
}

TEST_CASE("preset reload does not bypass settle polls when expected fields are empty")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto current = playerState();
    const auto restore = stateWith (
        *preset ("848d262d8ecb4782b64c0cf785589367"),
        playerState (17));
    PresetReload reload;
    const auto set = reload.start (
        16, *document, current, 24);
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    for (int attempt = 1;
         attempt < solstice::host::presetReloadMaximumAttempts;
         ++attempt)
    {
        advanceUnsettled (reload, restore);
        CHECK(reload.onReadback (restore).kind
              == PresetReloadAction::Kind::SetState);
    }
    advanceUnsettled (reload, restore);
    const auto failed = reload.onReadback (set.state);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.error
          == "The plugin did not keep the preset state.");
}

TEST_CASE("preset reload waits after an empty readback uuid")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    PresetReload reload;
    const auto set = reload.start (
        4, *document, playerState(), 0);
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    CHECK(reload.onReadback (playerState()).kind
          == PresetReloadAction::Kind::Poll);
    CHECK(reload.onReadback (set.state).kind
          == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload rejects a stale engine node with the same UUID")
{
    const auto legacy = legacyPreset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto modern = preset (legacy->uuid().value);
    PresetReload reload;
    const auto requested = reload.start (5, *legacy, playerState(), 0);
    REQUIRE(requested.kind == PresetReloadAction::Kind::SetState);

    const auto stale = stateWith (*modern, requested.state);
    CHECK(reload.onReadback (stale).kind
          == PresetReloadAction::Kind::Poll);
    CHECK(reload.onReadback (requested.state).kind
          == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload accepts the documented Equator2 version readback")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    auto bytes = *document->bytes();
    const auto versionStart = bytes.find ("version=\"2.0.11\"");
    REQUIRE(versionStart != std::string::npos);
    bytes.replace (
        versionStart, std::string_view ("version=\"2.0.11\"").size(),
        "version=\"2.0.16\"");
    const auto hostDocument = solstice::preset::parse (std::move (bytes));
    REQUIRE(hostDocument.document);
    const auto hostState =
        stateWith (*hostDocument.document, playerState());

    PresetReload reload;
    REQUIRE(reload.start (6, *document, playerState(), 0).kind
            == PresetReloadAction::Kind::SetState);
    CHECK(reload.onReadback (hostState).kind
          == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload resets the settle sequence after a restore")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto restore = preset (
        "848d262d8ecb4782b64c0cf785589367");
    const auto current = playerState();
    PresetReload reload;
    const auto set = reload.start (
        3, *document, current, 24);
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    for (int poll = 0; poll < 24; ++poll)
        CHECK(reload.onReadback (set.state).kind
              == PresetReloadAction::Kind::Poll);
    CHECK(reload.onReadback (stateWith (*restore, set.state)).kind
          == PresetReloadAction::Kind::Poll);
    for (int poll = 0; poll < 24; ++poll)
        CHECK(reload.onReadback (set.state).kind
              == PresetReloadAction::Kind::Poll);
    CHECK(reload.onReadback (set.state).kind
          == PresetReloadAction::Kind::Done);
}

TEST_CASE("preset reload sets state again after an unsettled attempt")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto current = playerState();
    const auto restore = stateWith (
        *preset ("848d262d8ecb4782b64c0cf785589367"),
        playerState (17));
    PresetReload reload;
    REQUIRE(reload.start (9, *document, current, 0).kind
            == PresetReloadAction::Kind::SetState);

    advanceUnsettled (reload, restore);
    const auto retry = reload.onReadback (restore);
    CHECK(retry.kind == PresetReloadAction::Kind::SetState);
    CHECK(retry.revision == 9);
    CHECK(retry.state.bytes
          == solstice::host::PresetStateAdapter::build (
                 *document, restore)
                 .bytes);
    CHECK(solstice::host::PresetStateAdapter::readLoadedPreset (
              retry.state)
              .uuid
          == document->uuid().value);
}

TEST_CASE("preset reload fails after three attempts")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto current = playerState();
    const auto restore = stateWith (
        *preset ("848d262d8ecb4782b64c0cf785589367"),
        playerState (17));
    PresetReload reload;
    REQUIRE(reload.start (2, *document, current, 0).kind
            == PresetReloadAction::Kind::SetState);

    for (int attempt = 1;
         attempt < solstice::host::presetReloadMaximumAttempts;
         ++attempt)
    {
        advanceUnsettled (reload, restore);
        const auto retry = reload.onReadback (restore);
        CHECK(retry.kind == PresetReloadAction::Kind::SetState);
        CHECK(retry.state.bytes
              == solstice::host::PresetStateAdapter::build (
                     *document, restore)
                     .bytes);
        CHECK(solstice::host::PresetStateAdapter::readLoadedPreset (
                  retry.state)
                  .uuid
              == document->uuid().value);
    }
    advanceUnsettled (reload, restore);
    const auto failed = reload.onReadback (restore);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.error
          == "The plugin did not keep the preset state.");
}

TEST_CASE("preset reload reports an unreadable readback")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    PresetReload reload;
    REQUIRE(reload.start (1, *document, playerState(), 0).kind
            == PresetReloadAction::Kind::SetState);

    const PluginStateBlob bad {{std::byte {0}}, {}};
    const auto failed = reload.onReadback (bad);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.error == "Current plugin state is too short.");
}

TEST_CASE("preset reload polls through transient stateData bad-header readback")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto transientBad = playerStateWithBadEquator2State();
    const auto readTransient =
        solstice::host::PresetStateAdapter::readLoadedPreset (transientBad);
    CHECK(readTransient.error == "Equator2 plugin state has an unknown layout.");
    CHECK(readTransient.transient);

    const PluginStateBlob outerBad {{std::byte {0}}, {}};
    const auto readOuter =
        solstice::host::PresetStateAdapter::readLoadedPreset (outerBad);
    CHECK(readOuter.error == "Current plugin state is too short.");
    CHECK_FALSE(readOuter.transient);

    PresetReload reload;
    const auto set = reload.start (10, *document, playerState(), 0);
    REQUIRE(set.kind == PresetReloadAction::Kind::SetState);

    CHECK(reload.onReadback (transientBad).kind
          == PresetReloadAction::Kind::Poll);
    const auto done = reload.onReadback (set.state);
    CHECK(done.kind == PresetReloadAction::Kind::Done);
    CHECK(done.state.bytes == set.state.bytes);

    PresetReload outerReload;
    REQUIRE(outerReload.start (11, *document, playerState(), 0).kind
            == PresetReloadAction::Kind::SetState);
    const auto failed = outerReload.onReadback (outerBad);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.error == "Current plugin state is too short.");
}

TEST_CASE("preset state read rejects a malformed modern core type")
{
    const auto malformed =
        playerStateWithBadEquator2State (5, true);
    const auto read =
        solstice::host::PresetStateAdapter::readLoadedPreset (malformed);
    CHECK(read.uuid.empty());
    CHECK(read.error
          == "Equator2 plugin state has an unreadable core state.");
    CHECK(read.transient);
}

TEST_CASE("preset reload includes last transient error after three attempts")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    const auto transientBad = playerStateWithBadEquator2State();

    PresetReload reload;
    REQUIRE(reload.start (12, *document, playerState(), 0).kind
            == PresetReloadAction::Kind::SetState);

    for (int attempt = 1;
         attempt < solstice::host::presetReloadMaximumAttempts;
         ++attempt)
    {
        advanceUnsettled (reload, transientBad);
        CHECK(reload.onReadback (transientBad).kind
              == PresetReloadAction::Kind::SetState);
    }
    advanceUnsettled (reload, transientBad);
    const auto failed = reload.onReadback (transientBad);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.error
          == "The plugin did not keep the preset state. "
             "Last error: Equator2 plugin state has an unknown layout.");
}

TEST_CASE("preset reload reports a build failure at start")
{
    const auto document = preset (
        "848d262d8ecb4782b64c0cf785589366");
    PresetReload reload;
    const auto failed = reload.start (6, *document, {}, 0);
    CHECK(failed.kind == PresetReloadAction::Kind::Failed);
    CHECK(failed.revision == 6);
    CHECK(failed.error == "Current plugin state is too short.");
}

TEST_CASE("preset state read reports no preset and bad bytes")
{
    const auto noPreset =
        solstice::host::PresetStateAdapter::readLoadedPreset (
            playerState());
    CHECK(noPreset.uuid.empty());
    CHECK(noPreset.error.empty());

    const auto emptyPreset =
        solstice::host::PresetStateAdapter::build (
            "<EQUATOR_PRESET uuid=\"\"></EQUATOR_PRESET>",
            playerState());
    REQUIRE(emptyPreset.ok());
    const auto readEmpty =
        solstice::host::PresetStateAdapter::readLoadedPreset (
            emptyPreset);
    CHECK(readEmpty.uuid.empty());
    CHECK(readEmpty.error.empty());

    const PluginStateBlob bad {{std::byte {0}}, {}};
    const auto readBad =
        solstice::host::PresetStateAdapter::readLoadedPreset (bad);
    CHECK(readBad.uuid.empty());
    CHECK_FALSE(readBad.error.empty());
}

TEST_CASE("performance parameter discovery finds six slots")
{
    solstice::host::ParameterResult parameters;
    parameters.parameters = {
        {4, 1335647034, "Volume", 0.2F},
        {3, 659925060, "Synth Macro 4", 0.3F},
        {0, 659925057, "Synth Macro 1", 0.1F},
        {5, 659925061, "Synth Macro 5", 0.5F},
        {1, 659925058, "Synth Macro 2", 0.2F},
        {2, 659925059, "Synth Macro 3", 0.4F}};

    const auto result =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE(result.ok());
    CHECK(result.macro1.index == 0);
    CHECK(result.macro1.id == 659925057);
    CHECK(result.macro2.id == 659925058);
    CHECK(result.macro3.id == 659925059);
    CHECK(result.x.index == 3);
    CHECK(result.x.id == 659925060);
    CHECK(result.y.id == 659925061);
    CHECK(result.level.index == 4);
    CHECK(result.level.id == 1335647034);
}

TEST_CASE("performance parameter discovery reports the missing name")
{
    solstice::host::ParameterResult parameters;
    const auto result =
        solstice::host::findPerformanceParameters (parameters);
    CHECK_FALSE(result.ok());
    CHECK(result.error
          == "VST3 parameter is missing: Synth Macro 1.");
}

TEST_CASE("performance parameter discovery rejects a changed public identity")
{
    solstice::host::ParameterResult parameters;
    parameters.parameters = {
        {0, 659925057, "Synth Macro 1", 0.0F},
        {1, 659925058, "Synth Macro 2", 0.0F},
        {2, 659925059, "Synth Macro 3", 0.0F},
        {3, 659925060, "Synth Macro 4", 0.0F},
        {4, 659925061, "Synth Macro 5", 0.0F},
        {5, 44, "Volume", 1.0F}};

    const auto result =
        solstice::host::findPerformanceParameters (parameters);
    CHECK_FALSE(result.ok());
    CHECK(result.error == "VST3 parameter is missing: Volume.");
}
