#pragma once

#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace solstice::ui
{
/**
 * The piano shows MIDI notes 0 to 120. The names use the ROLI convention
 * where C3 is note 60, so note 0 is C-2 and note 120 is C8. Any thread can
 * read the values. They cannot fail.
 */
inline constexpr int pianoLowestNote { 0 };
inline constexpr int pianoHighestNote { 120 };

/**
 * Gesture values. The pointer ID of the Space key is pianoSpacePointer. The
 * ID of a mouse, pen, or touch pointer is 0 or more. It is the source type
 * times pianoPointerTypeStride plus the JUCE source index: 0 for the mouse,
 * 1 for the pen, and 2 for touch. JUCE gives index 0 to the mouse, the pen,
 * and the first finger, so the type keeps their gestures separate. The
 * default bend range is the MPE member channel default in semitones. The
 * piano shows the Lift mark for pianoLiftDisplayMs after release. Any thread
 * can read the values. They cannot fail.
 */
inline constexpr int pianoSpacePointer { -1 };
inline constexpr int pianoPointerTypeStride { 100 };
inline constexpr double pianoDefaultBendRange { 48.0 };
inline constexpr int pianoLiftDisplayMs { 200 };

/**
 * Returns the gesture pointer ID of a JUCE mouse source. Call it on the JUCE
 * message thread. It cannot fail.
 */
int pianoPointerId(const juce::MouseInputSource& source) noexcept;

/**
 * View model for a PianoKeyboard. The owner makes a copy for each update and
 * sends it with setModel. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct PianoKeyboardModel
{
    juce::String id;    // automation ID
    juce::String label; // accessible name
    std::vector<int> highlightedNotes; // notes that the owner marks, for example notes that sound
    int rangeLow { pianoLowestNote };   // first note of the keytracking range
    int rangeHigh { pianoHighestNote }; // last note of the keytracking range
    double bendRange { pianoDefaultBendRange }; // semitones of Glide in each direction. The host uses the same range.
    bool enabled { true }; // a disabled keyboard starts no gesture
    bool compact { false };
    juce::String statusCaption; // short status shown over the dimmed keys when disabled
};

/** Phase of a PianoGestureAction. */
enum class PianoGesturePhase
{
    Start,  // the gesture strikes its note
    Update, // Press, Glide, or Slide changed
    End     // the gesture lifts its note
};

/**
 * One step of one gesture on a PianoKeyboard. A gesture comes from one
 * pointer or from the Space key. It sends one Start, zero or more Update, and
 * one End. Each action has all current values of the gesture. The note is the
 * key at Start for all steps of the gesture.
 *
 * The keyboard sends it on the JUCE message thread. The action is a copy. The
 * receiver can keep it.
 */
struct PianoGestureAction
{
    juce::String id; // keyboard ID
    PianoGesturePhase phase { PianoGesturePhase::Start };
    int pointer { pianoSpacePointer }; // the same ID for all steps of a gesture
    int note { 0 };
    int strike { 100 };   // note-on velocity, 1 to 127. The gesture keeps it from Start to End.
    int press { 0 };      // 0 to 127
    double glide { 0.0 }; // semitones from the note, -bendRange to +bendRange
    int slide { 64 };     // 0 to 127. The top of the key gives 127.
    int lift { 64 };      // note-off velocity, 0 to 127. It is set for End.
};

/** Receives each gesture action from a PianoKeyboard. */
using PianoGestureCallback = std::function<void(const PianoGestureAction&)>;

/** Input path of a sounding note. */
enum class PianoInput
{
    Local,   // the on-screen piano
    External // an MPE MIDI instrument
};

/**
 * Feedback for one note that sounds or that released recently. The input and
 * the voice identify the note, so two notes on the same pitch stay separate.
 * The voice is the MPE member channel. Plain data. Any thread can make or copy
 * it. It cannot fail.
 */
struct PianoNoteFeedback
{
    int note { 60 };
    PianoInput input { PianoInput::Local };
    int voice { 0 };
    int strike { 0 };      // note-on velocity, 0 to 127
    int press { 0 };       // 0 to 127
    double glide { 0.0 };  // semitones from the note. Negative is down.
    int slide { 64 };      // 0 to 127
    bool released { false };
    int lift { 0 };         // note-off velocity, 0 to 127. It is set when released is true.
    int releaseAgeMs { 0 }; // time since release. The piano hides the note at pianoLiftDisplayMs.
};

/** Returns true when all fields are equal. It cannot fail. */
inline bool operator==(const PianoNoteFeedback& a, const PianoNoteFeedback& b) noexcept
{
    return a.note == b.note && a.input == b.input && a.voice == b.voice && a.strike == b.strike
        && a.press == b.press && a.glide == b.glide && a.slide == b.slide && a.released == b.released
        && a.lift == b.lift && a.releaseAgeMs == b.releaseAgeMs;
}

/** Returns true when a field is different. It cannot fail. */
inline bool operator!=(const PianoNoteFeedback& a, const PianoNoteFeedback& b) noexcept
{
    return !(a == b);
}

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
class PianoKeyboard final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    /** Count of white keys from C-2 to C8. */
    static constexpr int whiteKeyCount { 71 };

    /** Returns true for a sharp note. Any thread can call it. It cannot fail. */
    static bool isBlackKey(int note) noexcept;
    /** Returns the name of a note, for example "C#3" for note 61. Any thread can call it. It cannot fail. */
    static juce::String noteName(int note);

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
    int gestureCount() const noexcept { return static_cast<int>(gestures_.size()); }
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

    struct Sample
    {
        juce::int64 time;
        juce::Point<float> position;
    };

    struct Gesture
    {
        PianoGestureAction state;
        juce::Rectangle<float> key; // bounds of the starting key
        juce::Point<float> origin;  // press point
        double rampStart { 0.0 }; // ramp clock at Start
        bool pressure { false };    // the pointer gave valid pressure at Start
        std::vector<Sample> history;
    };

    bool acceptsInput() const noexcept;
    bool isHighlighted(int note) const;
    bool isFeedbackVisible(const PianoNoteFeedback& note) const noexcept;
    bool hasVisibleFeedback(int note) const;
    Lane laneOf(std::size_t index) const;
    juce::Rectangle<float> keysArea() const;
    Gesture* findGesture(int pointer) noexcept;
    void startGesture(int pointer, int note, juce::Point<float> position, juce::int64 time, float pressure);
    void moveGesture(int pointer, juce::Point<float> position, juce::int64 time, float pressure);
    double rampNow() const;
    int rampPress(const Gesture& gesture) const;
    void startRampTimer();
    void endGesture(int pointer, juce::Point<float> position, juce::int64 time);
    void endSpaceGesture();
    int liftFor(const Gesture& gesture) const;
    bool isRamping() const noexcept;
    void send(const PianoGestureAction& action);
    void timerCallback() override;
    void drawKey(juce::Graphics& graphics, int note) const;
    void drawPress(juce::Graphics& graphics, std::size_t index) const;
    void drawMarks(juce::Graphics& graphics, std::size_t index) const;

    PianoKeyboardModel model_;
    PianoGestureCallback callback_;
    std::function<double()> rampClock_;
    std::function<bool()> isSpaceDown_;
    std::vector<Gesture> gestures_;
    std::vector<PianoNoteFeedback> feedback_;
    int selected_ { 60 };
    int hovered_ { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoKeyboard)
};
} // namespace solstice::ui
