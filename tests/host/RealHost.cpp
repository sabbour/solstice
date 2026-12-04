#include <doctest/doctest.h>

#include "HostSession.h"
#include "Preset.h"
#include "PresetStateAdapter.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <string>

#include <windows.h>

namespace
{
constexpr auto pluginPath =
    R"(C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3)";

struct LoadResult
{
    solstice::host::PluginStateBlob state;
    std::string error;

    [[nodiscard]] bool ok() const
    {
        return state.ok() && error.empty();
    }
};

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

void pumpMessages (const int milliseconds)
{
    const auto end =
        GetTickCount64() + static_cast<ULONGLONG> (milliseconds);
    while (GetTickCount64() < end)
    {
        MSG message {};
        while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage (&message);
            DispatchMessageW (&message);
        }
        Sleep (5);
    }
}

LoadResult loadPreset (
    solstice::host::HostSession& session,
    const solstice::preset::PresetDocument& preset)
{
    using solstice::host::PresetStateAdapter;
    constexpr int attempts = 3;
    constexpr int pollMilliseconds = 500;
    constexpr int timeoutMilliseconds = 20000;

    for (int attempt = 1; attempt <= attempts; ++attempt)
    {
        const auto current = session.getState();
        if (! current.ok())
            return {{}, current.error};

        const auto state =
            PresetStateAdapter::build (preset, current);
        if (! state.ok())
            return {{}, state.error};
        const auto expected = PresetStateAdapter::loadedPresetUuid (state);
        if (expected.empty())
            return {{}, "The built state has no preset uuid."};

        const auto setResult = session.setState (state);
        if (! setResult.ok())
            return {{}, setResult.error};

        for (int waited = 0;
             waited < timeoutMilliseconds;
             waited += pollMilliseconds)
        {
            pumpMessages (pollMilliseconds);
            const auto readback = session.getState();
            if (! readback.ok())
                return {{}, readback.error};
            if (PresetStateAdapter::loadedPresetUuid (readback)
                == expected)
                return {readback, {}};
        }
    }
    return {{}, "The plugin did not keep the preset state."};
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

    const auto loadedA = loadPreset (*loaded.session, *presetA.document);
    REQUIRE_MESSAGE(loadedA.ok(), loadedA.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedA.state)
          == presetA.document->uuid().value);
    const auto renderA = loaded.session->renderFixedMidi();
    REQUIRE(renderA.ok());
    const auto rmsA = rms (renderA);
    CHECK(rmsA > 0.000001);

    const auto loadedB = loadPreset (*loaded.session, *presetB.document);
    REQUIRE_MESSAGE(loadedB.ok(), loadedB.error);
    CHECK(solstice::host::PresetStateAdapter::loadedPresetUuid (
              loadedB.state)
          == presetB.document->uuid().value);
    const auto renderB = loaded.session->renderFixedMidi();
    REQUIRE(renderB.ok());
    const auto rmsB = rms (renderB);
    CHECK(rmsB > 0.000001);
    CHECK(rmsB < rmsA);

    const auto loadedAAgain =
        loadPreset (*loaded.session, *presetA.document);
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
