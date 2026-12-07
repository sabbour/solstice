#pragma once

#include <juce_core/juce_core.h>

#include <functional>

namespace solstice::ui
{
/**
 * View model for one value primitive. The owner makes a copy for each update
 * and sends it with setModel. The primitive keeps its copy until the next
 * update. It is plain data. Any thread can make or copy it. Copy can throw an
 * allocation exception.
 */
struct ControlModel
{
    juce::String id;        // schema ID or automation ID
    juce::String label;     // visible label and accessible name
    double value { 0.0 };
    double minimum { 0.0 };
    double maximum { 1.0 };
    double defaultValue { 0.0 };
    double step { 0.0 };    // raw value grid. Zero gives a continuous value. A Stepper uses 1 for zero.
    juce::String valueText; // text for the value. Empty text gives a formatted value.
    juce::String exactText; // full value text for the tooltip and the accessible value. Empty text uses the shown text.
    // Text for a value that has no valueText, for example the live value of a drag. It includes the unit.
    // An empty function gives a plain number. The primitive calls it on the message thread.
    std::function<juce::String(double)> format;
    juce::String unit;
    bool enabled { true };
    bool readOnly { false };
    bool invalid { false };
    bool busy { false };
    bool compact { false };
    juce::String note;
    juce::String errorText;
};

/** Kind of user gesture in a ControlEvent. */
enum class ControlGesture
{
    Preview,
    Commit,
    Cancel,
    Reset
};

/**
 * One user action from a value primitive. The primitive sends it on the JUCE
 * message thread. The event is a copy. The receiver can keep it.
 */
struct ControlEvent
{
    juce::String id;
    ControlGesture gesture { ControlGesture::Commit };
    double value { 0.0 };
};
} // namespace solstice::ui
