#include <doctest/doctest.h>

#include "HostSession.h"
#include "PresetStateAdapter.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
std::string readFile (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    return {std::istreambuf_iterator<char> (stream),
            std::istreambuf_iterator<char>()};
}

std::uint32_t readUint32LittleEndian (const solstice::host::PluginStateBlob& blob,
                                      const std::size_t offset)
{
    return static_cast<std::uint32_t> (blob.bytes[offset])
        | static_cast<std::uint32_t> (blob.bytes[offset + 1]) << 8U
        | static_cast<std::uint32_t> (blob.bytes[offset + 2]) << 16U
        | static_cast<std::uint32_t> (blob.bytes[offset + 3]) << 24U;
}

unsigned char decodeBase64Character (const char value)
{
    if (value >= 'A' && value <= 'Z')
        return static_cast<unsigned char> (value - 'A');
    if (value >= 'a' && value <= 'z')
        return static_cast<unsigned char> (value - 'a' + 26);
    if (value >= '0' && value <= '9')
        return static_cast<unsigned char> (value - '0' + 52);
    return value == '+' ? 62U : 63U;
}

std::string decodeBase64 (const std::string_view encoded)
{
    std::string decoded;
    for (std::size_t index = 0; index + 3 < encoded.size(); index += 4)
    {
        const std::uint32_t value =
            static_cast<std::uint32_t> (decodeBase64Character (encoded[index]))
                << 18U
            | static_cast<std::uint32_t> (
                  decodeBase64Character (encoded[index + 1]))
                << 12U
            | (encoded[index + 2] == '='
                   ? 0U
                   : static_cast<std::uint32_t> (
                         decodeBase64Character (encoded[index + 2]))
                       << 6U)
            | (encoded[index + 3] == '='
                   ? 0U
                   : static_cast<std::uint32_t> (
                       decodeBase64Character (encoded[index + 3])));
        decoded.push_back (static_cast<char> ((value >> 16U) & 0xFFU));
        if (encoded[index + 2] != '=')
            decoded.push_back (static_cast<char> ((value >> 8U) & 0xFFU));
        if (encoded[index + 3] != '=')
            decoded.push_back (static_cast<char> (value & 0xFFU));
    }
    return decoded;
}
} // namespace

TEST_CASE("preset state adapter wraps fixture bytes as VST3 component state")
{
    const auto preset = readFile (
        std::filesystem::path (SOLSTICE_SOURCE_DIR)
        / "test-data"
        / "equator2-2.0.11"
        / "init-mpe.equatorpreset");
    REQUIRE_FALSE(preset.empty());

    const auto blob = solstice::host::PresetStateAdapter::build (preset);
    REQUIRE(blob.ok());
    CHECK(readUint32LittleEndian (blob, 0) == 0x2130676U);
    CHECK(readUint32LittleEndian (blob, 4) == blob.bytes.size() - 8U);
    CHECK(blob.bytes.back() == std::byte { 0 });

    std::string xml;
    for (std::size_t index = 8; index + 1 < blob.bytes.size(); ++index)
        xml.push_back (static_cast<char> (
            std::to_integer<unsigned char> (blob.bytes[index])));
    const auto startTag = std::string ("<IComponent>");
    const auto marker = xml.find (startTag);
    REQUIRE(marker != std::string::npos);
    const auto start = marker + startTag.size();
    const auto end = xml.find ("</IComponent>", start);
    CHECK(xml.compare (0, 17, "<VST3PluginState>") == 0);
    CHECK(xml.compare (
              xml.size() - 18, 18, "</VST3PluginState>")
          == 0);
    REQUIRE(end != std::string::npos);
    CHECK(decodeBase64 (std::string_view (xml).substr (start, end - start))
          == preset);
}

TEST_CASE("preset state adapter rejects invalid input")
{
    CHECK_FALSE(solstice::host::PresetStateAdapter::build ({}).ok());
    CHECK_FALSE(
        solstice::host::PresetStateAdapter::build ("not a preset").ok());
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
