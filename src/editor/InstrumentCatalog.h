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
 * category is the Equator2 browser category, for example Keys, Equator1, Granular, or Uncategorized.
 * pack is the Soundpack folder name of a Soundpack entry and empty for the other origins.
 * The caller owns the strings and path. Any thread can copy it. It cannot fail.
 */
struct InstrumentEntry
{
    std::string uuid;
    std::string name;
    std::string category;
    WavetableSource source = WavetableSource::BaseLibrary;
    std::filesystem::path file;
    std::string pack;
};

/**
 * Returns the default factory sample folder under Public Documents.
 * The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultBaseInstrumentRoot();

/**
 * Returns the user sample folder: Documents\ROLI\Equator2\Samples. The folder can be missing.
 * The caller owns the returned path. Call it on a non-audio thread.
 * Returns an empty path if the system folder query fails. Allocation can throw an exception.
 */
std::filesystem::path defaultUserInstrumentRoot();

/**
 * Scans baseLibraryRoot, soundpacksRoot, and userRoot for .roliinstrument files and reads only their headers.
 * A Factory Library entry gets the category of its folder. A Soundpack or user entry is Granular when its version 2
 * header marks a Granular set, and Uncategorized in the other cases.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders and files with a header that is not valid are skipped.
 * Duplicate IDs keep the first entry in origin, category, and name order. Allocation can throw an exception.
 */
std::vector<InstrumentEntry> discoverInstruments(
    const std::filesystem::path& baseLibraryRoot,
    const std::filesystem::path& soundpacksRoot,
    const std::filesystem::path& userRoot = {});

/**
 * Scans the system factory sample folder, the installed Soundpacks folder, and the user sample folder.
 * The caller owns the returned list. Call it on the message thread or a worker thread.
 * This function must not run on the audio thread.
 * Missing or unreadable folders are skipped. Allocation can throw an exception.
 */
std::vector<InstrumentEntry> discoverInstruments();
} // namespace solstice::editor
