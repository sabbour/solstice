#include <doctest/doctest.h>

#include "HostSession.h"
#include "PerformanceParameters.h"
#include "Preset.h"
#include "PresetReload.h"
#include "PresetStateAdapter.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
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
              sum / static_cast<double> (
                  render.interleavedSamples.size()));
}
} // namespace

TEST_CASE("real host reloads A B A in one instance")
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
    const auto levelEdit = solstice::preset::apply (
        *presetA.document, levelPlan.plan);
    REQUIRE(levelEdit.valid());
    const auto uuidPlan = solstice::preset::planRootUuid (
        *levelEdit.document,
        "848d262d8ecb4782b64c0cf785589367");
    REQUIRE(uuidPlan.valid());
    const auto presetB = solstice::preset::apply (
        *levelEdit.document, uuidPlan.plan);
    REQUIRE(presetB.valid());

    const auto loadedA = solstice::host::reloadBlocking (
        *loaded.session,
        *presetA.document,
        solstice::host::presetReloadFirstLoadSettlePolls);
    REQUIRE_MESSAGE(loadedA.ok(), loadedA.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedA.state)
          == presetA.document->uuid().value);
    const auto renderA = loaded.session->renderFixedMidi();
    REQUIRE(renderA.ok());
    const auto rmsA = rms (renderA);
    CHECK(rmsA > 0.000001);

    const auto loadedB = solstice::host::reloadBlocking (
        *loaded.session, *presetB.document, 0);
    REQUIRE_MESSAGE(loadedB.ok(), loadedB.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedB.state)
          == presetB.document->uuid().value);
    const auto renderB = loaded.session->renderFixedMidi();
    REQUIRE(renderB.ok());
    const auto rmsB = rms (renderB);
    CHECK(rmsB > 0.000001);
    CHECK(rmsB < rmsA);

    const auto loadedAAgain = solstice::host::reloadBlocking (
        *loaded.session, *presetA.document, 0);
    REQUIRE_MESSAGE(loadedAAgain.ok(), loadedAAgain.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedAAgain.state)
          == presetA.document->uuid().value);
    const auto renderAAgain = loaded.session->renderFixedMidi();
    REQUIRE(renderAAgain.ok());
    const auto rmsAAgain = rms (renderAAgain);
    CHECK(rmsAAgain > 0.000001);
    CHECK(rmsAAgain == doctest::Approx (rmsA).epsilon (0.05));

    std::cout << "RMS A=" << std::setprecision (9) << rmsA
              << " B=" << rmsB << " A2=" << rmsAAgain << '\n';
}

TEST_CASE("real host finds performance parameters")
{
    juce::ScopedJuceInitialiser_GUI initializer;
    const auto loaded = solstice::host::HostSession::load (pluginPath);
    REQUIRE_MESSAGE(loaded.ok(), loaded.error);

    const auto parameters = loaded.session->listParameters();
    REQUIRE(parameters.ok());
    const auto performance =
        solstice::host::findPerformanceParameters (parameters);
    REQUIRE_MESSAGE(performance.ok(), performance.error);
    CHECK(performance.macro1.id == 659925057);
    CHECK(performance.macro2.id == 659925058);
    CHECK(performance.macro3.id == 659925059);
    CHECK(performance.x.id == 659925060);
    CHECK(performance.y.id == 659925061);
    CHECK(performance.level.id == 1335647034);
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
