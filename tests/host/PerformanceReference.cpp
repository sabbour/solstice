#include <doctest/doctest.h>

#include "../performance/PerformanceFixture.h"
#include "../../src/setup/Setup.h"
#include "HostSession.h"
#include "PerformanceParameters.h"
#include "PresetReload.h"
#include "PresetProcessorAdapter.h"
#include "Win.h"

#include <juce_events/juce_events.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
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
