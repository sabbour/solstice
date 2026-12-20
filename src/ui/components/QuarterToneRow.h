#pragma once

#include "components/PianoGestureTracker.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace solstice::ui
{
/**
 * One target of a QuarterToneRow: the base MIDI note and its bounds in the
 * local coordinates of the row. The target plays the note 50 cents higher.
 * Plain data. Any thread can make or copy it. It cannot fail.
 */
struct QuarterToneCell
{
    int note { 60 };
    juce::Rectangle<float> bounds;
};

/**
 * View model of a QuarterToneRow. The owner computes the cells from the
 * instrument under the row, so each target sits between its base note and the
 * next note. Plain data. Any thread can make or copy it. Allocation can throw
 * an exception.
 */
struct QuarterToneRowModel
{
    juce::String id;    // automation ID. Each gesture action has this ID.
    juce::String label; // accessible name
    std::vector<QuarterToneCell> cells; // in note order
    juce::Rectangle<float> captionBounds; // the place of the "+50¢" label. Empty: no label.
    float semitoneWidth { 0.0f };          // one semitone of Glide and the Lift unit, in px
    double bendRange { pianoDefaultBendRange };
    bool enabled { true }; // a disabled row starts no gesture
};

/**
 * A row of +50 cent note targets for the piano and the Seaboard Block. Each
 * pointer and the Space key make a separate gesture, as on the instrument, so
 * a raised note and its ordinary neighbour can play at the same time. Each
 * gesture action has quarterTone true and the base note of its cell.
 *
 * Input:
 * - A press on a cell starts its note. Strike, Press, and Lift come from
 *   PianoGestureTracker. Glide is the horizontal movement from the press point
 *   in semitone widths, within the bend range. Slide is the height in the cell.
 * - A click does not take the keyboard focus, so a held note on the instrument
 *   beside the row continues. Tab moves the focus to the row.
 * - Left and Right select the adjacent cell. Up and Down move the selection by
 *   one octave. Space plays the selected cell with Strike 100, Glide 0, and
 *   Slide 64 and ends with Lift 64. Escape ends each gesture.
 *
 * Display. Each cell is a raised key with a hairline gap. A held cell lights.
 * A feedback note with quarterTone true shows Press as a fill from the bottom
 * and Strike as a bar at the top. A released note shows Lift as a bar at the
 * bottom for pianoLiftDisplayMs. The focused row shows a focus ring on the
 * selected cell. The caption shows "+50¢".
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A model that refuses input, new cells, a hidden or disabled row, and
 * Escape end each gesture with End. Focus loss ends only the Space gesture,
 * because each pointer gesture ends with its own release. Destruction sends no
 * action. It cannot fail and writes no disk state.
 */
class QuarterToneRow final : public juce::Component, public juce::TooltipClient
{
public:
    /** Construction cannot fail. */
    QuarterToneRow();
    /** Destruction sends no action. */
    ~QuarterToneRow() override;

    /** Shows a model. A model that refuses input or has other notes ends each gesture first. */
    void setModel(QuarterToneRowModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const QuarterToneRowModel& model() const noexcept { return model_; }
    /** Sets the one callback for all gesture actions. An empty callback drops each action. */
    void setGestureCallback(PianoGestureCallback callback);
    /** Sets the millisecond clock of the Press ramp. Tests use it to control time. */
    void setRampClock(std::function<double()> clock);
    /** Sets the function that tells if Space is down. An empty function reads the desktop keyboard. */
    void setSpaceKeyState(std::function<bool()> isSpaceDown);
    /** Sends an Update for each gesture whose ramp Press increased. A test can call it to step the timer. */
    void advancePressRamp();
    /** Ends each gesture with End. */
    void releaseGestures();

    /** Shows the feedback notes with quarterTone true. A list equal to the last list requests no repaint. */
    void setFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Returns the last feedback list. The reference is valid until the next setFeedback. */
    const std::vector<PianoNoteFeedback>& feedback() const noexcept { return feedback_; }

    /** Returns the selected base note, or -1 for a row without cells. */
    int selectedNote() const noexcept { return selected_; }
    /** Selects a cell. A note outside the cells moves to the nearest cell. */
    void setSelectedNote(int note);
    /** Returns true while a gesture holds the note. */
    bool isNoteDown(int note) const noexcept { return tracker_.isNoteDown(note); }
    /** Returns the count of active gestures. */
    int gestureCount() const noexcept { return tracker_.count(); }
    /** Returns the base note of the cell under a local point, or -1. */
    int noteAt(juce::Point<float> position) const;
    /** Returns the bounds of the cell of a base note. A note without a cell gives an empty rectangle. */
    juce::Rectangle<float> cellBounds(int note) const;
    /** Returns the text that screen readers read, for example "C3 +50 cents, note 60". */
    juce::String announcement() const;
    /** Returns the label text of the row. Any thread can call it. It cannot fail. */
    static juce::String caption();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** Tracks the hovered cell. JUCE calls it on the message thread. */
    void mouseMove(const juce::MouseEvent&) override;
    /** Clears the hovered cell. JUCE calls it on the message thread. */
    void mouseExit(const juce::MouseEvent&) override;
    /** Starts a gesture on the cell under the pointer. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Updates the gesture of the pointer. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Ends the gesture of the pointer. JUCE also calls it when the mouse capture ends. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow keys, Space, and Escape. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Ends the Space gesture when Space goes up. JUCE calls it on the message thread. */
    bool keyStateChanged(bool isKeyDown) override;
    /** Shows the focus ring. JUCE calls it on the message thread. */
    void focusGained(FocusChangeType) override;
    /** Ends the Space gesture and hides the focus ring. JUCE calls it on the message thread. */
    void focusLost(FocusChangeType) override;
    /** Ends each gesture when the row becomes hidden. JUCE calls it on the message thread. */
    void visibilityChanged() override;
    /** Ends each gesture when the row becomes disabled. JUCE calls it on the message thread. */
    void enablementChanged() override;
    /** Returns the hovered note name or the label. JUCE calls it on the message thread. */
    juce::String getTooltip() override;
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;
    bool isFeedbackVisible(const PianoNoteFeedback& note) const noexcept;
    int cellIndex(int note) const noexcept;
    void startGesture(int pointer, int note, juce::Point<float> position, juce::int64 time, float pressure);
    void endSpaceGesture();

    QuarterToneRowModel model_;
    PianoGestureCallback callback_;
    std::function<bool()> isSpaceDown_;
    PianoGestureTracker tracker_;
    std::vector<PianoNoteFeedback> feedback_;
    int selected_ { -1 };
    int hovered_ { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuarterToneRow)
};
} // namespace solstice::ui
