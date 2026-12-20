#pragma once

#include "components/ControlModel.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * View model for an XyPad. Both values are 0 to 1. X grows to the right and
 * Y grows up. The owner makes a copy for each update and sends it with
 * setModel. Plain data. Any thread can make or copy it. It cannot fail.
 */
struct XyPadModel
{
    juce::String id;     // automation ID
    juce::String label;  // accessible name
    juce::String xLabel; // horizontal axis name, for example "Macro 1"
    juce::String yLabel; // vertical axis name, for example "Macro 2"
    double x { 0.5 };
    double y { 0.5 };
    double defaultX { 0.5 };
    double defaultY { 0.5 };
    bool enabled { true };
    bool readOnly { false };
    bool compact { false };
    // If true, the square pad grows to the largest size that the component bounds hold. Otherwise it has the token size.
    bool fill { false };
};

/**
 * One user action from an XyPad. The pad sends it on the JUCE message thread.
 * The event is a copy. The receiver can keep it.
 */
struct XyEvent
{
    juce::String id;
    ControlGesture gesture { ControlGesture::Commit };
    double x { 0.0 };
    double y { 0.0 };
};

/** Receives each event from an XyPad. */
using XyEventCallback = std::function<void(const XyEvent&)>;

/**
 * Two-value pad in a recessed display well with a crosshair grid. It shows
 * the axis names and a readout of both values. A compact pad is smaller and
 * shows no axis names.
 *
 * Input:
 * - A press in the well moves the point there and sends Preview. A drag sends
 *   Preview values. The release sends one Commit if the point moved, or Cancel with the start values if it did not.
 * - Escape during a drag sends Cancel with the start values.
 * - The arrow keys move the point by 0.05 and send Commit. Shift gives 0.01.
 * - Delete or Backspace sends Reset with the default values.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled or read-only model sends no event. It does not store the
 * committed values. The owner sends a new model. It cannot fail and writes no
 * disk state.
 */
class XyPad final : public juce::Component, public juce::TooltipClient
{
public:
    /** Construction cannot fail. */
    XyPad();

    /** Shows a model. An active drag continues. If the new model refuses input, the drag stops without an event. */
    void setModel(XyPadModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const XyPadModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(XyEventCallback callback);

    /** Returns the text that screen readers read, for example "Macro 1 0.46, Macro 2 0.52". */
    juce::String announcement() const;
    /** Returns the display well in local coordinates. */
    juce::Rectangle<float> padBounds() const;
    /** Returns the local point of a value pair. Values outside 0 to 1 move to the nearest edge. */
    juce::Point<float> pointForValue(double x, double y) const;

    /** Returns the width for the current model. */
    int preferredWidth() const;
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /**
     * Returns the smallest well width that shows the X and Y readout in full for each value from 0 to 1.
     * Call it on the message thread. It cannot fail.
     */
    static int readoutWidth();
    /** Returns the smallest height of a fill pad whose well shows the full readout. It cannot fail. */
    int minimumFillHeight() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Repaints the hover state. JUCE calls it on the message thread. */
    void mouseEnter(const juce::MouseEvent&) override;
    /** Repaints the hover state. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /** Starts a drag if the press is in the well. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Sends Preview values. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Sends the Commit of the drag. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow, Delete, Backspace, and Escape keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Returns the announcement. JUCE calls it on the message thread. */
    juce::String getTooltip() override { return announcement(); }
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;
    int axisColumnWidth() const noexcept;
    juce::Rectangle<float> valueArea() const;
    juce::Point<double> valueForPoint(juce::Point<float> position) const;
    juce::Point<double> shownValue() const;
    void send(ControlGesture gesture, juce::Point<double> value);

    XyPadModel model_;
    XyEventCallback callback_;
    bool dragging_ { false };
    bool cancelled_ { false };
    juce::Point<double> start_;
    juce::Point<double> preview_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(XyPad)
};
} // namespace solstice::ui
