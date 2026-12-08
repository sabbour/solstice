#include "editor/EditorRegistration.h"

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
        options.applicationName = "SolsticePanelStateTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

// The editor parts of the main window with a host that counts reloads.
struct Fixture
{
    Fixture()
    {
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        shell.setSize(1461, 972);
        parts.modelUpdates.push_back([this] { ++updates; });
        app::editor::registerPanelState(parts);
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    auto bytes() const
    {
        return *session.document()->bytes();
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
    int reloads { 0 };
    int refreshes { 0 };
    int updates { 0 };
    std::vector<std::string> messages;
    app::PresetWiring wiring {
        session, state,
        { [this](std::shared_ptr<const preset::PresetDocument>, std::vector<host::PresetReadbackField>, bool)
          { ++reloads; },
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, hostService, {},
        [this]
        {
            ++refreshes;
            for (const auto& update : parts.modelUpdates)
                update();
        },
        [this](const std::string& message) { messages.push_back(message); }
    };
};
} // namespace

TEST_CASE("Shared selection and focus make no preset write and no host reload")
{
    Fixture fixture;
    const auto before = fixture.bytes();
    REQUIRE(fixture.parts.panelAction);

    const std::vector<ui::EditorPanelAction> actions {
        ui::SelectSource { 2, ui::SourceClick::Row, false },
        ui::SelectSource { 2, ui::SourceClick::Badge, false },
        ui::ShowAnalyzer {},
        ui::SelectModulator { { ui::ModulatorKind::Envelope, 1 } },
        ui::SelectModulator { { ui::ModulatorKind::Lfo, 5 } },
        ui::SelectCurve { 3 },
        ui::SelectMathTab { ui::MathTab::Random },
        ui::ToggleExpansion { ui::WorkspaceExpansion::Lfos },
        ui::SelectEffectSlot { 7 },
        ui::SelectPage { ui::EditorTab::Routing },
        ui::FocusControl { ui::FocusTarget { ui::FocusArea::Workspace, "LFO 2" } },
        ui::PointControl { "Source 1 Level", true },
        ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Level" } },
        ui::CloseOverlay {},
        // An active source makes the ring drag a connection request. The app has no structural plan, so it writes nothing.
        ui::RingDrag { "Source 1 Level", 18.0, ui::ControlGesture::Commit },
        ui::EditConnection { { ui::ConnectionChange::Delete, { { ui::ModulatorKind::Lfo, 5 }, "Source 1 Level", 0.0 } } },
    };
    for (const auto& action : actions)
        fixture.parts.panelAction(action);

    CHECK(fixture.bytes() == before);
    CHECK_FALSE(fixture.session.unsaved());
    CHECK(fixture.reloads == 0);
    CHECK(fixture.refreshes == 0);
    CHECK(fixture.updates > 0);
    CHECK(fixture.messages.empty());
    CHECK(fixture.parts.panel.effectSlot == 7);
    CHECK(fixture.parts.panel.lfo == 5);
    // The shell still shows SYNTH, so the state follows the shell before each action.
    CHECK(fixture.parts.panel.page == ui::EditorTab::Synth);
}

TEST_CASE("A click that selects a powered-off source turns it on through one preset write")
{
    Fixture fixture;
    REQUIRE(fixture.wiring.control({ "Source 2 Enabled", ui::ControlGesture::Commit, 0.0 }).ok());
    const auto off = fixture.bytes();
    fixture.reloads = 0;

    fixture.parts.panelAction(ui::SelectSource { 1, ui::SourceClick::Row, true });
    CHECK(fixture.parts.panel.source == 1);
    CHECK(fixture.bytes() != off);
    CHECK(fixture.session.unsaved());
    CHECK(fixture.reloads == 1);
    CHECK(fixture.refreshes == 1);
    CHECK(fixture.messages.empty());
}

TEST_CASE("GLOBAL opens through the shared state and the state follows a modal that the shell closes")
{
    Fixture fixture;
    const auto before = fixture.bytes();

    REQUIRE(fixture.shell.globalButton().onClick != nullptr);
    fixture.shell.globalButton().onClick();
    CHECK(fixture.shell.modal() == &fixture.global);
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::Global);

    fixture.parts.panelAction(ui::CloseOverlay {});
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::None);
    CHECK(fixture.parts.panel.focus == ui::FocusTarget { ui::FocusArea::TopBar, "GLOBAL" });

    // Onboarding hides the navigation and closes the modal without an action.
    fixture.shell.globalButton().onClick();
    REQUIRE(fixture.shell.modal() == &fixture.global);
    fixture.shell.setNavigationVisible(false);
    fixture.parts.panelAction(ui::SelectEffectSlot { 2 });
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::None);

    CHECK(fixture.bytes() == before);
    CHECK(fixture.reloads == 0);
}

TEST_CASE("The modulation pop-up stays open in the shared state after later actions")
{
    Fixture fixture;

    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Pan" } });
    fixture.parts.panelAction(ui::PointControl { "Source 1 Level", true });
    fixture.parts.panelAction(ui::FocusControl {});
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::Modulation);
    CHECK(fixture.parts.panel.modulationTarget == "Source 1 Pan");

    fixture.parts.panelAction(ui::CloseOverlay {});
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::None);
    CHECK(fixture.parts.panel.focus == ui::FocusTarget { ui::FocusArea::Page, "Source 1 Pan" });
}
