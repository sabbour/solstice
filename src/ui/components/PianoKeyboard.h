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
    bool enabled { true };
    bool readOnly { false };
    bool compact { false };
};

/** Kind of a NoteEvent. */
enum class NoteAction
{
    NoteOn,
    NoteOff
};

/**
 * One key press or release from a PianoKeyboard. The keyboard sends it on the
 * JUCE message thread. The event is a copy. The receiver can keep it.
 */
struct NoteEvent
{
    juce::String id;
    NoteAction action { NoteAction::NoteOn };
    int note { 0 };
};

/** Receives each event from a PianoKeyboard. */
using NoteEventCallback = std::function<void(const NoteEvent&)>;

/**
 * Piano keyboard from C-2 to C8 with 71 white keys. The keys fill the
 * component width. A bar above the keys shows the keytracking range. White
 * keys outside the range are darker. A label under each C names its octave.
 * A compact keyboard has shorter keys and no labels. The keyboard plays no
 * audio and opens no MIDI device.
 *
 * Input:
 * - A mouse press on a key selects it and sends NoteOn. A drag to another key
 *   sends NoteOff for the old key and NoteOn for the new key. The release sends NoteOff.
 *   A second pointer has no effect while the first pointer holds a key.
 * - Left and Right move the selected key by one note. Up and Down move it by one octave.
 * - Space sends NoteOn for the selected key. The Space release sends NoteOff.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled or read-only model sends no NoteOn. If the model refuses
 * input or the keyboard loses focus, the keyboard sends NoteOff for each key
 * that is down. An arrow key sends NoteOff for the Space key note before it
 * moves the selection. Destruction sends no event. It cannot fail and writes
 * no disk state.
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

    /** Construction cannot fail. */
    PianoKeyboard();

    /** Shows a model. If the model refuses input, the keyboard releases each key that is down. */
    void setModel(PianoKeyboardModel model);
    /** Returns the last model. The reference is valid until the next setModel. */
    const PianoKeyboardModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(NoteEventCallback callback);

    /** Returns the selected note. The first selected note is C3 (60). */
    int selectedNote() const noexcept { return selected_; }
    /** Selects a note. A note outside 0 to 120 moves to the nearest end. */
    void setSelectedNote(int note);
    /** Returns true while the mouse or Space holds a note down. */
    bool isNoteDown(int note) const noexcept { return note >= 0 && (note == mouseNote_ || note == keyNote_); }
    /** Returns the text that screen readers read, for example "C3, note 60". */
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
    /** Presses the key under the mouse. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Moves the press to the key under the mouse. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Releases the key of the mouse. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow and Space keys. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Releases the Space note when Space goes up. JUCE calls it on the message thread. */
    bool keyStateChanged(bool isKeyDown) override;
    /** Releases each key that is down. JUCE calls it on the message thread. */
    void focusLost(FocusChangeType) override;
    /** Returns the name of the hovered key, or the label. JUCE calls it on the message thread. */
    juce::String getTooltip() override;
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool acceptsInput() const noexcept;
    bool isHighlighted(int note) const;
    juce::Rectangle<float> keysArea() const;
    void press(int& slot, int note);
    void release(int& slot);
    void releaseAll();
    void send(NoteAction action, int note);
    void drawKey(juce::Graphics& graphics, int note) const;

    PianoKeyboardModel model_;
    NoteEventCallback callback_;
    int selected_ { 60 };
    int hovered_ { -1 };
    bool mouseActive_ { false };
    int mouseSource_ { -1 };
    int mouseNote_ { -1 };
    int keyNote_ { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoKeyboard)
};
} // namespace solstice::ui
