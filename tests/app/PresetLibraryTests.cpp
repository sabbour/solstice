#include "PresetLibrary.h"
#include "PresetSession.h"
#include "Win.h"

#include <doctest/doctest.h>

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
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
    CHECK(rowNamed(scan, "Tagged Standard").access == ui::PresetAccess::PlayOnly);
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
