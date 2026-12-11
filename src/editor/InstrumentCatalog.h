#pragma once

#include "WavetableCatalog.h"

#include <filesystem>
#include <string>
#include <vector>

namespace solstice::editor
{
/**
 * One Sampler or Granular sample set (.roliinstrument file) discovered on disk.
 * uuid has the hyphenated lowercase form that presets store. name is the file name without the extension.
 * category is the first folder under the root: the factory group or the Soundpack name.
 * The caller owns the strings and path. Any thread can copy it. It cannot fail.
 */
struct InstrumentEntry
{
    std::string uuid;
    std::string name;
    std::string category;
    WavetableSource source = WavetableSource::BaseLibrary;
    std::filesystem::path file;
};

/**
 * Returns the default factory sample folder under Public Documents.
 * The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultBaseInstrumentRoot();

/**
 * Scans baseLibraryRoot and soundpacksRoot for .roliinstrument files and reads only their headers.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders and files with a header that is not valid are skipped.
 * Duplicate IDs keep the first entry in sort order. Allocation can throw an exception.
 */
std::vector<InstrumentEntry> discoverInstruments(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot);

/**
 * Scans the system factory sample folder and the installed Soundpacks folder.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Allocation can throw an exception.
 */
std::vector<InstrumentEntry> discoverInstruments();
} // namespace solstice::editor
