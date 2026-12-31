#pragma once

#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/ValueControl.h"
#include "panels/SchemaControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace solstice::ui
{
/** A clock action, separate from preset control events. The value is BPM for SetTempo. */
enum class GlobalClockAction
{
    SetTempo,
    PreviousTempo,
    NextTempo,
    Tap,
    SelectInternal,
    SelectExternal
};

/** A clock event. Plain data that any thread can copy. It cannot fail. */
struct GlobalClockEvent
{
    GlobalClockAction action;
    double tempo { 0.0 };
};

/**
 * View model for GlobalPanel. The owner makes a copy for each update.
 * Plain data. Any thread can make or copy it. It cannot fail.
 */
struct GlobalPanelModel
{
    ControlValues values; // a missing ID shows the fixture value
    bool enabled { true };
    bool clockAvailable { false };
    double tempoBpm { 120.0 };
    bool sourceSelectable { false };
    bool external { false };
};

/**
 * GLOBAL modal panel. AppShell::showModal puts the panel over the whole
 * editor canvas, so the panel origin is the canvas origin. The panel draws
 * the scrim and shows the GLOBAL PRESET SETTINGS card at the measured canvas
 * rectangles of docs/specs/EDITOR_UI.md. The card has these rows: the clock
 * and tempo, the octave and preset adjustments, the modes, and the
 * portamento. Each row carries the region of the layout contract.
 *
 * The octave arrows send a Commit of Octave Shift one step up or down. The
 * knobs, the selectors, and the TIME SYNC toggle send the events of their
 * schema fields. The voice count shows only in Poly. In Poly, the portamento
 * controls are dimmed and send no event. The clock is separate from
 * preset fields. CLOCK, TEMPO, and TAP send clock events when the owner enables them.
 *
 * Each control is a help target. A schema control shows the catalog help of
 * its field with the notices of the field, such as a factory or play-only
 * preset. The octave arrows and the octave value show the help of Octave
 * Shift. CLOCK, TEMPO, TAP, and Close show their own catalog topics. The
 * panel adds the reasons that it owns, each with the next action if one
 * exists: external clock for CLOCK, TEMPO, and TAP, an octave arrow at the end
 * of the range, and Poly for the portamento controls. A page that accepts no
 * edits or a locked preset gets no Poly reason, because the owner notices
 * give the reason. The panel itself gives the GLOBAL dialog topic. The
 * accessible description of each control has the same text.
 *
 * An unavailable arrow, clock segment, or TAP button stays enabled, so the
 * pointer, Tab, and F1 can reach its help. It draws the disabled state,
 * ignores clicks and keys, and gives an accessibility handler with no press
 * action. A read of the help or of a description sends no event.
 *
 * The panel is a keyboard focus container, so Tab stays in the card. Close is
 * the first control, so the focus goes to it when the panel opens. Escape,
 * the Close button, and a click outside the card each send one close
 * request. The panel does not remove itself. The owner calls
 * AppShell::closeModal, which gives the focus back to the opener. The panel
 * does not store a value. The owner sends a new model. A disabled model sends
 * no control event.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class GlobalPanel final : public juce::Component, public HelpTarget
{
public:
    /** Makes the card at the fixture values. */
    GlobalPanel();
    /** Destruction cannot fail. */
    ~GlobalPanel() override;

    /** Shows a model in each control. */
    void setModel(GlobalPanelModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const GlobalPanelModel& model() const noexcept { return model_; }
    /** Sets the one callback for the control events. An empty callback drops each event. */
    void setControlCallback(ControlEventCallback callback);
    /** Sets the clock callback. An empty callback drops each event. */
    void setClockCallback(std::function<void(const GlobalClockEvent&)> callback);
    /** Sets the callback for a close request. An empty callback drops each request. */
    void setCloseCallback(std::function<void()> callback);
    /** Sends a close request. Escape, the Close button, and a click outside the card call it. */
    void requestClose();

    /** Returns the Close button. The panel owns it. */
    IconButton& closeButton() noexcept;
    /** Returns the card. The panel owns it. */
    juce::Component& card() noexcept;
    /** Returns the card bounds in panel coordinates. They are the canvas bounds of the card. */
    juce::Rectangle<int> cardBounds() const;

    /** Draws the scrim. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** A click outside the card sends a close request. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent& event) override;
    /** Escape sends a close request. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /**
     * Returns the GLOBAL dialog topic. AppShell calls it on the JUCE message
     * thread for the card and the scrim. It sends no event. Allocation can
     * throw an exception.
     */
    std::optional<HelpModel> helpModel() const override;

private:
    struct Parts;

    void update();
    void send(const ControlEvent& event) const;
    void stepOctave(int delta) const;
    void sendClock(GlobalClockAction action, double tempo = 0.0) const;

    std::unique_ptr<Parts> parts_;
    GlobalPanelModel model_;
    ControlEventCallback controlCallback_;
    std::function<void(const GlobalClockEvent&)> clockCallback_;
    std::function<void()> closeCallback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GlobalPanel)
};
} // namespace solstice::ui
