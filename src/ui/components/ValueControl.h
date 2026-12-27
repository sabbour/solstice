#pragma once

#include "components/ControlModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/** Receives each event from a value primitive. */
using ControlEventCallback = std::function<void(const ControlEvent&)>;

/**
 * Shared value logic for one value primitive. The primitive owns one instance
 * as a member. The instance keeps the last model and the state of one gesture.
 * It sends each event through the callback.
 *
 * Call every method on the JUCE message thread. The callback can send a new
 * model to the primitive. The callback must not delete the primitive. A
 * primitive that refuses input sends no event. No method throws.
 */
class ValueControl
{
public:
    /**
     * Replaces the model. An active gesture continues. If the new model refuses
     * input, the gesture sends no more events.
     */
    void setModel(ControlModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const ControlModel& model() const noexcept { return model_; }
    /** Replaces the callback. An empty callback drops each event. */
    void setEventCallback(ControlEventCallback callback);

    /** Returns true if the model is enabled, not read-only, and not busy. */
    bool acceptsInput() const noexcept;
    /** Limits a value to the model range and moves it to the nearest step of a model with a step. */
    double clamp(double value) const noexcept;

    /** Starts a drag gesture at a value. If the primitive refuses input, the call does nothing. */
    void beginGesture(double startValue);
    /** Returns true from beginGesture until endGesture. */
    bool gestureActive() const noexcept { return gesture_; }
    /** Returns true after Cancel, Reset, or Commit ends the events of the active gesture. */
    bool gestureClosed() const noexcept { return closed_; }
    /** Returns the start value of the active gesture. */
    double gestureStart() const noexcept { return start_; }
    /** Returns the value of the event that closed the active gesture. */
    double closedValue() const noexcept { return closedValue_; }
    /** Sends Preview for an active, open gesture. */
    void preview(double value);
    /** Ends the gesture. If the gesture is open and the value changed, it sends one Commit. */
    void endGesture(double value);
    /** Sends Cancel with the start value and closes the gesture. Returns false if no gesture is open. */
    bool cancelGesture();

    /** Sends Commit for a value. It closes an active gesture. */
    void commit(double value);
    /** Sends Reset with the model default value. It closes an active gesture. */
    void reset();
    /** Adds a delta to the model value and sends Commit if the clamped value changes. */
    void step(double delta);

    /**
     * Handles the value keys: Escape, Delete, Backspace, and the arrow keys.
     * Shift selects the fine step. Returns true if the key is a value key. A
     * primitive that refuses input uses the key and sends no event.
     */
    bool handleKey(const juce::KeyPress& key, double stepSize, double fineStepSize);

    /**
     * Returns the text for a shown value. If no gesture is active and the
     * model has value text, it returns that text. Otherwise it formats the
     * value with the model format function, or as a plain number.
     */
    juce::String valueText(double shownValue, int maximumDecimals) const;
    /**
     * Returns the text for the accessible value. If no gesture is active and
     * the model has exact text, it returns that text. Otherwise it returns
     * valueText.
     */
    juce::String exactValueText(double shownValue, int maximumDecimals) const;
    /**
     * Returns the help of the model with the current value. If the help has
     * no value, it gets the value text and the model unit. A model without
     * help gives nothing. It sends no event and changes no state.
     */
    std::optional<HelpModel> help(const juce::String& valueText) const;

private:
    void send(ControlGesture gesture, double value);

    ControlModel model_;
    ControlEventCallback callback_;
    bool gesture_ { false };
    bool closed_ { false };
    double start_ { 0.0 };
    double closedValue_ { 0.0 };
};

/** Formats a value with a maximum count of decimals and no trailing zeros. Any thread can call it. It cannot fail. */
juce::String formatValue(double value, int maximumDecimals);

/**
 * Returns the arrow-key step for a continuous model: the power of ten at or
 * below 1/100 of the range. If the range is empty, it returns 1. For a model
 * with a step, the result is a whole count of steps and at least one step.
 * Any thread can call it. It cannot fail.
 */
double coarseStep(const ControlModel& model);

/**
 * Returns the Shift step: 1/10 of coarseStep, as a whole count of steps and at
 * least one step for a model with a step. Any thread can call it. It cannot fail.
 */
double fineStep(const ControlModel& model);

/**
 * Returns the wheel step of a knob: tokens::size::knobWheelStep of the range.
 * For a model with a step, the result is a whole count of steps and at least
 * one step. If the range is empty, it returns 1. Any thread can call it. It
 * cannot fail.
 */
double wheelStep(const ControlModel& model);

/**
 * Makes an accessibility handler for a custom value primitive. It reads the
 * value from the control and sends Commit when a client sets a value. The
 * target owns the handler. Call it on the message thread. It cannot fail.
 */
std::unique_ptr<juce::AccessibilityHandler> makeValueAccessibility(juce::Component& target,
                                                                   ValueControl& control,
                                                                   std::function<juce::String()> valueText,
                                                                   double interval);

/**
 * Makes the accessibility handler of a primitive. An enabled primitive is
 * ignored, so a screen reader reads its editing child. A disabled primitive is
 * the help target of its disabled editing child: a group with the title and
 * the description of the model, a read-only value, and no actions. The
 * primitive owns the handler, and applyModel makes a new handler when the
 * enabled state changes. Call it on the message thread. It cannot fail.
 */
std::unique_ptr<juce::AccessibilityHandler> makePrimitiveAccessibility(juce::Component& primitive,
                                                                       const ValueControl& control,
                                                                       std::function<juce::String()> valueText);

/**
 * Applies the model identity to a primitive: the component ID, the accessible
 * title, the tooltip, the enabled state, and the look flags on the focus
 * target. The accessible description has the help notices, summary, detail,
 * and domain, then the note and the error text. If the primitive refuses
 * input, the focus target ignores the mouse.
 *
 * A disabled model disables the focus target, and the primitive stays
 * enabled. The primitive then takes the keyboard focus and has the same title
 * and description, so keyboard and screen reader users can read the help of
 * an unavailable control. It accepts no edit. Call it on the message thread.
 * It cannot fail.
 */
void applyModel(juce::Component& primitive,
                juce::Component& focusTarget,
                const ValueControl& control,
                const juce::String& valueText);

/** Returns the visual state of a primitive: the focus target state, with hover over the full primitive. */
ControlState primitiveState(const juce::Component& primitive, const juce::Component& focusTarget);

/**
 * Draws the label of a model. A busy model gets an information dot before the
 * label. A model with a PRISM mark gets a diamond for Changed or a pin for
 * Pinned before the label. Call it on the message thread. It cannot fail.
 */
void drawControlLabel(juce::Graphics& graphics,
                      const ControlModel& model,
                      juce::Rectangle<int> area,
                      const tokens::TypeRole& role,
                      juce::Colour ink,
                      juce::Justification justification);

/** Draws the error text of an invalid model. Call it on the message thread. It cannot fail. */
void drawControlError(juce::Graphics& graphics,
                      const ControlModel& model,
                      juce::Rectangle<int> area,
                      juce::Justification justification);

/** Returns the height of the error line. A compact model has no error line. It cannot fail. */
int errorLineHeight(const ControlModel& model);

/**
 * Connects a juce::Slider to a ValueControl. A drag sends Preview events and
 * one Commit. Escape during a drag sends Cancel. The primitive gets the slider
 * mouse events, so its mouseDoubleClick can call reset.
 *
 * The primitive owns the slider, the control, and the binding. Declare the
 * binding after the slider and the control, so that it is destroyed first.
 * Call every method on the JUCE message thread. It cannot fail.
 */
class SliderBinding final : private juce::KeyListener
{
public:
    /** Connects the slider callbacks. The slider takes keyboard focus. */
    SliderBinding(juce::Slider& slider, ValueControl& control, juce::Component& primitive);
    /** Removes the listeners. */
    ~SliderBinding() override;

    /** Copies the model range, value, and flags to the slider. During a gesture the slider keeps its value. */
    void sync();
    /** Returns the value that the slider shows. */
    double shownValue() const;
    /** Sends Reset and shows the model value. */
    void reset();
    /** Handles a value key with the coarseStep of the model. Shift gives 1/10 of that step. */
    bool handleKey(const juce::KeyPress& key);

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;
    void valueChanged();

    juce::Slider& slider_;
    ValueControl& control_;
    juce::Component& primitive_;

    JUCE_DECLARE_NON_COPYABLE(SliderBinding)
};

/**
 * Forwards keys from an inner focus target to the primitive keyPressed
 * method. The primitive owns the forwarder and the target. Declare the
 * forwarder after the target. Call it on the JUCE message thread.
 */
class KeyForwarder final : private juce::KeyListener
{
public:
    /** Starts to forward keys from the target to the primitive. */
    KeyForwarder(juce::Component& target, juce::Component& primitive);
    /** Stops forwarding. */
    ~KeyForwarder() override;

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override;

    juce::Component& target_;
    juce::Component& primitive_;

    JUCE_DECLARE_NON_COPYABLE(KeyForwarder)
};
} // namespace solstice::ui
