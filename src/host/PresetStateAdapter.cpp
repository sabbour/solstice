#include "PresetStateAdapter.h"

#include "Preset.h"

namespace solstice::host
{
PluginStateBlob PresetStateAdapter::build (const std::string_view presetBytes)
{
    if (presetBytes.empty())
        return {{}, "Preset bytes are empty."};

    if (presetBytes.find ("<EQUATOR_PRESET ") == std::string_view::npos
        || presetBytes.find ("</EQUATOR_PRESET>") == std::string_view::npos)
        return {{}, "Preset bytes do not contain an Equator preset document."};

    return {{}, "Preset bytes do not map to an accepted VST3 state blob."};
}

PluginStateBlob PresetStateAdapter::build (
    const solstice::preset::PresetDocument& preset)
{
    return build (*preset.bytes());
}
} // namespace solstice::host
