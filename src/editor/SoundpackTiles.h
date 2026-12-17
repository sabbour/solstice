#pragma once

#include "panels/PresetBrowserModel.h"

#include <atomic>
#include <filesystem>
#include <vector>

namespace solstice::editor
{

/**
 * Reads the installed Soundpacks under root and returns one pack tile for
 * each pack that has Equator or Equator2 presets. The function only reads
 * files.
 *
 * Each direct child folder of root is one pack. The function reads the first
 * .manifest file in that folder, takes the pack name from the SoundPack
 * element, and decodes the CoverArt mainPath image, or the thumbnailPath
 * image when mainPath does not decode. The tile keeps the lowercase UUIDs of
 * the Equator and Equator2 Preset elements, so the browser can find library
 * rows with the same preset identity. A UUID that is not 32 hexadecimal
 * characters is ignored. A relative art path is relative to the pack
 * folder, and an absolute path must be in the pack folder. The tile art is a
 * software image with a square crop and an edge of at most 256 pixels. The
 * crop is the first square Crop element, or the center square when there is
 * no usable Crop element.
 *
 * A worker thread calls this function. The caller owns the result. A missing
 * root, an unreadable manifest, or a pack with no Equator presets gives no
 * tile. A missing, outside, or unreadable image gives a tile with a null art
 * image. The function stops at the next pack after cancel becomes true and
 * returns partial data. Allocation exceptions can propagate.
 */
std::vector<ui::PackTileModel> discoverSoundpackTiles(const std::filesystem::path& root,
                                                      const std::atomic<bool>& cancel);

} // namespace solstice::editor
