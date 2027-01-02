#include "PresetCollections.h"

#include "PresetSave.h"
#include "Preset.h"
#include "Win.h"

#include <juce_core/juce_core.h>

#ifdef _WIN32
#include <Windows.h>
#include <Shellapi.h>
#endif

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

namespace solstice::editor
{
namespace
{

constexpr std::size_t maximumFileSize = 16 * 1024 * 1024;

std::string text(const std::vector<std::byte>& bytes)
{
    std::string output(bytes.size(), '\0');
    std::transform(bytes.begin(), bytes.end(), output.begin(),
                   [](std::byte value) { return static_cast<char>(value); });
    return output;
}

std::vector<std::byte> bytes(const std::string_view value)
{
    std::vector<std::byte> output(value.size());
    std::transform(value.begin(), value.end(), output.begin(),
                   [](char character) {
                       return static_cast<std::byte>(
                           static_cast<unsigned char>(character));
                   });
    return output;
}

bool readFile(
    const std::filesystem::path& file,
    std::vector<std::byte>& output,
    std::string& error)
{
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input)
    {
        error = "The file cannot be read.";
        return false;
    }
    const auto size = input.tellg();
    if (size < 0 || static_cast<unsigned long long>(size) > maximumFileSize)
    {
        error = "The file is too large.";
        return false;
    }
    input.seekg(0);
    output.resize(static_cast<std::size_t>(size));
    if (!output.empty())
        input.read(reinterpret_cast<char*>(output.data()),
                   static_cast<std::streamsize>(output.size()));
    if (input.bad())
    {
        error = "The file cannot be read.";
        return false;
    }
    return true;
}

bool validUuid(const std::string& uuid)
{
    return uuid.size() == 32
        && std::all_of(uuid.begin(), uuid.end(), [](char character) {
               return (character >= '0' && character <= '9')
                   || (character >= 'a' && character <= 'f');
           });
}

std::filesystem::path absolutePath(const std::filesystem::path& path)
{
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    return error ? path : absolute;
}

std::filesystem::path finalPath(const std::filesystem::path& path)
{
    const auto absolute = absolutePath(path);
    const auto result = win::resolveFinalPath(absolute);
    return result.status.ok ? result.path : absolute;
}

bool equalPathPart(
    const std::filesystem::path::string_type& left,
    const std::filesystem::path::string_type& right)
{
    if (left.size() != right.size())
        return false;
    return std::equal(left.begin(), left.end(), right.begin(),
                      [](auto a, auto b) {
                          return std::towupper(a) == std::towupper(b);
                      });
}

bool within(const std::filesystem::path& root, const std::filesystem::path& path)
{
    if (root.empty())
        return false;
    auto rootPart = root.begin();
    auto pathPart = path.begin();
    for (; rootPart != root.end(); ++rootPart, ++pathPart)
        if (pathPart == path.end()
            || !equalPathPart(rootPart->native(), pathPart->native()))
            return false;
    return true;
}

bool writablePlaylistPath(
    const std::filesystem::path& userRoot, const std::filesystem::path& file)
{
    return within(finalPath(userRoot), finalPath(file));
}

bool shellMoveToRecycleBin(const std::filesystem::path& path)
{
#ifdef _WIN32
    std::wstring source = path.wstring();
    source.push_back(L'\0');
    SHFILEOPSTRUCTW operation {};
    operation.wFunc = FO_DELETE;
    operation.pFrom = source.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    return SHFileOperationW(&operation) == 0 && !operation.fAnyOperationsAborted;
#else
    return juce::File(juce::String::fromUTF8(path.u8string().c_str())).moveToTrash();
#endif
}

PresetPlaylistWriteResult failure(
    const std::string& error, PresetPlaylistRecord playlist = {})
{
    return { false, std::move(playlist), false, error };
}

PresetPlaylistWriteResult changed(
    PresetPlaylistRecord playlist, const std::string& error)
{
    return { false, std::move(playlist), true, error };
}

std::string playlistNameError(const std::string& name)
{
    std::string error = presetNameError(name);
    std::size_t position = 0;
    while ((position = error.find("preset", position)) != std::string::npos)
    {
        error.replace(position, 6, "playlist");
        position += 8;
    }
    return error;
}

std::string escapeAttribute(const std::string& value)
{
    std::string output;
    output.reserve(value.size());
    for (const char character : value)
    {
        switch (character)
        {
        case '&': output += "&amp;"; break;
        case '<': output += "&lt;"; break;
        case '"': output += "&quot;"; break;
        default: output += character; break;
        }
    }
    return output;
}

std::vector<std::byte> emitPlaylist(const ui::PresetPlaylistModel& playlist)
{
    std::string output =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n\r\n<Collection uid=\""
        + escapeAttribute(playlist.id) + "\" name=\""
        + escapeAttribute(playlist.name) + "\">";
    for (const auto& entry : playlist.entries)
        output += "\r\n  <Preset uid=\"" + escapeAttribute(entry.uuid)
            + "\" name=\"" + escapeAttribute(entry.name) + "\"/>";
    output += "\r\n</Collection>\r\n";
    return bytes(output);
}

bool hasUnknownXmlData(const std::vector<std::byte>& data)
{
    const std::string source = text(data);
    const auto declaration = source.find("<?xml");
    const auto declarationEnd =
        declaration == std::string::npos ? std::string::npos : source.find("?>", declaration);
    return source.find("<!--") != std::string::npos
        || source.find("<!") != std::string::npos
        || (source.find("<?", declarationEnd == std::string::npos ? 0 : declarationEnd + 2)
            != std::string::npos);
}

bool knownAttributes(const juce::XmlElement& element,
                     const std::initializer_list<juce::String>& names)
{
    if (element.getNumAttributes() != static_cast<int>(names.size()))
        return false;
    return std::all_of(names.begin(), names.end(), [&element](const juce::String& name) {
        return element.hasAttribute(name);
    });
}

PresetPlaylistRecord parsePlaylist(
    const std::filesystem::path& file,
    const std::filesystem::path& factoryRoot,
    std::vector<std::byte> data)
{
    PresetPlaylistRecord result;
    result.path = file;
    result.originalBytes = std::move(data);
    result.model.factory = within(finalPath(factoryRoot), finalPath(file));
    result.model.readOnly = result.model.factory;

    const auto source = text(result.originalBytes);
    juce::XmlDocument document(juce::String::fromUTF8(
        source.data(), static_cast<int>(source.size())));
    auto root = document.getDocumentElement();
    if (!root)
    {
        result.error = document.getLastParseError().toStdString();
        return result;
    }
    if (!root->hasTagName("Collection") || root->getText().trim().isNotEmpty()
        || !knownAttributes(*root, { "uid", "name" })
        || hasUnknownXmlData(result.originalBytes))
    {
        result.ok = true;
        result.model.readOnly = true;
        result.model.name = root->getStringAttribute("name").toStdString();
        result.model.id = root->getStringAttribute("uid").toStdString();
        result.error = "The playlist contains data that Solstice does not know.";
        return result;
    }

    result.model.id = root->getStringAttribute("uid").toStdString();
    result.model.name = root->getStringAttribute("name").toStdString();
    if (!validUuid(result.model.id))
    {
        result.error = "The playlist UUID is invalid.";
        return result;
    }

    for (int index = 0; index < root->getNumChildElements(); ++index)
    {
        const auto* child = root->getChildElement(index);
        if (!child->hasTagName("Preset")
            || !knownAttributes(*child, { "uid", "name" })
            || child->getNumChildElements() != 0
            || child->getText().trim().isNotEmpty())
        {
            result.ok = true;
            result.model.readOnly = true;
            result.error = "The playlist contains data that Solstice does not know.";
            return result;
        }
        ui::PresetPlaylistEntryModel entry;
        entry.uuid = child->getStringAttribute("uid").toStdString();
        entry.name = child->getStringAttribute("name").toStdString();
        if (!validUuid(entry.uuid))
        {
            result.error = "A playlist preset UUID is invalid.";
            return result;
        }
        result.model.entries.push_back(std::move(entry));
    }

    result.ok = true;
    result.knownFormat = true;
    return result;
}

bool sameModel(
    const ui::PresetPlaylistModel& left, const ui::PresetPlaylistModel& right)
{
    if (left.id != right.id || left.name != right.name
        || left.entries.size() != right.entries.size())
        return false;
    for (std::size_t index = 0; index < left.entries.size(); ++index)
        if (left.entries[index].uuid != right.entries[index].uuid
            || left.entries[index].name != right.entries[index].name)
            return false;
    return true;
}

} // namespace

PresetCollections::PresetCollections(
    std::filesystem::path favoritesFile,
    std::filesystem::path factoryRoot,
    std::filesystem::path userPlaylists,
    MovePlaylistToRecycleBin moveToRecycleBin)
    : favoritesFile_(std::move(favoritesFile)),
      factoryRoot_(std::move(factoryRoot)),
      userPlaylists_(std::move(userPlaylists)),
      moveToRecycleBin_(std::move(moveToRecycleBin))
{
    if (!moveToRecycleBin_)
        moveToRecycleBin_ = shellMoveToRecycleBin;
}

PresetFavoritesResult PresetCollections::readFavorites() const
{
    std::error_code error;
    if (!std::filesystem::exists(favoritesFile_, error))
    {
        if (!error)
            return { true, {}, {} };
        return { false, {}, "The favorites file cannot be read: "
            + favoritesFile_.u8string() + ". " + error.message() };
    }

    std::vector<std::byte> data;
    std::string readError;
    if (!readFile(favoritesFile_, data, readError))
        return { false, {}, "The favorites file cannot be read: "
            + favoritesFile_.u8string() + ". " + readError };
    const auto source = text(data);
    const auto value = juce::JSON::parse(juce::String::fromUTF8(
        source.data(), static_cast<int>(source.size())));
    const auto* object = value.getDynamicObject();
    const auto* list = value["favorites"].getArray();
    if (object == nullptr || !value.hasProperty("version")
        || !value["version"].isInt()
        || static_cast<int>(value["version"]) != 1
        || list == nullptr)
        return { false, {}, "The favorites file cannot be read: "
            + favoritesFile_.u8string() + ". Leave it unchanged." };

    std::vector<std::string> uuids;
    for (const auto& item : *list)
    {
        if (!item.isString())
            return { false, {}, "The favorites file cannot be read: "
                + favoritesFile_.u8string() + ". Leave it unchanged." };
        auto uuid = item.toString().toStdString();
        if (!validUuid(uuid))
            return { false, {}, "The favorites file cannot be read: "
                + favoritesFile_.u8string() + ". Leave it unchanged." };
        uuids.push_back(std::move(uuid));
    }
    return { true, std::move(uuids), {} };
}

PresetFavoritesWriteResult PresetCollections::toggleFavorite(const std::string& uuid)
{
    if (!validUuid(uuid))
        return { false, "The preset UUID is invalid." };
    const auto favorites = readFavorites();
    if (!favorites.available)
        return { false, favorites.error };

    std::set<std::string> values(favorites.uuids.begin(), favorites.uuids.end());
    if (!values.erase(uuid))
        values.insert(uuid);

    juce::Array<juce::var> list;
    for (const auto& value : values)
        list.add(juce::String(value));
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    object->setProperty("version", 1);
    object->setProperty("favorites", list);
    const auto json = juce::JSON::toString(juce::var(object.get()), true) + "\n";

    std::error_code directoryError;
    std::filesystem::create_directories(favoritesFile_.parent_path(), directoryError);
    if (directoryError)
        return { false, directoryError.message() };
    const auto status = win::writeFileDurable(favoritesFile_, bytes(json.toStdString()));
    return { status.ok, status.ok ? "" : status.message };
}

PresetPlaylistRecord PresetCollections::readPlaylist(
    const std::filesystem::path& file) const
{
    std::vector<std::byte> data;
    std::string error;
    if (!readFile(file, data, error))
    {
        PresetPlaylistRecord result;
        result.path = file;
        result.error = error;
        return result;
    }
    return parsePlaylist(file, factoryRoot_, std::move(data));
}

PresetPlaylistLibrary PresetCollections::readPlaylists() const
{
    PresetPlaylistLibrary result;
    const std::vector<std::filesystem::path> roots {
        factoryRoot_ / "Playlists",
        userPlaylists_
    };
    for (const auto& root : roots)
    {
        std::error_code error;
        const bool exists = std::filesystem::exists(root, error);
        if (error)
        {
            result.errors.push_back(error.message());
            continue;
        }
        if (!exists)
            continue;
        std::filesystem::directory_iterator iterator(
            root, std::filesystem::directory_options::skip_permission_denied, error);
        if (error)
        {
            result.errors.push_back(error.message());
            continue;
        }
        const std::filesystem::directory_iterator end;
        while (iterator != end)
        {
            const auto& entry = *iterator;
            if (entry.is_regular_file(error)
                && entry.path().extension() == ".rolicollection")
                result.records.push_back(readPlaylist(entry.path()));
            if (error)
            {
                result.errors.push_back(error.message());
                error.clear();
            }
            iterator.increment(error);
            if (error)
            {
                result.errors.push_back(error.message());
                error.clear();
            }
        }
    }
    std::sort(result.records.begin(), result.records.end(),
              [](const auto& left, const auto& right) {
                  return left.model.name < right.model.name;
              });
    return result;
}

PresetPlaylistWriteResult PresetCollections::writePlaylist(
    const PresetPlaylistRecord& playlist) const
{
    if (!playlist.ok)
        return failure(playlist.error.empty()
            ? "The playlist cannot be read." : playlist.error, playlist);
    if (playlist.model.readOnly || playlist.model.factory || !playlist.knownFormat)
        return failure("The playlist is read-only.", playlist);
    if (within(finalPath(factoryRoot_), finalPath(playlist.path)))
        return failure("The Factory Library is read-only.", playlist);
    if (!writablePlaylistPath(userPlaylists_, playlist.path))
        return failure("The playlist is outside the user playlist folder.", playlist);

    auto current = readPlaylist(playlist.path);
    std::error_code existsError;
    const bool exists = std::filesystem::exists(playlist.path, existsError);
    if (existsError)
        return failure(existsError.message(), current);
    if (!exists)
        return changed(std::move(current),
                       "The playlist changed outside Solstice. It has been reloaded.");
    if (!current.ok)
        return failure(current.error, current);
    if (current.originalBytes != playlist.originalBytes)
        return changed(std::move(current),
                       "The playlist changed outside Solstice. It has been reloaded.");

    const auto unchanged = sameModel(current.model, playlist.model);
    const auto output = unchanged ? playlist.originalBytes : emitPlaylist(playlist.model);
    const auto status = win::writeFileDurable(playlist.path, output);
    if (!status.ok)
        return failure(status.message, playlist);
    auto written = readPlaylist(playlist.path);
    const auto error = written.error;
    const bool ok = written.ok;
    return { ok, std::move(written), false, error };
}

PresetPlaylistWriteResult PresetCollections::renamePlaylist(
    const PresetPlaylistRecord& playlist, const std::string& name) const
{
    const auto nameError = playlistNameError(name);
    if (!nameError.empty())
        return failure(nameError, playlist);
    auto renamed = playlist;
    renamed.model.name = name;
    auto target = playlist.path.parent_path()
        / std::filesystem::u8path(name + ".rolicollection");
    std::error_code existsError;
    if (target != playlist.path && std::filesystem::exists(target, existsError))
        return failure("A playlist with this name exists.", playlist);
    if (existsError)
        return failure(existsError.message(), playlist);

    auto write = writePlaylist(renamed);
    if (!write.ok)
        return write;
    if (target == playlist.path)
        return write;
    std::error_code renameError;
    std::filesystem::rename(playlist.path, target, renameError);
    if (!renameError)
    {
        auto renamedRecord = readPlaylist(target);
        const bool ok = renamedRecord.ok;
        const auto error = renamedRecord.error;
        return { ok, std::move(renamedRecord), false, error };
    }

    const auto rollback = win::writeFileDurable(playlist.path, playlist.originalBytes);
    return failure(renameError.message()
        + (rollback.ok ? "" : " The previous file state could not be restored."),
        rollback.ok ? readPlaylist(playlist.path) : write.playlist);
}

PresetPlaylistWriteResult PresetCollections::addToPlaylist(
    const PresetPlaylistRecord& playlist,
    const std::string& uuid,
    const std::string& name) const
{
    if (!validUuid(uuid))
        return failure("The preset UUID is invalid.", playlist);
    auto edited = playlist;
    edited.model.entries.push_back({ uuid, name, {} });
    return writePlaylist(edited);
}

PresetPlaylistWriteResult PresetCollections::movePlaylistEntry(
    const PresetPlaylistRecord& playlist,
    const std::size_t from,
    const std::size_t to) const
{
    if (from >= playlist.model.entries.size()
        || to >= playlist.model.entries.size())
        return failure("The playlist entry index is invalid.", playlist);
    auto edited = playlist;
    auto entry = edited.model.entries[from];
    edited.model.entries.erase(edited.model.entries.begin()
        + static_cast<std::ptrdiff_t>(from));
    edited.model.entries.insert(edited.model.entries.begin()
        + static_cast<std::ptrdiff_t>(to), std::move(entry));
    return writePlaylist(edited);
}

PresetPlaylistWriteResult PresetCollections::removePlaylistEntry(
    const PresetPlaylistRecord& playlist, const std::size_t index) const
{
    if (index >= playlist.model.entries.size())
        return failure("The playlist entry index is invalid.", playlist);
    auto edited = playlist;
    edited.model.entries.erase(edited.model.entries.begin()
        + static_cast<std::ptrdiff_t>(index));
    return writePlaylist(edited);
}

PresetPlaylistWriteResult PresetCollections::createPlaylist()
{
    std::error_code directoryError;
    std::filesystem::create_directories(userPlaylists_, directoryError);
    if (directoryError)
        return failure(directoryError.message());

    std::string name = "New Playlist";
    std::size_t suffix = 2;
    std::filesystem::path target;
    for (;;)
    {
        target = userPlaylists_
            / std::filesystem::u8path(name + ".rolicollection");
        std::error_code existsError;
        if (!std::filesystem::exists(target, existsError) && !existsError)
            break;
        if (existsError)
            return failure(existsError.message());
        name = "New Playlist " + std::to_string(suffix++);
    }

    ui::PresetPlaylistModel model;
    model.id = preset::newPresetUuid();
    model.name = name;
    const auto data = emitPlaylist(model);
    const auto temp = win::writeTempFile(target, data);
    if (!temp.status.ok)
        return failure(temp.status.message);
    const auto published = win::publishNewFile(temp.path, target);
    if (!published.ok)
    {
        win::removeCreatedTemp(temp.path);
        return failure(published.message);
    }
    auto created = readPlaylist(target);
    const bool ok = created.ok;
    const auto error = created.error;
    return { ok, std::move(created), false, error };
}

PresetPlaylistWriteResult PresetCollections::deletePlaylist(
    const PresetPlaylistRecord& playlist) const
{
    if (!playlist.ok)
        return failure(playlist.error.empty()
            ? "The playlist cannot be read." : playlist.error, playlist);
    if (playlist.model.factory
        || within(finalPath(factoryRoot_), finalPath(playlist.path)))
        return failure("The Factory Library is read-only.", playlist);
    if (playlist.model.readOnly || !playlist.knownFormat)
        return failure("The playlist is read-only.", playlist);
    if (!writablePlaylistPath(userPlaylists_, playlist.path))
        return failure("The playlist is outside the user playlist folder.", playlist);
    const auto current = readPlaylist(playlist.path);
    std::error_code existsError;
    if (!std::filesystem::exists(playlist.path, existsError) && !existsError)
        return changed(readPlaylist(playlist.path),
                       "The playlist changed outside Solstice. It has been reloaded.");
    if (existsError)
        return failure(existsError.message(), current);
    if (!current.ok)
        return failure(current.error, current);
    if (current.originalBytes != playlist.originalBytes)
        return changed(current,
                       "The playlist changed outside Solstice. It has been reloaded.");
    if (!moveToRecycleBin_(playlist.path))
        return failure("The playlist could not be moved to the Recycle Bin.", playlist);
    return { true, {}, false, {} };
}

} // namespace solstice::editor
