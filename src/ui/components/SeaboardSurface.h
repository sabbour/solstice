#pragma once

#include "components/PianoGestureTracker.h"
#include "theme/SolsticeTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace solstice::ui
{
/** The page-owned key appearance. Plain value, safe to copy on any thread. It cannot fail. */
enum class SeaboardAppearance { Dark, Contrast };

/**
 * The Seaboard Block playing surface: 25 keywave cells between two glide
 * ribbons. The surface plays no audio and opens no MIDI device. It consumes
 * an MpePianoModel and the feedback notes, and it sends PianoGestureAction
 * values to its callback.
 *
 * Input. Each finger, pen, mouse, and the Space key makes a separate
 * gesture, so a chord can play and bend one note at a time:
 * - A touch on a keywave or a ribbon starts the note of its cell. The cells
 *   have equal widths. At a cell boundary the higher note wins.
 * - Glide is the horizontal distance from the start point. One cell width is
 *   one semitone, within the bend range of the model. A move across a ridge
 *   or into a ribbon keeps the note. Outside the surface, the gesture
 *   continues at the nearest edge.
 * - Slide is the height in the keywave field: 0 at the bottom and 127 at the
 *   top. The lower ribbon gives 0 and the upper ribbon gives 127.
 * - Strike, Press, and Lift come from PianoGestureTracker. One cell width is
 *   the Lift unit. The contact area function gives Press when the pointer
 *   has no pressure.
 * - Left and Right select the adjacent note. Up and Down move the selection
 *   by one octave in the visible range. Space plays the selected note with
 *   Strike 100, Glide 0, and Slide 64 and ends with Lift 64. Escape ends
 *   each local gesture.
 *
 * Display. The surface has no fill. The SEABOARD page draws the body art
 * with the keywaves, the ridges, and the light lines under it, with the
 * centres of the surface cells. The surface draws only the marks. Each held
 * feedback note shows a Press circle that grows with pressure, a Slide light
 * with a vertical trail, and a Glide line with a tick on both ribbons. Each
 * mark has a soft glow in its hue. A Strike shows a soft bloom that grows and
 * fades out over seaboardStrikeFadeMs, brighter for a harder strike. A
 * release shows a Lift ripple that grows and fades out over
 * seaboardLiftFadeMs, larger for a faster release, while the Press circle
 * and the light of the note dissolve. The blooms and the ripples outlive the
 * feedback list, so a timer repaints the surface while one fades. With
 * reduced motion, a fixed Strike bar and a fixed Lift ring replace the bloom
 * and the ripple, and nothing animates. A note outside the range shows a
 * Glide arrow at the nearer edge. The selected note shows a focus ring
 * around its keywave and a focus dot in the lower ribbon only while the
 * surface shows the keyboard cue: after Tab moves the focus to it, or after
 * a surface key. A touch or a click hides the cue. The surface draws its own
 * cue, so the shell draws no focus ring around it. A surface that refuses
 * input shows the status at its centre. Each keywave with a non-zero keyCents
 * offset in the keyboard model shows its signed label, such as "−50¢", at the
 * top of the keywave field under all marks. The label is part of the keywave:
 * it is not a hit region or a focus stop. The announcement of the selected
 * keywave says the offset, such as "E3, minus 50 cents". A feedback note with quarterTone true
 * belongs to the +50 cent strip of the SEABOARD page, so the surface does not
 * show it.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A model that refuses input, a new first note, focus loss, a hidden
 * or disabled surface, and Escape end each gesture with End before the
 * change. A cancel ends one gesture with Lift 0. Destruction sends no action.
 * It cannot fail and writes no disk state.
 */
class SeaboardSurface final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    /** Construction cannot fail. */
    SeaboardSurface();
    /** Destruction sends no action. */
    ~SeaboardSurface() override;

    /**
     * Shows a model. The surface reads the keyboard model, the first note,
     * and reduced motion. It ignores the view. A new first note or a model
     * that refuses input ends each gesture first.
     */
    void setModel(const MpePianoModel& model);
    /** Changes the drawing on the message thread without ending gestures. It cannot fail. */
    void setAppearance(SeaboardAppearance appearance);
    /** Returns the current appearance on the message thread. It cannot fail. */
    SeaboardAppearance appearance() const noexcept { return appearance_; }
    /** Returns the last model. The reference is valid until the next setModel. */
    const MpePianoModel& model() const noexcept { return model_; }
    /** Sets the one callback for all gesture actions. An empty callback drops each action. */
    void setGestureCallback(PianoGestureCallback callback);
    /**
     * Sets the function that gives the contact area of a pointer from 0 to
     * 1, or no value. The surface calls it for each pointer sample on the
     * message thread. An empty function gives no area.
     */
    void setContactArea(std::function<std::optional<float>(int pointer)> area);
    /** Sets the millisecond clock of the Press ramp. Tests use it to control time. */
    void setRampClock(std::function<double()> clock);
    /** Sets the millisecond clock of the fading marks. The gallery and the tests use it to fix the time. */
    void setDisplayClock(std::function<double()> clock);
    /** Removes the faded marks and repaints the marks that still fade. The timer calls it. A test can call it. */
    void advanceFades();
    /** Returns the count of Strike blooms and Lift ripples that still fade. */
    int fadingMarks() const noexcept { return static_cast<int>(fades_.size()); }
    /** Sets the function that tells if Space is down. An empty function reads the desktop keyboard. */
    void setSpaceKeyState(std::function<bool()> isSpaceDown);
    /** Sends an Update for each gesture whose ramp Press increased. A test can call it to step the timer. */
    void advancePressRamp();
    /** Ends each gesture with End. */
    void releaseGestures();
    /** Ends the gesture of one pointer with Lift 0, for a touch cancel or a lost capture. */
    void cancelPointer(int pointer);

    /** Shows the feedback notes. A list equal to the last list requests no repaint. */
    void setFeedback(std::vector<PianoNoteFeedback> feedback);
    /** Returns the last feedback list. The reference is valid until the next setFeedback. */
    const std::vector<PianoNoteFeedback>& feedback() const noexcept { return feedback_; }
    /** Returns the count of feedback lists that changed the display. A test can read it to count repaints. */
    int feedbackRepaints() const noexcept { return feedbackRepaints_; }
    /** Returns the centre of the Slide light of a feedback note, or no value for a hidden note. */
    std::optional<juce::Point<float>> feedbackPosition(std::size_t index) const;

    /** Returns the first note of the visible range. */
    int firstNote() const noexcept { return model_.firstNote; }
    /** Returns the last note of the visible range. */
    int lastNote() const noexcept { return model_.firstNote + seaboardNoteCount - 1; }
    /** Returns the selected note. It is in the visible range. */
    int selectedNote() const noexcept { return selected_; }
    /** Selects a note. A note outside the visible range moves to the nearest end. */
    void setSelectedNote(int note);
    /** Returns true while a gesture holds the note. */
    bool isNoteDown(int note) const noexcept { return tracker_.isNoteDown(note); }
    /** Returns the count of active gestures. */
    int gestureCount() const noexcept { return tracker_.count(); }
    /** Returns the screen reader text: the range, the selected note, and its feedback values. */
    juce::String announcement() const;
    /** Returns true while the surface shows the keyboard cue on the selected note. It cannot fail. */
    bool showsFocusCue() const;

    /** Returns the note of a local point, or -1 outside the surface. */
    int noteAt(juce::Point<float> position) const;
    /** Returns the cell of a note across the field and both ribbons. A note outside the range gives an empty rectangle. */
    juce::Rectangle<float> cellBounds(int note) const;
    /** Returns the keywave field between the ribbons. */
    juce::Rectangle<float> fieldBounds() const;
    /** Returns the upper glide ribbon. */
    juce::Rectangle<float> upperRibbon() const;
    /** Returns the lower glide ribbon. */
    juce::Rectangle<float> lowerRibbon() const;

    /** Draws the marks, the keyboard cue, and the status. JUCE calls it on the message thread. */
    void paint(juce::Graphics&) override;
    /** Starts a gesture on the cell under the pointer. JUCE calls it on the message thread. */
    void mouseDown(const juce::MouseEvent&) override;
    /** Updates the gesture of the pointer. JUCE calls it on the message thread. */
    void mouseDrag(const juce::MouseEvent&) override;
    /** Ends the gesture of the pointer. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** Handles the arrow keys, Space, and Escape. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** Ends the Space gesture when Space goes up. JUCE calls it on the message thread. */
    bool keyStateChanged(bool isKeyDown) override;
    /** Shows the keyboard cue if Tab moved the focus. JUCE calls it on the message thread. */
    void focusGained(FocusChangeType) override;
    /** Ends each gesture and hides the keyboard cue. JUCE calls it on the message thread. */
    void focusLost(FocusChangeType) override;
    /** Ends each gesture and each fade when the surface becomes hidden. JUCE calls it on the message thread. */
    void visibilityChanged() override;
    /** Ends each gesture when the surface becomes disabled. JUCE calls it on the message thread. */
    void enablementChanged() override;
    /** Returns the status or the label. JUCE calls it on the message thread. */
    juce::String getTooltip() override;
    /** JUCE calls this method on the message thread. The handler reads the announcement. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    // A Strike bloom or a Lift ripple. The position is a fraction of the surface size, so a new scale keeps it.
    struct Fade
    {
        bool lift { false };
        juce::Point<float> position;
        float strength { 0.0f }; // Strike: the bloom opacity. Lift: the fraction of the largest ripple.
        float press { 0.0f };    // Lift: the Press circle diameter at the release
        double startMs { 0.0 };
    };

    struct Lane
    {
        int index { 0 };
        int count { 0 };
    };

    bool acceptsInput() const noexcept;
    bool isVisibleFeedback(const PianoNoteFeedback& note) const noexcept;
    Lane laneOf(std::size_t index) const;
    float cellWidth() const;
    float centreOf(double note) const;
    juce::Point<float> clampToSurface(juce::Point<float> position) const;
    int slideAt(float y) const;
    PianoGestureTracker::Sample sampleOf(const juce::MouseEvent& event) const;
    void endSpaceGesture();
    void timerCallback() override;
    double displayNow() const;
    void startFades(const std::vector<PianoNoteFeedback>& previous);
    float pressDiameter(int press) const;
    void drawFeedback(juce::Graphics& graphics, std::size_t index) const;
    void drawFade(juce::Graphics& graphics, const Fade& fade, double now) const;

    MpePianoModel model_;
    SeaboardAppearance appearance_ { SeaboardAppearance::Dark };
    PianoGestureCallback callback_;
    std::function<std::optional<float>(int)> contactArea_;
    std::function<bool()> isSpaceDown_;
    std::function<double()> displayClock_;
    PianoGestureTracker tracker_;
    std::vector<PianoNoteFeedback> feedback_;
    std::vector<Fade> fades_;
    int selected_ { 60 };
    bool keyboardCue_ { false };
    int feedbackRepaints_ { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SeaboardSurface)
};
} // namespace solstice::ui
