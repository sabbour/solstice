#pragma once

#include <cstddef>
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
 * Stateless VST3 state conversion helpers. Calls borrow inputs and own returned bytes.
 * The message thread calls each function. Invalid bytes return an error blob or empty UUID.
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
    // It returns the loaded uuid. It returns an empty string for unreadable state.
    [[nodiscard]] static std::string loadedPresetUuid (
        const PluginStateBlob& state);
};
} // namespace solstice::host
