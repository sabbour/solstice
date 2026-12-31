#include <doctest/doctest.h>

#include "HostSession.h"
#include "Preset.h"
#include "PresetStateAdapter.h"

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

// This state model contains the observed ROLI Studio Player layout.
solstice::host::PluginStateBlob playerState()
{
    juce::ValueTree player ("RoliStudioPlayer");
    juce::ValueTree graph ("PluginGraph");
    graph.appendChild (
        juce::ValueTree ("MidiInspector")
            .setProperty ("graphNodeId", 1, nullptr),
        nullptr);
    graph.appendChild (
        juce::ValueTree ("Equator")
            .setProperty ("graphNodeId", 5, nullptr)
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

    const auto* data =
        static_cast<const std::byte*> (blob.getData());
    return {{data, data + blob.getDataSize()}, {}};
}
} // namespace

TEST_CASE("host accepts only the supported plugin identity")
{
    CHECK(solstice::host::pluginIdentityError ("ROLI Studio Player").empty());
    CHECK(solstice::host::pluginIdentityError ("Another Instrument")
          == "Unsupported VST3 plugin: Another Instrument.");
}

TEST_CASE("preset state adapter puts the preset into the Equator2 node")
{
    const auto preset = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    REQUIRE_FALSE(preset.empty());
    const auto parsed = solstice::preset::parse (preset);
    REQUIRE(parsed.valid());

    const auto current = playerState();
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (current)
              .empty());

    const auto result = solstice::host::PresetStateAdapter::build (
        *parsed.document, current);
    REQUIRE(result.ok());
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (result)
          == "848d262d8ecb4782b64c0cf785589366");

    const auto again = solstice::host::PresetStateAdapter::build (
        *parsed.document, result);
    REQUIRE(again.ok());
    CHECK(again.bytes == result.bytes);

    const auto read = solstice::host::PresetStateAdapter::readLoadedPreset (
        result);
    REQUIRE(read.error.empty());
    CHECK(read.values.at ("MODMATRIX.connection.count") == "10");
    CHECK(read.values.at ("MODMATRIX.connection.0.source") == "Strike 1:0");
    CHECK(read.values.at ("MODMATRIX.connection.0.dest") == "Amp Envelope:4");
    CHECK(read.values.at ("EFFECT_CHAIN.slot.count") == "12");
    CHECK(read.values.at ("EFFECT_CHAIN.slot.0.categoryId") == "0");
    CHECK(read.values.at ("WAVETABlE.slot.count") == "6");
    CHECK(read.values.at ("WAVETABlE.slot.0.id")
          == "51e4c29db49544c3970d13482978978b");
    CHECK(read.values.at ("KEYTRACKING1.mode") == "0");
    CHECK(read.values.at ("KEYTRACKING1.node.count") == "2");
    CHECK(read.values.at ("KEYTRACKING1.node.1.pitch") == "1.0");
    CHECK(read.values.at ("KEYTRACKING1.node.1.amount") == "1.0");
    CHECK(read.engineNode == "Equator2");
    CHECK(read.version == "2.0.11");
}

TEST_CASE("preset state adapter puts an Equator 1 preset into the legacy node")
{
    const std::string bytes =
        "<EQUATOR_PRESET version=\"1.9.6\" uuid=\"legacyuuid\">"
        "<PARAM id=\"Reverb Wet\" value=\"0.5\"/>"
        "</EQUATOR_PRESET>";
    const auto result = solstice::host::PresetStateAdapter::build (
        bytes, playerState());
    REQUIRE(result.ok());

    const auto read =
        solstice::host::PresetStateAdapter::readLoadedPreset (result);
    REQUIRE(read.error.empty());
    CHECK(read.engineNode == "Equator");
    CHECK(read.uuid == "legacyuuid");
    CHECK(read.version == "1.9.6");
    CHECK(read.values.at ("PARAM.Reverb Wet.value") == "0.5");
}

TEST_CASE("preset state adapter validates empty and invalid input")
{
    const auto current = playerState();
    CHECK(solstice::host::PresetStateAdapter::build ({}, current).error
          == "Preset bytes are empty.");
    CHECK(solstice::host::PresetStateAdapter::build (
              "not a preset", current)
              .error
          == "Preset bytes do not contain an Equator preset document.");
    CHECK(solstice::host::PresetStateAdapter::build (
              "<EQUATOR_PRESET uuid=\"u\"></EQUATOR_PRESET>", {})
              .error
          == "Current plugin state is too short.");
}

TEST_CASE("host session reports a missing plugin path")
{
    const auto result = solstice::host::HostSession::load (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "missing-plugin.vst3");
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("not found") != std::string::npos);
}

TEST_CASE("offline block size is checked before plugin loading")
{
    const auto missing = std::filesystem::path (SOLSTICE_SOURCE_DIR) / "missing-plugin.vst3";
    for (const int size : {128, 256, 512})
        CHECK(solstice::host::HostSession::load (missing, size).error.find ("not found") != std::string::npos);
    for (const int size : {-1, 0, 127, 384, 1024})
        CHECK(solstice::host::HostSession::load (missing, size).error.find ("block size") != std::string::npos);
}

TEST_CASE("offline block boundaries keep each MIDI event at its original frame")
{
    for (const std::size_t size : {128U, 256U, 512U})
    {
        CAPTURE(size);
        const auto note = juce::MidiMessage::noteOn (2, 60, 0.8F);
        const std::vector<solstice::host::MidiRenderEvent> events {
            {size - 1, note}, {size, note}, {size + 1, note}, {size + 2, note}};
        juce::MidiBuffer first, tail;
        for (const auto& event : events)
        {
            event.addToBlock (first, 0, size);
            event.addToBlock (tail, size, 2);
        }
        REQUIRE(first.getNumEvents() == 1);
        CHECK(first.getFirstEventTime() == static_cast<int> (size - 1));
        REQUIRE(tail.getNumEvents() == 2);
        CHECK(tail.getFirstEventTime() == 0);
        CHECK(tail.getLastEventTime() == 1);
    }
}
