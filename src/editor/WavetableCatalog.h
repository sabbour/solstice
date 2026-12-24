#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace solstice::editor
{
/**
 * Origin of one wavetable or sample instrument in the content catalogs.
 * Plain value. Any thread can copy it. It cannot fail.
 */
enum class WavetableSource
{
    BaseLibrary, // a file in the Equator2 Factory Library
    Soundpack,   // a file in an installed Soundpack
    User,        // a file in the user content folder
    BuiltIn      // a wavetable in the Equator2 binary. It has no file.
};

/**
 * One wavetable that a Wavetable source can load.
 * pack is the Soundpack folder name of a Soundpack entry and empty for the other origins.
 * file is empty for a BuiltIn entry.
 * The caller owns the strings and path. Any thread can copy it. It cannot fail.
 */
struct WavetableEntry
{
    std::string id;
    std::string name;
    std::string category;
    WavetableSource source = WavetableSource::BaseLibrary;
    std::filesystem::path file;
    std::string pack;
};

/**
 * Returns the default base wavetable folder under Public Documents.
 * The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultBaseWavetableRoot();

/**
 * Returns the default installed Soundpacks folder under Public Documents.
 * The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultSoundpacksRoot();

/**
 * Returns the user wavetable folder: Documents\ROLI\Equator2\Samples\Wavetables.
 * The folder can be missing. The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultUserWavetableRoot();

/**
 * Returns the wavetables in the Equator2 binary: the Single Cycle shapes and the Equator1 digital cycles.
 * Presets store their lowercase IDs, for example sine and digital_3. The caller owns the list.
 * Any thread can call it. Allocation can throw an exception.
 */
std::vector<WavetableEntry> builtInWavetables();

/**
 * Scans baseLibraryRoot, soundpacksRoot, and userRoot for .equatorwavetable files. It reads only the file headers.
 * A Factory Library entry gets its first folder as the category. A Soundpack or user entry gets the category in its
 * file header, or "Uncategorized". A Soundpack entry gets its Soundpack folder name as pack.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Duplicate IDs keep the first entry in origin, category, and name order.
 * Allocation can throw an exception.
 */
std::vector<WavetableEntry> discoverWavetables(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot,
    const std::filesystem::path& userRoot = {});

/**
 * Returns builtInWavetables followed by a scan of the system Factory Library, Soundpacks, and user folders.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Allocation can throw an exception.
 */
std::vector<WavetableEntry> discoverWavetables();
} // namespace solstice::editor
