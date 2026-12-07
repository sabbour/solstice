#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace solstice::ui
{

/**
 * One copied playlist entry.
 *
 * The app owns the source playlist and gives a component this copied value
 * on the message thread. The value performs no I/O and cannot fail.
 */
struct PresetPlaylistEntryModel
{
    std::string uuid;
    std::string name;
    std::optional<std::string> rowId;
};

/**
 * One copied playlist.
 *
 * The app owns the file-backed record. A component keeps this copy until the
 * next model update. It performs no I/O and cannot fail.
 */
struct PresetPlaylistModel
{
    std::string id;
    std::string name;
    std::vector<PresetPlaylistEntryModel> entries;
    bool factory = false;
    bool readOnly = false;
};

/// Copied favorite action. The UI emits it on the message thread. It cannot perform I/O.
struct ToggleFavorite
{
    std::string uuid;
};

/// Copied open action. The app owns the target playlist. It cannot fail in the UI.
struct OpenPlaylist
{
    std::string id;
};

/// Copied create action. The app creates the file. The UI action cannot fail.
struct NewPlaylist
{
};

/// Copied rename action. The UI owns its strings. File failures return from the app.
struct RenamePlaylist
{
    std::string id;
    std::string name;
};

/// Copied delete action. The app owns the file lifetime and reports shell failures.
struct DeletePlaylist
{
    std::string id;
};

/// Copied add action. The app owns validation and file writes.
struct AddToPlaylist
{
    std::string id;
    std::string uuid;
    std::string name;
};

/// Copied move action. The app rejects invalid indexes before a write.
struct MovePlaylistEntry
{
    std::string id;
    std::size_t from = 0;
    std::size_t to = 0;
};

/// Copied remove action. The app rejects invalid indexes before a write.
struct RemovePlaylistEntry
{
    std::string id;
    std::size_t index = 0;
};

/// Service-free action values. Any thread can copy them. They perform no I/O.
using PresetPlaylistAction =
    std::variant<ToggleFavorite, OpenPlaylist, NewPlaylist, RenamePlaylist,
                 DeletePlaylist, AddToPlaylist, MovePlaylistEntry,
                 RemovePlaylistEntry>;

} // namespace solstice::ui

