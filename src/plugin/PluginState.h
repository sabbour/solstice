#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace solstice::plugin
{
inline constexpr std::uint32_t stateFormatVersion = 1;

inline constexpr std::array<const char*, 6> performanceParameterIds {
    "solstice.performance.macro1",
    "solstice.performance.macro2",
    "solstice.performance.macro3",
    "solstice.performance.x",
    "solstice.performance.y",
    "solstice.performance.master"};

inline constexpr std::array<const char*, 6> performanceParameterNames {
    "Macro 1", "Macro 2", "Macro 3", "X", "Y", "Master"};

/** Selects the host MIDI channel layout stored in the plug-in state. */
enum class PluginMpeMode
{
    Standard = 0,
    Lower = 1,
    Upper = 2
};

/** One MPE layout. Any thread can copy it. It owns no host resource. */
struct PluginMpeLayout
{
    PluginMpeMode mode = PluginMpeMode::Lower;
    int memberChannels = 15;
};

/**
 * One versioned project state value.
 * The value owns exact requested and accepted preset bytes.
 * Allocation exceptions propagate when values or strings are copied.
 */
struct PluginState
{
    std::string requestedPreset;
    std::string acceptedPreset;
    std::array<float, 6> performance {0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};
    PluginMpeLayout mpe;
};

/** The result of one state decode. The decoded state owns copied bytes. */
struct PluginStateDecode
{
    enum class Status
    {
        Valid,
        Corrupt,
        UnsupportedVersion
    };

    Status status = Status::Corrupt;
    PluginState state;
    std::vector<std::uint8_t> opaque;
    std::string error;

    [[nodiscard]] bool valid() const noexcept
    {
        return status == Status::Valid;
    }
};

/**
 * Encodes one known state with little-endian lengths and values.
 * The caller owns the returned bytes. Invalid values and large state throw.
 * Allocation exceptions propagate.
 */
[[nodiscard]] std::vector<std::uint8_t> encodePluginState (
    const PluginState& state);

/**
 * Decodes an untrusted state. A corrupt value reports Corrupt.
 * A complete frame with another version reports UnsupportedVersion and keeps
 * the exact frame in opaque for a byte-identical next save.
 */
[[nodiscard]] PluginStateDecode decodePluginState (
    const void* data, std::size_t size);
} // namespace solstice::plugin
