#include "editor/EditorRegistration.h"
#include "DesktopEditorEngine.h"
#include "HostTestState.h"
#include "PresetDocumentModel.h"
#include "StructureProjection.h"
#include "Win.h"
#include "components/ListRow.h"
#include "components/IconButton.h"
#include "panels/ControlFactory.h"
#include "schema/ControlCatalog.h"
#include "schema/ControlValue.h"
#include "../ui/DesktopTest.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <memory>
#include <atomic>
#include <chrono>
#include <cmath>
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

class TestAudioEngine final : public host::LiveAudioEngine
{
public:
    void prepare(double, int) override {}
    void processBlock(
        juce::AudioBuffer<float>&, juce::MidiBuffer&) noexcept override {}
    void reset() noexcept override {}
    void release() override {}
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

    // A copy of the file in format 2.0.9. The session can open it only as a play-only preset.
    std::filesystem::path addPlayOnly()
    {
        std::ifstream input(path_, std::ios::binary);
        std::string bytes { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
        const auto version = bytes.find("2.0.11");
        REQUIRE(version != std::string::npos);
        bytes.replace(version, 6, "2.0.9");
        const std::string description = " description=\"\"";
        const auto descriptionOffset = bytes.find(description);
        REQUIRE(descriptionOffset != std::string::npos);
        bytes.erase(descriptionOffset, description.size());
        const std::string macros = "  <MacroValues/>\r\n";
        const auto macrosOffset = bytes.find(macros);
        REQUIRE(macrosOffset != std::string::npos);
        bytes.erase(macrosOffset, macros.size());
        const auto target = folder_ / "Play Only.equatorpreset";
        std::ofstream output(target, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
        return target;
    }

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
    // Empty hooks use the real VST3 host. Tests that load a plugin give hooks.
    explicit Fixture(
        app::HostService::TestHooks hooks = {},
        const bool connectHost = false)
        : hostService { settings.get(), std::move(hooks) },
          wiring {
              session, state,
              {
                  [this, connectHost](
                      std::shared_ptr<const preset::PresetDocument> document,
                      std::vector<host::PresetReadbackField> fields,
                      const bool preserveLiveValues)
                  {
                      if (connectHost)
                          static_cast<void>(hostService.reloadDocument(
                              std::move(document),
                              std::move(fields),
                              preserveLiveValues));
                  },
                  [this, connectHost](const int macro, const double value)
                  {
                      return connectHost
                          ? hostService.setMacroValue(macro, value)
                          : host::HostResult {};
                  },
                  [this, connectHost]
                  {
                      return connectHost
                          ? hostService.generation()
                          : std::uint64_t { 1 };
                  }
              }
          }
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setSelectedTab(ui::EditorTab::Routing);
        shell.setPage(&routing, "ROUTING", &workspace);
        shell.setSize(1461, 972);
        parts.browser = &browser;
        parts.seaboard = &seaboard;
        parts.refresh = [this]
        {
            ++refreshes;
            if (session.path())
                shell.setDocument({ juce::String::fromUTF8(session.path()->stem().u8string().c_str()),
                                    session.unsaved(), session.canSave() });
            for (const auto& update : parts.modelUpdates)
                update();
        };
        parts.updateTopBar = [this]
        {
            ++topBarUpdates;
            auto model = shell.topBarModel();
            model.canStep = parts.canStepPreset && parts.canStepPreset();
            shell.setTopBarModel(model);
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
    ui::SeaboardPage seaboard;
    app::PresetSession session;
    app::EditorViewState state { app::makeEditorViewState() };
    app::HostService hostService;
    app::DesktopEditorEngine engine { hostService };
    app::PresetWiring wiring;
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, engine, {},
        [] {}, [this](const std::string& message) { messages.push_back(message); }
    };
    std::vector<std::string> messages;
    std::string before;
    int refreshes { 0 };
    int topBarUpdates { 0 };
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

juce::Component* findComponent(juce::Component& root, const juce::String& id)
{
    std::vector<juce::Component*> stack { &root };
    while (!stack.empty())
    {
        auto* component = stack.back();
        stack.pop_back();
        if (component->getComponentID() == id)
            return component;
        for (auto* child : component->getChildren())
            stack.push_back(child);
    }
    return nullptr;
}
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
    CHECK(fixture.refreshes == 1);
    CHECK(fixture.shell.presetNameText() == "Browser Load");
    CHECK(fixture.topBarUpdates > 0);

    // Escape keeps the loaded preset. It does not restore the earlier one.
    fixture.browser.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    CHECK(fixture.shell.page() == &fixture.routing);
    CHECK(*fixture.session.path() == fixture.file.path());
}

TEST_CASE("A failed unsaved save keeps the pending load canceled")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();
    fixture.makeEdits();
    fixture.parts.saveDocument = [](std::function<void()>) {};

    fixture.clickRow();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Save);

    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.session.unsaved());
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK(fixture.refreshes == 0);
}

TEST_CASE("A removed row starts a library rescan and keeps the current preset")
{
    Fixture fixture;
    fixture.parts.openPresetBrowser();
    int refreshes = 0;
    fixture.parts.refreshLibrary = [&refreshes] { ++refreshes; };
    const auto before = *fixture.session.document()->bytes();
    std::filesystem::remove(fixture.file.path());

    fixture.clickRow();

    CHECK(*fixture.session.document()->bytes() == before);
    CHECK(fixture.messages.size() == 1);
    CHECK(refreshes == 1);
    CHECK(fixture.refreshes == 0);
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

TEST_CASE("The SEABOARD preset selector lists the rows of the arrows and loads a choice on its page")
{
    Fixture fixture;
    const auto next = fixture.file.add("Browser Next", "11111111111111111111111111111111");
    // An empty file is unreadable, so the arrows and the selector skip it.
    std::ofstream(fixture.file.folder() / "Browser Middle.equatorpreset").close();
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
    REQUIRE(fixture.session.open(fixture.file.path()).ok);
    library.scan(fixture.file.folder() / "Factory", fixture.file.folder());
    dispatch.run();
    REQUIRE(fixture.browser.model().library.rows.size() == 3);

    auto& page = fixture.seaboard;
    auto& selector = page.presetSelector();
    const auto& rows = page.presets().rows;
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].name == "Browser Load");
    CHECK(rows[1].name == "Browser Next");
    CHECK(page.presets().loadedId == fixture.file.id());
    CHECK(selector.shownText() == "Browser Load");
    // Each row has the preset type of its browser row, so the selector shows the same type icon.
    for (const auto& row : rows)
    {
        const auto& all = fixture.browser.model().library.rows;
        const auto source = std::find_if(all.begin(), all.end(), [&row](const auto& item) { return item.id == row.id; });
        REQUIRE(source != all.end());
        CHECK(source->type.has_value());
        CHECK(row.type == source->type);
    }

    // The arrows skip the unreadable row, and the selector follows each load.
    fixture.parts.stepPreset(1);
    REQUIRE(fixture.session.path().has_value());
    CHECK(*fixture.session.path() == next);
    CHECK(selector.selectedIndex() == 1);

    // A choice on the page ends the held note, loads the row, and keeps the page.
    fixture.shell.setSelectedTab(ui::EditorTab::Seaboard);
    fixture.shell.setPage(&page, ui::editorTabName(ui::EditorTab::Seaboard), nullptr);
    std::vector<ui::PianoGestureAction> notes;
    page.setPianoCallback([&notes](const ui::PianoGestureAction& action) { notes.push_back(action); });
    REQUIRE(page.surface().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(selector.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(*fixture.session.path() == fixture.file.path());
    CHECK(fixture.shell.page() == &page);
    REQUIRE(notes.size() == 2);
    CHECK(notes.back().phase == ui::PianoGesturePhase::End);
    CHECK(selector.selectedIndex() == 0);

    // With edits, a choice asks first, as a browser load does.
    fixture.makeEdits();
    CHECK(selector.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Cancel);
    CHECK(fixture.session.unsaved());
    CHECK_FALSE(fixture.session.path().has_value());
    CHECK(fixture.shell.page() == &page);
}

TEST_CASE("preset step and load events use basenames")
{
    Fixture fixture;
    const auto logDirectory = fixture.file.folder() / "logs";
    std::filesystem::create_directories(logDirectory);
    solstice::win::RuntimeLog log(logDirectory);
    fixture.parts.log = &log;

    fixture.parts.stepPreset(1);
    fixture.clickRow();

    std::ifstream input(log.path(), std::ios::binary);
    const std::string text {
        std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()
    };
    CHECK(text.find("\"action\":\"stepPreset\"") != std::string::npos);
    CHECK(text.find("\"direction\":\"next\"") != std::string::npos);
    CHECK(text.find("\"outcome\":\"missing\"") != std::string::npos);
    CHECK(text.find("\"action\":\"LoadPreset\"") != std::string::npos);
    CHECK(text.find("Browser Load.equatorpreset") != std::string::npos);
    CHECK(text.find(fixture.file.folder().u8string()) == std::string::npos);
}

TEST_CASE("Refresh reloads favorites and playlists from disk")
{
    Fixture fixture;
    REQUIRE(fixture.session.open(fixture.file.path()).ok);
    const auto uuid = fixture.session.document()->uuid().value;
    app::PresetCollections collections(
        fixture.file.folder() / "favorites.json",
        fixture.file.folder() / "Factory",
        fixture.file.folder() / "Playlists");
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

    REQUIRE(collections.toggleFavorite(uuid).ok);
    REQUIRE(collections.createPlaylist().ok);
    auto* reload = dynamic_cast<ui::IconButton*>(
        findComponent(fixture.browser, "browser.reload"));
    REQUIRE(reload != nullptr);
    reload->press();
    dispatch.run();

    REQUIRE(fixture.browser.model().library.rows.size() == 1);
    CHECK(fixture.browser.model().library.rows.front().favorite);
    CHECK(fixture.browser.model().playlists.size() == 1);
}

TEST_CASE("Delete playlist reloads a file changed outside Solstice")
{
    Fixture fixture;
    REQUIRE(fixture.session.open(fixture.file.path()).ok);
    app::PresetCollections collections(
        fixture.file.folder() / "favorites.json",
        fixture.file.folder() / "Factory",
        fixture.file.folder() / "Playlists");
    auto created = collections.createPlaylist();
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
    fixture.browser.showView(ui::PresetBrowserView::Playlists);
    fixture.browser.openPlaylist(playlistId);
    fixture.browser.showView(ui::PresetBrowserView::EditPlaylist);

    auto changed = collections.readPlaylist(created.playlist.path);
    changed.model.name = "Changed outside";
    const auto external = collections.writePlaylist(changed);
    REQUIRE(external.ok);
    auto* remove = dynamic_cast<juce::Button*>(
        findComponent(fixture.browser, "browser.deletePlaylist"));
    REQUIRE(remove != nullptr);
    REQUIRE(remove->onClick);
    remove->onClick();

    const auto found = std::find_if(
        fixture.browser.model().playlists.begin(),
        fixture.browser.model().playlists.end(),
        [&playlistId](const auto& playlist) { return playlist.id == playlistId; });
    REQUIRE(found != fixture.browser.model().playlists.end());
    CHECK(found->name == "Changed outside");
    CHECK(fixture.messages.size() == 1);
    CHECK(std::filesystem::exists(external.playlist.path));
}

TEST_CASE("Favorites and open-playlist steps use the collection services end to end")
{
    Fixture fixture;
    fixture.file.add("Browser Next", "22222222222222222222222222222222");
    fixture.file.add("ZZ Browser", "33333333333333333333333333333333");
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
    const auto beforeQuery = fixture.topBarUpdates;
    juce::Component* search = nullptr;
    stack = { &fixture.browser };
    while (!stack.empty() && search == nullptr)
    {
        auto* component = stack.back();
        stack.pop_back();
        if (component->getComponentID() == "browser.resultsSearch")
            search = component;
        for (auto* child : component->getChildren())
            stack.push_back(child);
    }
    REQUIRE(search != nullptr);
    juce::TextEditor* searchEditor = nullptr;
    for (auto* child : search->getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            searchEditor = editor;
    REQUIRE(searchEditor != nullptr);
    searchEditor->insertTextAtCaret("No match");
    CHECK(fixture.topBarUpdates > beforeQuery);
    CHECK(fixture.browser.model().library.rows.size() == 2);
    CHECK(fixture.shell.topBarModel().canStep);
    CHECK(fixture.browser.listKeyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->stem().u8string() == "Browser Next");

    fixture.browser.showView(ui::PresetBrowserView::Presets);
    auto visible = fixture.browser.model();
    visible.library.query.search.clear();
    fixture.browser.setModel(std::move(visible));
    fixture.parts.updateBrowserModel();
    fixture.parts.stepPreset(1);
    REQUIRE(fixture.session.path().has_value());
    CHECK(fixture.session.path()->stem().u8string() == "ZZ Browser");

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

TEST_CASE("A browser macro move leaves the preset bytes and the unsaved state, and reading help changes no state")
{
    Fixture fixture;
    fixture.makeEdits();
    const auto revision = fixture.session.revision();
    app::editor::registerHelp(fixture.parts);
    fixture.parts.openPresetBrowser();

    // The test has no VST3 engine, so PRESETS, the macros, and the piano give the audition notice.
    const auto notices = app::editor::auditionNotices(fixture.engine);
    REQUIRE(notices.size() == 1);
    CHECK(notices.front().kind == ui::HelpNoticeKind::LivePerformance);
    REQUIRE(fixture.browser.model().auditionNotices.size() == 1);
    CHECK(fixture.browser.model().auditionNotices.front().reason == notices.front().reason);
    const auto page = fixture.shell.pageTopic();
    REQUIRE(page.has_value());
    CHECK(page->id == "workflow.open");
    REQUIRE(page->notices.size() == 1);
    CHECK(page->notices.front().kind == ui::HelpNoticeKind::LivePerformance);

    // The test has no library scan, so it gives the details of a loaded preset. The macros show only with details.
    auto shown = fixture.browser.model();
    shown.details = ui::PresetDetailsModel {};
    fixture.browser.setModel(shown);

    // Reading the help of the piano and each macro sends no gesture and changes no host or preset state.
    const auto macros = fixture.hostService.liveMacros();
    for (const auto* id : { "browser.piano", "browser.macro.1", "browser.macro.2", "browser.macro.3", "browser.macro.4",
                            "browser.macro.5" })
    {
        CAPTURE(std::string(id));
        auto* control = findComponent(fixture.browser, id);
        REQUIRE(control != nullptr);
        fixture.shell.setPointerTarget(control);
        const auto topic = fixture.shell.helpTopic();
        REQUIRE(topic.has_value());
        REQUIRE(topic->notices.size() == 1);
        CHECK(topic->notices.front().reason == notices.front().reason);
        if (const auto handler = control->createAccessibilityHandler())
            juce::ignoreUnused(handler->getDescription());
    }
    fixture.shell.setPointerTarget(nullptr);
    CHECK(fixture.messages.empty());
    CHECK(fixture.hostService.liveMacros().values == macros.values);
    CHECK(fixture.hostService.liveMacros().available == macros.available);
    CHECK(fixture.session.revision() == revision);

    // A macro move goes to the host. The engine is not ready, so the user sees the error. The preset does not change.
    // The knob gives its ID to a holder. The slider is a child of the holder.
    auto* holder = findComponent(fixture.browser, "browser.macro.1");
    REQUIRE(holder != nullptr);
    juce::Slider* macro = nullptr;
    for (auto* child : holder->getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child))
            macro = slider;
    REQUIRE(macro != nullptr);
    macro->setValue(0.7, juce::sendNotificationSync);
    CHECK(fixture.messages.size() == 1);
    CHECK(*fixture.session.document()->bytes() == fixture.before);
    CHECK(fixture.session.unsaved());
    CHECK(fixture.session.revision() == revision);
}

TEST_CASE("A play-only preset gives its notice on SYNTH, ROUTING, EFFECTS, and PRESETS")
{
    Fixture fixture;
    REQUIRE(fixture.session.open(fixture.file.addPlayOnly()).ok);
    const auto expected = app::presetNotice(fixture.session);
    REQUIRE(expected.has_value());
    CHECK(expected->kind == ui::HelpNoticeKind::PlayOnly);
    app::editor::registerHelp(fixture.parts);

    const auto hasNotice = [&fixture, &expected]
    {
        const auto page = fixture.shell.pageTopic();
        REQUIRE(page.has_value());
        for (const auto& notice : page->notices)
            if (notice.kind == expected->kind && notice.reason == expected->reason && notice.nextAction == expected->nextAction)
                return true;
        return false;
    };
    fixture.shell.setPage(&fixture.synth, "SYNTH", &fixture.workspace);
    CHECK(hasNotice());
    fixture.shell.setPage(&fixture.routing, "ROUTING", &fixture.workspace);
    CHECK(hasNotice());
    fixture.shell.setPage(&fixture.effects, "EFFECTS", &fixture.workspace);
    CHECK(hasNotice());
    fixture.parts.openPresetBrowser();
    REQUIRE(fixture.shell.page() == &fixture.browser);
    CHECK(hasNotice());
}

TEST_CASE("A host status change updates the audition notices of the open browser")
{
    auto currentState = app::test::playerState();
    int loadCount = 0;
    app::HostService::TestHooks hooks;
    hooks.hash = [](const std::filesystem::path&) { return std::string(); };
    hooks.load = [&loadCount](std::uint64_t, const std::filesystem::path&, bool) { ++loadCount; };
    hooks.parameterList = [] { return app::test::performanceParameterList(); };
    hooks.state = [&currentState] { return currentState; };
    hooks.setState = [&currentState](const host::PluginStateBlob& blob)
    {
        currentState = blob;
        return host::HostResult {};
    };
    hooks.readParameter = [](const host::PerformanceParameter&) { return host::ParameterValueResult { {}, 0.25F }; };
    hooks.setParameter = [](const host::PerformanceParameter&, float) { return host::HostResult {}; };
    hooks.openAudio = [] { return host::HostResult {}; };

    Fixture fixture(std::move(hooks));
    app::editor::registerPanelState(fixture.parts);
    app::editor::registerTopBar(fixture.parts);
    fixture.parts.openPresetBrowser();
    REQUIRE(fixture.browser.model().auditionNotices.size() == 1);

    // The plugin loads, and the reload of the preset completes. The engine is ready, so the notice goes away.
    fixture.hostService.loadBundle("C:\\Current.vst3", false);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (loadCount == 0 && std::chrono::steady_clock::now() < deadline)
    {
        MSG message {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(loadCount == 1);
    const auto generation = fixture.hostService.generation();
    fixture.hostService.reloadActionForTesting(
        generation, { host::PresetReloadAction::Kind::Done, generation, currentState, {} });
    REQUIRE(fixture.hostService.liveMacros().available);
    CHECK(fixture.browser.model().auditionNotices.empty());

    // A failed reload closes the engine. The browser shows the notice again.
    fixture.hostService.reloadActionForTesting(
        generation, { host::PresetReloadAction::Kind::Failed, generation, currentState, "Test failure." });
    REQUIRE_FALSE(fixture.hostService.liveMacros().available);
    CHECK(fixture.browser.model().auditionNotices.size() == 1);
}

TEST_CASE("A browser preset load blocks audition until the new engine is ready")
{
    std::atomic<int> compileCount { 0 };
    std::atomic<bool> compileStarted { false };
    std::atomic<bool> continueCompile { false };
    int publishCount = 0;
    int midiCount = 0;
    std::vector<std::uint64_t> midiGenerations;
    app::HostService* service = nullptr;

    app::HostService::TestHooks hooks;
    hooks.compileEngine =
        [&compileCount, &compileStarted, &continueCompile](
            const preset::PresetDocument&, double)
        {
            if (++compileCount == 2)
            {
                compileStarted.store(true);
                while (!continueCompile.load())
                    std::this_thread::yield();
            }
            return host::LiveAudioEngineResult {
                std::make_unique<TestAudioEngine>(), {}
            };
        };
    hooks.openEngine =
        [](std::unique_ptr<host::LiveAudioEngine>)
        { return host::HostResult {}; };
    hooks.publishEngine =
        [&publishCount](
            std::unique_ptr<host::LiveAudioEngine>, std::uint64_t)
        {
            ++publishCount;
            return host::HostResult {};
        };
    hooks.acceptEngine = [](std::uint64_t) { return true; };
    hooks.rejectEngine = [](std::uint64_t) { return false; };
    hooks.midi =
        [&midiCount, &midiGenerations, &service](
            const host::HostMidiCommand& command)
        {
            if (command.kind == host::HostMidiCommand::Kind::NoteStart)
            {
                ++midiCount;
                midiGenerations.push_back(
                    service->audioEngineStatus().generation);
            }
            return host::HostMidiCommandResult {{}, true, {}};
        };

    Fixture fixture(std::move(hooks), true);
    service = &fixture.hostService;
    app::editor::registerTopBar(fixture.parts);
    REQUIRE(fixture.hostService.setDocument(
        fixture.session.document()).ok());
    fixture.hostService.setPresetContext(
        {"Initial.equatorpreset", "2.0.11", "editable"});
    fixture.hostService.start("C:\\Missing.vst3");
    const auto wait = [](const std::function<bool()>& done)
    {
        for (int step = 0; step < 1000; ++step)
        {
            if (done())
                return true;
            MSG message {};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != 0)
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return done();
    };
    CHECK(wait([&fixture]
              {
                  return fixture.hostService.audioEngineStatus().phase
                      == app::AudioEnginePhase::Ready;
              }));
    CHECK(fixture.hostService.pianoReady());
    fixture.parts.openPresetBrowser();
    CHECK(fixture.browser.piano().model().enabled);

    fixture.hostService.setPresetContext(
        {"Browser Load.equatorpreset", "2.0.11", "editable"});
    fixture.clickRow();
    CHECK(wait([&compileStarted] { return compileStarted.load(); }));
    CHECK(fixture.shell.hostStatus().state == ui::HostState::Loading);
    CHECK(fixture.shell.hostStatus().detail == "Loading Browser Load.");
    CHECK_FALSE(fixture.browser.piano().model().enabled);
    CHECK_FALSE(fixture.engine.pianoGesture({
        "Audition piano", ui::PianoGesturePhase::Start,
        31, 60, 100, 0, 0.0, 64, 64
    }).ok());
    CHECK(midiCount == 0);

    continueCompile.store(true);
    CHECK(wait([&publishCount] { return publishCount == 1; }));
    fixture.hostService.engineSwapStepForTesting();
    REQUIRE(fixture.hostService.audioEngineStatus().phase
            == app::AudioEnginePhase::Ready);
    CHECK(fixture.hostService.pianoReady());
    CHECK(fixture.browser.piano().model().enabled);
    CHECK(fixture.shell.hostStatus().state == ui::HostState::Ready);
    CHECK(fixture.engine.pianoGesture({
        "Audition piano", ui::PianoGesturePhase::Start,
        32, 62, 100, 0, 0.0, 64, 64
    }).ok());
    CHECK(midiCount == 1);
    REQUIRE(midiGenerations.size() == 1);
    CHECK(midiGenerations.front()
          == fixture.hostService.audioEngineStatus().generation);
}

TEST_CASE("A browser load shows the values of the loaded preset in each control and keeps no fixture structure")
{
    Fixture fixture;
    app::editor::registerSynth(fixture.parts);
    app::editor::registerRouting(fixture.parts);
    app::editor::registerEffects(fixture.parts);
    app::editor::registerWorkspace(fixture.parts);
    app::editor::registerGlobal(fixture.parts);
    // As in the main window, a refresh gives the editor state to each page.
    fixture.parts.refresh = [&fixture]
    {
        fixture.synth.setModel({ fixture.state.values, fixture.state.synth, true });
        fixture.workspace.setModel({ fixture.state.values, fixture.state.synth, true, {}, false, {} });
        fixture.routing.setModel({ fixture.state.values, true });
        fixture.effects.setModel({ fixture.state.values, true, fixture.session.editable() });
        fixture.global.setModel({ fixture.state.values, true });
        for (const auto& update : fixture.parts.modelUpdates)
            update();
    };

    // Each editable control of the file gets a value that is not its init value.
    std::string bytes;
    {
        std::ifstream input(fixture.file.path(), std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }
    auto document = preset::parse(bytes).document;
    std::vector<std::pair<juce::String, double>> changed;
    for (const auto& spec : ui::controlCatalog())
    {
        if (spec.editability != ui::Editability::Editable || !spec.rangeKnown || spec.maximum <= spec.minimum)
            continue;
        const auto raw = ui::snapControlRawValue(spec, spec.minimum + (spec.maximum - spec.minimum) * 0.37);
        const auto plan = ui::planControlRawValue(*document, spec, raw);
        if (!plan.valid())
            continue;
        const auto next = preset::apply(*document, plan.plan);
        if (!next.valid())
            continue;
        document = next.document;
        changed.emplace_back(ui::specText(spec.schemaId), raw);
    }
    REQUIRE(changed.size() > 200);
    {
        std::ofstream output(fixture.file.path(), std::ios::binary | std::ios::trunc);
        output << *document->bytes();
        REQUIRE(output.good());
    }

    fixture.parts.openPresetBrowser();
    fixture.clickRow();
    fixture.browser.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    REQUIRE(*fixture.session.document()->bytes() == *document->bytes());

    CHECK(fixture.state.synth.sourcePreviews.empty());
    {
        // The macro names come from the loaded file and not from the layout sample.
        ui::SynthStructure expected;
        auto expectedValues = ui::documentControlValues(*document);
        (void) app::projectStructure(*document, {}, {}, true, expected, expectedValues);
        REQUIRE(fixture.state.synth.macroDescriptions.size() == expected.macroDescriptions.size());
        for (std::size_t i = 0; i < expected.macroDescriptions.size(); ++i)
        {
            CHECK(fixture.state.synth.macroDescriptions[i].schemaId == expected.macroDescriptions[i].schemaId);
            CHECK(fixture.state.synth.macroDescriptions[i].text == expected.macroDescriptions[i].text);
        }
    }
    for (const auto& [id, raw] : changed)
    {
        CAPTURE(id);
        const auto found = fixture.state.values.find(id);
        REQUIRE(found != fixture.state.values.end());
        CHECK(std::abs(found->second.raw - raw) < 1e-6);
    }
    std::size_t checked = 0;
    for (juce::Component* page : std::initializer_list<juce::Component*> {
             &fixture.synth, &fixture.routing, &fixture.effects, &fixture.workspace, &fixture.global })
    {
        std::vector<juce::Component*> stack { page };
        while (!stack.empty())
        {
            auto* component = stack.back();
            stack.pop_back();
            for (auto* child : component->getChildren())
                stack.push_back(child);
            const auto* model = ui::controlModel(*component);
            const auto found = fixture.state.values.find(component->getComponentID());
            if (model == nullptr || found == fixture.state.values.end() || !found->second.present)
                continue;
            CAPTURE(component->getComponentID());
            CHECK(std::abs(model->value - found->second.raw) < 1e-6);
            ++checked;
        }
    }
    CHECK(checked > 300);
}