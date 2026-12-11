#include "PluginState.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace solstice::plugin
{
namespace
{
constexpr std::array<std::uint8_t, 4> magic {'S', 'L', 'V', '3'};
constexpr std::size_t fixedHeaderSize = 52;
constexpr std::uint64_t maximumPresetBytes = 64ULL * 1024ULL * 1024ULL;

void appendUint32 (
    std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
    for (std::size_t shift = 0; shift < sizeof (value); ++shift)
        bytes.push_back (static_cast<std::uint8_t> (value >> (shift * 8U)));
}

void appendUint64 (
    std::vector<std::uint8_t>& bytes, const std::uint64_t value)
{
    for (std::size_t shift = 0; shift < sizeof (value); ++shift)
        bytes.push_back (static_cast<std::uint8_t> (value >> (shift * 8U)));
}

std::uint32_t readUint32 (const std::uint8_t* bytes)
{
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 4; ++index)
        value |= static_cast<std::uint32_t> (bytes[index]) << (index * 8U);
    return value;
}

std::uint64_t readUint64 (const std::uint8_t* bytes)
{
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index)
        value |= static_cast<std::uint64_t> (bytes[index]) << (index * 8U);
    return value;
}

void appendFloat (std::vector<std::uint8_t>& bytes, float value)
{
    std::uint32_t bits = 0;
    static_assert (sizeof (bits) == sizeof (value));
    std::memcpy (&bits, &value, sizeof (bits));
    appendUint32 (bytes, bits);
}

float readFloat (const std::uint8_t* bytes)
{
    const auto bits = readUint32 (bytes);
    float value = 0.0F;
    std::memcpy (&value, &bits, sizeof (value));
    return value;
}

PluginStateDecode corrupt (std::string message)
{
    return {PluginStateDecode::Status::Corrupt, {},
            {}, std::move (message)};
}

PluginStateDecode unsupported (
    const std::uint8_t* source, const std::size_t size, const std::uint32_t version)
{
    return {
        PluginStateDecode::Status::UnsupportedVersion,
        {},
        std::vector<std::uint8_t> (source, source + size),
        "The Solstice state version " + std::to_string (version)
            + " is not supported."};
}
} // namespace

std::vector<std::uint8_t> encodePluginState (const PluginState& state)
{
    for (const auto value : state.performance)
        if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
            throw std::invalid_argument (
                "The Solstice performance parameter is not valid.");
    if (state.mpe.mode < PluginMpeMode::Standard
        || state.mpe.mode > PluginMpeMode::Upper
        || state.mpe.memberChannels < 1
        || state.mpe.memberChannels > 15)
        throw std::invalid_argument (
            "The Solstice MPE layout is not valid.");
    const auto requestedSize = state.requestedPreset.size();
    const auto acceptedSize = state.acceptedPreset.size();
    if (requestedSize > maximumPresetBytes
        || acceptedSize > maximumPresetBytes)
        throw std::length_error ("The Solstice preset exceeds the state limit.");

    std::vector<std::uint8_t> bytes;
    bytes.reserve (
        fixedHeaderSize + requestedSize + acceptedSize);
    bytes.insert (bytes.end(), magic.begin(), magic.end());
    appendUint32 (bytes, stateFormatVersion);
    appendUint64 (bytes, requestedSize);
    appendUint64 (bytes, acceptedSize);
    for (const auto value : state.performance)
        appendFloat (bytes, value);
    bytes.push_back (static_cast<std::uint8_t> (state.mpe.mode));
    bytes.push_back (
        static_cast<std::uint8_t> (std::clamp (
            state.mpe.memberChannels, 1, 15)));
    bytes.push_back (0);
    bytes.push_back (0);
    bytes.insert (
        bytes.end(),
        state.requestedPreset.begin(), state.requestedPreset.end());
    bytes.insert (
        bytes.end(),
        state.acceptedPreset.begin(), state.acceptedPreset.end());
    return bytes;
}

PluginStateDecode decodePluginState (
    const void* data, const std::size_t size)
{
    if (data == nullptr || size < fixedHeaderSize)
        return corrupt ("The Solstice state header is incomplete.");
    const auto* const bytes = static_cast<const std::uint8_t*> (data);
    if (! std::equal (magic.begin(), magic.end(), bytes))
        return corrupt ("The Solstice state header is not valid.");

    const auto version = readUint32 (bytes + 4);
    const auto requestedSize = readUint64 (bytes + 8);
    const auto acceptedSize = readUint64 (bytes + 16);
    if (requestedSize > maximumPresetBytes
        || acceptedSize > maximumPresetBytes
        || requestedSize
               > std::numeric_limits<std::size_t>::max() - acceptedSize
        || fixedHeaderSize + requestedSize + acceptedSize != size)
        return corrupt ("The Solstice state length is not valid.");
    if (version != stateFormatVersion)
        return unsupported (bytes, size, version);

    PluginState state;
    for (std::size_t index = 0; index < state.performance.size(); ++index)
    {
        const auto value = readFloat (
            bytes + 24 + index * sizeof (std::uint32_t));
        if (! std::isfinite (value) || value < 0.0F || value > 1.0F)
            return corrupt (
                "The Solstice performance parameter is not valid.");
        state.performance[index] = value;
    }

    const auto mode = bytes[48];
    const auto memberChannels = static_cast<int> (bytes[49]);
    if (mode > static_cast<std::uint8_t> (PluginMpeMode::Upper)
        || memberChannels < 1 || memberChannels > 15)
        return corrupt ("The Solstice MPE layout is not valid.");
    if (bytes[50] != 0 || bytes[51] != 0)
        return corrupt ("The Solstice state flags are not valid.");
    state.mpe.mode = static_cast<PluginMpeMode> (mode);
    state.mpe.memberChannels = memberChannels;

    const auto requestedStart = bytes + fixedHeaderSize;
    state.requestedPreset.assign (
        reinterpret_cast<const char*> (requestedStart),
        static_cast<std::size_t> (requestedSize));
    state.acceptedPreset.assign (
        reinterpret_cast<const char*> (requestedStart + requestedSize),
        static_cast<std::size_t> (acceptedSize));
    return {PluginStateDecode::Status::Valid, std::move (state), {}, {}};
}
} // namespace solstice::plugin
