#pragma once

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
    bool attack { false };  // true on the first display frame after the note-on, also for a tap that ended between frames
};

/** Returns true when all fields are equal. It cannot fail. */
inline bool operator==(const PianoNoteFeedback& a, const PianoNoteFeedback& b) noexcept
{
    return a.note == b.note && a.input == b.input && a.voice == b.voice && a.strike == b.strike
        && a.press == b.press && a.glide == b.glide && a.slide == b.slide && a.released == b.released
        && a.lift == b.lift && a.releaseAgeMs == b.releaseAgeMs && a.attack == b.attack;
}

/** Returns true when a field is different. It cannot fail. */
inline bool operator!=(const PianoNoteFeedback& a, const PianoNoteFeedback& b) noexcept
{
    return !(a == b);
}

/** The playing surface of the editor footer and of the browser audition strip. */
enum class PianoView
{
    Keytracking,  // the C-2 to C8 piano on the Keytracking curve axis
    SeaboardBlock // 25 keywaves and two glide ribbons
};

/**
 * The Seaboard Block shows 25 notes. The first note starts at C2 (48) and
 * moves by one octave. The lowest range starts at C-2 and the highest range
 * ends at C8. Any thread can read the values. They cannot fail.
 */
inline constexpr int seaboardNoteCount { 25 };
inline constexpr int seaboardDefaultFirstNote { 48 };
inline constexpr int seaboardLowestFirstNote { pianoLowestNote };
inline constexpr int seaboardHighestFirstNote { pianoHighestNote - seaboardNoteCount + 1 };

/**
 * The shared view state of the two playing surfaces of one editor window.
 * The editor owns the view and the first note. The keyboard model gives the
 * ID, the label, the bend range, readiness, and the status of one location.
 * No field is preset data. Plain data. Any thread can make or copy it. It
 * cannot fail.
 */
struct MpePianoModel
{
    PianoView view { PianoView::Keytracking };
    int firstNote { seaboardDefaultFirstNote }; // first Seaboard Block note, a multiple of 12 from 0 to 96
    PianoKeyboardModel keyboard;
    bool reducedMotion { false }; // fixed marks replace the Strike flash and the Lift fade
};

/**
 * The shared view state of one editor window, and the action of the view
 * selector and the octave buttons. Reduced motion comes from the system
 * setting of the window. Plain data. Any thread can make or copy it.
 */
struct PianoViewAction
{
    PianoView view { PianoView::Keytracking };
    int firstNote { seaboardDefaultFirstNote };
    bool reducedMotion { false };
};

/** Receives each view or octave change. The receiver sends the new model to both surfaces. */
using PianoViewCallback = std::function<void(const PianoViewAction&)>;

/** Limits a first note to the Seaboard Block range on an octave step. Any thread can call it. It cannot fail. */
constexpr int clampSeaboardFirstNote(int note) noexcept
{
    const auto octave = (note < 0 ? note - 11 : note) / 12 * 12;
    return octave < seaboardLowestFirstNote ? seaboardLowestFirstNote
         : octave > seaboardHighestFirstNote ? seaboardHighestFirstNote
                                            : octave;
}
} // namespace solstice::ui
