#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace solstice::editor::catalog
{
/**
 * The fixed start of one ROLI content file: "ROLI", a 4-byte little-endian version,
 * and a null-terminated text field at offset 8.
 * Plain value. Any thread can copy it. It cannot fail.
 */
struct RoliHeader
{
    std::uint32_t version = 0;
    std::string text;
    std::string rest; // the bytes after the text terminator, up to 512 bytes from the file start
};

/**
 * Reads the ROLI header of file. The text field can have at most 127 bytes. rest holds the bytes that follow it.
 * Call it on a non-audio thread.
 * Returns no value if the file cannot be read, the magic is wrong, or the text is empty or not terminated.
 * Allocation can throw an exception.
 */
std::optional<RoliHeader> readRoliHeader(const std::filesystem::path& file);

/**
 * Returns all regular files under root that have the lowercase extension (for example ".roliinstrument").
 * The comparison ignores case. The scan skips symbolic links, reparse points, and folders it cannot read.
 * Call it on a non-audio thread. Returns an empty list if root is empty or is not a usable folder.
 * Allocation can throw an exception.
 */
std::vector<std::filesystem::path> findFiles(const std::filesystem::path& root, std::string_view extension);
} // namespace solstice::editor::catalog
