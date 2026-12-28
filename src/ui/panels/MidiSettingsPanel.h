#pragma once

#include "components/ActionButton.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/Toggle.h"
#include "panels/AudioMidiSettings.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace solstice::ui
{
/**
 * View model of the plug-in MIDI Settings: the MPE layout and the tuning
 * selectors. A value type. Any thread can make and copy it. Copy can throw
 * an allocation exception.
 */
struct MidiSettingsModel
{
    MpeSettingsModel mpe;
    TuningModel tuning;
};

/**
 * MIDI Settings of the Solstice VST3 plug-in. It covers the whole canvas with
 * the scrim and shows one card of tokens::canvas::dialogWidth at the centre.
 * The card has the title MIDI SETTINGS, one row with the MPE switch and the
 * Zone and Member channels selectors, the Tuning mode selector, and Reset to
 * Defaults and Done. In Maqam, the Maqam profile and Tonic selectors and the
 * text "50-cent approximation" show under Tuning mode, and the card grows by
 * their row. If a hidden selector had the focus, the focus moves to Tuning
 * mode. The DAW
 * owns the audio device and the MIDI routing, so the card has no device
 * selector, test tone, meter, or input row. Zone and Member channels are
 * disabled while MPE is off. AppShell::showModal shows the panel. The panel
 * is a keyboard focus container, so Tab stays in the card.
 *
 * Each control sends one AudioMidiAction: MpeEnabled with the new state in
 * enabled, MpeZone with 0 for the lower zone and 1 for the upper zone,
 * MpeChannels with the member channel count minus 1, TuningMode with the
 * TuningModeChoice index, MaqamProfile with the profile index, MaqamTonic with
 * the pitch class, ResetDefaults, and Done.
 * Escape and Done send Done. The panel does not store a value and does not
 * remove itself. The owner applies each action, sends a new model, and
 * closes the modal.
 *
 * Help: each control has the catalog help of its ID. While MPE is off, the
 * help of Zone and Member channels says to turn on MPE. The panel itself is a
 * help target with the dialog topic. Reading the help sends no action.
 *
 * The owner owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state and opens no device. Allocation can throw
 * an exception. Other operations cannot fail.
 */
class MidiSettingsPanel final : public juce::Component, public HelpTarget
{
public:
    /** Makes the panel with the default MPE layout. */
    MidiSettingsPanel();
    /** Destruction cannot fail. */
    ~MidiSettingsPanel() override;

    /** Returns the dialog topic. Called on the JUCE message thread. It sends no action. */
    std::optional<HelpModel> helpModel() const override;

    /** Shows the MIDI settings. The panel copies them. It sends no action. */
    void setModel(const MidiSettingsModel& model);
    /** Returns the MIDI settings that show now. */
    const MidiSettingsModel& model() const noexcept { return model_; }
    /** Sets the callback for each action. An empty callback drops each action. */
    void setActionCallback(std::function<void(const AudioMidiAction&)> callback);

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the controls of the card in reading order. The panel owns them. */
    std::vector<juce::Component*> controls();
    /** Returns the MPE switch. The panel owns it. */
    Toggle& mpeToggle() noexcept { return mpe_; }
    /** Returns the zone selector: 0 is the lower zone. The panel owns it. */
    ComboBox& zoneSelector() noexcept { return zone_; }
    /** Returns the member channel selector: index 0 is one channel. The panel owns it. */
    ComboBox& channelSelector() noexcept { return channels_; }
    /** Returns the Tuning mode selector. The panel owns it. */
    ComboBox& tuningModeSelector() noexcept { return tuningMode_; }
    /** Returns the Maqam profile selector. It is visible only in Maqam. The panel owns it. */
    ComboBox& maqamProfileSelector() noexcept { return maqamProfile_; }
    /** Returns the Tonic selector. It is visible only in Maqam. The panel owns it. */
    ComboBox& maqamTonicSelector() noexcept { return maqamTonic_; }
    /** Returns Reset to Defaults. The panel owns it. */
    juce::Button& resetButton() noexcept { return reset_; }
    /** Returns Done. The panel owns it. */
    juce::Button& doneButton() noexcept { return done_; }
    /**
     * Returns the component that gets the focus when the Tuning button opens
     * the card: Tuning mode, or the card itself while Tuning mode is disabled.
     * Call it after setModel. See TuningCardFocus.
     */
    juce::Component& tuningFocusTarget();

    /** Draws the scrim, the card, the title, and the hairline. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Done. Tab on the card moves into it. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Shows the card focus ring. JUCE calls it on the message thread. */
    void focusGained(FocusChangeType cause) override;
    /** Ends the card focus. JUCE calls it on the message thread. */
    void focusLost(FocusChangeType cause) override;

private:
    void send(AudioMidiAction action);
    int cardHeight() const;

    MidiSettingsModel model_;
    Toggle mpe_;
    ComboBox zone_;
    ComboBox channels_;
    ComboBox tuningMode_;
    ComboBox maqamProfile_;
    ComboBox maqamTonic_;
    ActionButton reset_ { "Reset to Defaults", ActionButton::Variant::Secondary };
    ActionButton done_ { "Done", ActionButton::Variant::Primary };
    std::function<void(const AudioMidiAction&)> callback_;
    TuningCardFocus tuningFocus_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiSettingsPanel)
};
} // namespace solstice::ui
