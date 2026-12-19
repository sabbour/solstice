#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::preset
{
class PresetDocument;
}

namespace solstice::host
{
struct PluginStateBlob
{
    // Owns opaque VST3 state bytes. An error means the bytes are not usable.
    std::vector<std::byte> bytes;
    std::string error;

    // Any thread. Returns true if the blob has bytes and no error.
    [[nodiscard]] bool ok() const { return error.empty() && ! bytes.empty(); }
};

/**
 * One decoded preset identity. The result owns the engine, UUID, and version text.
 * Any thread can copy it. Readback decode failures return an error.
 * A transient error marks an incomplete engine state payload during reload.
 */
struct LoadedPreset
{
    std::string engineNode;
    std::string uuid;
    std::string version;
    std::map<std::string, std::string> values;
    bool hasMpeConfiguration = false;
    std::string error;
    bool transient = false;
};

/**
 * One expected raw preset field. The result owns both strings.
 * Any thread can copy it. Validation errors report through PresetReload.
 */
struct PresetReadbackField
{
    std::string id;
    std::string rawValue;
    double scale = 1.0;
};

/**
 * Stateless VST3 state conversion helpers. Calls borrow inputs and own returned bytes.
 * The message thread calls each function. Invalid bytes return an error.
 */
class PresetStateAdapter
{
public:
    // Message thread. The function borrows the preset and state for the call.
    // The result owns its bytes. Invalid input returns an error.
    [[nodiscard]] static PluginStateBlob build (
        std::string_view presetBytes,
        const PluginStateBlob& currentState);

    // Message thread. The function borrows the document and state for the call.
    // The result owns its bytes. Invalid input returns an error.
    [[nodiscard]] static PluginStateBlob build (
        const solstice::preset::PresetDocument& preset,
        const PluginStateBlob& currentState);

    // Message thread. The function borrows the state for the call.
    // It returns copied UUID and raw values. Decode failures return an error.
    [[nodiscard]] static LoadedPreset readLoadedPreset (
        const PluginStateBlob& state);

    // Message thread. The function borrows the state for the call.
    // It returns a copied UUID. Decode failures return an empty UUID.
    [[nodiscard]] static std::string loadedPresetUuid (
        const PluginStateBlob& state);
};
} // namespace solstice::host
