#include "editor/EditorRegistration.h"
#include "DesktopEditorEngine.h"

#include <doctest/doctest.h>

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
        options.applicationName = "SolsticeUnsavedTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

// The editor parts of the main window. The save stub records each write and calls the continuation only on success.
struct Fixture
{
    Fixture()
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        shell.setSize(1461, 972);
        parts.saveDocument = [this](std::function<void()> after)
        {
            log.push_back("write");
            if (saveSucceeds && after)
                after();
        };
        app::editor::registerUnsaved(parts);
        REQUIRE(parts.continueAfterUnsaved);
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

    // Requests a navigation that only records that it ran.
    void navigate()
    {
        parts.continueAfterUnsaved([this] { log.push_back("navigate"); });
    }

    juce::ScopedJuceInitialiser_GUI initialiser;
    TestSettings settings;
    ui::AppShell shell;
    ui::SynthPage synth;
    ui::RoutingPage routing;
    ui::EffectsPage effects;
    ui::LowerWorkspace workspace;
    ui::GlobalPanel global;
    ui::UnsavedDialog unsaved;
    app::PresetSession session;
    app::EditorViewState state { app::makeEditorViewState() };
    app::PresetWiring wiring {
        session, state,
        { [](std::shared_ptr<const preset::PresetDocument>, std::vector<host::PresetReadbackField>, bool) {},
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::DesktopEditorEngine engine { hostService };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, engine, {},
        [] {}, [](const std::string&) {}
    };
    std::vector<std::string> log;
    std::string before;
    bool saveSucceeds { true };
};
} // namespace

TEST_CASE("A navigation without edits runs at once and shows no dialog")
{
    Fixture fixture;
    REQUIRE_FALSE(fixture.session.unsaved());

    fixture.navigate();
    CHECK(fixture.log == std::vector<std::string> { "navigate" });
    CHECK(fixture.shell.modal() == nullptr);
}

TEST_CASE("With edits, a navigation opens the dialog with Cancel focused and waits for a choice")
{
    Fixture fixture;
    fixture.makeEdits();

    fixture.navigate();
    CHECK(fixture.log.empty());
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    CHECK(fixture.shell.focusedControl() == &fixture.unsaved.button(ui::UnsavedChoice::Cancel));
}

TEST_CASE("Save writes one time and then runs the navigation")
{
    Fixture fixture;
    fixture.makeEdits();
    fixture.navigate();

    fixture.unsaved.button(ui::UnsavedChoice::Save).onClick();
    CHECK(fixture.log == std::vector<std::string> { "write", "navigate" });
    CHECK(fixture.shell.modal() == nullptr);

    // The choice used the pending action, so a second choice does nothing.
    fixture.unsaved.choose(ui::UnsavedChoice::Save);
    CHECK(fixture.log.size() == 2);
}

TEST_CASE("A save error keeps the preset open with its edits and runs no navigation")
{
    Fixture fixture;
    fixture.makeEdits();
    fixture.saveSucceeds = false;
    fixture.navigate();

    fixture.unsaved.choose(ui::UnsavedChoice::Save);
    CHECK(fixture.log == std::vector<std::string> { "write" });
    CHECK(fixture.session.unsaved());
    CHECK(*fixture.session.document()->bytes() == fixture.before);
}

TEST_CASE("Discard runs the navigation one time without a write")
{
    Fixture fixture;
    fixture.makeEdits();
    fixture.navigate();

    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    CHECK(fixture.log == std::vector<std::string> { "navigate" });
    CHECK(fixture.shell.modal() == nullptr);
    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    CHECK(fixture.log.size() == 1);
}

TEST_CASE("Cancel, Close, and Escape keep the preset and its edits and run no navigation")
{
    Fixture fixture;
    fixture.makeEdits();

    const std::vector<std::function<void()>> closes {
        [&] { fixture.unsaved.button(ui::UnsavedChoice::Cancel).onClick(); },
        [&] { fixture.unsaved.closeButton().press(); },
        [&] { fixture.unsaved.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); },
    };
    for (std::size_t index = 0; index < closes.size(); ++index)
    {
        CAPTURE(index);
        fixture.navigate();
        REQUIRE(fixture.shell.modal() == &fixture.unsaved);
        closes[index]();
        CHECK(fixture.shell.modal() == nullptr);
        CHECK(fixture.log.empty());
        CHECK(fixture.session.unsaved());
        CHECK(*fixture.session.document()->bytes() == fixture.before);
    }

    // A later Save after Cancel has no pending action, so it writes nothing.
    fixture.unsaved.choose(ui::UnsavedChoice::Save);
    CHECK(fixture.log.empty());
}

TEST_CASE("A navigation handles an open candidate first and then the earlier preset with its edits")
{
    Fixture fixture;
    solstice::editor::PresetCandidate candidate;
    fixture.parts.candidate = &candidate;
    fixture.makeEdits();
    app::PresetSession other;
    REQUIRE(candidate.open(fixture.session, other.document()).ok);

    // Cancel keeps the candidate.
    fixture.navigate();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Cancel);
    CHECK(fixture.log.empty());
    CHECK(candidate.owns(fixture.session));

    // Discard of the candidate restores the earlier preset, which then gets its own prompt.
    fixture.navigate();
    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    CHECK(fixture.log.empty());
    CHECK_FALSE(candidate.owns(fixture.session));
    CHECK(*fixture.session.document()->bytes() == fixture.before);
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Cancel);
    CHECK(fixture.log.empty());
    CHECK(*fixture.session.document()->bytes() == fixture.before);

    // Save of the candidate continues to the earlier preset in the same way, and its edits are never lost.
    REQUIRE(candidate.open(fixture.session, other.document()).ok);
    fixture.navigate();
    fixture.unsaved.choose(ui::UnsavedChoice::Save);
    CHECK(fixture.log == std::vector<std::string> { "write" });
    CHECK(*fixture.session.document()->bytes() == fixture.before);
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    CHECK(fixture.log == std::vector<std::string> { "write", "navigate" });
}

TEST_CASE("A prompt for an older candidate saves and restores nothing after another candidate or preset opens")
{
    Fixture fixture;
    solstice::editor::PresetCandidate candidate;
    fixture.parts.candidate = &candidate;
    fixture.makeEdits();
    app::PresetSession other;
    REQUIRE(candidate.open(fixture.session, other.document()).ok);

    // The prompt belongs to the first candidate. A second candidate opens before the choice.
    fixture.navigate();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    REQUIRE(candidate.restore(fixture.session).ok);
    app::PresetSession second;
    REQUIRE(candidate.open(fixture.session, second.document()).ok);
    const auto newer = candidate.attachment();
    fixture.unsaved.choose(ui::UnsavedChoice::Save);
    CHECK(fixture.log.empty());
    CHECK(candidate.owns(fixture.session, newer));
    CHECK(fixture.session.document() == second.document());

    // A prompt of that candidate, and then another preset opens before the choice.
    fixture.navigate();
    REQUIRE(fixture.shell.modal() == &fixture.unsaved);
    REQUIRE(fixture.session.newDocument().ok);
    const auto latest = fixture.session.document();
    fixture.unsaved.choose(ui::UnsavedChoice::Discard);
    CHECK(fixture.log.empty());
    CHECK(fixture.session.document() == latest);
    CHECK(fixture.shell.modal() == nullptr);
}