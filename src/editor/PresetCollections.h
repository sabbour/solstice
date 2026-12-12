#pragma once

#include "panels/PresetPlaylistModel.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace solstice::editor
{

/**
 * One favorites read.
 *
 * The caller owns all data. The message thread reads the result. An unavailable
 * result identifies a file error and leaves the favorites file unchanged.
 */
struct PresetFavoritesResult
{
    bool available = false;
    std::vector<std::string> uuids;
    std::string error;
};

/**
 * One favorites write.
 *
 * The caller owns the result. The message thread reads it. A false result
 * leaves the favorites file unchanged and gives a reason in error.
 */
struct PresetFavoritesWriteResult
{
    bool ok = false;
    std::string error;
};

/**
 * One file-backed playlist read.
 *
 * The caller owns the bytes and model. The message thread can edit and pass the
 * record back to the store. Read errors set ok to false and make no file change.
 */
struct PresetPlaylistRecord
{
    bool ok = false;
    ui::PresetPlaylistModel model;
    std::filesystem::path path;
    std::vector<std::byte> originalBytes;
    bool knownFormat = false;
    std::string error;
};

/**
 * All playlists from the two roots.
 *
 * The caller owns the records and errors. The message thread reads the result.
 * A root or file failure appears in errors and leaves other files in records.
 */
struct PresetPlaylistLibrary
{
    std::vector<PresetPlaylistRecord> records;
    std::vector<std::string> errors;
};

/**
 * One playlist write result.
 *
 * The caller owns the result. The message thread uses the returned playlist
 * after a changed-file reload. File failures set ok to false and return a reason.
 */
struct PresetPlaylistWriteResult
{
    bool ok = false;
    PresetPlaylistRecord playlist;
    bool changedOutside = false;
    std::string error;
};

/// The shell operation behind playlist deletion. Tests can replace it.
using MovePlaylistToRecycleBin =
    std::function<bool(const std::filesystem::path&)>;

/**
 * Reads and writes Solstice favorites and Equator2 playlists.
 *
 * The app owns the store. Calls run on the message thread and perform synchronous
 * file I/O. Failed writes preserve the old file. Unreadable favorites stay
 * untouched, and stale or unknown playlists are not written.
 */
class PresetCollections
{
public:
    /**
     * Takes ownership of the copied paths and trash callback.
     *
     * The app calls this on the message thread. Construction performs no I/O and
     * has no failure state. The default callback calls the Windows shell.
     */
    PresetCollections(
        std::filesystem::path favoritesFile,
        std::filesystem::path factoryRoot,
        std::filesystem::path userPlaylists,
        MovePlaylistToRecycleBin moveToRecycleBin = {});

    /**
     * Reads favorites. A missing file returns an available empty result.
     *
     * The message thread calls it. The caller owns the copied result. A read or
     * format failure returns unavailable data and leaves the file untouched.
     */
    PresetFavoritesResult readFavorites() const;

    /// Adds or removes one UUID on the message thread. Failure preserves the file.
    PresetFavoritesWriteResult toggleFavorite(const std::string& uuid);

    /// Reads both roots on the message thread. Root errors appear beside readable files.
    PresetPlaylistLibrary readPlaylists() const;

    /// Reads one file on the message thread. Failure returns an unusable record.
    PresetPlaylistRecord readPlaylist(const std::filesystem::path& file) const;

    /// Atomically creates New Playlist on the message thread. Failure keeps disk state.
    PresetPlaylistWriteResult createPlaylist();

    /// Atomically writes a read record. Stale, unknown, and factory files are not written.
    PresetPlaylistWriteResult writePlaylist(const PresetPlaylistRecord& playlist) const;

    /// Renames a user playlist on the message thread. Failure keeps the old file.
    PresetPlaylistWriteResult renamePlaylist(
        const PresetPlaylistRecord& playlist, const std::string& name) const;

    /// Appends one entry on the message thread. Invalid and stale data is not written.
    PresetPlaylistWriteResult addToPlaylist(
        const PresetPlaylistRecord& playlist,
        const std::string& uuid,
        const std::string& name) const;

    /// Moves one entry on the message thread. Invalid indexes are not written.
    PresetPlaylistWriteResult movePlaylistEntry(
        const PresetPlaylistRecord& playlist, std::size_t from, std::size_t to) const;

    /// Removes one entry on the message thread. An invalid index is not written.
    PresetPlaylistWriteResult removePlaylistEntry(
        const PresetPlaylistRecord& playlist, std::size_t index) const;

    /// Uses the shell callback to remove a user playlist on the message thread.
    PresetPlaylistWriteResult deletePlaylist(
        const PresetPlaylistRecord& playlist) const;

private:
    std::filesystem::path favoritesFile_;
    std::filesystem::path factoryRoot_;
    std::filesystem::path userPlaylists_;
    MovePlaylistToRecycleBin moveToRecycleBin_;
};

} // namespace solstice::editor
