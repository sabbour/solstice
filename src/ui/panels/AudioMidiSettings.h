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

/** The tuning modes in selector order. Any thread can copy them. */
enum class TuningModeChoice
{
    Standard,
    QuarterToneKeys,
    Maqam
};

/**
 * The tuning selectors. Standard is the default. Profile is the index in
 * maqamProfileNames and tonic is the pitch class from 0 (C) to 11 (B). The
 * profile and tonic selectors show only in Maqam. While available is false,
 * the mode selector is disabled and unavailableText shows beside it and in its
 * help. A value type. Any thread can make and copy it. Copy can throw an
 * allocation exception.
 */
struct TuningModel
{
    TuningModeChoice mode { TuningModeChoice::Standard };
    int profile { 0 };
    int tonic { 0 };
    bool available { true };
    juce::String unavailableText;
};

/** Returns the option texts of the tuning mode selector, in TuningModeChoice order. Any thread. Allocation can throw. */
juce::StringArray tuningModeNames();
/** Returns the option texts of the Maqam profile selector. Any thread. Allocation can throw. */
juce::StringArray maqamProfileNames();
/** Returns the option texts of the Tonic selector, C to B. Any thread. Allocation can throw. */
juce::StringArray tonicNames();

/**
 * Returns the control models of the tuning selectors with the IDs
 * midi.tuningMode, midi.maqamProfile, and midi.maqamTonic and their catalog
 * help. An unavailable mode selector is disabled, and its help gives
 * unavailableText as the reason. Any thread can call them. Allocation can
 * throw an exception.
 */
ControlModel tuningModeControl(const TuningModel& model);
ControlModel maqamProfileControl(const TuningModel& model);
ControlModel maqamTonicControl(const TuningModel& model);

struct AudioMidiAction;

/**
 * Shared wiring of the three tuning selectors for the settings panels. The
 * caller owns the selectors. Message thread only.
 * connectTuningSelectors sets the options and sends TuningMode, MaqamProfile,
 * or MaqamTonic with the option index for each commit.
 * showTuningSelectors sets the models and shows the profile and tonic only in
 * Maqam. If a hidden selector had the focus, the mode selector gets it.
 */
void connectTuningSelectors(ComboBox& mode, ComboBox& profile, ComboBox& tonic,
                            std::function<void(const AudioMidiAction&)> send);
void showTuningSelectors(ComboBox& mode, ComboBox& profile, ComboBox& tonic, const TuningModel& model);
/**
 * Places the mode selector at the top of area and, while the profile is
 * visible, the profile and tonic in the next row. Each takes columnWidth. It
 * removes the used height from area. Message thread only.
 */
void layoutTuningSelectors(juce::Rectangle<int>& area, int columnWidth, ComboBox& mode, ComboBox& profile,
                           ComboBox& tonic);
/**
 * Draws unavailableText beside the mode selector and, in Maqam, the text
 * "50-cent approximation" beside the tonic. Right is the right edge of the
 * text area. Message thread only.
 */
void drawTuningNotes(juce::Graphics& graphics, const TuningModel& model, const ComboBox& mode, const ComboBox& tonic,
                     int right);
/**
 * Returns the bounds of the unavailable text beside the mode selector. Right
 * is the right edge of the text area. Message thread only. It cannot fail.
 */
juce::Rectangle<int> tuningNoteBounds(const ComboBox& mode, int right);
/** Returns the next action of an unavailable tuning: select the Solstice engine. Any thread. Allocation can throw. */
juce::String tuningUnavailableAction();

/**
 * The keyboard focus of a settings card that the Tuning button opens. The
 * mode selector gets the focus if the tuning is available. While it is
 * unavailable, the card takes the focus. The card then has the unavailable
 * text and its next action as its accessible description, and it draws the
 * focus ring around the text beside the selector. Tab and Shift+Tab on the
 * card move to its first or last control. When the card loses the focus, it
 * stops taking the focus and clears the description. The menu path does not
 * use this object, so its focus stays the same.
 *
 * The card owns one instance and passes itself to each call. Message thread
 * only. It sends no action and cannot fail. Allocation can throw an
 * exception.
 */
class TuningCardFocus
{
public:
    /** Returns the component that gets the focus when the card opens from the Tuning button. */
    juce::Component& target(juce::Component& card, ComboBox& mode, const TuningModel& model);
    /** Returns true while the card itself has the focus for the unavailable text. */
    bool shows(const juce::Component& card) const;
    /** Ends the card focus after the card loses the focus. Call it from focusLost of the card. */
    void focusLost(juce::Component& card);
    /** Moves the focus from the card to its first control for Tab or its last control for Shift+Tab. */
    bool keyPressed(juce::Component& card, const juce::KeyPress& key);

private:
    bool active_ { false };
};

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
    TuningModel tuning;
    std::vector<MidiInputModel> inputs;
};

/**
 * One action from Audio and MIDI Settings. A selector action carries the
 * option index: 0 for the lower zone and 1 for the upper zone, the member
 * channel count minus 1, the TuningModeChoice, the Maqam profile, or the tonic
 * pitch class. MpeEnabled carries the new state in enabled. A MIDI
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
        TuningMode,
        MaqamProfile,
        MaqamTonic,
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
 * for all inputs, the Tuning mode selector under them, and one row for each
 * input with a checkbox and a dot for incoming notes. The selectors are
 * disabled while MPE is off. Tuning mode does not depend on MPE. In Maqam,
 * the Maqam profile and Tonic selectors and the text "50-cent approximation"
 * show under Tuning mode, and the card grows by their row. If a hidden
 * selector had the focus, the focus moves to Tuning mode. Reset to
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
    /** Returns the Tuning mode selector. The panel owns it. */
    ComboBox& tuningModeSelector() noexcept { return tuningMode_; }
    /** Returns the Maqam profile selector. It is visible only in Maqam. The panel owns it. */
    ComboBox& maqamProfileSelector() noexcept { return maqamProfile_; }
    /** Returns the Tonic selector. It is visible only in Maqam. The panel owns it. */
    ComboBox& maqamTonicSelector() noexcept { return maqamTonic_; }
    /** Returns the checkbox of one MIDI input row. The panel owns it. */
    Checkbox& inputCheckbox(std::size_t index) noexcept;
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

    /** Draws the scrim, the card, the titles, and the activity dots. JUCE calls it on the message thread. */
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
    ComboBox tuningMode_;
    ComboBox maqamProfile_;
    ComboBox maqamTonic_;
    std::vector<std::unique_ptr<InputRow>> inputs_;
    ActionButton reset_ { "Reset to Defaults", ActionButton::Variant::Secondary };
    ActionButton done_ { "Done", ActionButton::Variant::Primary };
    std::function<void(const AudioMidiAction&)> callback_;
    TuningCardFocus tuningFocus_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioMidiSettings)
};
} // namespace solstice::ui
