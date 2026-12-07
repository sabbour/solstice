#include "PresetCollections.h"

#include <doctest/doctest.h>

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{

namespace app = solstice::app;

const std::string firstUuid = "11111111111111111111111111111111";
const std::string secondUuid = "22222222222222222222222222222222";
const std::string thirdUuid = "33333333333333333333333333333333";
const std::string collectionUuid = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

class TempDirectory
{
public:
    explicit TempDirectory(const char* name)
    {
        path_ = std::filesystem::current_path()
            / (std::string("solstice-collections-") + name + "-"
               + std::to_string(GetCurrentProcessId()));
        std::filesystem::remove_all(path_);
        REQUIRE(std::filesystem::create_directories(path_));
    }

    ~TempDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void write(const std::filesystem::path& path, const std::string& value)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(value.data(), static_cast<std::streamsize>(value.size()));
    REQUIRE(stream.good());
}

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    return { std::istreambuf_iterator<char>(stream),
             std::istreambuf_iterator<char>() };
}

std::string playlistXml(
    const std::string& name = "Pad &amp; O'Brien",
    const std::string& extraAttribute = "")
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
           "\r\n"
           "<Collection uid=\"" + collectionUuid + "\" name=\"" + name + "\""
           + extraAttribute + ">\r\n"
           "  <Preset uid=\"" + firstUuid + "\" name=\"One &amp; Only\"/>\r\n"
           "  <Preset uid=\"" + secondUuid + "\" name=\"O'Brien\"/>\r\n"
           "</Collection>\r\n";
}

app::PresetCollections store(
    const TempDirectory& directory,
    app::MovePlaylistToRecycleBin move = {})
{
    return {
        directory.path() / "local" / "Solstice" / "favorites.json",
        directory.path() / "Factory Library",
        directory.path() / "Documents" / "ROLI" / "Equator2" / "Playlists",
        std::move(move)
    };
}

std::filesystem::path userPlaylist(const TempDirectory& directory)
{
    return directory.path() / "Documents" / "ROLI" / "Equator2" / "Playlists"
        / "Pad.rolicollection";
}

} // namespace

TEST_CASE("favorites are persistent and unreadable data stays untouched")
{
    TempDirectory directory("favorites");
    auto collections = store(directory);
    CHECK(collections.readFavorites().available);
    CHECK(collections.readFavorites().uuids.empty());

    CHECK(collections.toggleFavorite(firstUuid).ok);
    CHECK(collections.readFavorites().uuids == std::vector<std::string> { firstUuid });
    CHECK(collections.toggleFavorite(firstUuid).ok);
    CHECK(collections.readFavorites().uuids.empty());

    const auto favorites = directory.path() / "local" / "Solstice" / "favorites.json";
    const std::string damaged = "{\"version\":1,\"favorites\":";
    write(favorites, damaged);
    const auto result = collections.toggleFavorite(secondUuid);
    CHECK_FALSE(result.ok);
    CHECK_FALSE(collections.readFavorites().available);
    CHECK(read(favorites) == damaged);

    const std::string wrongType = "{\"version\":\"1\",\"favorites\":[]}";
    write(favorites, wrongType);
    CHECK_FALSE(collections.toggleFavorite(secondUuid).ok);
    CHECK(read(favorites) == wrongType);
}

TEST_CASE("unedited playlist round trips exactly")
{
    TempDirectory directory("roundtrip");
    const auto file = userPlaylist(directory);
    const auto original = playlistXml();
    write(file, original);
    auto collections = store(directory);

    const auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);
    CHECK(record.knownFormat);
    CHECK_FALSE(record.model.readOnly);
    CHECK(record.model.entries.size() == 2);
    CHECK(record.model.entries[0].name == "One & Only");
    CHECK(record.model.entries[1].name == "O'Brien");

    const auto written = collections.writePlaylist(record);
    REQUIRE(written.ok);
    CHECK(read(file) == original);
}

TEST_CASE("playlist edits preserve order and publish atomically")
{
    TempDirectory directory("edits");
    const auto file = userPlaylist(directory);
    write(file, playlistXml());
    auto collections = store(directory);
    auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);

    auto added = collections.addToPlaylist(record, thirdUuid, "Third");
    REQUIRE(added.ok);
    auto moved = collections.movePlaylistEntry(added.playlist, 2, 0);
    REQUIRE(moved.ok);
    CHECK(moved.playlist.model.entries[0].uuid == thirdUuid);
    auto removed = collections.removePlaylistEntry(moved.playlist, 1);
    REQUIRE(removed.ok);
    CHECK(removed.playlist.model.entries.size() == 2);
    CHECK(removed.playlist.model.entries[0].uuid == thirdUuid);
    CHECK(removed.playlist.model.entries[1].uuid == secondUuid);

    auto renamed = collections.renamePlaylist(removed.playlist, "New Name");
    REQUIRE(renamed.ok);
    CHECK(renamed.playlist.model.name == "New Name");
    CHECK_FALSE(std::filesystem::exists(file));
    CHECK(renamed.playlist.path
          == file.parent_path() / "New Name.rolicollection");
    std::filesystem::directory_iterator iterator(renamed.playlist.path.parent_path());
    CHECK(std::none_of(
        iterator, std::filesystem::directory_iterator {},
        [](const auto& entry) {
            return entry.path().filename().wstring().find(L".solstice-") == 0;
        }));

    const auto dotted = collections.renamePlaylist(renamed.playlist, "New.Mix");
    REQUIRE(dotted.ok);
    CHECK(dotted.playlist.path
          == file.parent_path() / "New.Mix.rolicollection");
}

TEST_CASE("unknown playlist data and factory playlists refuse every write")
{
    TempDirectory directory("readonly");
    auto file = userPlaylist(directory);
    const auto original = playlistXml("Unknown", " extra=\"keep\"");
    write(file, original);
    auto collections = store(directory);
    auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);
    CHECK(record.model.readOnly);
    CHECK_FALSE(record.knownFormat);
    CHECK_FALSE(collections.writePlaylist(record).ok);
    CHECK_FALSE(collections.renamePlaylist(record, "Other").ok);
    CHECK_FALSE(collections.addToPlaylist(record, thirdUuid, "Third").ok);
    CHECK_FALSE(collections.movePlaylistEntry(record, 0, 1).ok);
    CHECK_FALSE(collections.removePlaylistEntry(record, 0).ok);
    CHECK_FALSE(collections.deletePlaylist(record).ok);
    CHECK(read(file) == original);

    const auto factory = directory.path() / "Factory Library" / "Playlists"
        / "Factory.rolicollection";
    write(factory, playlistXml("Factory"));
    const auto factoryRecord = collections.readPlaylist(factory);
    REQUIRE(factoryRecord.ok);
    CHECK(factoryRecord.model.factory);
    CHECK(factoryRecord.model.readOnly);
    CHECK_FALSE(collections.renamePlaylist(factoryRecord, "Other").ok);
    CHECK_FALSE(collections.deletePlaylist(factoryRecord).ok);
    CHECK(read(factory) == playlistXml("Factory"));
}

TEST_CASE("changed playlist refuses writes and returns the reloaded file")
{
    TempDirectory directory("changed");
    const auto file = userPlaylist(directory);
    write(file, playlistXml());
    auto collections = store(directory);
    const auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);
    const auto outside = playlistXml("Outside");
    write(file, outside);

    const auto result = collections.addToPlaylist(record, thirdUuid, "Third");
    CHECK_FALSE(result.ok);
    CHECK(result.changedOutside);
    CHECK(result.playlist.model.name == "Outside");
    CHECK(read(file) == outside);
}

TEST_CASE("a removed playlist refuses recreation")
{
    TempDirectory directory("removed");
    const auto file = userPlaylist(directory);
    write(file, playlistXml());
    auto collections = store(directory);
    const auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);
    REQUIRE(std::filesystem::remove(file));

    const auto result = collections.writePlaylist(record);
    CHECK_FALSE(result.ok);
    CHECK(result.changedOutside);
    CHECK_FALSE(std::filesystem::exists(file));
}

TEST_CASE("playlist names avoid collisions")
{
    TempDirectory directory("names");
    const auto file = userPlaylist(directory);
    write(file, playlistXml());
    write(file.parent_path() / "Other.rolicollection", playlistXml("Other"));
    auto collections = store(directory);
    const auto record = collections.readPlaylist(file);

    const auto collision = collections.renamePlaylist(record, "Other");
    CHECK_FALSE(collision.ok);
    CHECK(read(file) == playlistXml());
    CHECK(read(file.parent_path() / "Other.rolicollection") == playlistXml("Other"));

    const auto invalid = collections.renamePlaylist(record, "Bad/Name");
    CHECK_FALSE(invalid.ok);
    CHECK(read(file) == playlistXml());
}

TEST_CASE("new playlist picks the next name")
{
    TempDirectory directory("new-name");
    const auto folder = directory.path() / "Documents" / "ROLI" / "Equator2" / "Playlists";
    write(folder / "New Playlist.rolicollection", playlistXml("New Playlist"));
    auto collections = store(directory);

    const auto created = collections.createPlaylist();
    REQUIRE(created.ok);
    CHECK(created.playlist.model.name == "New Playlist 2");
    CHECK(created.playlist.model.id.size() == 32);
    CHECK(std::filesystem::exists(folder / "New Playlist 2.rolicollection"));
}

TEST_CASE("delete uses the Recycle Bin shell seam")
{
    TempDirectory directory("delete");
    const auto file = userPlaylist(directory);
    write(file, playlistXml());
    bool called = false;
    std::filesystem::path requested;
    auto collections = store(directory, [&](const auto& path) {
        called = true;
        requested = path;
        std::error_code error;
        return std::filesystem::remove(path, error) && !error;
    });
    const auto record = collections.readPlaylist(file);
    REQUIRE(record.ok);

    const auto deleted = collections.deletePlaylist(record);
    CHECK(deleted.ok);
    CHECK(called);
    CHECK(requested == file);
    CHECK_FALSE(std::filesystem::exists(file));
}

