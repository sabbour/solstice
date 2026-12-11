#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace solstice::editor
{
/**
 * Origin of one discovered wavetable file.
 * Plain value. Any thread can copy it. It cannot fail.
 */
enum class WavetableSource
{
    BaseLibrary,
    Soundpack
};

/**
 * One wavetable entry discovered on disk.
 * The caller owns the strings and path. Any thread can copy it. It cannot fail.
 */
struct WavetableEntry
{
    std::string id;
    std::string name;
    std::string category;
    WavetableSource source = WavetableSource::BaseLibrary;
    std::filesystem::path file;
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
 * Scans baseLibraryRoot and soundpacksRoot for .equatorwavetable files.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Duplicate IDs keep the first entry.
 * Allocation can throw an exception.
 */
std::vector<WavetableEntry> discoverWavetables(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot);

/**
 * Scans the system base wavetable folder and installed Soundpacks folder.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Allocation can throw an exception.
 */
std::vector<WavetableEntry> discoverWavetables();
} // namespace solstice::editor
