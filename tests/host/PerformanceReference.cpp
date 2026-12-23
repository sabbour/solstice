#include <doctest/doctest.h>

#include "../performance/PerformanceFixture.h"
#include "../../src/setup/Setup.h"
#include "HostSession.h"
#include "PerformanceParameters.h"
#include "PresetReload.h"
#include "PresetProcessorAdapter.h"
#include "Win.h"

#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace
{
using namespace performance;
using solstice::host::HostSession;
using solstice::host::PerformanceParameter;
const std::filesystem::path pluginPath = []
{
    const auto* overridePath = std::getenv ("SOLSTICE_PERFORMANCE_REFERENCE_PATH");
    return overridePath != nullptr && *overridePath != '\0' ? std::filesystem::path (overridePath)
        : std::filesystem::path (LR"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)");
}();
const std::filesystem::path pluginBinary = pluginPath / "Contents" / "x86_64-win" / "ROLI Studio Player.vst3";

std::string text (const Scalars& value)
{
    std::ostringstream out;
    out << std::setprecision (12) << "peak=" << value.peak << " rms=" << value.rms
        << " side=" << value.side << " tail=" << value.tail;
    return out.str();
}

std::vector<solstice::host::MidiRenderEvent> referenceNotes()
{
    std::vector<solstice::host::MidiRenderEvent> result;
    for (const auto& note : fixedNotes())
        result.push_back ({note.frame, note.on
            ? juce::MidiMessage::noteOn (note.channel, note.pitch, static_cast<std::uint8_t> (note.velocity))
            : juce::MidiMessage::noteOff (note.channel, note.pitch, static_cast<std::uint8_t> (note.velocity))});
    return result;
}

struct Case
{
    std::string name;
    float macro1, y;
};

std::vector<float> native (const Case& run)
{
    struct EmptyAssets final : synth::AssetResolver
    {
        const synth::DecodedWavetable* resolveWavetable (std::string_view) const override { return nullptr; }
        synth::ResolvedSample resolveSample (std::string_view) const override { return {}; }
    } assets;
    const auto parsed = solstice::preset::parse (fixture());
    REQUIRE(parsed.valid());
    const auto compiled = synth::compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    auto processor = std::make_unique<synth::PresetProcessor> (*compiled.preset, 48000.0);
    auto adapter = std::make_unique<synth::PresetProcessorAdapter> (*processor);
    synth::PerformanceSnapshot performance;
    performance.macro1 = run.macro1;
    performance.y = run.y;
    performance.master = 0.5F;
    performance.masterEnabled = true;
    const auto samples = render (fixedNotes(), [&] (auto& buffer, auto& midi, auto)
    {
        adapter->processBlock (buffer, midi, performance, {synth::MidiChannelMode::Lower, 15});
    });
    const auto value = scalars (samples);
    std::cout << "PERFORMANCE native " << run.name << " " << text (value) << std::endl;
    return samples;
}

std::vector<float> reference (HostSession& session, const Case& run, const std::string& expectedHash,
                              const bool first)
{
    const auto parameters = session.listParameters();
    REQUIRE_MESSAGE(parameters.ok(), parameters.error);
    const auto performance = solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    const auto parsed = solstice::preset::parse (fixture());
    REQUIRE(parsed.valid());
    const std::vector<solstice::host::PresetReadbackField> fields {
        {"EQUATOR_PRESET.uuid", uuid},
        {"PARAM.Source 1 Level.value", "0"},
        {"PARAM.Effect 7 Type.value", "4"},
        {"PARAM.Effect 7 Enabled.value", "1"},
        {"MODMATRIX.connection.count", "2"},
        {"MODMATRIX.connection.0.source", "Macro:0"},
        {"MODMATRIX.connection.0.dest", "Source 1:0"},
        {"MODMATRIX.connection.1.source", "Macro:4"},
        {"MODMATRIX.connection.1.dest", "Effect 7:16"}};
    const auto reload = solstice::host::reloadBlocking (session, *parsed.document,
        first ? solstice::host::presetReloadFirstLoadSettlePolls : 0, fields);
    REQUIRE_MESSAGE(reload.ok(), reload.error);
    const auto state = solstice::host::PresetStateAdapter::readLoadedPreset (reload.state);
    REQUIRE(state.error.empty());
    CHECK(state.values.at ("MODMATRIX.connection.0.node.0.coef") == "0.5");
    CHECK(state.values.at ("MODMATRIX.connection.1.node.0.coef") == "0.5");
    const auto mpe = solstice::host::findMpeParameters (parameters);
    REQUIRE(mpe.found);
    const std::array<const PerformanceParameter*, 5> mpeParameters {
        &mpe.enabled, &mpe.zoneType, &mpe.channels, &mpe.firstChannel, &mpe.lastChannel};
    const auto mpeValues = solstice::host::mpeParameterValues ({});
    for (std::size_t i = 0; i < mpeParameters.size(); ++i)
    {
        const auto set = session.setParameterValue (*mpeParameters[i], mpeValues[i]);
        REQUIRE_MESSAGE(set.ok(), set.error);
    }
    const std::array<Parameter, 3> expected {{
        {"659925057", 0, run.macro1, run.macro1},
        {"659925061", 0, run.y, run.y},
        {"1335647034", 0, 0.5F, 0.5F}}};
    std::vector<Parameter> actual;
    const auto set = [&] (const PerformanceParameter& parameter, const float value)
    {
        const auto result = session.setParameterValue (parameter, value);
        REQUIRE_MESSAGE(result.ok(), result.error);
        const auto read = session.readParameterValue (parameter);
        REQUIRE_MESSAGE(read.ok(), read.error);
        actual.push_back ({std::to_string (parameter.id), 0, value, read.value});
    };
    set (performance.macro1, run.macro1);
    set (performance.y, run.y);
    set (performance.level, 0.5F);
    CHECK(parameterDifference ({expected.begin(), expected.end()}, actual).empty());
    CHECK(actual[0].observed == doctest::Approx (run.macro1).epsilon (0.001));
    CHECK(actual[1].observed == doctest::Approx (run.y).epsilon (0.001));
    CHECK(actual[2].observed == doctest::Approx (0.5F).epsilon (0.001));
    const auto prime = session.renderTimeline ({}, HostSession::blockSize, 120.0);
    REQUIRE_MESSAGE(prime.ok(), prime.error);
    std::vector<solstice::host::MidiRenderEvent> clear;
    for (int channel = 1; channel <= 16; ++channel)
        clear.push_back ({0, juce::MidiMessage::allSoundOff (channel)});
    const auto flush = session.renderTimeline (clear, renderFrames, 120.0);
    REQUIRE_MESSAGE(flush.ok(), flush.error);
    const auto rendered = session.renderTimeline (referenceNotes(), renderFrames, 120.0);
    REQUIRE_MESSAGE(rendered.ok(), rendered.error);
    REQUIRE(rendered.channels == 2);
    REQUIRE(rendered.frames == renderFrames);
    const auto latency = session.latencyFrames();
    REQUIRE(latency >= 0);
    const auto value = scalars (rendered.interleavedSamples);
    REQUIRE(std::isfinite (value.peak));
    std::cout << "PERFORMANCE reference " << run.name << " hash=" << expectedHash
              << " preset=" << solstice::win::sha256Bytes (fixture()).sha256
              << " latency=" << latency << " macro1=" << actual[0].observed
              << " y=" << actual[1].observed << " master=" << actual[2].observed
              << " " << text (value) << std::endl;
    return rendered.interleavedSamples;
}

PerformanceParameter parameter (
    const solstice::host::ParameterResult& parameters, const std::string_view name)
{
    const auto found = std::find_if (
        parameters.parameters.begin(), parameters.parameters.end(),
        [name] (const auto& value) { return value.name == name; });
    REQUIRE_MESSAGE(found != parameters.parameters.end(), std::string (name));
    return {found->index, found->id};
}

void set (
    HostSession& session, const solstice::host::ParameterResult& parameters,
    const std::string_view name, const float value)
{
    const auto result = session.setParameterValue (parameter (parameters, name), value);
    REQUIRE_MESSAGE(result.ok(), result.error);
}

std::string text (
    HostSession& session, const solstice::host::ParameterResult& parameters,
    const std::string_view name)
{
    const auto selected = parameter (parameters, name);
    const auto value = session.readParameterValue (selected);
    REQUIRE_MESSAGE(value.ok(), value.error);
    const auto display = session.parameterText (selected, value.value);
    REQUIRE_MESSAGE(display.ok(), display.error);
    return display.text;
}

void configureMpe (HostSession& session, const solstice::host::ParameterResult& parameters)
{
    const auto mpe = solstice::host::findMpeParameters (parameters);
    REQUIRE(mpe.found);
    const std::array<const PerformanceParameter*, 5> slots {
        &mpe.enabled, &mpe.zoneType, &mpe.channels, &mpe.firstChannel, &mpe.lastChannel};
    const auto values = solstice::host::mpeParameterValues ({});
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        const auto result = session.setParameterValue (*slots[i], values[i]);
        REQUIRE_MESSAGE(result.ok(), result.error);
    }
}

std::optional<std::string> graphNodeState (
    const solstice::host::PluginStateBlob& state, const juce::String& type)
{
    constexpr auto hostMagic = 0x21324356U;
    if (state.bytes.size() < 8
        || juce::ByteOrder::littleEndianInt (state.bytes.data()) != hostMagic)
        return {};
    const auto xmlSize = static_cast<std::size_t> (
        juce::ByteOrder::littleEndianInt (state.bytes.data() + 4));
    if (xmlSize > state.bytes.size() - 8)
        return {};
    const auto xml = juce::String::fromUTF8 (
        reinterpret_cast<const char*> (state.bytes.data() + 8),
        static_cast<int> (xmlSize));
    const auto open = xml.indexOf ("<IComponent>");
    const auto close = xml.indexOf ("</IComponent>");
    if (open < 0 || close < open)
        return {};
    juce::MemoryBlock component;
    if (! component.fromBase64Encoding (xml.substring (open + 12, close))
        || component.getSize() < 0xB0)
        return {};
    const auto* componentBytes = static_cast<const std::uint8_t*> (
        component.getData());
    const auto chunkSize =
        (static_cast<std::uint32_t> (componentBytes[0xAC]) << 24U)
        | (static_cast<std::uint32_t> (componentBytes[0xAD]) << 16U)
        | (static_cast<std::uint32_t> (componentBytes[0xAE]) << 8U)
        | static_cast<std::uint32_t> (componentBytes[0xAF]);
    if (chunkSize > component.getSize() - 0xB0)
        return {};
    juce::MemoryInputStream stream (
        componentBytes + 0xB0, chunkSize, false);
    const auto player = juce::ValueTree::readFromStream (stream);
    const auto graph = player.getChildWithName ("PluginGraph");
    if (! graph.isValid())
        return {};
    const auto node = graph.getChildWithName (type);
    if (! node.isValid() || ! node.hasProperty ("stateData"))
        return {};
    juce::MemoryBlock data;
    if (! data.fromBase64Encoding (node.getProperty ("stateData").toString()))
        return {};
    return juce::String::fromUTF8 (
        static_cast<const char*> (data.getData()),
        static_cast<int> (std::min<std::size_t> (
            data.getSize(),
            static_cast<std::size_t> (
                std::numeric_limits<int>::max())))).toStdString();
}

std::string xmlParameter (const std::string& xml, const std::string_view id)
{
    const auto tag = "<PARAM id=\"" + std::string (id) + "\"";
    const auto begin = xml.find (tag);
    if (begin == std::string::npos)
        return "missing";
    const auto end = xml.find ("/>", begin);
    if (end == std::string::npos)
        return "invalid";
    const auto line = xml.substr (begin, end - begin);
    constexpr std::string_view marker {"value=\""};
    const auto value = line.find (marker);
    if (value == std::string::npos)
        return "default";
    const auto first = value + marker.size();
    const auto last = line.find ('"', first);
    return last == std::string::npos ? "invalid" : line.substr (first, last - first);
}

std::string quote (std::string_view value)
{
    return "\"" + std::string (value) + "\"";
}

std::unique_ptr<HostSession> loadChecked (const std::string& expectedHash)
{
    auto loaded = HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const auto hash = solstice::win::sha256File (pluginBinary);
    REQUIRE(hash.status.ok);
    REQUIRE(hash.sha256 == expectedHash);
    return std::move (loaded.session);
}

void loadFixture (
    HostSession& session, const std::string& bytes,
    const bool directSource = false, const char* noiseType = nullptr)
{
    const auto parsed = solstice::preset::parse (bytes);
    REQUIRE(parsed.valid());
    std::vector<solstice::host::PresetReadbackField> fields {
        {"EQUATOR_PRESET.uuid", uuid},
        {"PARAM.Source 1 Level.value", directSource ? "1" : "0"},
        {"PARAM.Effect 7 Type.value", "4"},
        {"PARAM.Effect 7 Enabled.value", "1"}};
    if (noiseType != nullptr)
        fields.push_back ({"PARAM.Source 1 Noise Type.value", noiseType});
    if (directSource)
    {
        fields.push_back ({"MODMATRIX.connection.count", "1"});
        fields.push_back ({"MODMATRIX.connection.0.source", "Amp Envelope:0"});
        fields.push_back ({"MODMATRIX.connection.0.dest", "Output Mixer Gain:1"});
    }
    else
    {
        fields.push_back ({"MODMATRIX.connection.count", "2"});
        fields.push_back ({"MODMATRIX.connection.0.source", "Macro:0"});
        fields.push_back ({"MODMATRIX.connection.0.dest", "Source 1:0"});
        fields.push_back ({"MODMATRIX.connection.1.source", "Macro:4"});
        fields.push_back ({"MODMATRIX.connection.1.dest", "Effect 7:16"});
    }
    const auto reload = solstice::host::reloadBlocking (
        session, *parsed.document,
        solstice::host::presetReloadFirstLoadSettlePolls, fields);
    REQUIRE_MESSAGE(reload.ok(), reload.error);
}

struct InteractionCase
{
    std::string id;
    float strum;
    bool arpeggiator;
};

struct ExpectedEdge
{
    std::size_t frame;
    int pitch, velocity, channel;
};

std::vector<solstice::host::MidiRenderEvent> noteEvents (
    const solstice::host::RenderResult& rendered, const bool noteOn)
{
    std::vector<solstice::host::MidiRenderEvent> result;
    for (const auto& event : rendered.midiEvents)
        if (noteOn ? event.message.isNoteOn() : event.message.isNoteOff())
            result.push_back (event);
    return result;
}

void expectEdges (
    const std::vector<solstice::host::MidiRenderEvent>& actual,
    const std::vector<ExpectedEdge>& expected)
{
    REQUIRE(actual.size() >= expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        INFO("edge=" << i);
        CHECK(actual[i].sampleOffset == expected[i].frame);
        CHECK(actual[i].message.getNoteNumber() == expected[i].pitch);
        CHECK(actual[i].message.getVelocity() == expected[i].velocity);
        CHECK(actual[i].message.getChannel() == expected[i].channel);
    }
}

void expectPitchOnset (
    const std::vector<solstice::host::MidiRenderEvent>& actual,
    const ExpectedEdge& expected)
{
    const auto found = std::find_if (
        actual.begin(), actual.end(),
        [expected] (const auto& event)
        {
            return event.message.getNoteNumber() == expected.pitch;
        });
    REQUIRE_MESSAGE(
        found != actual.end(),
        ("MIDI missing first pitch " + std::to_string (expected.pitch)));
    CHECK(found->sampleOffset == expected.frame);
    CHECK(found->message.getVelocity() == expected.velocity);
    CHECK(found->message.getChannel() == expected.channel);
}

void expectInteraction (
    const InteractionCase& run, const solstice::host::RenderResult& rendered)
{
    const auto ons = noteEvents (rendered, true);
    const auto offs = noteEvents (rendered, false);
    if (run.id == "strum-0-arp-off")
    {
        expectEdges (ons, {{4352, 60, 96, 2}, {4352, 64, 96, 2}, {4352, 67, 96, 3}});
        expectEdges (offs, {{120000, 60, 80, 2}, {120000, 64, 80, 2}, {120000, 67, 80, 3}});
    }
    else if (run.id == "strum-plus-100-arp-off")
    {
        expectEdges (ons, {{4096, 60, 96, 2}, {52064, 64, 96, 2}, {100096, 67, 96, 3}});
        expectEdges (offs, {{120000, 60, 80, 2}, {120000, 64, 80, 2}, {120000, 67, 80, 3}});
    }
    else if (run.id == "strum-minus-100-arp-off")
    {
        expectEdges (ons, {{4096, 67, 96, 2}, {52064, 64, 96, 3}, {100096, 60, 96, 2}});
        expectEdges (offs, {{120000, 67, 80, 2}, {120000, 64, 80, 3}, {120000, 60, 80, 2}});
    }
    else if (run.id == "strum-0-arp-on")
    {
        expectEdges (ons, {{5488, 64, 96, 2}, {11488, 67, 96, 3}, {17488, 60, 96, 4}});
    }
    else if (run.id == "strum-plus-100-arp-on")
    {
        expectEdges (ons, {{5488, 60, 96, 2}, {11488, 60, 96, 2}, {17488, 60, 96, 2}});
        expectPitchOnset (ons, {53488, 64, 96, 4});
        expectPitchOnset (ons, {101488, 67, 96, 3});
    }
    else
        FAIL("Unknown interaction case");
}

void configureInteraction (
    HostSession& session, const InteractionCase& run)
{
    const auto parameters = session.listParameters();
    REQUIRE_MESSAGE(parameters.ok(), parameters.error);
    configureMpe (session, parameters);
    set (session, parameters, "Smart Chords Enabled", 1.0F);
    set (session, parameters, "Smart Chords Add Bass Note", 0.0F);
    set (session, parameters, "Smart Chords Adaptive Voicing", 0.0F);
    set (session, parameters, "Smart Chords Strum Time", run.strum);
    set (session, parameters, "Synth Macro 1", 1.0F);
    for (int degree = 1; degree <= 12; ++degree)
        set (session, parameters, "Chord " + std::to_string (degree) + " Shape",
             1.0F / 6.0F);
    set (session, parameters, "Arp Enabled", run.arpeggiator ? 1.0F : 0.0F);
    set (session, parameters, "Arp Latched", 0.0F);
    set (session, parameters, "Arp Swing", 0.0F);
    set (session, parameters, "Arp Layer 1 Octaves", 0.0F);
    set (session, parameters, "Arp Layer 1 Hits", 0.75F);
    set (session, parameters, "Arp Layer 1 Offset", 0.0F);
    set (session, parameters, "Arp Layer 1 Rate", 0.5F);
    set (session, parameters, "Arp Layer 1 Tuplet", 0.5F);
    set (session, parameters, "Arp Layer 1 Pattern", 0.125F);
    set (session, parameters, "Arp Layer 2 Hits", 0.0F);
    set (session, parameters, "Arp Layer 3 Hits", 0.0F);
}

std::vector<float> directSourceNative (const std::vector<Note>& notes, const char* noiseType)
{
    struct EmptyAssets final : synth::AssetResolver
    {
        const synth::DecodedWavetable* resolveWavetable (std::string_view) const override { return nullptr; }
        synth::ResolvedSample resolveSample (std::string_view) const override { return {}; }
    } assets;
    const auto parsed = solstice::preset::parse (fixture (false, true, noiseType));
    REQUIRE(parsed.valid());
    const auto compiled = synth::compileRuntimePreset (*parsed.document, assets);
    REQUIRE_MESSAGE(compiled.preset, compiled.errorMessage (*parsed.document));
    auto processor = std::make_unique<synth::PresetProcessor> (*compiled.preset, 48000.0);
    auto adapter = std::make_unique<synth::PresetProcessorAdapter> (*processor);
    // The reference keeps its default Volume, which is unity gain. The native default is also unity.
    const synth::PerformanceSnapshot performance;
    const auto samples = render (notes, [&] (auto& buffer, auto& midi, auto)
    {
        adapter->processBlock (buffer, midi, performance, {synth::MidiChannelMode::Lower, 15});
    });
    return samples;
}

std::vector<solstice::host::MidiRenderEvent> hostNotes (const std::vector<Note>& notes)
{
    std::vector<solstice::host::MidiRenderEvent> result;
    for (const auto& note : notes)
        result.push_back ({note.frame, note.on
            ? juce::MidiMessage::noteOn (note.channel, note.pitch, static_cast<std::uint8_t> (note.velocity))
            : juce::MidiMessage::noteOff (note.channel, note.pitch, static_cast<std::uint8_t> (note.velocity))});
    return result;
}
}

TEST_CASE("performance replays fixed notes through the optional Studio Player reference")
{
    if (! std::filesystem::is_regular_file (pluginBinary))
    {
        std::cout << "ROLI Studio Player 1.4.1 is absent. Skipping with code 77.\n";
        std::exit (77);
    }
    const auto hash = solstice::win::sha256File (pluginBinary);
    REQUIRE(hash.status.ok);
    const auto expected = std::string (solstice::setup::kCompatibilityTable[1].patchedHash);
    const auto hashMessage = "ROLI Studio Player 1.4.1 VST3 is not patched: " + hash.sha256;
    REQUIRE_MESSAGE(hash.sha256 == expected, hashMessage);
    juce::ScopedJuceInitialiser_GUI initializer;
    auto loaded = HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);
    const std::array<Case, 3> cases {{{"control", 0.0F, 0.0F}, {"source", 1.0F, 0.0F}, {"chorus", 1.0F, 0.5F}}};
    const auto control = reference (*loaded.session, cases[0], hash.sha256, true);
    const auto source = reference (*loaded.session, cases[1], hash.sha256, false);
    const auto chorus = reference (*loaded.session, cases[2], hash.sha256, false);
    const auto nativeControl = native (cases[0]);
    const auto nativeSource = native (cases[1]);
    const auto nativeChorus = native (cases[2]);
    CHECK(scalars (control).peak == 0);
    CHECK(scalars (source).peak > 0);
    CHECK(scalars (chorus).peak > 0);
    CHECK(scalars (nativeControl).peak == 0);
    CHECK(scalars (nativeSource).peak > 0);
    CHECK(scalars (nativeChorus).peak > 0);
    CHECK_FALSE(audioDifference (source, chorus).empty());
    const auto mismatch = scalarDifference (scalars (source), scalars (chorus));
    std::cout << "PERFORMANCE reference source-to-chorus first=" << (mismatch.empty() ? "match" : mismatch) << '\n';
    const auto nativeMismatch = scalarDifference (scalars (nativeChorus), scalars (chorus));
    std::cout << "PERFORMANCE native-to-reference chorus first=" << (nativeMismatch.empty() ? "match" : nativeMismatch) << '\n';
}

TEST_CASE("performance captures bounded Studio Player Strum and Arpeggiator interactions")
{
    if (! std::filesystem::is_regular_file (pluginBinary))
    {
        std::cout << "ROLI Studio Player 1.4.1 is absent. Skipping with code 77.\n";
        std::exit (77);
    }
    const auto pluginHash = solstice::win::sha256File (pluginBinary);
    REQUIRE(pluginHash.status.ok);
    const auto expectedHash = std::string (solstice::setup::kCompatibilityTable[1].patchedHash);
    REQUIRE(pluginHash.sha256 == expectedHash);
    juce::ScopedJuceInitialiser_GUI initializer;
    const std::array<InteractionCase, 5> cases {{
        {"strum-0-arp-off", 0.5F, false},
        {"strum-plus-100-arp-off", 1.0F, false},
        {"strum-minus-100-arp-off", 0.0F, false},
        {"strum-0-arp-on", 0.5F, true},
        {"strum-plus-100-arp-on", 1.0F, true}}};
    const std::array<solstice::host::MidiRenderEvent, 2> input {{
        {4352, juce::MidiMessage::noteOn (2, 60, static_cast<std::uint8_t> (96))},
        {120000, juce::MidiMessage::noteOff (2, 60, static_cast<std::uint8_t> (80))}}};

    for (const auto& run : cases)
    {
        auto session = loadChecked (expectedHash);
        loadFixture (*session, fixture());
        configureInteraction (*session, run);
        const auto state = session->getState();
        REQUIRE(state.ok());
        const auto chord = graphNodeState (state, "StudioChordGenerator");
        const auto arp = graphNodeState (state, "StudioArpeggiator");
        REQUIRE(chord.has_value());
        REQUIRE(arp.has_value());
        const auto parameters = session->listParameters();
        REQUIRE_MESSAGE(parameters.ok(), parameters.error);
        std::cout << "PERFORMANCE interaction " << quote (run.id)
                  << " sampleRate=48000 block=512 tempo=120 transport=stopped"
                  << " inputFrame=4352 inputPpq=" << std::setprecision (15)
                  << (4352.0 / 48000.0 * 120.0 / 60.0)
                  << " releaseFrame=120000 releasePpq=5"
                  << " strumNormalized=" << run.strum
                  << " strumReadback=" << quote (text (*session, parameters, "Smart Chords Strum Time"))
                  << " strumTime=" << xmlParameter (*chord, "StrumTime")
                  << " arpBypass=" << xmlParameter (*arp, "bypass")
                  << " arpLayer1.hits=" << xmlParameter (*arp, "Layer1numHits")
                  << " arpLayer1.division=" << xmlParameter (*arp, "Layer1division")
                  << " arpLayer1.tuplet=" << xmlParameter (*arp, "Layer1tuplet")
                  << " arpLayer1.pattern=" << xmlParameter (*arp, "Layer1patternType")
                  << " arpLayer1.noteLen=" << xmlParameter (*arp, "Layer1noteLen")
                  << '\n';
        const auto rendered = session->renderTimeline (
            {input.begin(), input.end()}, 144000, 120.0);
        REQUIRE_MESSAGE(rendered.ok(), rendered.error);
        std::size_t edge = 0;
        for (const auto& event : rendered.midiEvents)
        {
            const auto message = event.message;
            if (! message.isNoteOnOrOff())
                continue;
            std::cout << "PERFORMANCE edge " << quote (run.id)
                      << " index=" << edge++
                      << " frame=" << event.sampleOffset
                      << " kind=" << (message.isNoteOn() ? "on" : "off")
                      << " pitch=" << message.getNoteNumber()
                      << " velocity=" << static_cast<int> (message.getVelocity())
                      << " channel=" << message.getChannel()
                      << '\n';
        }
        const auto value = scalars (rendered.interleavedSamples);
        expectInteraction (run, rendered);
        CHECK(value.peak > 0.0);
        CHECK(value.rms > 0.0);
        CHECK(value.side > 0.0);
        CHECK(value.tail > 0.0);
        std::cout << "PERFORMANCE audio " << quote (run.id) << " " << text (value) << '\n';
    }

    auto referenceSession = loadChecked (expectedHash);
    std::vector<solstice::host::MidiRenderEvent> clear;
    for (int channel = 1; channel <= 16; ++channel)
        clear.push_back ({0, juce::MidiMessage::allSoundOff (channel)});
    const std::vector<Note> single {{0, true, 60, 96, midiChannel}, {releaseFrame, false, 60, 80, midiChannel}};
    const auto delta = [] (const Scalars& reference, const Scalars& native)
    {
        std::ostringstream out;
        out << "peak=" << 20.0 * std::log10 (reference.peak / native.peak)
            << " rms=" << 20.0 * std::log10 (reference.rms / native.rms)
            << " side=" << 20.0 * std::log10 (reference.side / native.side)
            << " tail=" << 20.0 * std::log10 (reference.tail / native.tail);
        return out.str();
    };
    // The RMS of 256-frame means of the mid signal while the note is held, divided by its RMS.
    const auto lowBandRatio = [] (const std::vector<float>& samples)
    {
        constexpr std::size_t window = 256;
        double means = 0.0, total = 0.0;
        std::size_t windows = 0;
        for (std::size_t start = 0; start + window <= releaseFrame; start += window, ++windows)
        {
            double sum = 0.0;
            for (auto frame = start; frame < start + window; ++frame)
            {
                const auto mid = 0.5 * (samples[2 * frame] + samples[2 * frame + 1]);
                sum += mid;
                total += mid * mid;
            }
            means += (sum / window) * (sum / window);
        }
        return std::sqrt ((means / windows) / (total / (windows * window)));
    };
    for (const auto& [noise, noiseType] : {std::pair {"white", "0.0"}, std::pair {"pink", "1.0"}})
    {
        loadFixture (*referenceSession, fixture (false, true, noiseType), true, noiseType);
        const auto parameters = referenceSession->listParameters();
        REQUIRE_MESSAGE(parameters.ok(), parameters.error);
        configureMpe (*referenceSession, parameters);
        set (*referenceSession, parameters, "Synth Macro 1", 0.0F);
        const auto performanceParameters = solstice::host::findPerformanceParameters (parameters);
        REQUIRE_MESSAGE(performanceParameters.ok(), performanceParameters.error);
        const auto volume = referenceSession->readParameterValue (performanceParameters.level);
        REQUIRE_MESSAGE(volume.ok(), volume.error);
        // The native engine uses unity master gain. The default Studio Player Volume must give the same gain.
        CHECK(2.0F * synth::mixerGain (volume.value) == doctest::Approx (1.0).epsilon (0.001));
        // The first render after the load is silent with an Amp Envelope route. The prime and flush match reference().
        REQUIRE(referenceSession->renderTimeline ({}, HostSession::blockSize, 120.0).ok());
        REQUIRE(referenceSession->renderTimeline (clear, renderFrames, 120.0).ok());
        std::array<double, 2> referenceRms {}, nativeRms {};
        std::size_t index = 0;
        for (const auto& [name, notes] : {std::pair {"chord", fixedNotes()}, std::pair {"single", single}})
        {
            const auto direct = referenceSession->renderTimeline (hostNotes (notes), renderFrames, 120.0);
            REQUIRE_MESSAGE(direct.ok(), direct.error);
            REQUIRE(referenceSession->renderTimeline (clear, renderFrames, 120.0).ok());
            const auto nativeSamples = directSourceNative (notes, noiseType);
            const auto directReference = scalars (direct.interleavedSamples);
            const auto directNative = scalars (nativeSamples);
            CHECK(directReference.rms > 0.0);
            CHECK(directReference.tail > 0.0);
            CHECK(directNative.rms > 0.0);
            CHECK(directNative.tail > 0.0);
            referenceRms[index] = directReference.rms;
            nativeRms[index++] = directNative.rms;
            const auto label = std::string (noise) + " " + name;
            std::cout << "PERFORMANCE source-level-1 " << label << " volume=" << volume.value
                      << " reference " << text (directReference)
                      << " lowBand=" << lowBandRatio (direct.interleavedSamples) << '\n';
            std::cout << "PERFORMANCE source-level-1 " << label << " native " << text (directNative)
                      << " lowBand=" << lowBandRatio (nativeSamples) << '\n';
            std::cout << "PERFORMANCE source-level-1 " << label << " deltaDb "
                      << delta (directReference, directNative) << '\n';
        }
        // Equator2 Noise notes that start together add in phase, so a chord is three times one note.
        CHECK(nativeRms[0] / nativeRms[1] == doctest::Approx (referenceRms[0] / referenceRms[1]).epsilon (0.05));
    }
}
