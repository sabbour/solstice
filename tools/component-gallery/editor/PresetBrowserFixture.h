#pragma once

#include "panels/PresetBrowserPage.h"
#include "shell/AppShell.h"

#include <string>
#include <vector>

namespace solstice::gallery::editor
{
/** One preset browser state for the gallery and the snapshots. document is the shell model of the loaded preset. */
struct PresetBrowserState
{
    const char* name;
    ui::PresetBrowserPageModel model;
    ui::PresetBrowserView view { ui::PresetBrowserView::Presets };
    std::string playlist; // the playlist to open, or empty
    ui::DocumentModel document {};
};

/**
 * Makes one fixture row. Any thread can call it. Allocation can throw an
 * exception.
 */
inline ui::PresetRowModel presetBrowserRow(std::string name,
                                           ui::PresetLocation location,
                                           ui::PresetAccess access,
                                           std::string version = "2.0.11")
{
    ui::PresetRowModel row;
    row.id = "C:/Users/Player/Documents/ROLI/Equator2/Presets/" + name + ".equatorpreset";
    row.name = std::move(name);
    row.location = location;
    row.type = ui::PresetKind::Mpe;
    row.version = std::move(version);
    row.uuid = "uuid-" + row.name;
    row.lastModified = "05 DEC 2026";
    row.access = access;
    return row;
}

/**
 * The library of the fixtures: user presets, factory presets, one
 * play-only preset, and the Soundpack names. Any thread can call it.
 * Allocation can throw an exception.
 */
inline ui::PresetBrowserModel presetBrowserLibrary()
{
    using ui::PresetAccess;
    using ui::PresetLocation;
    ui::PresetBrowserModel library;
    for (const auto* name : { "Factory", "Glass Keys", "Night Signals", "Low Tides", "Paper Drums", "Wide Air" })
        library.packs.push_back({ name, {}, false });
    for (const auto* name : { "Afterglow Pad", "Bright Pluck", "Cello Swell", "Deep Sub", "Echo Bells", "Field Choir",
                              "Glass Bow", "Harbor Lead" })
        library.rows.push_back(presetBrowserRow(name, PresetLocation::User, PresetAccess::Editable));
    library.rows[1].favorite = true;
    library.rows[4].favorite = true;
    // A mix of MPE and Standard rows shows both type icons.
    for (const auto index : { 1, 3, 7 })
        library.rows[static_cast<std::size_t>(index)].type = ui::PresetKind::Standard;
    library.rows.push_back(presetBrowserRow("Init MPE", PresetLocation::Factory, PresetAccess::Editable));
    library.rows.push_back(presetBrowserRow("Old Format Keys", PresetLocation::User, PresetAccess::PlayOnly, "1.5.0"));
    library.status.fileCount = library.rows.size();
    library.status.readableCount = library.rows.size();
    return library;
}

/**
 * The details of one loaded fixture row. Any thread can call it. Allocation
 * can throw an exception.
 */
inline ui::PresetDetailsModel presetBrowserDetails(const ui::PresetRowModel& row)
{
    ui::PresetDetailsModel details;
    details.name = row.name;
    details.lastModified = row.lastModified;
    details.path = row.id;
    details.tags = { "Pad", "Warm", "Evolving" };
    details.macros = { 0.25, 0.5, 0.0, 0.75, 0.4 };
    details.voiceMode = "Poly";
    details.slideMode = "Absolute";
    return details;
}

/**
 * The seven preset browser states of the snapshots. Any thread can call it.
 * Allocation can throw an exception.
 */
inline std::vector<PresetBrowserState> presetBrowserStates()
{
    std::vector<PresetBrowserState> states;
    const auto loaded = [](ui::PresetBrowserPageModel model, std::size_t row)
    {
        model.library.loadedId = model.library.rows[row].id;
        model.details = presetBrowserDetails(model.library.rows[row]);
        return model;
    };

    ui::PresetBrowserPageModel base;
    base.library = presetBrowserLibrary();
    // The live playlist is not in library order, so the tests can tell the two orders apart.
    base.playlists = {
        { "live", "Live Set", { { "uuid-Echo Bells", "Echo Bells", base.library.rows[4].id },
                                { "uuid-Afterglow Pad", "Afterglow Pad", base.library.rows[0].id },
                                { "uuid-Harbor Lead", "Harbor Lead", base.library.rows[7].id } } },
        { "factory", "Factory Favorites", { { "uuid-Init MPE", "Init MPE", base.library.rows[8].id } }, true, true },
    };

    states.push_back({ "browser", loaded(base, 2) });

    auto readError = base;
    readError.library.rows.erase(readError.library.rows.begin() + 3, readError.library.rows.end());
    auto broken = presetBrowserRow("Broken Pad", ui::PresetLocation::User, ui::PresetAccess::Unreadable);
    broken.name.clear();
    broken.error = "The file is not a preset.";
    readError.library.rows.push_back(broken);
    readError.library.status.fileCount = readError.library.rows.size();
    readError.library.status.readableCount = readError.library.rows.size() - 1;
    readError.library.status.unreadableCount = 1;
    states.push_back({ "browser-read-error", loaded(readError, 0) });

    // A new computer: the configured My presets folder does not exist yet, so only factory rows show.
    auto missing = base;
    missing.library.rows = { base.library.rows[8] };
    missing.library.status.fileCount = 1;
    missing.library.status.readableCount = 1;
    missing.library.status.roots = {
        { ui::PresetLocation::Factory, "C:\\Users\\Public\\Documents\\ROLI\\Equator2\\Factory Library\\Presets",
          ui::LibraryRootState::Ready, {}, 1 },
        { ui::PresetLocation::User, "C:\\Users\\You\\OneDrive\\Documents\\ROLI\\Equator2\\Presets",
          ui::LibraryRootState::Missing, "The preset folder is missing.", 0 },
    };
    states.push_back({ "browser-my-presets-missing", loaded(missing, 0) });

    states.push_back({ "playlists", loaded(base, 0), ui::PresetBrowserView::Playlists, "live" });
    states.push_back({ "edit-playlist", loaded(base, 0), ui::PresetBrowserView::EditPlaylist, "live" });
    // The loaded play-only and factory presets show the preset banner, as in mocks 08 and 46.
    ui::DocumentModel playOnly { "Old Format Keys", false, false, false };
    playOnly.bannerText = juce::String::fromUTF8("MPE \xc2\xb7 version 1.5.0");
    playOnly.bannerReason = "Play only. Solstice edits version 2.0.11 presets.";
    playOnly.bannerTone = ui::StatusTone::Warning;
    states.push_back({ "read-only", loaded(base, 9), ui::PresetBrowserView::Presets, {}, playOnly });

    ui::DocumentModel factory { "Init MPE", false, false, true };
    factory.bannerText = juce::String::fromUTF8("Equator2 Factory \xc2\xb7 Factory \xc2\xb7 version 2.0.11");
    factory.bannerReason = "Factory preset. The original stays read-only. Use Save As to open an editable copy in My presets.";
    states.push_back({ "factory", loaded(base, 8), ui::PresetBrowserView::Presets, {}, factory });
    return states;
}
} // namespace solstice::gallery::editor
