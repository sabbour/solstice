#pragma once

#include "components/HelpModel.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>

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
    // The help of the control. The primitive is the help target. If the help has no value, the primitive adds its
    // current value text. A value from the owner stays, for example a labeled stored value. With no help, the shell
    // shows the tooltip text.
    std::optional<HelpModel> help;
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

/** The input that asks for the context action of a control. */
enum class ContextSource
{
    Pointer,  // a right-click
    Keyboard  // Shift+F10 on the focused control
};

/**
 * A request to open the context action of a control, for example the
 * modulation pop-up of a destination knob. The control does not open a view.
 * The owner decides what opens. The primitive sends it on the JUCE message
 * thread. The request is a copy. The receiver can keep it.
 */
struct ControlContextRequest
{
    juce::String id;
    ContextSource source { ContextSource::Pointer };
};

/** Receives each context request from a value primitive. The callback must not delete the primitive. */
using ControlContextCallback = std::function<void(const ControlContextRequest&)>;
} // namespace solstice::ui
