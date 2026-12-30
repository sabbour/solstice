#include "editor/EditorRegistration.h"
#include "DesktopAudioSettings.h"
#include "DesktopEditorEngine.h"
#include "EditorController.h"
#include "EditorView.h"

#include "PresetHistory.h"
#include "panels/AboutPanel.h"
#include "panels/AppMenu.h"
#include "panels/AudioMidiSettings.h"
#include "panels/NewPresetPanel.h"
#include "../ui/DesktopTest.h"

#include <doctest/doctest.h>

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
        options.applicationName = "SolsticeTopBarTests";
        options.folderName = "SolsticeTests";
        options.filenameSuffix = ".settings";
        options.doNotSave = true;
        settings_.setStorageParameters(options);
    }

    juce::ApplicationProperties& get() noexcept { return settings_; }

private:
    juce::ApplicationProperties settings_;
};

// A Preset Level commit, the same edit as a knob gesture.
ui::ControlEvent levelEdit(double value)
{
    return { "Preset Level", ui::ControlGesture::Commit, value };
}

// The editor parts of the main window. The document callback stands in for the file commands of the main window.
struct Fixture
{
    explicit Fixture(std::filesystem::path root = {}, bool touchScreen = false, bool updates = false)
        : factoryRoot(std::move(root))
    {
        shell.setFixedCanvas(true);
        shell.setNavigationVisible(true);
        shell.setPage(&synth, "SYNTH", &workspace);
        shell.setSize(1461, 972);
        shell.setDocumentCallback([this](ui::DocumentCommand command) { documents.push_back(command); });
        app::editor::registerPanelState(parts);
        parts.openDeviceSettings = [this] { audioSettings.show(); };
        parts.openRoliSetup = [this] { ++roliSetupOpens; };
        if (touchScreen)
            parts.openTouchSettings = [this] { ++touchSettingsOpens; };
        if (updates)
        {
            parts.updateMenu = [this] { return updateMenu; };
            parts.updateCommand = [this](solstice::editor::UpdateCommand command) { updateCommands.push_back(command); };
        }
        app::editor::registerTopBar(parts);
        parts.refresh();
    }

    ~Fixture()
    {
        shell.closeModal();
        shell.setPage(nullptr, {});
    }

    std::string bytes() const
    {
        return *session.document()->bytes();
    }

    void edit(double value)
    {
        const auto result = wiring.control(levelEdit(value));
        REQUIRE(result.ok());
        REQUIRE(result.changed);
        parts.refresh();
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
    // An empty Factory Library root keeps the tests away from the templates of the machine.
    std::filesystem::path factoryRoot;
    app::PresetSession session { factoryRoot };
    app::EditorViewState state { app::makeEditorViewState() };
    int reloads { 0 };
    std::vector<std::string> messages;
    std::vector<ui::DocumentCommand> documents;
    int roliSetupOpens { 0 };
    int touchSettingsOpens { 0 };
    solstice::editor::UpdateMenu updateMenu;
    std::vector<solstice::editor::UpdateCommand> updateCommands;
    app::PresetWiring wiring {
        session, state,
        { [this](std::shared_ptr<const preset::PresetDocument>, std::vector<host::PresetReadbackField>, bool) { ++reloads; },
          [](int, double) { return host::HostResult {}; },
          [] { return std::uint64_t { 1 }; } }
    };
    app::HostService hostService { settings.get() };
    app::DesktopEditorEngine engine { hostService };
    app::editor::EditorParts parts {
        shell, synth, routing, effects, workspace, global, unsaved, session, state, wiring, engine, {},
        [this]
        {
            wiring.sync();
            shell.setUnsaved(session.unsaved());
            for (const auto& update : parts.modelUpdates)
                update();
        },
        [this](const std::string& message) { messages.push_back(message); }
    };
    app::DesktopAudioSettings audioSettings {
        shell, hostService, [this](const std::string& message) { messages.push_back(message); }
    };
};
} // namespace

TEST_CASE("Undo and redo restore the documents of the current session revision")
{
    app::PresetSession session;
    app::PresetHistory history;
    history.observe(session);
    const auto original = session.document();
    CHECK_FALSE(history.canUndo());

    const auto plan = session.planParamValue(session.revision(), "Preset Level", "0.2");
    REQUIRE(plan.valid());
    REQUIRE(session.applyEdit(session.revision(), plan).ok);
    const auto edited = session.document();
    history.observe(session);
    REQUIRE(history.canUndo());

    REQUIRE(history.undo(session).ok);
    CHECK(session.document() == original);
    CHECK_FALSE(session.unsaved());
    REQUIRE(history.canRedo());
    REQUIRE(history.redo(session).ok);
    CHECK(session.document() == edited);
    CHECK(session.unsaved());

    // A restore with another revision changes nothing.
    const auto stale = session.restore(history.revision() + 1, original);
    CHECK_FALSE(stale.ok);
    CHECK(session.document() == edited);

    // A new document starts a new revision and a new history.
    REQUIRE(session.newDocument().ok);
    history.observe(session);
    CHECK(history.revision() == session.revision());
    CHECK_FALSE(history.canUndo());
    CHECK_FALSE(history.canRedo());
    CHECK_FALSE(history.undo(session).ok);
}

TEST_CASE("The top bar undo and redo use the session revision and reload the host")
{
    Fixture fixture;
    const auto clean = fixture.bytes();
    CHECK_FALSE(fixture.shell.undoButton().isEnabled());

    fixture.edit(0.2);
    const auto edited = fixture.bytes();
    REQUIRE(fixture.shell.undoButton().isEnabled());
    CHECK_FALSE(fixture.shell.redoButton().isEnabled());
    CHECK(fixture.shell.isUnsaved());

    const auto reloads = fixture.reloads;
    fixture.shell.undoButton().press();
    CHECK(fixture.bytes() == clean);
    CHECK_FALSE(fixture.shell.isUnsaved());
    CHECK(fixture.reloads == reloads + 1);
    CHECK_FALSE(fixture.shell.undoButton().isEnabled());
    REQUIRE(fixture.shell.redoButton().isEnabled());

    fixture.shell.redoButton().press();
    CHECK(fixture.bytes() == edited);
    CHECK(fixture.shell.isUnsaved());
    CHECK(fixture.messages.empty());

    // A new document has a new revision. The old steps do not apply to it.
    REQUIRE(fixture.session.newDocument().ok);
    fixture.wiring.documentReplaced();
    fixture.parts.refresh();
    CHECK_FALSE(fixture.shell.undoButton().isEnabled());
    CHECK_FALSE(fixture.shell.redoButton().isEnabled());
}

TEST_CASE("MASTER and MIDI reset leave the preset bytes, the unsaved marker, and the history intact")
{
    Fixture fixture;
    const auto before = fixture.bytes();
    const auto reloads = fixture.reloads;

    // Without a loaded plugin, the level waits in the settings for the next load.
    REQUIRE(fixture.hostService.setOutputLevel(0.5).ok());
    fixture.parts.refresh();
    CHECK(fixture.shell.topBarModel().master.enabled);
    CHECK(fixture.shell.topBarModel().master.value == doctest::Approx(0.5));

    // An arrow key on MASTER commits one step through the shell callback.
    CHECK(fixture.shell.masterKnob().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    REQUIRE(fixture.hostService.outputLevel().has_value());
    CHECK(*fixture.hostService.outputLevel() == doctest::Approx(0.51));
    fixture.shell.midiResetButton().press();
    fixture.parts.refresh();

    CHECK(fixture.bytes() == before);
    CHECK_FALSE(fixture.session.unsaved());
    CHECK_FALSE(fixture.shell.isUnsaved());
    CHECK_FALSE(fixture.shell.undoButton().isEnabled());
    CHECK(fixture.reloads == reloads);
    CHECK(fixture.messages.empty());
}

TEST_CASE("NEW opens the chooser, and Create sends NEW to the main window")
{
    Fixture fixture;
    fixture.edit(0.3);

    fixture.shell.newButton().onClick();
    auto* chooser = dynamic_cast<ui::NewPresetPanel*>(fixture.shell.modal());
    REQUIRE(chooser != nullptr);
    CHECK(chooser->model().unsaved);
    CHECK(chooser->model().selected == -1);
    CHECK(fixture.documents.empty());

    // Cancel keeps the preset and its edits.
    chooser->cancelButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.documents.empty());
    CHECK(fixture.session.unsaved());

    fixture.shell.newButton().onClick();
    chooser = dynamic_cast<ui::NewPresetPanel*>(fixture.shell.modal());
    REQUIRE(chooser != nullptr);
    chooser->createButton().onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.documents == std::vector { ui::DocumentCommand::New });
}

TEST_CASE("A click on the preset name opens the preset browser, or Open without a browser")
{
    Fixture fixture;
    fixture.shell.presetName().onClick();
    CHECK(fixture.documents == std::vector { ui::DocumentCommand::Open });

    int opened = 0;
    fixture.parts.openPresetBrowser = [&opened] { ++opened; };
    fixture.shell.presetName().onClick();
    CHECK(opened == 1);
    CHECK(fixture.documents.size() == 1);
}

TEST_CASE("The Standard template sets the type of the new preset before its history starts")
{
    Fixture fixture;
    fixture.shell.newButton().onClick();
    auto* chooser = dynamic_cast<ui::NewPresetPanel*>(fixture.shell.modal());
    REQUIRE(chooser != nullptr);
    REQUIRE(chooser->model().templates.size() == 1);
    chooser->row(0).select();
    CHECK(chooser->model().selected == 0);
    chooser->createButton().onClick();

    // The main window makes init MPE for NEW. This fixture does the same.
    REQUIRE(fixture.documents == std::vector { ui::DocumentCommand::New });
    REQUIRE(fixture.session.newDocument().ok);
    fixture.wiring.documentReplaced();
    fixture.parts.refresh();
    const auto type = preset::rootPresetType(*fixture.session.document());
    REQUIRE(type.has_value());
    CHECK(*type == preset::PresetType::Standard);
    CHECK_FALSE(fixture.shell.undoButton().isEnabled());
}

TEST_CASE("A Factory Library template opens as a new preset with the template name")
{
    const auto root = std::filesystem::temp_directory_path() / ("solstice-top-bar-templates-" + std::to_string(juce::Time::currentTimeMillis()));
    std::filesystem::remove_all(root);
    const auto folder = root / "Preset Templates" / "MPE";
    REQUIRE(std::filesystem::create_directories(folder));
    std::ifstream source(std::filesystem::path(SOLSTICE_SOURCE_DIR) / "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset",
                         std::ios::binary);
    const std::string bytes { std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>() };
    REQUIRE_FALSE(bytes.empty());
    std::ofstream(folder / "FM Pluck.equatorpreset", std::ios::binary) << bytes;

    {
        Fixture fixture(root);
        fixture.shell.newButton().onClick();
        auto* chooser = dynamic_cast<ui::NewPresetPanel*>(fixture.shell.modal());
        REQUIRE(chooser != nullptr);
        REQUIRE(chooser->model().templates.size() == 2);
        CHECK(chooser->model().templates[0].name == "init Standard");
        CHECK(chooser->model().templates[1].name == "FM Pluck");
        CHECK(chooser->model().templates[1].type == "MPE");

        chooser->row(1).select();
        chooser->createButton().onClick();
        REQUIRE(fixture.documents == std::vector { ui::DocumentCommand::New });

        // The main window makes init MPE for NEW. The template then replaces it.
        REQUIRE(fixture.session.newDocument().ok);
        fixture.wiring.documentReplaced();
        fixture.parts.refresh();
        CHECK(fixture.session.document()->bytes()->size() == bytes.size());
        CHECK_FALSE(fixture.session.path().has_value());
        CHECK(fixture.session.unsaved());
        CHECK(fixture.shell.document().name == "FM Pluck");
        CHECK(fixture.shell.presetNameText() == "FM Pluck *");
        CHECK_FALSE(fixture.shell.undoButton().isEnabled());
    }
    std::filesystem::remove_all(root);
}

TEST_CASE("A template file that does not read keeps the open preset and its edits")
{
    const auto root = std::filesystem::temp_directory_path() / ("solstice-top-bar-bad-template-" + std::to_string(juce::Time::currentTimeMillis()));
    std::filesystem::remove_all(root);
    const auto folder = root / "Preset Templates" / "MPE";
    REQUIRE(std::filesystem::create_directories(folder));
    std::ofstream(folder / "Broken.equatorpreset", std::ios::binary) << "not a preset";

    {
        Fixture fixture(root);
        fixture.edit(0.3);
        const auto before = fixture.bytes();
        const auto revision = fixture.session.revision();

        fixture.shell.newButton().onClick();
        auto* chooser = dynamic_cast<ui::NewPresetPanel*>(fixture.shell.modal());
        REQUIRE(chooser != nullptr);
        REQUIRE(chooser->model().templates.size() == 2);
        chooser->row(1).select();
        // The file goes away after the chooser lists it.
        std::filesystem::remove(folder / "Broken.equatorpreset");
        chooser->createButton().onClick();

        CHECK(fixture.documents.empty());
        CHECK(fixture.messages.size() == 1);
        CHECK(fixture.bytes() == before);
        CHECK(fixture.session.revision() == revision);
        CHECK(fixture.session.unsaved());
        CHECK(fixture.shell.undoButton().isEnabled());
    }
    std::filesystem::remove_all(root);
}

TEST_CASE("MASTER shows a percent while the plugin gives no Volume text")
{
    Fixture fixture;
    REQUIRE(fixture.hostService.setOutputLevel(0.5).ok());
    fixture.parts.refresh();
    const auto& master = fixture.shell.topBarModel().master;
    REQUIRE(master.format);
    CHECK(master.format(0.5) == "50%");
}

TEST_CASE("Audio and MIDI Settings sets one MPE layout for all inputs")
{
    Fixture fixture;
    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    menu->row(ui::AppMenuCommand::AudioMidiSettings).onClick();
    auto* settings = dynamic_cast<ui::AudioMidiSettings*>(fixture.shell.modal());
    REQUIRE(settings != nullptr);

    // The defaults are the Studio Player defaults. The layout does not wait for an open audio device.
    CHECK(settings->model().mpe.enabled);
    CHECK_FALSE(settings->model().mpe.upperZone);
    CHECK(settings->model().mpe.memberChannels == 15);
    CHECK(settings->zoneSelector().isEnabled());

    // Down on the zone selector picks Upper. Up on the channel selector moves from 15 down to 14.
    CHECK(settings->zoneSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(settings->channelSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    const auto layout = fixture.hostService.mpeLayout();
    CHECK(layout.enabled);
    CHECK(layout.upperZone);
    CHECK(layout.memberChannels == 14);
}

TEST_CASE("Desktop live tuning and Audio and MIDI Settings share the saved mode, profile and tonic")
{
    using Kind = ui::AudioMidiAction::Kind;
    const juce::ScopedJuceInitialiser_GUI initialiser;
    TestSettings storage;
    app::HostService service(storage.get());
    app::DesktopEditorEngine engine(service);
    solstice::editor::EditorView view;
    auto& shell = view.shell();
    shell.setSize(juce::roundToInt(ui::tokens::canvas::width * ui::tokens::canvas::minimumScale),
                  juce::roundToInt(ui::tokens::canvas::height * ui::tokens::canvas::minimumScale));
    std::unique_ptr<solstice::test::PointerHost> peer;
    if (solstice::test::desktopTestsEnabled())
        peer = std::make_unique<solstice::test::PointerHost>(shell, true);
    const auto open = [&](auto& page)
    {
        auto& tuning = page.tuningButton();
        if (peer)
        {
            solstice::test::focus(page.viewSwitch());
            REQUIRE(peer->pressKey(juce::KeyPress(juce::KeyPress::tabKey)));
            REQUIRE(tuning.button().hasKeyboardFocus(false));
            REQUIRE(peer->pressKey(juce::KeyPress(juce::KeyPress::returnKey)));
            CHECK(tuning.selector(Kind::TuningMode).hasKeyboardFocus(true));
        }
        else
            tuning.button().onClick();
        REQUIRE(tuning.panelOpen());
        CHECK(shell.getLocalBounds().contains(shell.getLocalArea(&tuning.panel(), tuning.panel().getLocalBounds())));
        REQUIRE(shell.modal() == nullptr);
    };
    app::DesktopAudioSettings audio(shell, service, {});
    solstice::editor::EditorPlatform platform;
    platform.openDeviceSettings = [&audio] { audio.show(); };
    solstice::editor::EditorController controller(engine, std::move(platform));
    controller.attach(view);
    controller.showPage(ui::EditorTab::Seaboard);
    auto& seaboard = view.seaboard().tuningButton();
    open(view.seaboard());
    const juce::KeyPress down(juce::KeyPress::downKey);
    REQUIRE(seaboard.selector(Kind::TuningMode).keyPressed(down));
    REQUIRE(seaboard.selector(Kind::TuningMode).keyPressed(down));
    REQUIRE(seaboard.selector(Kind::MaqamProfile).keyPressed(down));
    controller.showPerform();
    auto& perform = view.perform().tuningButton();
    open(view.perform());
    REQUIRE(perform.selector(Kind::MaqamTonic).keyPressed(down));
    REQUIRE(perform.selector(Kind::MaqamTonic).keyPressed(down));
    CHECK(seaboard.model().setting == "Maqam, Bayati (Nahawand), D");
    CHECK(perform.model().setting == seaboard.model().setting);
    auto* file = storage.get().getUserSettings();
    REQUIRE(file != nullptr);
    CHECK(file->getIntValue("midi.tuningMode") == 2);
    CHECK(file->getIntValue("midi.maqamProfile") == 1);
    CHECK(file->getIntValue("midi.maqamTonic") == 2);
    app::HostService reopened(storage.get());
    CHECK(reopened.tuning().mode == solstice::synth::TuningMode::Maqam);
    CHECK(reopened.tuning().profile == solstice::synth::MaqamProfile::BayatiNahawand);
    CHECK(reopened.tuning().tonic == 2);

    shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(shell.modal());
    REQUIRE(menu != nullptr);
    menu->row(ui::AppMenuCommand::AudioMidiSettings).onClick();
    REQUIRE(shell.modal() == &audio.panel());
    CHECK(audio.panel().model().tuning.mode == ui::TuningModeChoice::Maqam);
    CHECK(audio.panel().model().tuning.profile == 1);
    CHECK(audio.panel().model().tuning.tonic == 2);
    REQUIRE(audio.panel().tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    audio.panel().doneButton().onClick();
    controller.refresh();
    CHECK(perform.model().text == "Quarter tones");
    CHECK(seaboard.model().text == "Quarter tones");
}

TEST_CASE("Audio and MIDI Settings stores the tuning in the app settings, and Reset to Defaults restores Standard")
{
    Fixture fixture;
    const auto before = fixture.bytes();
    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    menu->row(ui::AppMenuCommand::AudioMidiSettings).onClick();
    auto* settings = dynamic_cast<ui::AudioMidiSettings*>(fixture.shell.modal());
    REQUIRE(settings != nullptr);
    // The panel gets each new model after the control callback returns. The test shows it at once.
    const auto showTuning = [settings](ui::TuningModeChoice mode, int profile, int tonic)
    {
        auto model = settings->model();
        model.tuning.mode = mode;
        model.tuning.profile = profile;
        model.tuning.tonic = tonic;
        settings->setModel(model);
    };

    // The desktop starts the Solstice engine, so the selector is available and starts in Standard.
    CHECK(settings->model().tuning.mode == ui::TuningModeChoice::Standard);
    CHECK(settings->model().tuning.available);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fixture.hostService.tuning().mode == solstice::synth::TuningMode::QuarterToneKeys);
    auto* file = fixture.settings.get().getUserSettings();
    REQUIRE(file != nullptr);
    CHECK(file->getIntValue("midi.tuningMode") == 1);
    CHECK_FALSE(file->containsKey("midi.quarterTones"));

    // Maqam starts with Rast (Upper Rast) on C, so E and B play 50 cents lower.
    showTuning(ui::TuningModeChoice::QuarterToneKeys, 0, 0);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    auto tuning = fixture.hostService.tuning();
    CHECK(tuning.mode == solstice::synth::TuningMode::Maqam);
    CHECK(tuning.profile == solstice::synth::MaqamProfile::RastUpperRast);
    CHECK(tuning.tonic == 0);
    CHECK(tuning.cents[4] == -50);
    CHECK(tuning.cents[11] == -50);
    CHECK(tuning.cents[1] == 0);

    // The profile and the tonic change one value each and keep the mode.
    showTuning(ui::TuningModeChoice::Maqam, 0, 0);
    CHECK(settings->maqamProfileSelector().isVisible());
    CHECK(settings->maqamProfileSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    showTuning(ui::TuningModeChoice::Maqam, 1, 0);
    CHECK(settings->maqamTonicSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    tuning = fixture.hostService.tuning();
    CHECK(tuning.mode == solstice::synth::TuningMode::Maqam);
    CHECK(tuning.profile == solstice::synth::MaqamProfile::BayatiNahawand);
    CHECK(tuning.tonic == 1);
    CHECK(tuning.cents[3] == -50);
    CHECK(file->getIntValue("midi.maqamTonic") == 1);

    for (int profile = 2; profile <= 5; ++profile)
    {
        showTuning(ui::TuningModeChoice::Maqam, profile - 1, 1);
        CHECK(settings->maqamProfileSelector().keyPressed(
            juce::KeyPress(juce::KeyPress::downKey)));
        tuning = fixture.hostService.tuning();
        CHECK(static_cast<int>(tuning.profile) == profile);
        CHECK(tuning.tonic == 1);
        CHECK(file->getIntValue("midi.maqamProfile") == profile);
    }

    // Standard keeps the last profile and tonic for the next Maqam selection.
    showTuning(ui::TuningModeChoice::Maqam, 5, 1);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    showTuning(ui::TuningModeChoice::QuarterToneKeys, 5, 1);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    CHECK(fixture.hostService.tuning().mode == solstice::synth::TuningMode::Standard);
    CHECK(fixture.hostService.tuning().profile == solstice::synth::MaqamProfile::Nairuz);
    CHECK(fixture.hostService.tuning().tonic == 1);
    showTuning(ui::TuningModeChoice::Standard, 5, 1);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    showTuning(ui::TuningModeChoice::QuarterToneKeys, 5, 1);
    CHECK(settings->tuningModeSelector().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    CHECK(fixture.hostService.tuning().mode == solstice::synth::TuningMode::Maqam);
    CHECK(fixture.hostService.tuning().tonic == 1);

    // The tuning is not preset data, so the preset bytes and the unsaved marker stay.
    CHECK(fixture.bytes() == before);
    CHECK_FALSE(fixture.session.unsaved());

    // A restart reads the stored tuning.
    app::HostService restarted { fixture.settings.get() };
    CHECK(solstice::synth::sameTuningSettings(restarted.tuning(), fixture.hostService.tuning()));

    settings->resetButton().onClick();
    tuning = fixture.hostService.tuning();
    CHECK(tuning.mode == solstice::synth::TuningMode::Standard);
    CHECK(tuning.profile == solstice::synth::MaqamProfile::RastUpperRast);
    CHECK(tuning.tonic == 0);
    CHECK_FALSE(file->containsKey("midi.tuningMode"));
    CHECK_FALSE(file->containsKey("midi.quarterTones"));
    CHECK(fixture.bytes() == before);
}

TEST_CASE("desktop tuning stores Bayati and migrates legacy and malformed settings")
{
    Fixture fixture;
    const auto before = fixture.bytes();
    auto* file = fixture.settings.get().getUserSettings();
    REQUIRE(file != nullptr);
    const auto bayati = solstice::synth::makeTuningSettings (
        solstice::synth::TuningMode::Maqam,
        solstice::synth::MaqamProfile::BayatiNahawand, 11);
    REQUIRE(fixture.hostService.setTuning (bayati));
    CHECK(solstice::synth::sameTuningSettings (
              fixture.hostService.tuning(), bayati));
    CHECK(file->getIntValue("midi.tuningMode") == 2);
    CHECK(file->getIntValue("midi.maqamProfile") == 1);
    CHECK(file->getIntValue("midi.maqamTonic") == 11);
    CHECK(fixture.bytes() == before);
    CHECK_FALSE(fixture.session.unsaved());

    for (const auto profile : {
             solstice::synth::MaqamProfile::HijazRast,
             solstice::synth::MaqamProfile::Suznak,
             solstice::synth::MaqamProfile::BayatiRast,
             solstice::synth::MaqamProfile::Nairuz})
    {
        const auto settings = solstice::synth::makeTuningSettings (
            solstice::synth::TuningMode::Maqam, profile, 11);
        REQUIRE(fixture.hostService.setTuning (settings));
        app::HostService profileRestarted { fixture.settings.get() };
        CHECK(solstice::synth::sameTuningSettings (
                  profileRestarted.tuning(), settings));
        CHECK(file->getIntValue("midi.maqamProfile") == static_cast<int> (profile));
        CHECK(file->getIntValue("midi.maqamTonic") == 11);
        CHECK(fixture.bytes() == before);
        CHECK_FALSE(fixture.session.unsaved());
    }

    REQUIRE(fixture.hostService.setTuning (bayati));
    fixture.hostService.setQuarterTones(true);
    const auto quarter = fixture.hostService.tuning();
    CHECK(quarter.mode == solstice::synth::TuningMode::QuarterToneKeys);
    CHECK(quarter.profile == bayati.profile);
    CHECK(quarter.tonic == bayati.tonic);
    CHECK(solstice::synth::validTuningSettings (quarter));
    CHECK_FALSE(file->containsKey("midi.quarterTones"));
    fixture.hostService.setQuarterTones(false);
    CHECK(fixture.hostService.tuning().mode
          == solstice::synth::TuningMode::Standard);
    REQUIRE(fixture.hostService.setTuning (bayati));

    app::HostService restarted { fixture.settings.get() };
    CHECK(solstice::synth::sameTuningSettings (restarted.tuning(), bayati));

    file->removeValue("midi.tuningMode");
    file->removeValue("midi.maqamProfile");
    file->removeValue("midi.maqamTonic");
    file->setValue("midi.quarterTones", true);
    CHECK(restarted.tuning().mode
          == solstice::synth::TuningMode::QuarterToneKeys);
    file->setValue("midi.quarterTones", false);
    CHECK(restarted.tuning().mode == solstice::synth::TuningMode::Standard);
    file->setValue("midi.quarterTones", "invalid");
    CHECK(restarted.tuning().mode == solstice::synth::TuningMode::Standard);
    file->setValue("midi.tuningMode", "invalid");
    CHECK(restarted.tuning().mode == solstice::synth::TuningMode::Standard);
    file->setValue("midi.tuningMode", 2);
    file->setValue("midi.maqamProfile", 6);
    CHECK(restarted.tuning().profile
          == solstice::synth::MaqamProfile::RastUpperRast);
    CHECK(restarted.tuning().tonic == 0);
}

TEST_CASE("The app menu marks the engine that plays and opens About Solstice")
{
    Fixture fixture;
    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);

    // The desktop starts the Solstice engine, so its row has the check mark.
    auto& solstice = menu->row(ui::AppMenuCommand::SolsticeEngine);
    auto& vst3 = menu->row(ui::AppMenuCommand::Vst3Engine);
    CHECK(solstice.isVisible());
    CHECK(vst3.isVisible());
    CHECK(menu->row(ui::AppMenuCommand::SelectVst3).isVisible());
    CHECK(solstice.getToggleState());
    CHECK_FALSE(vst3.getToggleState());
    CHECK(menu->cardBounds().getHeight() == ui::tokens::canvas::appMenu.height);

    // The commands keep their order and their Tab order without the Animation row.
    const std::vector<juce::Component*> rows {
        &menu->row(ui::AppMenuCommand::Open), &menu->row(ui::AppMenuCommand::AudioMidiSettings),
        &menu->row(ui::AppMenuCommand::RoliSetup), &solstice, &vst3, &menu->row(ui::AppMenuCommand::SelectVst3),
        &menu->row(ui::AppMenuCommand::Manual), &menu->row(ui::AppMenuCommand::Support), &menu->row(ui::AppMenuCommand::About)
    };
    CHECK(menu->controls() == rows);
    CHECK(static_cast<int>(rows.size()) * ui::tokens::canvas::appMenuRowHeight + 2 * ui::tokens::space::xs
          == ui::tokens::canvas::appMenu.height);
    for (std::size_t index = 1; index < rows.size(); ++index)
        CHECK(rows[index]->getExplicitFocusOrder() > rows[index - 1]->getExplicitFocusOrder());

    // About Solstice replaces the menu. Escape closes it.
    menu->row(ui::AppMenuCommand::About).onClick();
    auto* about = dynamic_cast<ui::AboutPanel*>(fixture.shell.modal());
    REQUIRE(about != nullptr);
    CHECK(about->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(fixture.shell.modal() == nullptr);
}

TEST_CASE("The plug-in app menu has no engine rows")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::AppMenu menu;
    ui::AppMenuModel model;
    model.profile = ui::ShellProfile::Plugin;
    menu.setModel(model);
    menu.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);

    for (const auto command : {
             ui::AppMenuCommand::RoliSetup,
             ui::AppMenuCommand::SolsticeEngine,
             ui::AppMenuCommand::Vst3Engine,
             ui::AppMenuCommand::SelectVst3
         })
        CHECK_FALSE(menu.row(command).isVisible());
    CHECK(menu.controls() == std::vector<juce::Component*> {
        &menu.row(ui::AppMenuCommand::Open), &menu.row(ui::AppMenuCommand::AudioMidiSettings),
        &menu.row(ui::AppMenuCommand::Manual), &menu.row(ui::AppMenuCommand::Support), &menu.row(ui::AppMenuCommand::About) });
    CHECK(menu.cardBounds().getHeight() == ui::tokens::canvas::appMenu.height - 4 * ui::tokens::canvas::appMenuRowHeight);
}

TEST_CASE("the app menu opens optional ROLI Setup without replacing the preset")
{
    Fixture fixture;
    fixture.edit(0.3);
    const auto before = fixture.bytes();

    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    menu->row(ui::AppMenuCommand::RoliSetup).onClick();

    CHECK(fixture.roliSetupOpens == 1);
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.bytes() == before);
    CHECK(fixture.session.unsaved());
}

TEST_CASE("A touch screen adds Touch Settings, which opens Windows Settings only on a click")
{
    {
        Fixture fixture;
        fixture.shell.menuButton().press();
        auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
        REQUIRE(menu != nullptr);
        CHECK_FALSE(menu->row(ui::AppMenuCommand::TouchSettings).isVisible());
        CHECK(menu->cardBounds().getHeight() == ui::tokens::canvas::appMenu.height);
    }

    Fixture fixture({}, true);
    fixture.edit(0.3);
    const auto before = fixture.bytes();
    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    CHECK(fixture.touchSettingsOpens == 0);

    auto& row = menu->row(ui::AppMenuCommand::TouchSettings);
    CHECK(row.isVisible());
    CHECK(menu->cardBounds().getHeight() == ui::tokens::canvas::appMenu.height + ui::tokens::canvas::appMenuRowHeight);
    const auto* target = dynamic_cast<ui::HelpTarget*>(&row);
    REQUIRE(target != nullptr);
    const auto help = target->helpModel();
    REQUIRE(help.has_value());
    CHECK(help->detail.contains("Settings > Bluetooth & devices > Touch"));
    CHECK(help->detail.contains("Three and four-finger touch gestures"));
    const auto seaboard = ui::catalogHelp(std::string_view { "seaboard.surface" });
    REQUIRE(seaboard.has_value());
    CHECK(seaboard->detail.contains("Touch Settings in the menu"));

    row.onClick();
    CHECK(fixture.touchSettingsOpens == 1);
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.bytes() == before);
    CHECK(fixture.session.unsaved());
}
TEST_CASE("The desktop update rows send typed commands and keep the unsaved preset")
{
    {
        // Without update callbacks, as in a local build and the VST3, the menu has no update rows.
        Fixture fixture;
        fixture.shell.menuButton().press();
        auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
        REQUIRE(menu != nullptr);
        CHECK_FALSE(menu->row(ui::AppMenuCommand::CheckForUpdates).isVisible());
        CHECK_FALSE(menu->row(ui::AppMenuCommand::ViewRelease).isVisible());
    }

    Fixture fixture({}, false, true);
    fixture.edit(0.3);
    const auto before = fixture.bytes();
    fixture.updateMenu.release = "0.3.10";
    fixture.updateMenu.detail = "Stable 0.3.10. Installer Solstice-0.3.10-windows-x64-setup.exe, SHA-256 " + std::string(64, 'a') + ".";
    fixture.parts.refresh();
    fixture.shell.menuButton().press();
    auto* menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    auto& check = menu->row(ui::AppMenuCommand::CheckForUpdates);
    auto& release = menu->row(ui::AppMenuCommand::ViewRelease);
    CHECK(check.isVisible());
    CHECK(release.isVisible());
    CHECK(menu->cardBounds().getHeight() == ui::tokens::canvas::appMenu.height + 2 * ui::tokens::canvas::appMenuRowHeight);
    const auto* target = dynamic_cast<ui::HelpTarget*>(&release);
    REQUIRE(target != nullptr);
    const auto help = target->helpModel();
    REQUIRE(help.has_value());
    REQUIRE(help->value.has_value());
    CHECK(help->value->contains(std::string(64, 'a')));

    release.onClick();
    CHECK(fixture.shell.modal() == nullptr);
    CHECK(fixture.updateCommands == std::vector { solstice::editor::UpdateCommand::ViewRelease });
    CHECK(fixture.bytes() == before);
    CHECK(fixture.session.unsaved());

    // A running check disables both rows.
    fixture.updateMenu.checking = true;
    fixture.parts.refresh();
    fixture.shell.menuButton().press();
    menu = dynamic_cast<ui::AppMenu*>(fixture.shell.modal());
    REQUIRE(menu != nullptr);
    CHECK_FALSE(menu->row(ui::AppMenuCommand::CheckForUpdates).isEnabled());
    CHECK_FALSE(menu->row(ui::AppMenuCommand::ViewRelease).isEnabled());
    fixture.updateMenu.checking = false;
    fixture.parts.refresh();
    menu->row(ui::AppMenuCommand::CheckForUpdates).onClick();
    CHECK(fixture.updateCommands.back() == solstice::editor::UpdateCommand::Check);
    CHECK(fixture.session.unsaved());
}

TEST_CASE("The plug-in app menu has no update rows, also with update callbacks")
{
    juce::ScopedJuceInitialiser_GUI initialiser;
    ui::AppMenu menu;
    ui::AppMenuModel model;
    model.profile = ui::ShellProfile::Plugin;
    model.updates = { true, false, "0.3.10", "Stable 0.3.10" };
    menu.setModel(model);
    menu.setSize(ui::tokens::canvas::width, ui::tokens::canvas::height);
    CHECK_FALSE(menu.row(ui::AppMenuCommand::CheckForUpdates).isVisible());
    CHECK_FALSE(menu.row(ui::AppMenuCommand::ViewRelease).isVisible());
    CHECK(menu.cardBounds().getHeight() == ui::tokens::canvas::appMenu.height - 4 * ui::tokens::canvas::appMenuRowHeight);
}
