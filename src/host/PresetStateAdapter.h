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

class PresetStateAdapter
{
public:
    // Any thread. The source bytes remain valid for the call.
    // The result owns its bytes. Invalid or unsupported input returns an error without throwing.
    [[nodiscard]] static PluginStateBlob build (std::string_view presetBytes);

    // Any thread. The source document remains valid. The result owns its bytes.
    // Invalid or unsupported input returns an error without throwing.
    [[nodiscard]] static PluginStateBlob build (
        const solstice::preset::PresetDocument& preset);
};
} // namespace solstice::host
