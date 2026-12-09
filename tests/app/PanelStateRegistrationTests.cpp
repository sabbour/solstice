#include "editor/EditorRegistration.h"

#include "panels/ModulationPopup.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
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
    explicit Fixture(bool popup = false)
    {
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        shell.setSize(1461, 972);
        parts.modelUpdates.push_back([this] { ++updates; });
        app::editor::registerPanelState(parts);
        if (popup)
            app::editor::registerModulationPopup(parts);
    }

    ui::ModulationPopup* popup() const
    {
        return dynamic_cast<ui::ModulationPopup*>(shell.modal());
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
    Fixture fixture(true);

    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Pan" } });
    fixture.parts.panelAction(ui::PointControl { "Source 1 Level", true });
    fixture.parts.panelAction(ui::FocusControl {});
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::Modulation);
    CHECK(fixture.parts.panel.modulationTarget == "Source 1 Pan");
    REQUIRE(fixture.popup() != nullptr);
    CHECK(fixture.popup()->titleText() == "Source 1 - Pan");

    fixture.parts.panelAction(ui::CloseOverlay {});
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::None);
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.parts.panel.focus == ui::FocusTarget { ui::FocusArea::Page, "Source 1 Pan" });

    // The close icon sends CloseOverlay through the shared state.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Pan" } });
    REQUIRE(fixture.popup() != nullptr);
    fixture.popup()->requestClose();
    CHECK(fixture.parts.panel.overlay == ui::EditorOverlay::None);
    CHECK(fixture.shell.modal() == nullptr);
}

TEST_CASE("The app pop-up reads the document connections and writes only an amount through the weight plan")
{
    Fixture fixture(true);
    const auto before = fixture.bytes();

    // The Init preset routes Glidetracking:0 to Source 1:1, which is Source 1 Coarse, with weight 1.0.
    // Coarse uses half the stored weight, so the pop-up shows 50.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Coarse" } });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].source == "Glidetracking");
    CHECK(popup->model().rows[0].amount == doctest::Approx(50.0));
    CHECK(popup->destinationText(0).getText() == "Source 1 - Coarse");

    // Add, change source, and delete stay disabled and give the reason. A request that comes anyway writes nothing.
    CHECK_FALSE(popup->addSourceSelector().model().enabled);
    CHECK_FALSE(popup->sourceSelector(0).model().enabled);
    CHECK_FALSE(popup->addButton().isEnabled());
    CHECK_FALSE(popup->deleteButton(0).isEnabled());
    CHECK(popup->deleteButton(0).getTooltip().contains("#108"));
    popup->deleteButton(0).onClick();
    popup->addButton().onClick();
    CHECK(fixture.bytes() == before);
    CHECK(fixture.reloads == 0);

    // An arrow key commits a new amount. The weight plan writes it and the host reloads once.
    REQUIRE(popup->amountSlider(0).keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    const auto amount = popup->model().rows[0].amount;
    CHECK(amount < 50.0);
    CHECK(fixture.bytes() != before);
    const auto& connections = fixture.session.document()->connections();
    CHECK(connections.size() == preset::parse(before).document->connections().size());
    // The half-scale destination stores twice the shown fraction.
    CHECK(std::stod(connections[1].weight.value) == doctest::Approx(amount / 50.0).epsilon(0.001));
    CHECK(fixture.reloads == 1);
    CHECK(fixture.messages.empty());
    CHECK(fixture.shell.modal() == popup);

    // A document that opens after the last projection makes the row index stale, so the amount change is rejected.
    REQUIRE(fixture.session.newDocument().ok);
    const auto opened = fixture.bytes();
    REQUIRE(popup->amountSlider(0).keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fixture.bytes() == opened);
    REQUIRE(fixture.messages.size() == 1);
    CHECK(fixture.messages.front() == "The preset changed. Open the pop-up again.");
    // The refresh after the rejection projects the new document.
    CHECK(popup->model().rows[0].amount == doctest::Approx(50.0));
}

TEST_CASE("The app pop-up shows non-Source destinations and writes their full-scale weight")
{
    Fixture fixture(true);

    // The Init preset routes Strike 1:0 to Amp Envelope:4, which is Amp Envelope Level, with weight 0.79.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Amp Envelope Level" } });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].amount == doctest::Approx(79.09).epsilon(0.001));

    REQUIRE(popup->amountSlider(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    const auto amount = popup->model().rows[0].amount;
    CHECK(amount > 79.1);
    CHECK(std::stod(fixture.session.document()->connections()[0].weight.value)
          == doctest::Approx(amount / 100.0).epsilon(0.001));
    CHECK(fixture.reloads == 1);
    fixture.parts.panelAction(ui::CloseOverlay {});

    // Output Mixer Gain:0 is the Output to FX 1 Mixer Gain on the routing page.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Output to FX 1 Mixer Gain" } });
    popup = fixture.popup();
    REQUIRE(popup != nullptr);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].source == "Amp Envelope");
    CHECK(popup->model().rows[0].amount == doctest::Approx(100.0));
}

TEST_CASE("The app pop-up rejects an amount change in a read-only preset")
{
    Fixture fixture(true);
    auto bytes = fixture.bytes();
    const auto replace = [&bytes](const std::string& from, const std::string& to)
    {
        const auto found = bytes.find(from);
        REQUIRE(found != std::string::npos);
        bytes.replace(found, from.size(), to);
    };
    // Preset format 2.0.9 opens as play-only.
    replace("2.0.11", "2.0.9");
    replace(" description=\"\"", "");
    const auto macros = bytes.find("  <MacroValues/>");
    if (macros != std::string::npos)
        bytes.erase(macros, bytes.find('\n', macros) + 1 - macros);
    const auto path = std::filesystem::current_path() / "modulation-popup-read-only.equatorpreset";
    {
        std::ofstream output(path, std::ios::binary);
        output << bytes;
    }
    const auto opened = fixture.session.open(path);
    std::filesystem::remove(path);
    REQUIRE(opened.ok);
    REQUIRE_FALSE(fixture.session.editable());

    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Coarse" } });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    CHECK(popup->model().readOnly);
    CHECK(popup->amountSlider(0).model().readOnly);
    static_cast<void>(popup->amountSlider(0).keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fixture.bytes() == bytes);
    CHECK(fixture.reloads == 0);
}
