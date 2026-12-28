#include "editor/GalleryRegistration.h"
#include "editor/TopBarFixture.h"

namespace solstice::gallery::editor
{
namespace
{
ui::TopBarModel topBarModel(bool canRedo)
{
    ui::TopBarModel model;
    model.canUndo = true;
    model.canRedo = canRedo;
    model.stepReason = "The preset library adds the previous and next presets.";
    model.stepAction = "Click the preset name to open the preset browser and choose a preset.";
    model.master.value = 0.8;
    model.master.defaultValue = 0.8;
    model.master.format = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
    return model;
}
} // namespace

const std::vector<TopBarViewEntry>& topBarViews()
{
    static const std::vector<TopBarViewEntry> views {
        { "shell-editor", TopBarView::Editor },     { "shell", TopBarView::HostError },
        { "dialog-about", TopBarView::About },      { "menu-app", TopBarView::AppMenu },
        { "menu-app-touch", TopBarView::TouchAppMenu }, { "menu-app-update", TopBarView::UpdateAppMenu },
        { "dialog-audio-midi", TopBarView::AudioMidi }, { "dialog-new-preset", TopBarView::NewPreset },
        { "shell-vst3-tooltip", TopBarView::HostErrorTooltip }, { "shell-plugin", TopBarView::PluginShell },
        { "dialog-midi-settings", TopBarView::MidiSettings },
        { "dialog-audio-midi-maqam", TopBarView::AudioMidiMaqam },
        { "dialog-audio-midi-maqam-profiles", TopBarView::AudioMidiMaqamProfiles },
        { "dialog-midi-settings-maqam", TopBarView::MidiSettingsMaqam },
    };
    return views;
}

ui::AudioMidiModel audioMidiFixture()
{
    ui::AudioMidiModel model;
    model.driver = { { "Windows Audio", "Windows Audio (Exclusive Mode)", "ASIO" }, 0 };
    model.device = { { "Speakers (Realtek USB Audio)", "Headphones (USB DAC)" }, 0 };
    model.sampleRate = { { "44100 Hz", "48000 Hz" }, 1 };
    model.bufferSize = { { "128 samples (2.7 ms)", "256 samples (5.3 ms)", "512 samples (10.7 ms)" }, 1 };
    model.level = 0.3;
    model.inputs = { { "seaboard", "ROLI Seaboard RISE 2", true, true },
                     { "lumi", "LUMI Keys", true, false },
                     { "keystep", "Arturia KeyStep 37", false, false } };
    return model;
}

ui::NewPresetModel newPresetFixture()
{
    ui::NewPresetModel model;
    model.blankDetail = juce::String::fromUTF8("init MPE \xc2\xb7 MPE");
    model.templates = { { "standard", "init Standard", "Standard" } };
    model.unsaved = true;
    return model;
}

TopBarFixture::TopBarFixture(TopBarView view, double scale, ui::ShellProfile profile)
{
    const auto pluginView = view == TopBarView::PluginShell || view == TopBarView::PluginShellLoading
        || view == TopBarView::PluginShellError || view == TopBarView::PluginAppMenu || view == TopBarView::MidiSettings
        || view == TopBarView::MidiSettingsMaqam;
    if (pluginView)
        profile = ui::ShellProfile::Plugin;
    const auto plugin = profile == ui::ShellProfile::Plugin;

    shell_.setFixedCanvas(true);
    shell_.setProfile(profile);
    shell_.setNavigationVisible(true);
    shell_.setSelectedTab(ui::EditorTab::Synth);
    shell_.setPage(&synth_, "SYNTH", &workspace_);

    const auto error = view == TopBarView::HostError || view == TopBarView::HostErrorTooltip;
    if (view == TopBarView::PluginShellError)
        shell_.setHostStatus({ ui::HostState::Error, "Engine Error", "The Solstice engine did not start." });
    else if (view == TopBarView::PluginShellLoading)
        shell_.setHostStatus({ ui::HostState::Loading, "Engine Loading", {} });
    else if (error)
        shell_.setHostStatus({ ui::HostState::Error, "VST3 Error", "The VST3 bundle is not patched." });
    else
        shell_.setHostStatus({ ui::HostState::Ready, plugin ? "Engine Ready" : "VST3 Ready", {} });
    // Mock 60 and mock 61 show the default preset with no edit, so SAVE does not show.
    shell_.setDocument({ error ? "A preset name that is longer than the preset slot can show" : "init MPE", !pluginView, true });
    shell_.setTopBarModel(topBarModel(error));
    shell_.setSize(juce::roundToInt(ui::tokens::canvas::width * scale), juce::roundToInt(ui::tokens::canvas::height * scale));

    about_.setModel({ "0.1.0-alpha.4", "54fb69e" });
    ui::AppMenuModel menu;
    menu.profile = profile;
    // The badge shows VST3 Ready, so the menu marks the VST3 engine.
    menu.engine = ui::AppMenuEngine::Vst3;
    menu.touchSettings = view == TopBarView::TouchAppMenu;
    if (view == TopBarView::UpdateAppMenu)
        menu.updates = { true, false, "0.3.10", "Stable 0.3.10. Installer Solstice-0.3.10-windows-x64-setup.exe." };
    menu_.setModel(menu);
    // The Maqam states select Rast (Upper Rast) on C, the first Maqam choice.
    const ui::TuningModel maqam { ui::TuningModeChoice::Maqam, 0, 0 };
    auto audio = audioMidiFixture();
    if (view == TopBarView::AudioMidiMaqam
        || view == TopBarView::AudioMidiMaqamProfiles)
        audio.tuning = maqam;
    audio_.setModel(audio);
    newPreset_.setModel(newPresetFixture());
    ui::MidiSettingsModel midi;
    if (view == TopBarView::MidiSettingsMaqam)
        midi.tuning = maqam;
    midiSettings_.setModel(midi);

    switch (view)
    {
        case TopBarView::Editor:
        case TopBarView::HostError:
        case TopBarView::PluginShell:
        case TopBarView::PluginShellLoading:
        case TopBarView::PluginShellError:
            break;
        case TopBarView::HostErrorTooltip:
            shell_.setPointerTarget(&shell_.hostBadge());
            shell_.showPendingTooltip();
            break;
        case TopBarView::About:
            shell_.showModal(&about_, &shell_.wordmarkButton());
            break;
        case TopBarView::AppMenu:
        case TopBarView::TouchAppMenu:
        case TopBarView::UpdateAppMenu:
        case TopBarView::PluginAppMenu:
            shell_.showModal(&menu_, &shell_.menuButton());
            break;
        case TopBarView::AudioMidi:
        case TopBarView::AudioMidiMaqam:
        case TopBarView::AudioMidiMaqamProfiles:
            shell_.showModal(&audio_, &shell_.menuButton());
            break;
        case TopBarView::NewPreset:
            shell_.showModal(&newPreset_, &shell_.newButton());
            break;
        case TopBarView::MidiSettings:
        case TopBarView::MidiSettingsMaqam:
            shell_.showModal(&midiSettings_, &shell_.menuButton());
            break;
    }
    if (view == TopBarView::AudioMidiMaqamProfiles)
        audio_.maqamProfileSelector().showMenu();
}

TopBarFixture::~TopBarFixture()
{
    shell_.closeModal();
    shell_.setPage(nullptr, {});
}

// The Slice C states need the fixed editor canvas. The snapshot and contract tests read them from TopBarFixture, so
// the flow gallery gets no section.
void addTopBarSections(std::vector<SectionEntry>&)
{
}
} // namespace solstice::gallery::editor
