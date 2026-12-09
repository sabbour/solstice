#pragma once

#include "panels/AboutPanel.h"
#include "panels/AppMenu.h"
#include "panels/AudioMidiSettings.h"
#include "panels/LowerWorkspace.h"
#include "panels/NewPresetPanel.h"
#include "panels/SynthPage.h"
#include "shell/AppShell.h"

#include <vector>

namespace solstice::gallery::editor
{
/** One canvas state of Slice C: the top bar and each overlay that it opens. */
enum class TopBarView
{
    Editor,    // SYNTH with the Ready state and an edited preset, as in mock 01
    HostError, // a long preset name, edits, VST3 Error, and Select VST3, as in mock 24
    HostErrorTooltip, // HostError with the tooltip of the VST3 Error badge, as in mock 24
    About,     // About Solstice over SYNTH, as in mock 20
    AppMenu,   // the app menu over SYNTH, as in mock 21
    AudioMidi, // Audio and MIDI Settings over SYNTH, as in mock 22
    NewPreset  // the New preset chooser over an edited preset, as in mock 23
};

/** One snapshot stem and its view. */
struct TopBarViewEntry
{
    const char* name;
    TopBarView view;
};

/** Returns the Slice C canvas states in snapshot order. Static data. Call it on the JUCE message thread. */
const std::vector<TopBarViewEntry>& topBarViews();

/** The fixture model of the Audio and MIDI Settings view: the default MPE layout and three MIDI inputs. */
ui::AudioMidiModel audioMidiFixture();
/** The fixture model of the New preset view: the init Standard template and unsaved edits. */
ui::NewPresetModel newPresetFixture();

/**
 * A fixed canvas AppShell that shows one Slice C view at a scale. It shows
 * the SYNTH page and the lower workspace with fixture values under the view.
 * The fixture owns the shell, the pages, and the panels. Construct and use it
 * on the JUCE message thread. It writes no disk state. Allocation can throw
 * an exception.
 */
class TopBarFixture final
{
public:
    /** Shows the view on a client of the canvas size times the scale. */
    TopBarFixture(TopBarView view, double scale);
    /** Closes the overlay and removes the pages from the shell. */
    ~TopBarFixture();

    TopBarFixture(const TopBarFixture&) = delete;
    TopBarFixture& operator=(const TopBarFixture&) = delete;

    /** Returns the shell. The fixture owns it. */
    ui::AppShell& shell() noexcept { return shell_; }
    /** Returns About Solstice. The fixture owns it. */
    ui::AboutPanel& about() noexcept { return about_; }
    /** Returns the app menu. The fixture owns it. */
    ui::AppMenu& menu() noexcept { return menu_; }
    /** Returns Audio and MIDI Settings. The fixture owns it. */
    ui::AudioMidiSettings& audioMidi() noexcept { return audio_; }
    /** Returns the New preset chooser. The fixture owns it. */
    ui::NewPresetPanel& newPreset() noexcept { return newPreset_; }

private:
    ui::AppShell shell_;
    ui::SynthPage synth_;
    ui::LowerWorkspace workspace_;
    ui::AboutPanel about_;
    ui::AppMenu menu_;
    ui::AudioMidiSettings audio_;
    ui::NewPresetPanel newPreset_;
};
} // namespace solstice::gallery::editor
