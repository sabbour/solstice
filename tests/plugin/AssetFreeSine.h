#pragma once

#include <doctest/doctest.h>

#include "LocalAssetResolver.h"
#include "Preset.h"
#include "RuntimePreset.h"

#include <string>

namespace solstice::plugin::test
{
/// Returns the preset bytes with Source 1 set to the built-in sine wavetable.
/// The default Source 1 wavetable is a factory asset. A computer without ROLI content cannot play it.
/// The test thread calls this function. A failed step stops the current test case.
inline std::string assetFreeSinePreset (const std::string& bytes)
{
    const auto parsed = preset::parse (bytes);
    REQUIRE(parsed.valid());
    const auto type = preset::planParamValue (
        *parsed.document, "Source 1 Type", "0");
    REQUIRE(type.valid());
    const auto wavetable = preset::apply (*parsed.document, type.plan);
    REQUIRE(wavetable.valid());
    const auto choice = preset::planWavetableChoice (
        *wavetable.document, 1, "sine", std::string {});
    REQUIRE(choice.valid());
    const auto sine = preset::apply (*wavetable.document, choice.plan);
    REQUIRE(sine.valid());
    const synth::LocalAssetResolver noAssets ({}, {});
    const auto compiled = synth::compileRuntimePreset (*sine.document, noAssets);
    INFO(compiled.errorMessage (*sine.document));
    REQUIRE(compiled.preset.has_value());
    return std::string (*sine.document->bytes());
}
} // namespace solstice::plugin::test
