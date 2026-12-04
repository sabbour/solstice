#include <doctest/doctest.h>

#include "HostSession.h"
#include "PresetStateAdapter.h"
#include "Preset.h"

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
} // namespace

TEST_CASE("preset state adapter reports the unsupported contract")
{
    const auto preset = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    REQUIRE_FALSE(preset.empty());

    const auto result = solstice::host::PresetStateAdapter::build (preset);
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("do not map") != std::string::npos);
}

TEST_CASE("preset state adapter accepts a parsed preset document")
{
    const auto bytes = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    const auto parsed = solstice::preset::parse (bytes);
    REQUIRE(parsed.valid());

    const auto result =
        solstice::host::PresetStateAdapter::build (*parsed.document);
    CHECK_FALSE(result.ok());
    CHECK(result.error.find ("do not map") != std::string::npos);
}

TEST_CASE("preset state adapter validates empty and invalid input")
{
    CHECK(solstice::host::PresetStateAdapter::build ({}).error
          == "Preset bytes are empty.");
    CHECK(solstice::host::PresetStateAdapter::build ("not a preset").error
          == "Preset bytes do not contain an Equator preset document.");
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
