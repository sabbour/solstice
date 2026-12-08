#include "editor/EditorRegistration.h"
#include "Win.h"
#include "components/ListRow.h"
#include "../ui/DesktopTest.h"

#include <doctest/doctest.h>
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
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
    std::string id() const { return path_.lexically_normal().u8string(); }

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
