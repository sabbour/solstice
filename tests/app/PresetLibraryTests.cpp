#include "PresetLibrary.h"
#include "PresetSession.h"
#include "SoundpackTiles.h"
#include "Win.h"

#include <doctest/doctest.h>
#include <juce_graphics/juce_graphics.h>

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace ui = solstice::ui;

class TempDirectory
{
public:
    explicit TempDirectory(const char* name)
    {
        path_ = std::filesystem::current_path()
            / (std::string("solstice-library-") + name + "-"
               + std::to_string(GetCurrentProcessId()));
        std::filesystem::remove_all(path_);
        REQUIRE(std::filesystem::create_directories(path_));
    }

    ~TempDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

std::string read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

void write(const std::filesystem::path& path, const std::string& bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.good());
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

std::string replaceOnce(std::string text, const std::string& from, const std::string& to)
{
    const auto offset = text.find(from);
    REQUIRE(offset != std::string::npos);
    text.replace(offset, from.size(), to);
    return text;
}

std::string fixture()
{
    return read(std::filesystem::path(SOLSTICE_SOURCE_DIR)
                / "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset");
}

std::string preset(std::string version, const std::string& tags)
{
    auto bytes = replaceOnce(fixture(), "2.0.11", version);
    return replaceOnce(bytes, "Uncategorized,5D", tags);
}

const ui::PresetRowModel& rowNamed(const app::LibraryScan& scan, const std::string& name)
{
    const auto found = std::find_if(scan.rows.begin(), scan.rows.end(),
        [&name](const ui::PresetRowModel& row) { return row.name == name; });
    REQUIRE(found != scan.rows.end());
    return *found;
}

std::vector<std::string> names(const std::vector<ui::PresetRowModel>& rows)
{
    std::vector<std::string> values;
    for (const auto& row : rows)
        values.push_back(row.name);
    return values;
}

// Writes a 40 x 80 image with a top band, a middle band, and a bottom band.
std::string bandedImage(juce::ImageFileFormat& format, juce::Colour top, juce::Colour middle)
{
    juce::Image image(juce::Image::RGB, 40, 80, true, juce::SoftwareImageType());
    image.clear(image.getBounds(), juce::Colours::black);
    image.clear({ 0, 0, 40, 20 }, top);
    image.clear({ 0, 20, 40, 40 }, middle);
    juce::MemoryOutputStream stream;
    REQUIRE(format.writeImageToStream(image, stream));
    return { static_cast<const char*>(stream.getData()), stream.getDataSize() };
}

std::string packManifest(const std::string& name, const std::string& engine, const std::string& cover)
{
    return "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<SoundPack name=\"" + name
        + "\" version=\"1.0.0\">\n" + cover + "\n<Presets><Preset engine=\"" + engine
        + "\" name=\"One\" path=\"" + engine + "/Presets/One.equatorpreset\"/></Presets>\n</SoundPack>\n";
}

const ui::PackTileModel* tileNamed(const std::vector<ui::PackTileModel>& tiles, const std::string& name)
{
    const auto found = std::find_if(tiles.begin(), tiles.end(),
        [&name](const ui::PackTileModel& tile) { return tile.name == name; });
    return found == tiles.end() ? nullptr : &*found;
}

bool closeTo(juce::Colour actual, juce::Colour expected)
{
    return std::abs(actual.getRed() - expected.getRed()) < 40
        && std::abs(actual.getGreen() - expected.getGreen()) < 40
        && std::abs(actual.getBlue() - expected.getBlue()) < 40;
}

class DispatchQueue
{
public:
    void dispatch(std::function<void()> callback)
    {
        {
            std::scoped_lock lock(mutex_);
            callbacks_.push_back(std::move(callback));
        }
        wake_.notify_all();
    }

    void runNext()
    {
        std::function<void()> callback;
        {
            std::unique_lock lock(mutex_);
            REQUIRE(wake_.wait_for(lock, std::chrono::seconds(5),
                                   [this] { return !callbacks_.empty(); }));
            callback = std::move(callbacks_.front());
            callbacks_.erase(callbacks_.begin());
        }
        callback();
    }

private:
    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::function<void()>> callbacks_;
};

} // namespace

TEST_CASE("Library scan keeps each file and reports unreadable rows")
{
    TempDirectory directory("scan");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    write(factory / "Pack A" / "MPE" / "A2.equatorpreset", preset("2.0.9", "Pad,5D"));
    write(factory / "Pack B" / "Standard" / "B.equatorpreset", preset("2.0.9", "Bass,2D"));
    write(factory / "equator1" / "Old.equatorpreset", preset("1.9.0", "Keys"));
    write(user / "Top.equatorpreset", preset("2.0.11", "Pad,5D"));
    write(user / "Standard" / "A10.equatorpreset", preset("2.0.11", "Pad,2D"));
    write(user / "A3.equatorpreset", preset("2.0.11", "Bass,2D"));
    write(user / "Empty.equatorpreset", {});
    write(user / "Large.equatorpreset", std::string(2 * 1024 * 1024, 'x'));

    const auto scan = app::scanLibrary(factory, user);

    CHECK(scan.rows.size() == 8);
    CHECK(scan.status.fileCount == 8);
    CHECK(scan.status.readableCount == 6);
    CHECK(scan.status.unreadableCount == 2);
    CHECK(rowNamed(scan, "A2").collection == "Pack A");
    CHECK(rowNamed(scan, "B").collection == "Pack B");
    CHECK(rowNamed(scan, "Top").collection.empty());
    CHECK(rowNamed(scan, "A10").collection == "Standard");
    CHECK(rowNamed(scan, "A2").type == ui::PresetKind::Mpe);
    CHECK(rowNamed(scan, "A10").type == ui::PresetKind::Standard);
    CHECK(rowNamed(scan, "Empty").access == ui::PresetAccess::Unreadable);
    CHECK(rowNamed(scan, "Empty").error == "The preset file is empty.");
    CHECK(rowNamed(scan, "Large").error == "The preset file is larger than 1 MB.");
    REQUIRE(scan.status.roots.size() == 2);
    CHECK(scan.status.roots[0].state == ui::LibraryRootState::Ready);
    CHECK(scan.status.roots[1].state == ui::LibraryRootState::Ready);
}

TEST_CASE("Library type uses the last root tag instead of the folder")
{
    TempDirectory directory("type");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    const auto path = factory / "MPE" / "Tagged Standard.equatorpreset";
    write(path, preset("2.0.9", "Keys,2D"));
    REQUIRE(std::filesystem::create_directories(user));

    const auto scan = app::scanLibrary(factory, user);

    CHECK(rowNamed(scan, "Tagged Standard").type == ui::PresetKind::Standard);
    CHECK(rowNamed(scan, "Tagged Standard").access == ui::PresetAccess::Editable);
}

TEST_CASE("A missing root does not hide the other root")
{
    TempDirectory directory("missing");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "missing-user";
    write(factory / "Available.equatorpreset", preset("2.0.9", "5D"));

    const auto scan = app::scanLibrary(factory, user);

    CHECK(scan.rows.size() == 1);
    REQUIRE(scan.status.roots.size() == 2);
    CHECK(scan.status.roots[0].state == ui::LibraryRootState::Ready);
    CHECK(scan.status.roots[1].state == ui::LibraryRootState::Missing);
}

TEST_CASE("An empty root stays missing")
{
    TempDirectory directory("empty-root");
    const auto user = directory.path() / "user";
    write(user / "Available.equatorpreset", preset("2.0.11", "5D"));

    const auto scan = app::scanLibrary({}, user);

    CHECK(scan.rows.size() == 1);
    REQUIRE(scan.status.roots.size() == 2);
    CHECK(scan.status.roots[0].state == ui::LibraryRootState::Missing);
    CHECK(scan.status.roots[0].path.empty());
}

TEST_CASE("Library query combines groups and sorts rows naturally")
{
    TempDirectory directory("query");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    write(factory / "Pack" / "MPE" / "Factory Pad.equatorpreset",
          preset("2.0.9", "Pad,Acoustic,5D"));
    write(user / "Pad 10.equatorpreset", preset("2.0.11", "Pad,Acoustic,2D"));
    write(user / "Pad 2.equatorpreset", preset("2.0.11", "Pad,Acoustic,5D"));
    write(user / "Bass.equatorpreset", preset("2.0.11", "Bass,Digital,2D"));
    write(user / "Unreadable.equatorpreset", "not a preset");
    const auto clockNow = std::filesystem::file_time_type::clock::now();
    std::filesystem::last_write_time(user / "Pad 10.equatorpreset", clockNow);
    std::filesystem::last_write_time(user / "Pad 2.equatorpreset",
                                     clockNow - std::chrono::hours(2));
    std::filesystem::last_write_time(user / "Bass.equatorpreset",
                                     clockNow - std::chrono::hours(1));
    std::filesystem::last_write_time(user / "Unreadable.equatorpreset",
                                     clockNow - std::chrono::minutes(30));

    auto initial = app::scanLibrary(factory, user);
    std::find_if(initial.rows.begin(), initial.rows.end(),
        [](const auto& row) { return row.name == "Pad 2"; })->favorite = true;
    DispatchQueue dispatch;
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    options.scan = [&initial](const auto&, const auto&, const auto&) {
        return initial;
    };
    app::PresetLibrary library(std::move(options));
    library.scan(factory, user);
    dispatch.runNext();

    ui::PresetQuery query;
    query.search = "pad";
    query.types = { ui::PresetKind::Mpe };
    query.locations = { ui::PresetLocation::User };
    query.tags = { "Pad" };
    query.sources = { "Acoustic" };
    CHECK(names(library.visibleRows(query)) == std::vector<std::string> { "Pad 2" });

    query.types.clear();
    query.locations = { ui::PresetLocation::Factory, ui::PresetLocation::User };
    CHECK(names(library.visibleRows(query))
          == std::vector<std::string> { "Factory Pad", "Pad 2", "Pad 10" });
    query.favoritesOnly = true;
    CHECK(names(library.visibleRows(query)) == std::vector<std::string> { "Pad 2" });

    query = {};
    query.locations = { ui::PresetLocation::Soundpacks };
    CHECK(library.visibleRows(query).empty());
    query = {};
    query.engines = { ui::PresetEngine::Equator };
    CHECK(library.visibleRows(query).empty());

    query = {};
    query.sort = ui::PresetSort::LastModified;
    query.locations = { ui::PresetLocation::User };
    const auto rows = library.visibleRows(query);
    REQUIRE(rows.size() == 4);
    CHECK(rows[0].name == "Pad 10");
    CHECK(rows.back().name == "Pad 2");
}

TEST_CASE("Adjacent skips unreadable rows and wraps only outside the visible list")
{
    TempDirectory directory("adjacent");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    write(user / "A.equatorpreset", preset("2.0.11", "5D"));
    write(user / "B.equatorpreset", {});
    write(user / "C.equatorpreset", preset("2.0.11", "5D"));
    REQUIRE(std::filesystem::create_directories(factory));
    const auto initial = app::scanLibrary(factory, user);
    DispatchQueue dispatch;
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    options.scan = [&initial](const auto&, const auto&, const auto&) { return initial; };
    app::PresetLibrary library(std::move(options));
    library.scan(factory, user);
    dispatch.runNext();

    const auto a = rowNamed(initial, "A").id;
    const auto c = rowNamed(initial, "C").id;
    CHECK(library.adjacent(a, 1, {}) == c);
    CHECK_FALSE(library.adjacent(a, -1, {}));
    CHECK_FALSE(library.adjacent(c, 1, {}));
    CHECK(library.adjacent(std::string("not-visible"), 1, {}) == a);
    CHECK(library.adjacent(std::string("not-visible"), -1, {}) == c);
}

TEST_CASE("PresetLibrary destruction cancels a slow scan")
{
    std::atomic<bool> started { false };
    std::atomic<bool> cancelSeen { false };
    std::atomic<bool> release { false };
    app::PresetLibraryOptions options;
    options.dispatch = [](std::function<void()>) {};
    options.scan = [&](const auto&, const auto&,
                       const std::atomic<bool>& cancel) {
        started = true;
        while (!cancel.load() && !release.load())
            std::this_thread::yield();
        if (cancel.load())
            cancelSeen = true;
        return app::LibraryScan {};
    };
    auto* library = new app::PresetLibrary(std::move(options));
    const auto root = std::filesystem::current_path();
    library->scan(root, root);
    while (!started.load())
        std::this_thread::yield();

    std::atomic<bool> destroyed { false };
    std::thread destructor([&] {
        delete library;
        destroyed = true;
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!destroyed.load() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    const bool prompt = destroyed.load();
    if (!prompt)
        release = true;
    destructor.join();

    CHECK(prompt);
    CHECK(cancelSeen.load());
}

TEST_CASE("Quick refresh calls cancel work and keep only the latest pending scan")
{
    DispatchQueue dispatch;
    std::atomic<int> scans { 0 };
    std::atomic<bool> firstCancelled { false };
    std::atomic<bool> releaseFirst { false };
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    options.scan = [&](const auto&, const auto&, const std::atomic<bool>& cancel) {
        const auto number = ++scans;
        if (number == 1)
        {
            while (!cancel.load())
                std::this_thread::yield();
            firstCancelled = true;
            while (!releaseFirst.load())
                std::this_thread::yield();
        }
        app::LibraryScan result;
        result.rows.push_back({ std::to_string(number), "scan " + std::to_string(number) });
        return result;
    };
    app::PresetLibrary library(std::move(options));
    const auto root = std::filesystem::current_path();
    library.scan(root, root);
    while (scans.load() != 1)
        std::this_thread::yield();
    library.refresh();
    library.refresh();
    library.refresh();
    while (!firstCancelled.load())
        std::this_thread::yield();
    releaseFirst = true;
    dispatch.runNext();

    CHECK(scans.load() <= 2);
    REQUIRE(library.result().rows.size() == 1);
    CHECK(library.result().rows.front().name == "scan 2");
}

TEST_CASE("A newer completed scan applies after an older callback")
{
    std::mutex mutex;
    std::vector<std::function<void()>> callbacks;
    std::atomic<int> scans { 0 };
    app::PresetLibraryOptions options;
    options.dispatch = [&](std::function<void()> callback) {
        std::scoped_lock lock(mutex);
        callbacks.push_back(std::move(callback));
    };
    options.scan = [&](const auto&, const auto&, const auto&) {
        app::LibraryScan result;
        result.rows.push_back({ std::to_string(++scans), "result" });
        return result;
    };
    {
        app::PresetLibrary library(std::move(options));
        const auto root = std::filesystem::current_path();
        library.scan(root, root);
        for (;;)
        {
            {
                std::scoped_lock lock(mutex);
                if (!callbacks.empty())
                    break;
            }
            std::this_thread::yield();
        }
        library.refresh();
        for (;;)
        {
            {
                std::scoped_lock lock(mutex);
                if (callbacks.size() >= 2)
                    break;
            }
            std::this_thread::yield();
        }
        std::function<void()> newer;
        std::function<void()> older;
        {
            std::scoped_lock lock(mutex);
            newer = std::move(callbacks[1]);
            older = std::move(callbacks[0]);
        }
        newer();
        REQUIRE(library.result().rows.size() == 1);
        CHECK(library.result().rows.front().id == "2");
        older();
        CHECK(library.result().rows.front().id == "2");
    }
}

TEST_CASE("Loaded paths match row IDs without regard to letter case")
{
    TempDirectory directory("case");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    const auto file = user / "Case.equatorpreset";
    write(file, preset("2.0.11", "5D"));
    REQUIRE(std::filesystem::create_directories(factory));
    const auto initial = app::scanLibrary(factory, user);
    DispatchQueue dispatch;
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    options.scan = [&initial](const auto&, const auto&, const auto&) { return initial; };
    app::PresetLibrary library(std::move(options));
    library.scan(factory, user);
    dispatch.runNext();
    const auto differentCase = user / "CASE.EQUATORPRESET";
    library.setLoadedPath(differentCase);

    REQUIRE(library.rowId(differentCase));
    CHECK(library.browserModel({}).loadedId == rowNamed(initial, "Case").id);
}

TEST_CASE("PresetSession exposes the resolved factory root")
{
    TempDirectory directory("factory-root");
    const auto root = directory.path() / "Factory Library";
    REQUIRE(std::filesystem::create_directories(root));
    app::PresetSession session(root);

    CHECK(session.factoryRoot() == solstice::win::resolveFinalPath(root).path);
}

TEST_CASE("Soundpack tiles read the pack name and cover art and skip bad art without a failure")
{
    TempDirectory directory("soundpacks");
    const auto root = directory.path() / "Soundpacks";
    juce::JPEGImageFormat jpeg;
    juce::PNGImageFormat png;
    const auto red = juce::Colour(220, 30, 30);
    const auto blue = juce::Colour(30, 30, 220);
    const auto green = juce::Colour(30, 200, 30);

    // A Unicode name with spaces, a backslash path, an upper-case extension, and a square Crop.
    const auto unicode = root / std::filesystem::u8path(u8"Pack \u00DCn\u00EFcode");
    write(unicode / std::filesystem::u8path(u8"CoverArt/\u00DCn Cover.JPG"), bandedImage(jpeg, red, blue));
    write(unicode / "pack.manifest", packManifest(u8"\u00DCn\u00EFcode Pack", "Equator",
        u8"<CoverArt mainPath=\"CoverArt\\\u00DCn Cover.JPG\"><Crop x=\"0\" y=\"0\" width=\"40\" height=\"25\"/>"
        u8"<Crop x=\"0\" y=\"0\" width=\"40\" height=\"40\"/></CoverArt>"));

    // An absolute path in the pack folder, a PNG file, and no Crop, so the art is the center square.
    const auto absolute = root / "Absolute";
    const auto absoluteArt = absolute / "Art" / "Cover.PNG";
    write(absoluteArt, bandedImage(png, red, green));
    write(absolute / "Absolute.MANIFEST", packManifest("Absolute Pack", "Equator2",
        "<CoverArt mainPath=\"" + absoluteArt.u8string() + "\"/>"));

    // A main image that does not decode falls back to the thumbnail.
    const auto fallback = root / "Fallback";
    write(fallback / "CoverArt" / "main.jpg", "not an image");
    write(fallback / "CoverArt" / "thumb.png", bandedImage(png, blue, red));
    write(fallback / "pack.manifest", packManifest("Fallback Pack", "Equator",
        "<CoverArt mainPath=\"CoverArt/main.jpg\" thumbnailPath=\"CoverArt/thumb.png\"/>"));

    // Paths outside the pack folder and missing files give a tile with no art.
    const auto outside = root / "Outside";
    write(outside / "pack.manifest", packManifest("Outside Pack", "Equator",
        "<CoverArt mainPath=\"../Absolute/Art/Cover.PNG\" thumbnailPath=\"" + absoluteArt.u8string() + "\"/>"));
    const auto missing = root / "Missing";
    write(missing / "pack.manifest", packManifest("Missing Pack", "Equator",
        "<CoverArt mainPath=\"CoverArt/None.jpg\"/>"));

    // Packs with no Equator presets, no manifest, or a bad manifest give no tile.
    write(root / "Cypher" / "pack.manifest", packManifest("Cypher Pack", "Cypher2",
        "<CoverArt mainPath=\"CoverArt/c.jpg\"/>"));
    REQUIRE(std::filesystem::create_directories(root / "Empty"));
    write(root / "Broken" / "pack.manifest", "<SoundPack name=\"Broken\"");

    const std::atomic<bool> cancel { false };
    const auto tiles = solstice::editor::discoverSoundpackTiles(root, cancel);
    CHECK(tiles.size() == 5);

    const auto* named = tileNamed(tiles, u8"\u00DCn\u00EFcode Pack");
    REQUIRE(named != nullptr);
    CHECK(named->soundpack);
    REQUIRE(named->art.isValid());
    CHECK(named->art.getWidth() == 40);
    CHECK(named->art.getHeight() == 40);
    CHECK(closeTo(named->art.getPixelAt(20, 5), red));
    CHECK(closeTo(named->art.getPixelAt(20, 35), blue));

    const auto* placed = tileNamed(tiles, "Absolute Pack");
    REQUIRE(placed != nullptr);
    REQUIRE(placed->art.isValid());
    CHECK(closeTo(placed->art.getPixelAt(20, 5), green));
    CHECK(closeTo(placed->art.getPixelAt(20, 35), green));

    const auto* thumbnail = tileNamed(tiles, "Fallback Pack");
    REQUIRE(thumbnail != nullptr);
    REQUIRE(thumbnail->art.isValid());
    CHECK(closeTo(thumbnail->art.getPixelAt(20, 20), red));

    for (const auto* name : { "Outside Pack", "Missing Pack" })
    {
        CAPTURE(name);
        const auto* tile = tileNamed(tiles, name);
        REQUIRE(tile != nullptr);
        CHECK_FALSE(tile->art.isValid());
    }
    CHECK(solstice::editor::discoverSoundpackTiles(directory.path() / "None", cancel).empty());
}

TEST_CASE("Browser pack tiles merge Factory collections with installed Soundpacks")
{
    TempDirectory directory("pack-tiles");
    const auto root = directory.path() / "Soundpacks";
    juce::PNGImageFormat png;
    write(root / "Shared" / "pack.manifest", packManifest("Shared", "Equator2",
        "<CoverArt mainPath=\"art.png\"/>"));
    write(root / "Shared" / "art.png", bandedImage(png, juce::Colours::red, juce::Colours::red));
    write(root / "Only" / "pack.manifest", packManifest("Only Pack", "Equator", ""));

    DispatchQueue dispatch;
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    options.scan = [](const auto&, const auto&, const auto&) {
        app::LibraryScan result;
        ui::PresetRowModel row;
        row.id = "a";
        row.name = "A";
        row.location = ui::PresetLocation::Factory;
        row.collection = "Shared";
        result.rows.push_back(row);
        row.id = "b";
        row.collection = "Artist";
        result.rows.push_back(row);
        return result;
    };
    app::PresetLibrary library(std::move(options));
    library.scan(directory.path(), directory.path(), root);
    dispatch.runNext();

    const auto packs = library.browserModel({}).packs;
    REQUIRE(packs.size() == 3);
    CHECK(packs[0].name == "Artist");
    CHECK_FALSE(packs[0].soundpack);
    CHECK_FALSE(packs[0].art.isValid());
    CHECK(packs[1].name == "Only Pack");
    CHECK(packs[1].soundpack);
    CHECK(packs[2].name == "Shared");
    CHECK_FALSE(packs[2].soundpack);
    CHECK(packs[2].art.isValid());
}

TEST_CASE("A Soundpack tile selects library rows by manifest UUID and never by name")
{
    TempDirectory directory("pack-filter");
    const auto factory = directory.path() / "factory";
    const auto user = directory.path() / "user";
    const auto root = directory.path() / "Soundpacks";
    const std::string mpeArp = "8133e751cc625007b0145823cbb95514";
    const std::string standardArp = "a7ac1e524424531995c69a7c67443011";
    const std::string mpeBass = "5b8bba7403ef5dada234c5ef996f4fb2";
    const std::string standardBass = "dcd300f4ceca5b86819da923f9644489";
    const auto withUuid = [](const std::string& uuid, const std::string& tags) {
        return replaceOnce(preset("2.0.11", tags), "848d262d8ecb4782b64c0cf785589366", uuid);
    };
    const auto entry = [](const std::string& name, const std::string& folder, const std::string& uuid) {
        return "<Preset engine=\"Equator2\" name=\"" + name + "\" path=\"Equator2/Presets/" + folder + "/" + name
            + ".equatorpreset\" uuid=\"" + uuid + "\"/>";
    };
    // The manifest repeats each name for the MPE and Standard copies, as Veridis Quo does.
    write(root / "Veridis Quo" / "Veridis Quo.manifest",
          "<SoundPack name=\"Veridis Quo\">" + entry("Veridis Quo - Arpeggiator", "MPE", mpeArp)
              + entry("Veridis Quo - Saw Bass", "MPE", mpeBass)
              + entry("Veridis Quo - Arpeggiator", "Standard", standardArp)
              + entry("Veridis Quo - Saw Bass", "Standard", standardBass) + "</SoundPack>");
    write(root / "Veridis Quo" / "Equator2" / "Presets" / "MPE" / "Veridis Quo - Arpeggiator.equatorpreset",
          withUuid(mpeArp, "Pad,5D"));
    write(root / "Quiet" / "Quiet.manifest",
          "<SoundPack name=\"Quiet Pack\">" + entry("Quiet", "MPE", "0123456789abcdef0123456789abcdef")
              + "</SoundPack>");

    write(user / "Veridis Quo - Arpeggiator.equatorpreset", withUuid(mpeArp, "Pad,5D"));
    write(user / "Standard" / "Veridis Quo - Arpeggiator.equatorpreset", withUuid(standardArp, "Pad,2D"));
    write(user / "Veridis Quo - Saw Bass.equatorpreset", withUuid("5B8BBA7403EF5DADA234C5EF996F4FB2", "Bass,5D"));
    // These rows only share a name or a folder name with the pack.
    write(user / "Veridis Quo - Organ Bass.equatorpreset", withUuid("11111111111111111111111111111111", "Bass,5D"));
    write(user / "Veridis Quo" / "Folder Copy.equatorpreset", withUuid("22222222222222222222222222222222", "Pad,5D"));
    write(user / "Artist" / "User Artist.equatorpreset", withUuid("33333333333333333333333333333333", "Pad,5D"));
    write(factory / "Artist" / "Veridis Lookalike.equatorpreset", withUuid("44444444444444444444444444444444", "Pad,5D"));
    write(factory / "Artist" / "Factory Copy.equatorpreset", withUuid(standardBass, "Bass,2D"));

    DispatchQueue dispatch;
    app::PresetLibraryOptions options;
    options.dispatch = [&dispatch](std::function<void()> callback) {
        dispatch.dispatch(std::move(callback));
    };
    app::PresetLibrary library(std::move(options));
    library.scan(factory, user, root);
    dispatch.runNext();

    ui::PresetQuery query;
    query.search = "ver";
    CHECK(names(library.visibleRows(query)) == std::vector<std::string> {
        "Veridis Lookalike", "Veridis Quo - Arpeggiator", "Veridis Quo - Arpeggiator",
        "Veridis Quo - Organ Bass", "Veridis Quo - Saw Bass" });

    query = {};
    query.collections = { "Veridis Quo" };
    CHECK(names(library.visibleRows(query)) == std::vector<std::string> {
        "Factory Copy", "Veridis Quo - Arpeggiator", "Veridis Quo - Arpeggiator", "Veridis Quo - Saw Bass" });
    query.types = { ui::PresetKind::Standard };
    CHECK(names(library.visibleRows(query))
          == std::vector<std::string> { "Factory Copy", "Veridis Quo - Arpeggiator" });

    query = {};
    query.collections = { "Artist" };
    CHECK(names(library.visibleRows(query))
          == std::vector<std::string> { "Factory Copy", "Veridis Lookalike" });

    query = {};
    query.collections = { "Quiet Pack" };
    CHECK(library.visibleRows(query).empty());

    const auto packs = library.browserModel(query).packs;
    const auto* veridis = tileNamed(packs, "Veridis Quo");
    const auto* quiet = tileNamed(packs, "Quiet Pack");
    const auto* artist = tileNamed(packs, "Artist");
    REQUIRE(veridis != nullptr);
    REQUIRE(quiet != nullptr);
    REQUIRE(artist != nullptr);
    CHECK(veridis->soundpack);
    CHECK(veridis->presetUuids.size() == 4);
    CHECK(veridis->libraryRows == 4);
    CHECK(quiet->soundpack);
    CHECK(quiet->libraryRows == 0);
    CHECK_FALSE(artist->soundpack);
    CHECK(artist->libraryRows == 2);
}