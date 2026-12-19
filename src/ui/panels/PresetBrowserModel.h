#pragma once

#include "components/WorkflowModel.h"

#include <juce_graphics/juce_graphics.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace solstice::ui
{

/** One preset location filter. A copied value has no thread or failure state. */
enum class PresetLocation
{
    Soundpacks,
    Factory,
    User
};

/** The preset type that Studio Player reads from the last root tag. This value cannot fail. */
enum class PresetKind
{
    Mpe,
    Standard
};

/**
 * Returns the type icon of a preset: the icon, the name, and the colour that
 * each preset list and picker shows. Any thread can call it. Allocation can
 * throw an exception.
 */
inline RowMarker presetKindMarker(PresetKind kind)
{
    return kind == PresetKind::Mpe ? RowMarker { Icon::Keys, "MPE preset", tokens::colour::press }
                                   : RowMarker { Icon::StandardKeys, "Standard preset", tokens::colour::glide };
}

/** The engine that a preset can use. Solstice currently lists Equator2 presets. */
enum class PresetEngine
{
    Equator,
    Equator2
};

/** The operation that the current preset source and format allow. This value cannot fail. */
enum class PresetAccess
{
    Editable,
    PlayOnly,
    Unreadable
};

/** Row order. The app applies this value to a copied row list on the message thread. */
enum class PresetSort
{
    Name,
    LastModified
};

/**
 * One filter state in the preset browser.
 *
 * collections holds the names of the selected pack tiles. A Factory tile
 * selects the rows of its Factory collection. A Soundpack tile selects the
 * rows whose UUID is in the pack manifest. The values are plain copied data.
 * Any thread can read or copy them. The type has no I/O and cannot fail.
 */
struct PresetQuery
{
    std::string search;
    std::vector<PresetKind> types;
    std::vector<PresetEngine> engines;
    std::vector<PresetLocation> locations;
    std::vector<std::string> tags;
    std::vector<std::string> sources;
    std::vector<std::string> instruments;
    std::vector<std::string> articulations;
    std::vector<std::string> timbres;
    std::vector<std::string> collections;
    bool favoritesOnly = false;
    PresetSort sort = PresetSort::Name;
};

/**
 * One row in the preset browser.
 *
 * The owner keeps this copied data for one browser update. Any thread can
 * copy it. It owns strings and performs no I/O, so it cannot fail.
 */
struct PresetRowModel
{
    std::string id;
    std::string name;
    PresetLocation location = PresetLocation::User;
    std::string collection;
    std::optional<PresetKind> type;
    std::string version;
    std::string uuid;
    std::vector<std::string> tags;
    std::string lastModified;
    PresetAccess access = PresetAccess::Unreadable;
    bool favorite = false;
    std::string error;
};

/** The result of one library root scan. This copied value cannot fail. */
enum class LibraryRootState
{
    Ready,
    Missing,
    Unreadable
};

/** Status for one Factory Library or My presets root. The owner keeps a copy for one update. */
struct LibraryRootStatus
{
    PresetLocation location = PresetLocation::User;
    std::string path;
    LibraryRootState state = LibraryRootState::Unreadable;
    std::string error;
    std::size_t fileCount = 0;
};

/**
 * Scan state and counts for the complete library.
 *
 * The app updates this value on the message thread. A component keeps only
 * its copy. The value has no external lifetime and cannot fail.
 */
struct LibraryStatus
{
    bool scanning = false;
    std::size_t fileCount = 0;
    std::size_t readableCount = 0;
    std::size_t unreadableCount = 0;
    std::vector<LibraryRootStatus> roots;
};

/**
 * One pack tile in the preset browser. A tile is a Factory Library collection
 * or an installed Soundpack.
 *
 * art is a software image, so any thread can make, copy, or destroy the value.
 * A null art image shows the display color. soundpack is true for an installed
 * Soundpack that has no Factory collection of the same name. presetUuids holds
 * the lowercase UUIDs of the Equator and Equator2 presets in the pack
 * manifest. A library row with one of these UUIDs belongs to the tile.
 * libraryRows is the number of library rows that belong to the tile before
 * the other filters apply. The value performs no I/O and cannot fail.
 */
struct PackTileModel
{
    std::string name;
    juce::Image art;
    bool soundpack = false;
    std::vector<std::string> presetUuids;
    std::size_t libraryRows = 0;
};

/**
 * One service-free model for the preset browser.
 *
 * The app owns the source rows and sends a copied model on the message thread.
 * The component keeps its copy until the next update. No member starts I/O,
 * owns a service, or can fail.
 */
struct PresetBrowserModel
{
    std::vector<PresetRowModel> rows;
    std::vector<PackTileModel> packs;
    std::optional<std::string> loadedId;
    PresetQuery query;
    LibraryStatus status;
    bool favoritesAvailable = true;
};

/** Requests that the app load one row. The row ID stays stable across scans. */
struct LoadPreset
{
    std::string id;
};

/** Replaces the app-owned browser query. */
struct SetQuery
{
    PresetQuery query;
};

/** Requests a new scan of both roots. */
struct RefreshLibrary
{
};

/** Requests that the file manager show one row. */
struct RevealPreset
{
    std::string id;
};

/** Typed actions emitted by a service-free preset browser component. */
using PresetBrowserAction =
    std::variant<LoadPreset, SetQuery, RefreshLibrary, RevealPreset>;

} // namespace solstice::ui
