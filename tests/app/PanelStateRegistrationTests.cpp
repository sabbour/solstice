#include "editor/EditorRegistration.h"
#include "DesktopEditorEngine.h"
#include "StructureProjection.h"

#include "panels/ModulationPopup.h"

#include <doctest/doctest.h>

#include <algorithm>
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
    app::DesktopEditorEngine engine { hostService };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, engine, {},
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
    CHECK(popup->model().rows[0].source == "Glide");
    REQUIRE(popup->model().rows[0].id.has_value());
    CHECK(app::routeSourceText(*popup->model().rows[0].id) == "Glidetracking:0");
    CHECK(popup->model().rows[0].amount == doctest::Approx(50.0));
    CHECK(popup->destinationText(0).getText() == "Source 1 - Coarse");

    // A request without a row writes nothing.
    CHECK(popup->deleteButton(0).isEnabled());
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

TEST_CASE("A ring drag adds a route that the pop-up shows, and a delete removes it")
{
    Fixture fixture(true);
    const auto before = fixture.bytes();
    const auto count = fixture.session.document()->connections().size();
    const ui::ModulationSourceId lfo { ui::ModulatorKind::Lfo, 0 };

    fixture.parts.panelAction(ui::SelectModulator { lfo });
    fixture.parts.panelAction(ui::RingDrag { "Source 1 Pan", 40.0, ui::ControlGesture::Commit });
    REQUIRE(fixture.messages.empty());
    const auto& connections = fixture.session.document()->connections();
    REQUIRE(connections.size() == count + 1);
    const auto added = fixture.wiring.findConnection("LFO 1:0", "Source 1:3");
    REQUIRE(added.has_value());
    // Pan uses half the stored weight, so 40 percent stores 0.8.
    CHECK(std::stod(connections[*added].weight.value) == doctest::Approx(0.8));
    CHECK(fixture.refreshes > 0);

    // A second drag on the same pair changes the amount and adds no route.
    fixture.parts.panelAction(ui::RingDrag { "Source 1 Pan", -20.0, ui::ControlGesture::Commit });
    REQUIRE(fixture.session.document()->connections().size() == count + 1);
    CHECK(std::stod(fixture.session.document()->connections()[*fixture.wiring.findConnection("LFO 1:0", "Source 1:3")]
                        .weight.value)
          == doctest::Approx(-0.4));

    // The pop-up of the destination shows the new route with its amount.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Pan" } });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    REQUIRE(popup->model().structural);
    const auto row = std::find_if(popup->model().rows.begin(), popup->model().rows.end(),
                                  [](const auto& shown) { return shown.source == "LFO 1"; });
    REQUIRE(row != popup->model().rows.end());
    CHECK(row->amount == doctest::Approx(-20.0));

    // DELETE in the pop-up removes the route, so the document has its first bytes again.
    popup->deleteButton(static_cast<int>(std::distance(popup->model().rows.begin(), row))).onClick();
    CHECK(fixture.messages.empty());
    CHECK(fixture.session.document()->connections().size() == count);
    CHECK_FALSE(fixture.wiring.findConnection("LFO 1:0", "Source 1:3").has_value());
    CHECK(fixture.bytes() == before);
}

TEST_CASE("A ring drag maps each Random, Flip Flop, and Keytracking instance through the shared writer")
{
    const std::array<std::pair<ui::ModulationSourceId, const char*>, 9> sources { {
        { { ui::ModulatorKind::Random, 0 }, "Note On Randomise 1:0" },
        { { ui::ModulatorKind::Random, 1 }, "Note On Randomise 2:0" },
        { { ui::ModulatorKind::Random, 2 }, "Note On Randomise 3:0" },
        { { ui::ModulatorKind::Random, 3 }, "Note On Randomise 4:0" },
        { { ui::ModulatorKind::FlipFlop, 0 }, "Note On Flip Flop 1:0" },
        { { ui::ModulatorKind::Keytracking, 0 }, "Keytracking 1:0" },
        { { ui::ModulatorKind::Keytracking, 1 }, "Keytracking 2:0" },
        { { ui::ModulatorKind::Keytracking, 2 }, "Keytracking 3:0" },
        { { ui::ModulatorKind::Keytracking, 3 }, "Keytracking 4:0" },
    } };
    for (const auto& [source, stored] : sources)
    {
        CAPTURE(stored);
        Fixture fixture(true);
        const auto count = fixture.session.document()->connections().size();
        fixture.parts.panelAction(ui::SelectModulator { source });
        fixture.parts.panelAction(ui::RingDrag { "Source 1 Level", 35.0, ui::ControlGesture::Commit });
        REQUIRE(fixture.messages.empty());
        REQUIRE(fixture.session.document()->connections().size() == count + 1);
        const auto added = fixture.wiring.findConnection(stored, "Source 1:0");
        REQUIRE(added.has_value());
        CHECK(std::stod(fixture.session.document()->connections()[*added].weight.value) == doctest::Approx(0.35));
        CHECK(fixture.reloads == 1);
        fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Level" } });
        REQUIRE(fixture.popup() != nullptr);
        const auto row = std::find_if(
            fixture.popup()->model().rows.begin(), fixture.popup()->model().rows.end(),
            [&source](const auto& shown) { return shown.id && *shown.id == source; });
        REQUIRE(row != fixture.popup()->model().rows.end());
        CHECK(row->amount == doctest::Approx(35.0));
        if (source.kind == ui::ModulatorKind::FlipFlop)
        {
            CHECK(row->source == "Flip Flop");
            REQUIRE(row->id.has_value());
            CHECK(*row->id == source);
        }
    }
}

TEST_CASE("The app pop-up adds a route and a duplicate add selects the existing route")
{
    Fixture fixture(true);
    fixture.shell.setVisible(true);
    const auto count = fixture.session.document()->connections().size();

    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Source 1 Pan" } });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    const auto rows = popup->model().rows.size();

    const auto chooseLfo = [&fixture]
    {
        auto* shown = fixture.popup();
        auto& selector = shown->addSourceSelector();
        selector.showMenu();
        auto* menu = selector.openMenu();
        REQUIRE(menu != nullptr);
        const auto& categories = ui::modulationSourceCategories();
        const auto lfo = std::find_if(categories.begin(), categories.end(),
                                      [](const auto& category) { return category.name == "LFO"; });
        REQUIRE(lfo != categories.end());
        menu->choice(static_cast<int>(std::distance(categories.begin(), lfo))).onClick();
        auto* submenu = shown->instanceMenu();
        REQUIRE(submenu != nullptr);
        submenu->choice(0).onClick();
        REQUIRE(shown->pendingSource().has_value());
        REQUIRE(shown->addButton().isEnabled());
        shown->addButton().onClick();
    };

    chooseLfo();
    CHECK(fixture.messages.empty());
    REQUIRE(fixture.session.document()->connections().size() == count + 1);
    REQUIRE(popup->model().rows.size() == rows + 1);
    const auto reloads = fixture.reloads;
    const auto added = fixture.session.document()->connections();

    // The same source again writes nothing. The pop-up keeps one row for the pair.
    chooseLfo();
    CHECK(fixture.messages.empty());
    CHECK(fixture.reloads == reloads);
    CHECK(fixture.session.document()->connections().size() == count + 1);
    CHECK(popup->model().rows.size() == rows + 1);
}

TEST_CASE("The Cutoff pop-up distinguishes macro output indices")
{
    Fixture fixture(true);
    REQUIRE(fixture.wiring.addConnection("Macro:0", "Filter 1:0", fixture.wiring.documentGeneration(), 0.5).changed);
    REQUIRE(fixture.wiring.addConnection("Macro:1", "Filter 1:0", fixture.wiring.documentGeneration(), -0.25).changed);
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Page, "Filter 1 Cutoff" } });
    const auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    const auto& rows = popup->model().rows;
    for (int index = 0; index < 2; ++index)
    {
        const auto row = std::find_if(rows.begin(), rows.end(), [index](const auto& candidate)
            { return candidate.source == "Macro " + juce::String(index + 1); });
        REQUIRE(row != rows.end());
        CHECK(row->storedSource == "Macro:" + juce::String(index));
        CHECK(row->amount == doctest::Approx(index == 0 ? 50.0 : -25.0));
    }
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

namespace
{
// Chooses a destination by its field ID: the group in the first menu, then the control in the submenu.
void chooseDestination(ui::ModulationPopup& popup, ui::ComboBox& selector, const juce::String& id)
{
    const auto& destinations = popup.model().destinations;
    const auto found = std::find_if(destinations.begin(), destinations.end(),
                                    [&id](const auto& choice) { return choice.id == id; });
    REQUIRE(found != destinations.end());
    juce::StringArray groups;
    for (const auto& choice : destinations)
        groups.addIfNotAlreadyThere(choice.group);
    auto index = 0;
    for (auto item = destinations.begin(); item != found; ++item)
        index += item->group == found->group ? 1 : 0;

    selector.showMenu();
    auto* menu = selector.openMenu();
    REQUIRE(menu != nullptr);
    menu->choice(groups.indexOf(found->group)).onClick();
    auto* submenu = popup.instanceMenu();
    REQUIRE(submenu != nullptr);
    submenu->choice(index).onClick();
}

std::vector<preset::ModMatrixConnection> fromSource(const preset::PresetDocument& document, const std::string& source)
{
    std::vector<preset::ModMatrixConnection> found;
    std::copy_if(document.connections().begin(), document.connections().end(), std::back_inserter(found),
                 [&source](const auto& connection) { return connection.source == source; });
    return found;
}
} // namespace

TEST_CASE("A source pop-up edits the routes of its source, and the edits persist through a save and an open")
{
    Fixture fixture(true);
    fixture.shell.setVisible(true);
    const ui::ModulationSourceId lfo { ui::ModulatorKind::Lfo, 0 };
    REQUIRE(fromSource(*fixture.session.document(), "LFO 1:0").empty());

    // The right-click on the LFO 1 tab opens the pop-up of the source. It has no route yet.
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Workspace, "workspace.lfo.0" }, lfo });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    CHECK(popup->titleText() == "LFO 1");
    CHECK(popup->model().rows.empty());
    REQUIRE_FALSE(popup->model().destinations.empty());

    // ADD NEW CONNECTION with a destination adds one route at amount 50.
    chooseDestination(*popup, popup->addDestinationSelector(), "Filter 1 Cutoff");
    popup->addButton().onClick();
    REQUIRE(fixture.messages.empty());
    auto routes = fromSource(*fixture.session.document(), "LFO 1:0");
    REQUIRE(routes.size() == 1);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].destination == "Filter 1 Cutoff");
    CHECK(popup->model().rows[0].amount == doctest::Approx(ui::newConnectionAmount));

    // A new destination replaces the route and keeps its weight.
    const auto weight = routes[0].weight.value;
    chooseDestination(*popup, popup->destinationSelector(0), "Filter 1 Resonance");
    REQUIRE(fixture.messages.empty());
    routes = fromSource(*fixture.session.document(), "LFO 1:0");
    REQUIRE(routes.size() == 1);
    CHECK(routes[0].weight.value == weight);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].destination == "Filter 1 Resonance");

    // The amount and one transfer function node.
    REQUIRE(popup->amountSlider(0).keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    const auto amount = popup->model().rows[0].amount;
    CHECK(amount > ui::newConnectionAmount);
    popup->editButton(0).onClick();
    auto& curve = popup->curveEditor();
    REQUIRE(curve.model().nodes.size() >= 2);
    curve.beginDrag(0);
    curve.dragTo({ 0.0, 0.25 });
    curve.endDrag();
    REQUIRE(fixture.messages.empty());
    REQUIRE(popup->model().rows[0].curve.size() >= 2);
    CHECK(popup->model().rows[0].curve.front().y == doctest::Approx(0.25).epsilon(0.001));
    const auto edited = popup->model().rows[0];

    // Save and open the file again. The pop-up shows the same route from the stored bytes.
    const auto path = std::filesystem::current_path() / "source-popup-routes.equatorpreset";
    std::filesystem::remove(path);
    REQUIRE(fixture.session.saveAs(path).ok);
    REQUIRE(fixture.session.newDocument().ok);
    REQUIRE(fixture.session.open(path).ok);
    std::filesystem::remove(path);
    fixture.parts.refresh();
    fixture.parts.panelAction(ui::CloseOverlay {});
    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Workspace, "workspace.lfo.0" }, lfo });
    popup = fixture.popup();
    REQUIRE(popup != nullptr);
    REQUIRE(popup->model().rows.size() == 1);
    CHECK(popup->model().rows[0].destination == edited.destination);
    CHECK(popup->model().rows[0].amount == doctest::Approx(edited.amount));
    REQUIRE(popup->model().rows[0].curve.size() == edited.curve.size());
    CHECK(popup->model().rows[0].curve.front().y == doctest::Approx(edited.curve.front().y));

    // DELETE removes the route.
    popup->deleteButton(0).onClick();
    CHECK(fixture.messages.empty());
    CHECK(fromSource(*fixture.session.document(), "LFO 1:0").empty());
    CHECK(popup->model().rows.empty());
}

TEST_CASE("A Press lane pop-up adds weighted routes in one reload each, keeps engine-rejected routes available, and "
          "inert actions write nothing")
{
    Fixture fixture(true);
    fixture.shell.setVisible(true);
    app::PresetHistory history;
    history.observe(fixture.session);
    const auto original = fixture.bytes();
    const auto field = [](const char* destination) { return juce::String(preset::routeDestinationField(destination)->field); };
    const ui::ModulationSourceId press { ui::ModulatorKind::Expression, 3, 1 };

    fixture.parts.panelAction(ui::OpenModulation { { ui::FocusArea::Workspace, "workspace.expression.dot.3" }, press });
    auto* popup = fixture.popup();
    REQUIRE(popup != nullptr);
    CHECK(popup->titleText() == "Press 2");
    const auto choice = [&popup](const juce::String& id)
    {
        const auto& destinations = popup->model().destinations;
        const auto found = std::find_if(destinations.begin(), destinations.end(),
                                        [&id](const auto& item) { return item.id == id; });
        REQUIRE(found != destinations.end());
        return *found;
    };
    CHECK(choice(field("Amp Envelope:4")).enabled);
    CHECK(choice(field("Filter 1:0")).enabled);
    // The sound engine cannot play Press to Filter 1 Resonance yet. The preset can still store the route.
    CHECK(choice(field("Filter 1:1")).enabled);

    // ADD NEW CONNECTION with no destination writes nothing.
    popup->addButton().onClick();
    CHECK(fixture.bytes() == original);
    CHECK(fixture.reloads == 0);

    // Each add writes the route and its amount in one edit and one reload.
    for (const auto* destination : { "Amp Envelope:4", "Filter 1:0" })
    {
        const auto reloads = fixture.reloads;
        chooseDestination(*popup, popup->addDestinationSelector(), field(destination));
        popup->addButton().onClick();
        REQUIRE(fixture.messages.empty());
        CHECK(fixture.reloads == reloads + 1);
        history.observe(fixture.session);
    }
    const auto routes = fromSource(*fixture.session.document(), "Press 2:0");
    REQUIRE(routes.size() == 2);
    REQUIRE(popup->model().rows.size() == 2);
    for (const auto& row : popup->model().rows)
        CHECK(row.amount == doctest::Approx(ui::newConnectionAmount));
    const auto added = fixture.bytes();

    // A duplicate add writes nothing.
    chooseDestination(*popup, popup->addDestinationSelector(), field("Amp Envelope:4"));
    popup->addButton().onClick();
    CHECK(fixture.bytes() == added);
    CHECK(fixture.reloads == 2);

    // A DELETE from rows of an older document removes nothing. The pop-up shows the current rows.
    REQUIRE(fixture.wiring.addConnection("LFO 1:0", "Filter 1:0", fixture.wiring.documentGeneration()).changed);
    history.observe(fixture.session);
    const auto changed = fixture.bytes();
    const auto reloads = fixture.reloads;
    popup->deleteButton(0).onClick();
    CHECK(fixture.bytes() == changed);
    CHECK(fixture.reloads == reloads);
    REQUIRE(popup->model().rows.size() == 2);

    // Undo returns the original bytes in one step for each add.
    for (int step = 0; step < 3; ++step)
    {
        REQUIRE(history.undo(fixture.session).ok);
        fixture.wiring.documentReplaced(true);
    }
    CHECK(fixture.bytes() == original);
    CHECK_FALSE(history.canUndo());
}
