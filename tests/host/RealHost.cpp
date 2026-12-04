#include <doctest/doctest.h>

#include "HostSession.h"
#include "Preset.h"
#include "PresetStateAdapter.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{
constexpr auto pluginPath =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

double rms (const solstice::host::RenderResult& render)
{
    double sum = 0.0;
    for (const auto sample : render.interleavedSamples)
        sum += static_cast<double> (sample) * sample;
    return render.interleavedSamples.empty()
        ? 0.0
        : std::sqrt (
              sum / static_cast<double> (render.interleavedSamples.size()));
}
} // namespace

TEST_CASE("real host reloads two edited presets in one instance")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto presetBytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto presetA = solstice::preset::parse (presetBytes);
    REQUIRE(presetA.valid());

    const auto levelPlan = solstice::preset::planParamValue (
        *presetA.document, "Preset Level", "0.2");
    REQUIRE(levelPlan.valid());
    const auto presetB =
        solstice::preset::apply (*presetA.document, levelPlan.plan);
    REQUIRE(presetB.valid());

    const auto stateA =
        solstice::host::PresetStateAdapter::build (*presetA.document);
    REQUIRE_MESSAGE(stateA.ok(), stateA.error);
    REQUIRE(loaded.session->setState (stateA).ok());
    const auto readbackA = loaded.session->getState();
    REQUIRE(readbackA.ok());
    const auto renderA = loaded.session->renderFixedMidi();
    REQUIRE(renderA.ok());
    const auto rmsA = rms (renderA);
    CHECK(rmsA > 0.000001);

    const auto stateB =
        solstice::host::PresetStateAdapter::build (*presetB.document);
    REQUIRE_MESSAGE(stateB.ok(), stateB.error);
    REQUIRE(loaded.session->setState (stateB).ok());
    const auto readbackB = loaded.session->getState();
    REQUIRE(readbackB.ok());
    const auto renderB = loaded.session->renderFixedMidi();
    REQUIRE(renderB.ok());
    const auto rmsB = rms (renderB);
    CHECK(rmsB > 0.000001);
    CHECK(rmsB < rmsA * 0.5);
    CHECK(readbackA.bytes != readbackB.bytes);
}

TEST_CASE("real host reports a missing plugin path")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto result = solstice::host::HostSession::load (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "missing-plugin.vst3");
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("not found") != std::string::npos);
}
