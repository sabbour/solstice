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
 * "Maqam, Rast (Upper Rast), C". A non-empty unavailableText gives the reason why the mode cannot
 * change. A value type. Any thread can make and copy it. Copy can throw an
 * allocation exception.
 */
struct TuningButtonModel
{
    juce::String text { "Standard" };
    juce::String setting { "Standard" };
    juce::String unavailableText;
};

/** Returns true if two models show the same text and help. Any thread can call it. It cannot fail. */
bool operator==(const TuningButtonModel& a, const TuningButtonModel& b) noexcept;

/**
 * Returns the button model of a tuning: Standard, Quarter tones, or Maqam on
 * the button, and Unavailable while the mode selector is unavailable. The
 * setting names the profile and the tonic in Maqam. Any thread can call it. Allocation can
 * throw an exception.
 */
TuningButtonModel tuningButtonModel(const TuningModel& tuning);

/**
 * The Tuning button and compact live selectors of the SEABOARD tab.
 * The button sits beside View. The panel uses the free header space to its
 * right and passes pointer input through the gap. It never takes modal
 * focus. The owner applies each action and supplies the next model.
 * Escape closes the panel and returns focus to the button.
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
    /** Shows the stored tuning in the button and selectors. Allocation can throw. */
    void setTuning(const TuningModel& model);
    /** Shows the button and sets the receiver for selector commits. An empty receiver closes and hides it. */
    void setActionCallback(std::function<void(const AudioMidiAction&)> callback);
    /** Opens or closes the panel. Opening focuses the mode or unavailable reason. */
    void togglePanel();
    /** Closes the panel and optionally returns focus to the button. */
    void closePanel(bool returnFocus = false);
    /** Returns whether the live panel is open. */
    bool panelOpen() const noexcept;
    /** Returns the owned live panel and its initial focus target. */
    juce::Component& panel() noexcept;
    juce::Component& panelFocusTarget() noexcept;
    /** Returns the owned selector for a tuning action. Other action kinds return the mode. */
    ComboBox& selector(AudioMidiAction::Kind kind) noexcept;
    /** Returns the owned button that opens the live panel. */
    juce::Button& button() noexcept;
    /** Returns the caption line, the gap, and the compact button height. */
    int preferredHeight() const;
    /** Returns the button width, or the width through the open panel. */
    int preferredWidth() const;

    /** Draws the caption. JUCE calls it on the message thread. */
    void paint(juce::Graphics& graphics) override;
    /** Places the button under the caption. JUCE calls it on the message thread. */
    void resized() override;
    /** Handles Escape from the panel. Other keys keep their existing behavior. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Press;
    class LivePanel;

    void update();

    TuningButtonModel model_;
    std::unique_ptr<Press> button_;
    std::unique_ptr<LivePanel> panel_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TuningButton)
};
} // namespace solstice::ui
