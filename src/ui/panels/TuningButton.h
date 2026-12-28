#pragma once

#include "panels/AudioMidiSettings.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace solstice::ui
{
/**
 * What the Tuning button shows. Text is the short mode name on the button.
 * Setting is the full tuning for the help and the screen reader, such as
 * "Maqam, Rast (Upper Rast), C". SettingsName names the card that the button
 * opens. A non-empty unavailableText gives the reason why the mode cannot
 * change. A value type. Any thread can make and copy it. Copy can throw an
 * allocation exception.
 */
struct TuningButtonModel
{
    juce::String text { "Standard" };
    juce::String setting { "Standard" };
    juce::String settingsName { "Audio and MIDI Settings" };
    juce::String unavailableText;
};

/** Returns true if two models show the same text and help. Any thread can call it. It cannot fail. */
bool operator==(const TuningButtonModel& a, const TuningButtonModel& b) noexcept;

/**
 * Returns the button model of a tuning: Standard, Quarter tones, or Maqam on
 * the button, and Unavailable while the mode selector is unavailable. The
 * setting names the profile and the tonic in Maqam. SettingsName is the name
 * of the card that the button opens. Any thread can call it. Allocation can
 * throw an exception.
 */
TuningButtonModel tuningButtonModel(const TuningModel& tuning, const juce::String& settingsName);

/**
 * The Tuning caption and button of the SEABOARD tab. It sits beside the view
 * switch on the Seaboard view and the PERFORM view. The button shows the mode
 * and has no tuning control of its own. A click, Return, or Space calls the
 * callback, and the owner opens the settings card with the focus on Tuning
 * mode. While the tuning is unavailable, the card takes the focus. The help
 * and the accessible description give the full setting, or the reason while
 * the tuning is unavailable, and the card name and its focus. The accessible
 * title is "Tuning".
 *
 * Its owner owns it. Construct, update, and use it on the JUCE message
 * thread. It sends no action except the callback and cannot fail.
 */
class TuningButton final : public juce::Component
{
public:
    /** Builds the caption and the button with the Standard model. */
    TuningButton();
    ~TuningButton() override;

    /** Shows a model. A model equal to the last model changes nothing. */
    void setModel(TuningButtonModel model);
    /** Returns the last model. */
    const TuningButtonModel& model() const noexcept { return model_; }
    /** Sets the callback for a click, Return, or Space. An empty callback drops each press. */
    void setCallback(std::function<void()> callback);
    /** Returns the button. It takes the keyboard focus and is the opener of the card. The component owns it. */
    juce::Button& button() noexcept;
    /** Returns the caption line, the gap, and the compact button height. */
    int preferredHeight() const;

    /** Draws the caption. JUCE calls it on the message thread. */
    void paint(juce::Graphics& graphics) override;
    /** Places the button under the caption. JUCE calls it on the message thread. */
    void resized() override;

private:
    class Press;

    void update();

    TuningButtonModel model_;
    std::unique_ptr<Press> button_;
    std::function<void()> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TuningButton)
};
} // namespace solstice::ui
