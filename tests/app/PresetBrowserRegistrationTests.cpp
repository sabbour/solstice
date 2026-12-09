#include "editor/EditorRegistration.h"
#include "Win.h"
#include "components/ListRow.h"
#include "components/IconButton.h"
#include "../ui/DesktopTest.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <memory>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

namespace
{
namespace app = solstice::app;
namespace host = solstice::host;
namespace preset = solstice::preset;
namespace ui = solstice::ui;

class TestSettings final
{
public:
    TestSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "SolsticePresetBrowserTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

// One user preset file in a new temporary folder. The destructor removes the folder.
class PresetFile
{
public:
    PresetFile()
    {
        wchar_t base[MAX_PATH] {};
        REQUIRE(GetTempPathW(MAX_PATH, base) != 0);
        const auto resolved = solstice::win::resolveFinalPath(base);
        REQUIRE(resolved.status.ok);
        folder_ = resolved.path / ("solstice-browser-" + std::to_string(GetCurrentProcessId()));
        std::filesystem::remove_all(folder_);
        REQUIRE(std::filesystem::create_directories(folder_));

        std::ifstream input(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "test-data" / "equator2-2.0.11"
                                / "init-mpe.equatorpreset",
                            std::ios::binary);
        const std::string bytes { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
        REQUIRE_FALSE(bytes.empty());
        path_ = folder_ / "Browser Load.equatorpreset";
        std::ofstream output(path_, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
    }

    ~PresetFile()
    {
        std::error_code error;
        std::filesystem::remove_all(folder_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }
    const std::filesystem::path& folder() const noexcept { return folder_; }
    std::string id() const { return path_.lexically_normal().u8string(); }

    std::filesystem::path add(const std::string& name, const std::string& uuid)
    {
        std::ifstream input(path_, std::ios::binary);
        std::string bytes { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
        const auto uuidOffset = bytes.find("uuid=\"");
        REQUIRE(uuidOffset != std::string::npos);
        bytes.replace(uuidOffset + 6, 32, uuid);
        const auto target = folder_ / (name + ".equatorpreset");
        std::ofstream output(target, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
        return target;
    }

private:
    std::filesystem::path folder_;
    std::filesystem::path path_;
};

// The editor parts of the main window with the browser. refresh runs the model updates, as in the main window.
struct Fixture
{
    Fixture()
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSelectedTab(ui::EditorTab::Routing);
        shell.setPage(&routing, "ROUTING", &workspace);
        shell.setSize(1461, 972);
        parts.browser = &browser;
        parts.refresh = [this]
        {
            for (const auto& update : parts.modelUpdates)
                update();
        };
        app::editor::registerUnsaved(parts);
        app::editor::registerPresetBrowser(parts);
        REQUIRE(parts.openPresetBrowser);

        ui::PresetBrowserPageModel model;
        ui::PresetRowModel row;
        row.id = file.id();
        row.name = "Browser Load";
        row.access = ui::PresetAccess::Editable;
        model.library.rows.push_back(row);
        browser.setModel(model);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    void makeEdits()
    {
        REQUIRE(session.newDocument().ok);
        REQUIRE(session.unsaved());
        before = *session.document()->bytes();
    }

    // One click on the row of the file.
    void clickRow()
    {
        std::vector<juce::Component*> stack { &browser };
        while (!stack.empty())
        {
            auto* node = stack.back();
            stack.pop_back();
            if (auto* row = dynamic_cast<ui::ListRow*>(node); row != nullptr && row->isVisible()
                                                              && row->model().id.toStdString() == file.id())
            {
                row->select();
                return;
            }
            for (auto* child : node->getChildren())
                stack.push_back(child);
        }
        FAIL("no row for the file");
    }

    bool highlighted() const { return browser.model().library.loadedId == file.id(); }

    juce::ScopedJuceInitialiser_GUI initialiser;
    TestSettings settings;
    PresetFile file;
    ui::AppShell shell;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    ui::EffectsPage effects;
    ui::LowerWorkspace workspace;
    ui::GlobalPanel global;
    ui::UnsavedDialog unsaved;
    ui::PresetBrowserPage browser;
    app::PresetSession session;
    app::EditorViewState state { app::makeEditorViewState() };
    app::PresetWiring wiring {
        session, state,
        { [](std::shared_ptr<const preset::PresetDocument>, std::vector<host::PresetReadbackField>, bool) {},
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, hostService, {},
        [] {}, [this](const std::string& message) { messages.push_back(message); }
    };
    std::vector<std::string> messages;
    std::string before;
};

class DeferredDispatch
{
public:
    void dispatch(std::function<void()> action)
    {
        std::scoped_lock lock(mutex_);
        action_ = std::move(action);
    }

    void run()
    {
        for (int wait = 0; wait < 100; ++wait)
        {
            std::function<void()> action;
            {
                std::scoped_lock lock(mutex_);
                action = std::move(action_);
            }
            if (action)
            {
                action();
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        FAIL("the library result did not arrive");
    }

private:
    std::mutex mutex_;
    std::function<void()> action_;
};
} // namespace

TEST_CASE("The browser opens over the editor page, and Escape shows the same page with its workspace again")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();
    CHECK(fixture.shell.page() == &fixture.browser);
    CHECK(fixture.shell.workspace() == nullptr);

    CHECK(fixture.browser.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(fixture.shell.page() == &fixture.routing);
    CHECK(fixture.shell.workspace() == &fixture.workspace);
    CHECK(fixture.shell.selectedTab() == ui::EditorTab::Routing);
}

TEST_CASE("The browser takes the keyboard focus when it opens")
{
    if (!solstice::test::desktopTestsEnabled())
        return;

    Fixture fixture;
    // The focused test peer lets JUCE give the focus without a native window.
    solstice::test::PointerHost host(fixture.shell, true);
    fixture.parts.openPresetBrowser();
    CHECK(fixture.browser.hasKeyboardFocus(true));
}
TEST_CASE("Without edits, one click on a row loads the file and moves the highlight to it")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();

    fixture.clickRow();
    CHECK(fixture.shell.modal() == nullptr);
    REQUIRE(fixture.session.path().has_value());
    CHECK(*fixture.session.path() == fixture.file.path());
    CHECK_FALSE(fixture.session.unsaved());
    CHECK(fixture.highlighted());
    CHECK(fixture.messages.empty());

    // Escape keeps the loaded preset. It does not restore the earlier one.
    fixture.browser.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    CHECK(fixture.shell.page() == &fixture.routing);
    CHECK(*fixture.session.path() == fixture.file.path());
}

TEST_CASE("With edits, a load opens the unsaved dialog, and Cancel keeps the preset, its edits, and the highlight")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();
    fixture.makeEdits();

    fixture.clickRow();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    CHECK_FALSE(fixture.session.path().has_value());

    fixture.unsaved.choose(ui::UnsavedChoice::Cancel);
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == fixture.before);
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK_FALSE(fixture.highlighted());
    CHECK(fixture.shell.page() == &fixture.browser);

    // A load from the Down key also asks first.
    CHECK(fixture.browser.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Cancel);
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == fixture.before);
    CHECK_FALSE(fixture.highlighted());
}

TEST_CASE("With edits, Discard loads the requested file")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();
    fixture.makeEdits();

    fixture.clickRow();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    REQUIRE(fixture.session.path().has_value());
    CHECK(*fixture.session.path() == fixture.file.path());
    CHECK_FALSE(fixture.session.unsaved());
    CHECK(fixture.highlighted());
}

TEST_CASE("A live scan updates the browser, and the top bar steps the filtered rows")
{
    Fixture fixture;
    const auto next = fixture.file.add(
        "Browser Next", "11111111111111111111111111111111");
    DeferredDispatch dispatch;
    app::PresetLibrary library {
        app::PresetLibraryOptions {
            [&dispatch](std::function<void()> action) { dispatch.dispatch(std::move(action)); },
            {},
            [&fixture]
            {
                if (fixture.parts.updateBrowserModel)
                    fixture.parts.updateBrowserModel();
            }
        }
    };
    fixture.parts.library = &library;
    fixture.parts.refreshLibrary = [&library] { library.refresh(); };
    REQUIRE(fixture.session.open(fixture.file.path()).ok);

    library.scan(fixture.file.folder() / "Factory", fixture.file.folder());
    dispatch.run();

    const auto& rows = fixture.browser.model().library.rows;
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].name == "Browser Load");
    CHECK(rows[1].name == "Browser Next");
    CHECK(fixture.browser.model().library.loadedId == fixture.file.id());
    REQUIRE(fixture.parts.canStepPreset());
    fixture.parts.stepPreset(1);
    REQUIRE(fixture.session.path().has_value());
    CHECK(*fixture.session.path() == next);
    fixture.parts.stepPreset(-1);
    REQUIRE(fixture.session.path().has_value());
    CHECK(*fixture.session.path() == fixture.file.path());
}

TEST_CASE("Favorites and open-playlist steps use the collection services end to end")
{
    Fixture fixture;
    fixture.file.add("Browser Next", "22222222222222222222222222222222");
    REQUIRE(fixture.session.open(fixture.file.path()).ok);
    const auto firstUuid = fixture.session.document()->uuid().value;
    const auto playlistsFolder = fixture.file.folder() / "Playlists";
    app::PresetCollections collections(
        fixture.file.folder() / "favorites.json",
        fixture.file.folder() / "Factory",
        playlistsFolder);
    auto created = collections.createPlaylist();
    REQUIRE(created.ok);
    created = collections.addToPlaylist(
        created.playlist, firstUuid, "Browser Load");
    REQUIRE(created.ok);
    created = collections.addToPlaylist(
        created.playlist, "ffffffffffffffffffffffffffffffff", "Missing");
    REQUIRE(created.ok);
    created = collections.addToPlaylist(
        created.playlist, "22222222222222222222222222222222", "Browser Next");
    REQUIRE(created.ok);
    const auto playlistId = created.playlist.model.id;

    DeferredDispatch dispatch;
    app::PresetLibrary library {
        app::PresetLibraryOptions {
            [&dispatch](std::function<void()> action) { dispatch.dispatch(std::move(action)); },
            {},
            [&fixture]
            {
                if (fixture.parts.updateBrowserModel)
                    fixture.parts.updateBrowserModel();
            }
        }
    };
    fixture.parts.library = &library;
    fixture.parts.collections = &collections;
    fixture.parts.refreshLibrary = [&library] { library.refresh(); };
    library.scan(fixture.file.folder() / "Factory", fixture.file.folder());
    dispatch.run();
    fixture.parts.openPresetBrowser();

    ui::IconButton* heart = nullptr;
    std::vector<juce::Component*> stack { &fixture.browser };
    while (!stack.empty() && heart == nullptr)
    {
        auto* component = stack.back();
        stack.pop_back();
        if (auto* button = dynamic_cast<ui::IconButton*>(component);
            button != nullptr && button->getComponentID().contains(firstUuid))
            heart = button;
        for (auto* child : component->getChildren())
            stack.push_back(child);
    }
    REQUIRE(heart != nullptr);
    heart->press();
    const auto favorites = collections.readFavorites();
    CHECK(std::find(favorites.uuids.begin(), favorites.uuids.end(), firstUuid)
          != favorites.uuids.end());

    fixture.browser.showView(ui::PresetBrowserView::Playlists);
    fixture.browser.openPlaylist(playlistId);
    CHECK(fixture.browser.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->stem().u8string() == "Browser Next");

    fixture.browser.showView(ui::PresetBrowserView::EditPlaylist);
    ui::IconButton* removeMissing = nullptr;
    stack = { &fixture.browser };
    while (!stack.empty() && removeMissing == nullptr)
    {
        auto* component = stack.back();
        stack.pop_back();
        if (auto* button = dynamic_cast<ui::IconButton*>(component);
            button != nullptr && button->getComponentID() == "browser.remove.1")
            removeMissing = button;
        for (auto* child : component->getChildren())
            stack.push_back(child);
    }
    REQUIRE(removeMissing != nullptr);
    removeMissing->press();
    const auto diskPlaylists = collections.readPlaylists();
    REQUIRE_FALSE(diskPlaylists.records.empty());
    CHECK(diskPlaylists.records.front().model.entries.size() == 2);
}
