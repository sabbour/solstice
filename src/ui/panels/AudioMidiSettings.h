#pragma once

#include "components/ActionButton.h"
#include "components/Checkbox.h"
#include "components/ComboBox.h"
#include "components/HelpModel.h"
#include "components/Toggle.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * One audio output selector: the option texts and the selected index. An
 * index of -1 selects nothing. A value type. Any thread can make and copy it.
 * Copy can throw an allocation exception.
 */
struct AudioChoice
{
    juce::StringArray options;
    int selected { -1 };
};

/**
 * One MIDI input row. The ID is the device identifier. Active shows the dot
 * for incoming notes. A value type. Any thread can make and copy it. Copy can
 * throw an allocation exception.
 */
struct MidiInputModel
{
    juce::String id;
    juce::String name;
    bool enabled { false };
    bool active { false };
};

/**
 * The one MPE layout for all MIDI inputs: MPE on or off, the lower or the
 * upper zone, and 1 to 15 member channels. The default is the Studio Player
 * default: MPE on, the lower zone, and 15 member channels. A value type. Any
 * thread can make and copy it. It cannot fail.
 */
struct MpeSettingsModel
{
    bool enabled { true };
    bool upperZone { false };
    int memberChannels { 15 };
};

/**
 * The Quarter tones switch. It is off by default. While available is false,
 * the switch is disabled and unavailableText shows beside it and in its help.
 * A value type. Any thread can make and copy it. Copy can throw an allocation
 * exception.
 */
struct QuarterToneModel
{
    bool enabled { false };
    bool available { true };
    juce::String unavailableText;
};

/**
 * Returns the control model of the Quarter tones switch with the ID
 * midi.quarterTones and its catalog help. An unavailable switch is disabled,
 * and its help gives unavailableText as the reason. Any thread can call it.
 * Allocation can throw an exception.
 */
ControlModel quarterToneControl(const QuarterToneModel& model);

/**
 * View model of Audio and MIDI Settings. While available is false, the audio
 * selectors and Play Test Tone are disabled and unavailableText replaces the
 * subtitle of the card. Their help gives unavailableText as the reason and
 * unavailableAction as the next action. Level is the output level of the meter from 0 to 1. A value
 * type. Any thread can make and copy it. Copy can throw an allocation
 * exception.
 */
struct AudioMidiModel
{
    AudioChoice driver;
    AudioChoice device;
    AudioChoice sampleRate;
    AudioChoice bufferSize;
    bool available { true };
    juce::String unavailableText;
    juce::String unavailableAction;
    double level { 0.0 };
    MpeSettingsModel mpe;
    QuarterToneModel quarterTones;
    std::vector<MidiInputModel> inputs;
};

/**
 * One action from Audio and MIDI Settings. A selector action carries the
 * option index: 0 for the lower zone and 1 for the upper zone, or the member
 * channel count minus 1. MpeEnabled and QuarterTones carry the new state in enabled. A MIDI
 * input action carries the device ID and the new enabled state. Any thread can
 * copy it.
 */
struct AudioMidiAction
{
    enum class Kind
    {
        Driver,
        Device,
        SampleRate,
        BufferSize,
        PlayTestTone,
        MpeEnabled,
        MpeZone,
        MpeChannels,
        QuarterTones,
        MidiInput,
        ResetDefaults,
        Done
    };

    Kind kind { Kind::Done };
    int index { 0 };
    juce::String id;
    bool enabled { false };
};

/**
 * Audio and MIDI Settings. It covers the whole canvas with the scrim and
 * shows one card of tokens::canvas::dialogWidth at the centre. The card has
 * the AUDIO OUTPUT group with the driver type, output device, sample rate,
 * and buffer size selectors, Play Test Tone, and the output level meter. The
 * MIDI INPUTS group has the MPE switch, the zone and member channel selectors
 * for all inputs, the Quarter tones switch under them, and one row for each
 * input with a checkbox and a dot for incoming notes. The selectors are
 * disabled while MPE is off. Quarter tones does not depend on MPE. Reset to
 * Defaults and Done
 * end the card. AppShell::showModal shows the panel. The panel is a keyboard
 * focus container, so Tab stays in the card.
 *
 * Each control sends one typed action. Escape and Done send Done. The panel
 * does not store a value and does not remove itself. The owner applies each
 * action, sends a new model, and closes the modal.
 *
 * Help: each control has the catalog help of its ID. Each MIDI input
 * checkbox has the help of midi.input. While available is false, the help
 * of the audio selectors and Play Test Tone has unavailableText as an
 * unavailable notice. While MPE is off, the help of the zone and member
 * channel selectors says to turn on MPE. The panel itself is a help target
 * with the dialog topic. Reading the help sends no action.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state and opens no device. Allocation can throw
 * an exception. Other operations cannot fail.
 */
class AudioMidiSettings final : public juce::Component, public HelpTarget
{
public:
    /** Returns the dialog topic. Called on the JUCE message thread. It sends no action. */
    std::optional<HelpModel> helpModel() const override;
    /** Makes the panel with an empty model. */
    AudioMidiSettings();
    /** Destruction cannot fail. */
    ~AudioMidiSettings() override;

    /** Shows a model. The panel copies it. A new input count lays out the card again. */
    void setModel(AudioMidiModel model);
    /** Returns the model that shows now. */
    const AudioMidiModel& model() const noexcept { return model_; }
    /** Shows a new meter level and new activity dots without a new layout. */
    void setActivity(double level, const std::vector<bool>& active);
    /** Sets the callback for each action. An empty callback drops each action. */
    void setActionCallback(std::function<void(const AudioMidiAction&)> callback);

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the controls of the card in reading order. The panel owns them. */
    std::vector<juce::Component*> controls();
    /** Returns the selector of one audio choice: 0 driver, 1 device, 2 sample rate, 3 buffer size. The panel owns it. */
    ComboBox& selector(int index) noexcept;
    /** Returns Play Test Tone. The panel owns it. */
    juce::Button& testToneButton() noexcept { return testTone_; }
    /** Returns the output level meter. The panel owns it. */
    juce::Component& meter() noexcept;
    /** Returns the MPE switch. The panel owns it. */
    Toggle& mpeToggle() noexcept { return mpe_; }
    /** Returns the zone selector: 0 is the lower zone. The panel owns it. */
    ComboBox& zoneSelector() noexcept { return zone_; }
    /** Returns the member channel selector: index 0 is one channel. The panel owns it. */
    ComboBox& channelSelector() noexcept { return channels_; }
    /** Returns the Quarter tones switch. The panel owns it. */
    Toggle& quarterTonesToggle() noexcept { return quarterTones_; }
    /** Returns the checkbox of one MIDI input row. The panel owns it. */
    Checkbox& inputCheckbox(std::size_t index) noexcept;
    /** Returns Reset to Defaults. The panel owns it. */
    juce::Button& resetButton() noexcept { return reset_; }
    /** Returns Done. The panel owns it. */
    juce::Button& doneButton() noexcept { return done_; }

    /** Draws the scrim, the card, the titles, and the activity dots. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Done. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Meter;
    struct InputRow;

    void send(AudioMidiAction action);
    int cardHeight() const;
    void updateInputs();

    AudioMidiModel model_;
    std::array<ComboBox, 4> selectors_;
    ActionButton testTone_ { "Play Test Tone", ActionButton::Variant::Secondary };
    std::unique_ptr<Meter> meter_;
    Toggle mpe_;
    ComboBox zone_;
    ComboBox channels_;
    Toggle quarterTones_;
    std::vector<std::unique_ptr<InputRow>> inputs_;
    ActionButton reset_ { "Reset to Defaults", ActionButton::Variant::Secondary };
    ActionButton done_ { "Done", ActionButton::Variant::Primary };
    std::function<void(const AudioMidiAction&)> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioMidiSettings)
};
} // namespace solstice::ui
