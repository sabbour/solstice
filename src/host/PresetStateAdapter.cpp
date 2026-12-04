#include "PresetStateAdapter.h"

#include <cstdint>
#include <limits>
#include <string>

namespace solstice::host
{
namespace
{
constexpr std::uint32_t juceXmlMagic = 0x2130676U;
constexpr char base64Chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encodeBase64 (const std::string_view input)
{
    std::string output;
    output.reserve (((input.size() + 2U) / 3U) * 4U);

    for (std::size_t index = 0; index < input.size(); index += 3)
    {
        const auto first = static_cast<std::uint32_t> (
            static_cast<unsigned char> (input[index]));
        const auto second = index + 1 < input.size()
            ? static_cast<std::uint32_t> (
                  static_cast<unsigned char> (input[index + 1]))
            : 0U;
        const auto third = index + 2 < input.size()
            ? static_cast<std::uint32_t> (
                  static_cast<unsigned char> (input[index + 2]))
            : 0U;
        const auto value = (first << 16U) | (second << 8U) | third;

        output.push_back (base64Chars[(value >> 18U) & 0x3FU]);
        output.push_back (base64Chars[(value >> 12U) & 0x3FU]);
        output.push_back (
            index + 1 < input.size() ? base64Chars[(value >> 6U) & 0x3FU] : '=');
        output.push_back (
            index + 2 < input.size() ? base64Chars[value & 0x3FU] : '=');
    }

    return output;
}

void appendUint32LittleEndian (std::vector<std::byte>& bytes,
                               const std::uint32_t value)
{
    bytes.push_back (static_cast<std::byte> (value & 0xFFU));
    bytes.push_back (static_cast<std::byte> ((value >> 8U) & 0xFFU));
    bytes.push_back (static_cast<std::byte> ((value >> 16U) & 0xFFU));
    bytes.push_back (static_cast<std::byte> ((value >> 24U) & 0xFFU));
}
} // namespace

PluginStateBlob PresetStateAdapter::build (const std::string_view presetBytes)
{
    if (presetBytes.empty())
        return {{}, "Preset bytes are empty."};

    if (presetBytes.find ("<EQUATOR_PRESET ") == std::string_view::npos
        || presetBytes.find ("</EQUATOR_PRESET>") == std::string_view::npos)
        return {{}, "Preset bytes do not contain an Equator preset document."};

    const auto xml = std::string ("<VST3PluginState><IComponent>")
                     + encodeBase64 (presetBytes)
                     + "</IComponent></VST3PluginState>";
    if (xml.size() + 1U > std::numeric_limits<std::uint32_t>::max())
        return {{}, "Preset is too large for a JUCE state blob."};

    std::vector<std::byte> bytes;
    bytes.reserve (8U + xml.size() + 1U);
    appendUint32LittleEndian (bytes, juceXmlMagic);
    appendUint32LittleEndian (
        bytes, static_cast<std::uint32_t> (xml.size() + 1U));
    for (const auto character : xml)
        bytes.push_back (static_cast<std::byte> (
            static_cast<unsigned char> (character)));
    bytes.push_back (std::byte { 0 });
    return {std::move (bytes), {}};
}
} // namespace solstice::host
