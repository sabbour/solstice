#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Read-only progress bar. Its parent owns it. Construct, update, and paint it
 * on the JUCE message thread. Values outside [0, 1] are clamped. It writes no
 * disk state.
 */
class ProgressBar : public juce::Component, private juce::Timer
{
public:
    /** Construction cannot fail. */
    ProgressBar();

    /** Stops the moving segment, clamps progress to [0, 1] and repaints. */
    void setValue(double progress);
    /** Shows activity without a numeric value. Cannot fail. */
    void setIndeterminate();
    /** Returns true while the bar shows activity without a fraction. */
    bool isIndeterminate() const noexcept { return isTimerRunning(); }
    /** Returns the clamped progress. */
    double getValue() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a read-only progress handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void timerCallback() override;
    float phase_ {};
    double value_ { 0.0 };
};
} // namespace solstice::ui
