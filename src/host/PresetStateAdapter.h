#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::host
{
struct PluginStateBlob
{
    std::vector<std::byte> bytes;
    std::string error;

    [[nodiscard]] bool ok() const { return error.empty() && ! bytes.empty(); }
};

class PresetStateAdapter
{
public:
    [[nodiscard]] static PluginStateBlob build (std::string_view presetBytes);
};
} // namespace solstice::host
