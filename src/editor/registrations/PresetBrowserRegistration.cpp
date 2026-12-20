#include "registrations/EditorRegistration.h"

#include "PresetFolder.h"
#include "Win.h"

#include <algorithm>
#include <memory>
#include <type_traits>
#include <utility>

namespace solstice::editor
{
namespace
{
struct BrowserReturn
{
    juce::Component::SafePointer<juce::Component> page;
    juce::Component::SafePointer<juce::Component> workspace;
    ui::EditorTab tab { ui::EditorTab::Synth };
};

struct BrowserState
{
    std::vector<PresetPlaylistRecord> playlists;
    bool autoDetect = false;
    bool collectionsCurrent = false;
    bool favoritesAvailable = true;
};

std::string pathId(const std::filesystem::path& path)
{
    return path.lexically_normal().u8string();
}

std::optional<PresetPlaylistRecord*> findPlaylist(
    std::vector<PresetPlaylistRecord>& playlists, const std::string& id)
{
    const auto found = std::find_if(playlists.begin(), playlists.end(),
        [&id](const auto& playlist) { return playlist.model.id == id; });
    return found == playlists.end()
        ? std::nullopt
        : std::optional<PresetPlaylistRecord*> { &*found };
}

void showResult(EditorParts& parts, const PresetPlaylistWriteResult& result)
{
    if (!result.ok && !result.error.empty())
        parts.showMessage(result.error);
}
} // namespace

void registerPresetBrowser(EditorParts& parts)
{
    if (parts.browser == nullptr)
        return;

    auto back = std::make_shared<BrowserReturn>();
    auto state = std::make_shared<BrowserState>();

    const auto reveal = [&parts](const std::filesystem::path& path)
    {
        const auto result = win::revealInFileManager(path);
        if (!result.ok && !result.message.empty())
            parts.showMessage(result.message);
    };

    const auto syncCollections = [&parts, state]
    {
        if (parts.collections == nullptr || parts.library == nullptr)
            return;
        if (parts.library->result().status.scanning)
        {
            state->collectionsCurrent = false;
            return;
        }
        if (state->collectionsCurrent)
            return;

        const auto favorites = parts.collections->readFavorites();
        if (!favorites.available && !favorites.error.empty())
            parts.showMessage(favorites.error);
        state->favoritesAvailable = favorites.available;
        parts.library->setFavorites(favorites.available ? favorites.uuids : std::vector<std::string> {});

        const auto playlists = parts.collections->readPlaylists();
        state->playlists = playlists.records;
        for (const auto& error : playlists.errors)
            if (!error.empty())
                parts.showMessage(error);
        state->collectionsCurrent = true;
    };

    // The preset arrows and the SEABOARD preset selector use these rows: the open playlist, or the rows of the browser
    // query. A row that Solstice cannot read is not in the list.
    const auto navigationRows = [&parts, state]
    {
        std::vector<ui::PresetRowModel> rows;
        if (parts.library == nullptr)
            return rows;
        const auto openId = parts.browser->openPlaylistId();
        if (parts.browser->view() != ui::PresetBrowserView::Presets && !openId.empty())
        {
            const auto playlist = findPlaylist(state->playlists, openId);
            if (playlist && (*playlist)->ok)
            {
                const auto& all = parts.library->result().rows;
                for (const auto& entry : (*playlist)->model.entries)
                {
                    if (!entry.rowId)
                        continue;
                    const auto row = std::find_if(all.begin(), all.end(),
                        [&entry](const auto& item) { return item.id == *entry.rowId; });
                    if (row != all.end() && row->access != ui::PresetAccess::Unreadable)
                        rows.push_back(*row);
                }
                return rows;
            }
        }
        rows = parts.library->visibleRows(parts.browser->model().library.query);
        rows.erase(std::remove_if(rows.begin(), rows.end(),
            [](const auto& row) { return row.access == ui::PresetAccess::Unreadable; }), rows.end());
        return rows;
    };

    const auto showSeaboardPresets = [&parts, navigationRows]
    {
        if (parts.seaboard == nullptr)
            return;
        ui::SeaboardPresetsModel model;
        for (const auto& row : navigationRows())
            model.rows.push_back({ row.id, juce::String::fromUTF8(row.name.c_str()), row.type });
        if (parts.library != nullptr && parts.session.path())
            model.loadedId = parts.library->rowId(*parts.session.path()).value_or(std::string {});
        model.name = parts.shell.document().name;
        parts.seaboard->setPresets(std::move(model));
    };

    const auto update = [&parts, state, syncCollections, showSeaboardPresets]
    {
        auto model = parts.browser->model();
        if (parts.library != nullptr)
        {
            if (!parts.library->result().status.scanning)
                syncCollections();
            parts.library->setLoadedPath(parts.session.path());
            model.library = parts.library->browserModel(model.library.query);
            model.library.favoritesAvailable = state->favoritesAvailable;
            for (auto& playlist : state->playlists)
            {
                for (auto& entry : playlist.model.entries)
                {
                    entry.rowId.reset();
                    const auto found = std::find_if(parts.library->result().rows.begin(),
                        parts.library->result().rows.end(),
                        [&entry](const auto& row) { return row.uuid == entry.uuid; });
                    if (found != parts.library->result().rows.end())
                        entry.rowId = found->id;
                }
            }
            const auto openId = parts.browser->openPlaylistId();
            if (parts.browser->view() != ui::PresetBrowserView::Presets && !openId.empty())
            {
                const auto playlist = findPlaylist(state->playlists, openId);
                if (playlist)
                {
                    const auto allRows = parts.library->visibleRows({});
                    for (const auto& entry : (*playlist)->model.entries)
                    {
                        if (!entry.rowId)
                            continue;
                        const auto row = std::find_if(allRows.begin(), allRows.end(),
                            [&entry](const auto& item) { return item.id == *entry.rowId; });
                        const auto shown = std::find_if(model.library.rows.begin(),
                            model.library.rows.end(),
                            [&entry](const auto& item) { return item.id == *entry.rowId; });
                        if (row != allRows.end() && shown == model.library.rows.end())
                            model.library.rows.push_back(*row);
                    }
                }
            }
        }
        else
        {
            const auto& path = parts.session.path();
            model.library.loadedId = path ? std::optional<std::string>(pathId(*path)) : std::nullopt;
        }

        model.playlists.clear();
        model.playlists.reserve(state->playlists.size());
        for (const auto& playlist : state->playlists)
            model.playlists.push_back(playlist.model);
        model.details.reset();
        if (model.library.loadedId && parts.library != nullptr)
        {
            const auto loaded = std::find_if(parts.library->result().rows.begin(),
                parts.library->result().rows.end(),
                [&model](const auto& row) { return row.id == *model.library.loadedId; });
            if (loaded != parts.library->result().rows.end())
            {
                ui::PresetDetailsModel details;
                details.name = loaded->name;
                details.lastModified = loaded->lastModified;
                details.path = loaded->id;
                details.tags = loaded->tags;
                details.macros = parts.engine.liveMacros().values;
                // The loaded row is the session preset, so its names are the names that the editor projected.
                for (int macro = 0; macro < ui::liveMacroCount; ++macro)
                    details.macroNames[static_cast<std::size_t>(macro)] =
                        ui::liveMacroLabel(macro, parts.state.synth.macroDescriptions);
                if (loaded->type)
                    details.voiceMode = *loaded->type == ui::PresetKind::Mpe ? "MPE" : "Standard";
                model.details = std::move(details);
            }
        }
        model.autoDetect = state->autoDetect;
        model.auditionNotices = auditionNotices(parts.engine, parts.profile);
        parts.browser->setModel(std::move(model));
        showSeaboardPresets();
        if (parts.updateTopBar)
            parts.updateTopBar();
    };

    const auto load = [&parts, update](const std::string& id)
    {
        if (parts.log != nullptr)
            parts.log->write("preset_selection", {
                { "action", "LoadPreset" },
                { "basename", std::filesystem::u8path(id).filename().u8string() },
                { "outcome", "start" }
            });
        parts.continueAfterUnsaved(
            [&parts, update, id]
            {
                const auto result = parts.session.open(std::filesystem::u8path(id));
                if (!result.ok)
                {
                    if (!result.error.empty())
                        parts.showMessage(result.error);
                    else if (!result.diagnostics.empty())
                        parts.showMessage(result.diagnostics.front().message);
                    if (parts.refreshLibrary)
                        parts.refreshLibrary();
                    return;
                }
                parts.wiring.sync();
                if (parts.library)
                    parts.library->setLoadedPath(parts.session.path());
                update();
                parts.wiring.documentReplaced();
                if (parts.refresh)
                    parts.refresh();
            });
    };

    const auto adjacent = [&parts, navigationRows](int step) -> std::optional<std::string>
    {
        const auto rows = navigationRows();
        if (rows.empty())
            return std::nullopt;
        const auto loaded = parts.session.path()
            ? parts.library->rowId(*parts.session.path())
            : std::nullopt;
        const auto found = loaded
            ? std::find_if(rows.begin(), rows.end(), [&loaded](const auto& row) { return row.id == *loaded; })
            : rows.end();
        // A preset outside the list steps to the first or the last row.
        if (found == rows.end())
            return step < 0 ? rows.back().id : rows.front().id;
        const auto next = std::distance(rows.begin(), found) + (step < 0 ? -1 : 1);
        if (next < 0 || next >= static_cast<std::ptrdiff_t>(rows.size()))
            return std::nullopt;
        return rows[static_cast<std::size_t>(next)].id;
    };

    parts.stepPreset = [&parts, adjacent, load](int step)
    {
        const auto id = adjacent(step);
        if (auto* logger = parts.log; logger != nullptr)
            logger->write("preset_selection", {
                { "action", "stepPreset" },
                { "direction", step < 0 ? "previous" : "next" },
                { "outcome", id ? "found" : "missing" }
            });
        if (id)
            load(*id);
    };
    parts.canStepPreset = [adjacent]
    {
        return adjacent(-1).has_value() || adjacent(1).has_value();
    };
    parts.updateBrowserModel = update;
    if (parts.seaboard != nullptr)
        parts.seaboard->setPresetCallback([load](const ui::LoadPreset& action) { load(action.id); });

    parts.openPresetBrowser = [&parts, back, update]
    {
        if (parts.shell.page() == parts.browser)
            return;
        back->page = parts.shell.page();
        back->workspace = parts.shell.workspace();
        back->tab = parts.shell.selectedTab();
        update();
        parts.shell.setPage(parts.browser, "PRESETS", nullptr);
        parts.browser->grabKeyboardFocus();
    };

    const auto close = [&parts, back]
    {
        if (parts.shell.page() != parts.browser)
            return;
        parts.shell.setPage(back->page.getComponent(), ui::editorTabName(back->tab), back->workspace.getComponent());
    };

    const auto updateWrite = [&parts, state, update](const PresetPlaylistWriteResult& result)
    {
        showResult(parts, result);
        if (result.ok)
        {
            if (auto playlist = findPlaylist(state->playlists, result.playlist.model.id))
                **playlist = result.playlist;
            else
                state->playlists.push_back(result.playlist);
        }
        else if (result.changedOutside && result.playlist.ok)
        {
            if (auto playlist = findPlaylist(state->playlists, result.playlist.model.id))
                **playlist = result.playlist;
        }
        update();
    };

    parts.browser->setActionCallback(
        [&parts, state, update, close, load, reveal, updateWrite, showSeaboardPresets](
            const ui::PresetBrowserPageAction& action)
        {
            std::visit(
                [&](const auto& value)
                {
                    using Action = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Action, ui::ClosePresetBrowser>)
                        close();
                    else if constexpr (std::is_same_v<Action, ui::RevealLibrary>)
                    {
                        const auto folder = parts.userPresets ? parts.userPresets() : std::filesystem::path();
                        const auto result = openPresetFolder(folder, parts.openFolder);
                        if (!result.ok)
                            parts.showMessage(result.error);
                        // A new folder changes the My presets root from Missing to Ready.
                        if (result.created && parts.refreshLibrary)
                        {
                            state->collectionsCurrent = false;
                            parts.refreshLibrary();
                        }
                    }
                    else if constexpr (std::is_same_v<Action, ui::SetAutoDetect>)
                    {
                        state->autoDetect = value.on;
                        update();
                    }
                    else if constexpr (std::is_same_v<Action, ui::PlayMacro>)
                    {
                        const auto result = parts.engine.setPerformance(
                            static_cast<PerformanceControl>(value.index), value.value, GestureEdge::Change);
                        if (!result.ok())
                            parts.showMessage(result.error);
                    }
                    else if constexpr (std::is_same_v<Action, ui::AuditionNote>)
                        static_cast<void>(parts.engine.pianoGesture(value.gesture));
                    else if constexpr (std::is_same_v<Action, ui::PresetBrowserAction>)
                    {
                        std::visit(
                            [&](const auto& item)
                            {
                                using Item = std::decay_t<decltype(item)>;
                                if constexpr (std::is_same_v<Item, ui::LoadPreset>)
                                    load(item.id);
                                else if constexpr (std::is_same_v<Item, ui::SetQuery>)
                                {
                                    auto model = parts.browser->model();
                                    if (parts.library)
                                    {
                                        model.library = parts.library->browserModel(item.query);
                                        model.library.favoritesAvailable = state->favoritesAvailable;
                                    }
                                    else
                                        model.library.query = std::move(item.query);
                                    const auto openId = parts.browser->openPlaylistId();
                                    if (parts.library
                                        && parts.browser->view() != ui::PresetBrowserView::Presets
                                        && !openId.empty())
                                    {
                                        const auto playlist = findPlaylist(state->playlists, openId);
                                        if (playlist)
                                        {
                                            const auto allRows = parts.library->visibleRows({});
                                            for (const auto& entry : (*playlist)->model.entries)
                                            {
                                                if (!entry.rowId)
                                                    continue;
                                                const auto source = std::find_if(allRows.begin(),
                                                    allRows.end(),
                                                    [&entry](const auto& row)
                                                    { return row.id == *entry.rowId; });
                                                const auto shown = std::find_if(model.library.rows.begin(),
                                                    model.library.rows.end(),
                                                    [&entry](const auto& row)
                                                    { return row.id == *entry.rowId; });
                                                if (source != allRows.end()
                                                    && shown == model.library.rows.end())
                                                    model.library.rows.push_back(*source);
                                            }
                                        }
                                    }
                                    parts.browser->setModel(std::move(model));
                                    showSeaboardPresets();
                                    if (parts.updateTopBar)
                                        parts.updateTopBar();
                                }
                                else if constexpr (std::is_same_v<Item, ui::RefreshLibrary>)
                                {
                                    state->collectionsCurrent = false;
                                    if (parts.refreshLibrary)
                                        parts.refreshLibrary();
                                }
                                else if constexpr (std::is_same_v<Item, ui::RevealPreset>)
                                    reveal(std::filesystem::u8path(item.id));
                            },
                            value);
                    }
                    else if constexpr (std::is_same_v<Action, ui::PresetPlaylistAction>)
                    {
                        if (parts.collections == nullptr)
                            return;
                        std::visit(
                            [&](const auto& item)
                            {
                                using Item = std::decay_t<decltype(item)>;
                                if constexpr (std::is_same_v<Item, ui::ToggleFavorite>)
                                {
                                    const auto result = parts.collections->toggleFavorite(item.uuid);
                                    if (!result.ok)
                                    {
                                        if (!result.error.empty())
                                            parts.showMessage(result.error);
                                        return;
                                    }
                                    state->collectionsCurrent = false;
                                    update();
                                }
                                else if constexpr (std::is_same_v<Item, ui::OpenPlaylist>)
                                    update();
                                else if constexpr (std::is_same_v<Item, ui::NewPlaylist>)
                                {
                                    const auto result = parts.collections->createPlaylist();
                                    state->collectionsCurrent = true;
                                    updateWrite(result);
                                    if (result.ok)
                                    {
                                        parts.browser->openPlaylist(result.playlist.model.id);
                                        parts.browser->showView(ui::PresetBrowserView::EditPlaylist);
                                    }
                                }
                                else if constexpr (std::is_same_v<Item, ui::RenamePlaylist>)
                                {
                                    if (const auto playlist = findPlaylist(state->playlists, item.id))
                                    {
                                        state->collectionsCurrent = true;
                                        updateWrite(parts.collections->renamePlaylist(**playlist, item.name));
                                    }
                                }
                                else if constexpr (std::is_same_v<Item, ui::DeletePlaylist>)
                                {
                                    if (const auto playlist = findPlaylist(state->playlists, item.id))
                                    {
                                        const auto result = parts.collections->deletePlaylist(**playlist);
                                        state->collectionsCurrent = true;
                                        showResult(parts, result);
                                        if (result.ok)
                                        {
                                            state->playlists.erase(std::remove_if(state->playlists.begin(),
                                                state->playlists.end(),
                                                [&item](const auto& record) { return record.model.id == item.id; }),
                                                state->playlists.end());
                                            parts.browser->showView(ui::PresetBrowserView::Playlists);
                                        }
                                        else if (result.changedOutside && result.playlist.ok)
                                        {
                                            if (auto current =
                                                findPlaylist(state->playlists, result.playlist.model.id))
                                                **current = result.playlist;
                                        }
                                        update();
                                    }
                                }
                                else if constexpr (std::is_same_v<Item, ui::AddToPlaylist>)
                                {
                                    if (const auto playlist = findPlaylist(state->playlists, item.id))
                                    {
                                        state->collectionsCurrent = true;
                                        updateWrite(parts.collections->addToPlaylist(
                                            **playlist, item.uuid, item.name));
                                    }
                                }
                                else if constexpr (std::is_same_v<Item, ui::MovePlaylistEntry>)
                                {
                                    if (const auto playlist = findPlaylist(state->playlists, item.id))
                                    {
                                        state->collectionsCurrent = true;
                                        updateWrite(parts.collections->movePlaylistEntry(
                                            **playlist, item.from, item.to));
                                    }
                                }
                                else if constexpr (std::is_same_v<Item, ui::RemovePlaylistEntry>)
                                {
                                    if (const auto playlist = findPlaylist(state->playlists, item.id))
                                    {
                                        state->collectionsCurrent = true;
                                        updateWrite(parts.collections->removePlaylistEntry(
                                            **playlist, item.index));
                                    }
                                }
                            },
                            value);
                    }
                },
                action);
        });

    parts.modelUpdates.push_back(update);
    update();
}
} // namespace solstice::editor
