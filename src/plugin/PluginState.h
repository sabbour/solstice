#pragma once

#include "PerformanceConfig.h"
#include "../midi/NoteConfiguration.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace solstice::plugin
{
inline constexpr std::uint32_t stateFormatVersion = 10;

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
    midi::NoteSettings notes;
    bool standardUpperZone = false; // MPE zone to restore when leaving Standard.
};

/** Names the source of the open editor document in the plug-in state. */
enum class PluginDocumentSource : std::uint8_t
{
    Draft = 0,
    UserFile = 1,
    Factory = 2
};

inline constexpr float minimumEditorScale = 0.68F;
inline constexpr float maximumEditorScale = 2.0F;
inline constexpr float defaultEditorScale = 0.75F;

/**
 * The editor document facts that a host project keeps with the preset bytes.
 * path is UTF-8 and empty for a draft. savedDigest is the uppercase SHA-256
 * hex of the bytes last saved or opened, or empty when no saved copy exists.
 * Any thread can copy the value. It owns no host resource.
 */
struct PluginDocument
{
    std::string path;
    PluginDocumentSource source = PluginDocumentSource::Draft;
    std::string savedDigest;
    float editorScale = defaultEditorScale;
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
    PluginDocument document;
    synth::PerformanceConfig performanceConfig;
    synth::TuningMode tuningMode = synth::TuningMode::Standard;
    synth::MaqamProfile maqamProfile = synth::MaqamProfile::RastUpperRast;
    int maqamTonic = 0;
    // Compatibility for version 4. A newly written state stores tuningMode.
    bool quarterTones = false;
    synth::ClockSettings clock;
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
    /** The frame version. Versions before 4 use Standard tuning. */
    std::uint32_t version = 0;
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
 * Decodes an untrusted state. A corrupt value reports Corrupt. A document path
 * that is not valid UTF-8 or that contains a NUL byte is corrupt.
 * Versions 1 to 10 decode. A framed state with another version
 * reports UnsupportedVersion and keeps the exact input in opaque for a
 * byte-identical next save.
 */
[[nodiscard]] PluginStateDecode decodePluginState (
    const void* data, std::size_t size);
} // namespace solstice::plugin
