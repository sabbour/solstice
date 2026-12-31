#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace solstice::ui
{
/**
 * One outer ring drag on a knob. amount is the connection amount from -100 to
 * 100 percent. The gesture is Preview during the drag and Commit on release.
 * Plain data. Any thread can copy it. It cannot fail.
 */
struct KnobRingEvent
{
    juce::String id;
    double amount { 0.0 };
    ControlGesture gesture { ControlGesture::Commit };
};

/** Receives outer ring drags. The knob calls it on the JUCE message thread. */
using KnobRingCallback = std::function<void(const KnobRingEvent&)>;

/**
 * Rotary value control. It shows a knob, one text line, and the error text.
 * The line shows the label. While the user points at, drags, or focuses the
 * knob, the line shows the value. A model with valueLine always shows the
 * value. A model with capText shows that text in the middle of the dial.
 * These are the Equator2 gestures:
 *
 * - A click grabs the knob and keeps the value. A double-click, a Ctrl+click,
 *   and a Shift+click also keep the value.
 * - A vertical drag changes the value. A drag of tokens::size::knobDragTravel
 *   px in the knob coordinates covers the full range at each canvas scale.
 *   Horizontal travel does nothing. Shift+drag has the same rate.
 * - Ctrl+drag hides the pointer and changes the value by the drag speed, for
 *   fine steps.
 * - Alt+click sends Reset. A drag after the Alt press keeps the default.
 * - One wheel notch moves wheelStep of the model, with or without Shift or Ctrl.
 * - A right-click or Shift+F10 sends a context request and keeps the value.
 * - With a ring amount, a drag that starts in the outer ring band of the dial
 *   sends ring events and keeps the value. The pointer is an up-down arrow
 *   over the band. A drag up raises the amount by knobRingAmountPerPx for
 *   each canvas px. Without a ring amount, the band acts as the dial.
 *
 * A model with a modulation value shows the movement of the routes on the
 * dial. The span is a lane on the inner edge of the track, from the value
 * plus minimum to the value plus maximum. The knob limits each end to its
 * travel. A span with no width draws no lane. A tick across the track marks
 * the base value. If current has a value, a marker shows the moved value.
 * A named dimension uses its hue. No dimension uses the ink that is not the
 * value fill. A read-only model uses the secondary ink. A disabled or busy
 * model uses the disabled ink. The value fill, the pointer, and the focus
 * ring keep their normal appearance. The accessible description names the
 * limited end values.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. It sends Preview during a drag and one Commit on release. Escape
 * during a drag sends Cancel. Alt+click or Delete sends Reset. The arrow keys
 * and each wheel notch send Commit. A disabled, read-only, or busy model sends
 * no value event and no context request. It does not store the committed
 * value. The owner sends a new model. It cannot fail and writes no disk state.
 */
class Knob final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    Knob();

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /**
     * Sets the callback for context requests. Without a callback, a
     * right-click and Shift+F10 do nothing. The owner sets it only on a
     * modulation target.
     */
    void setContextCallback(ControlContextCallback callback);
    /**
     * Sets the amount of the connection from the active modulation source, or
     * 0 when the source has no connection to this knob. No value means that no
     * source is active, so the ring acts as the dial. The callback gets the
     * ring drags. A disabled, read-only, or busy model sends no ring event.
     */
    void setRing(std::optional<double> amount, KnobRingCallback callback);
    /** Returns the ring amount that setRing gave. */
    std::optional<double> ringAmount() const noexcept { return ringAmount_; }
    /**
     * Shows the live marker at offset from the base value, in knob travel,
     * or hides it for no value. The model, the span, and the edit state stay
     * the same. A knob without a modulation span shows no marker. The knob
     * repaints the dial only when the marker changes. A later setModel shows
     * the marker of the new model.
     */
    void setModulationCurrent(std::optional<double> offset);
    /** Returns the marker offset that the dial draws, or no value. */
    std::optional<double> modulationCurrent() const;
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Returns true if the text line shows the value in place of the label. */
    bool showsValue() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Repaints, so the value replaces the label. JUCE calls it on the message thread. */
    void mouseEnter(const juce::MouseEvent&) override;
    /** Repaints, so the label shows again. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /**
     * One wheel notch sends Commit with wheelStep of the model. A knob that
     * refuses input passes the wheel to its parent. JUCE calls it on the
     * message thread.
     */
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** Handles the value keys and Shift+F10. JUCE and the inner slider call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Repaints when the inner slider gets or loses focus. JUCE calls it on the message thread. */
    void focusOfChildComponentChanged(FocusChangeType) override;
    /** JUCE calls this method on the message thread. The inner slider holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    // The inner slider. It takes the right-click and the Alt+click before juce::Slider can start a drag.
    class Dial final : public juce::Slider
    {
    public:
        explicit Dial(Knob& owner) : owner_(owner) {}

        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseMove(const juce::MouseEvent&) override;

    private:
        bool inRing(juce::Point<float> position) const;

        Knob& owner_;
        bool held_ { false };
        std::optional<double> ringStart_; // the amount at the start of a ring drag
    };

    int diameter() const;
    void requestContext(ContextSource source);
    // Writes the modulation span of the model to the slider properties that drawRotarySlider reads.
    void showModulation();
    void refreshContextHelp();

    ValueControl control_;
    ControlContextCallback context_;
    std::optional<double> ringAmount_;
    KnobRingCallback ring_;
    Dial slider_ { *this };
    SliderBinding binding_ { slider_, control_, *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Knob)
};
} // namespace solstice::ui
