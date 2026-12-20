#pragma once

#include "components/PianoGestureTracker.h"
#include "components/QuarterToneRow.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace solstice::ui
{
/**
 * Piano keyboard from C-2 to C8 with 71 white keys. The keys fill the
 * component width. A bar above the keys shows the keytracking range. White
 * keys outside the range are darker. A label under each C names its octave.
 * A compact keyboard has shorter keys and no labels. The keyboard plays no
 * audio and opens no MIDI device.
 *
 * Input. Each pointer and the Space key make a separate gesture, so many
 * notes can play at the same time:
 * - A press on a key selects it and starts a gesture on that key. Strike is
 *   the initial touch pressure, or 100 without pressure input.
 * - Press is the touch pressure. Without pressure input, Press increases from
 *   0 to 127 over 250 ms of hold time on the ramp clock. It never goes down.
 * - Glide is the horizontal movement from the press point. One width of the
 *   starting key gives one semitone, within the bend range of the model.
 * - Slide is the vertical position on the starting key.
 * - Lift is the pointer speed over the last 80 ms at release. Speeds from 0 to
 *   4 key widths each second give 0 to 127.
 * - A drag to another key bends the note. It does not start a new note. The
 *   gesture keeps its note outside the keys and clamps each value.
 * - Left and Right move the selected key by one note. Up and Down move it by
 *   one octave.
 * - Space starts a gesture on the selected key with Strike 100, Glide 0, and
 *   Slide 64. Press increases over 250 ms. The Space release ends it with Lift 64.
 *
 * Quarter tones. A model with quarterTones true shows a QuarterToneRow above
 * the keytracking bar. The "+50¢" label has its own line over the cells, so it
 * covers no target. The cells sit between the centres of two adjacent keys,
 * so each target plays its lower key 50 cents higher. The keys keep their size
 * and move down by the row height. The row is a child with its own focus stop
 * after the keys, and a click on it keeps the focus on the keys. A feedback note
 * with quarterTone true shows only on the row. With quarterTones false, the
 * keyboard has the same size and pixels as before.
 *
 * Tuning labels. A model with a non-zero keyCents entry shows a caption line
 * directly above the keys. Each key with a non-zero offset in that pitch class
 * shows its signed label, such as "−50¢", centred over the key. The line is
 * not a hit region and has no focus stop, so the keys keep their size, input,
 * and focus. The selected key says the offset in its accessible name, such as
 * "E3, minus 50 cents". With all entries zero, the keyboard has the same size
 * and pixels as before.
 *
 * Display. For each feedback note, the key shows Strike as a bar at the top,
 * Press as a fill from the bottom, Glide as a signed horizontal line, and
 * Slide as a diamond at its height. A released note shows only Lift as an
 * up arrow. Each mark has its dimension hue and its own shape. Two feedback
 * notes on the same key split the key into lanes.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled model starts no gesture. If the model refuses input, the
 * keyboard loses focus or visibility, or JUCE ends the mouse capture, the
 * keyboard ends each gesture with End. An arrow key ends the Space gesture
 * before it moves the selection. Destruction sends no action. It cannot fail
 * and writes no disk state.
 */
class PianoKeyboard final : public juce::Component, public juce::TooltipClient
{
public:
    /** Count of white keys from C-2 to C8. */
    static constexpr int whiteKeyCount { 71 };

    /** Returns true for a sharp note. Any thread can call it. It cannot fail. */
    static bool isBlackKey(int note) noexcept;
    /** Returns the name of a note, for example "C#3" for note 61. Any thread can call it. It cannot fail. */
    static juce::String noteName(int note);
    /** Returns the offset of a note in keyCents. Any thread can call it. It cannot fail. */
    static int keyCentsOf(const std::array<int, 12>& keyCents, int note) noexcept;
    /** Returns true if one entry of keyCents is not zero. Any thread can call it. It cannot fail. */
    static bool hasKeyCents(const std::array<int, 12>& keyCents) noexcept;
    /** Returns the label of an offset, for example "−50¢". Any thread. Allocation can throw. */
    static juce::String centsLabel(int cents);
    /** Returns the spoken offset, for example "minus 50 cents". Any thread. Allocation can throw. */
    static juce::String centsSpoken(int cents);

    /** Construction cannot fail. */
    PianoKeyboard();
    /** Destruction sends no action. */
    ~PianoKeyboard() override;

    /** Shows a model. If the model refuses input, the keyboard ends each gesture. */
    void setModel(PianoKeyboardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PianoKeyboardModel& model() const noexcept { return model_; }
    /** Sets the one callback for all gesture actions. An empty callback drops each action. */
    void setGestureCallback(PianoGestureCallback callback);
    /** Ends each gesture with End. The page calls it when the user leaves the page. */
    void releaseGestures();
    /**
     * Sets the millisecond clock of the Press ramp. The start, each drag, and
     * each timer step read this one clock. An empty function selects
     * juce::Time::getMillisecondCounterHiRes. Tests use it to control time.
     */
    void setRampClock(std::function<double()> clock);
    /**
     * Sets the function that tells if Space is down. The keyboard keeps the
     * function until the next call or its destruction. Objects that the
     * function captures by reference must stay valid for that time.
     * keyStateChanged calls it on the JUCE message thread, and only while a
     * Space gesture is active. An empty function selects
     * juce::KeyPress::isKeyCurrentlyDown, which reads the desktop keyboard.
     * Call the setter on the message thread. The setter cannot fail. An
     * exception from the function goes to the caller of keyStateChanged.
     * Tests use it to make the Space state independent of the desktop.
     */
    void setSpaceKeyState(std::function<bool()> isSpaceDown);
    /**
     * Sends an Update for each gesture whose ramp Press increased. The timer
     * calls it while a gesture ramps. A test can call it to step the timer.
     */
    void advancePressRamp();

    /**
     * Shows the feedback notes. The list replaces the last list. A model
     * update keeps it. A list equal to the last list requests no repaint.
     */
    void setFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Returns the last feedback list. The reference is valid until the next setFeedback. */
    const std::vector<PianoNoteFeedback>& feedback() const noexcept { return feedback_; }
    /**
     * Returns the lane of a feedback note in local coordinates. A hidden note
     * or an index outside the list gives an empty rectangle.
     */
    juce::Rectangle<float> feedbackBounds(std::size_t index) const;

    /** Returns the selected note. The first selected note is C3 (60). */
    int selectedNote() const noexcept { return selected_; }
    /** Selects a note. A note outside 0 to 120 moves to the nearest end. */
    void setSelectedNote(int note);
    /** Returns true while a gesture holds the note. */
    bool isNoteDown(int note) const noexcept;
    /** Returns the count of active gestures. */
    int gestureCount() const noexcept { return tracker_.count(); }
    /**
     * Returns the text that screen readers read, for example "C3, note 60".
     * Each feedback note on the selected key adds its input and its gesture values.
     */
    juce::String announcement() const;

    /** Returns the note under a local point, or -1. Black keys are on top of white keys. */
    int noteAt(juce::Point<float> position) const;
    /** Returns the bounds of a key in local coordinates. A note outside 0 to 120 gives an empty rectangle. */
    juce::Rectangle<float> keyBounds(int note) const;

    /** Returns the height for the current model. The width is free. */
    int preferredHeight() const;
    /** Returns the +50 cent row. The keyboard owns it. It is visible only while the model has quarterTones true. */
    QuarterToneRow& raisedRow() noexcept { return raised_; }
    /** Places the +50 cent row. JUCE calls it on the message thread. */
    void resized() override;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Tracks the hovered key. JUCE calls it on the message thread. */
    void mouseMove(const juce::MouseEvent&) override;
    /** Clears the hovered key. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /** Starts a gesture on the key under the pointer. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Updates the gesture of the pointer. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Ends the gesture of the pointer. JUCE also calls it when the mouse capture ends. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow and Space keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Ends the Space gesture when Space goes up. JUCE calls it on the message thread. */
    bool keyStateChanged(bool isKeyDown) override;
    /** Ends each gesture. JUCE calls it on the message thread. */
    void focusLost(FocusChangeType) override;
    /** Ends each gesture when the keyboard becomes hidden. JUCE calls it on the message thread. */
    void visibilityChanged() override;
    /** Returns the name of the hovered key, or the label. JUCE calls it on the message thread. */
    juce::String getTooltip() override;
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    struct Lane
    {
        int index { 0 };
        int count { 0 }; // 0 for a hidden feedback note
    };

    bool acceptsInput() const noexcept;
    bool isHighlighted(int note) const;
    bool isFeedbackVisible(const PianoNoteFeedback& note) const noexcept;
    bool hasVisibleFeedback(int note) const;
    Lane laneOf(std::size_t index) const;
    juce::Rectangle<float> keysArea() const;
    int raisedHeight() const noexcept;
    int tuningLabelHeight() const noexcept;
    void drawTuningLabels(juce::Graphics& graphics) const;
    void updateRaisedRow();
    void startGesture(int pointer, int note, juce::Point<float> position, juce::int64 time, float pressure);
    void moveGesture(int pointer, juce::Point<float> position, juce::int64 time, float pressure);
    void endGesture(int pointer, juce::Point<float> position, juce::int64 time);
    void endSpaceGesture();
    void drawKey(juce::Graphics& graphics, int note) const;
    void drawPress(juce::Graphics& graphics, std::size_t index) const;
    void drawMarks(juce::Graphics& graphics, std::size_t index) const;

    PianoKeyboardModel model_;
    PianoGestureCallback callback_;
    std::function<bool()> isSpaceDown_;
    PianoGestureTracker tracker_;
    std::vector<PianoNoteFeedback> feedback_;
    int selected_ { 60 };
    int hovered_ { -1 };
    QuarterToneRow raised_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoKeyboard)
};
} // namespace solstice::ui
