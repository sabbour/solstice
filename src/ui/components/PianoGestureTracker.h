#pragma once

#include "components/PianoGesture.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

namespace solstice::ui
{
/**
 * The Press, Lift, and release state of the gestures on one playing surface.
 * PianoKeyboard and SeaboardSurface share it, so both surfaces give the same
 * values for the same motion. The surface converts each position to Glide and
 * Slide. The tracker keeps the note, the origin, and the unit of each gesture
 * from Start to End and sends each action to its callback.
 *
 * Press uses the valid JUCE pressure first. Without pressure, it uses the
 * contact area as a fraction of the maximum area. A missing area sample keeps
 * the last value. Without either measurement, Press increases from 0 to 127
 * over 250 ms of hold time on the ramp clock and never goes down. Lift is the
 * pointer speed over the last 80 ms: 0 to 4 units each second give 0 to 127.
 * A cancel ends with Lift 0. The Space gesture ends with Lift 64.
 *
 * The surface owns it. Construct, use, and destroy it on the JUCE message
 * thread. Each End removes its gesture before the callback, so a callback
 * that changes the surface cannot end the same gesture twice. Destruction
 * sends no action. Allocation can throw an exception. Other operations cannot
 * fail.
 */
class PianoGestureTracker final : private juce::Timer
{
public:
    /** One gesture position after the conversion of the surface. */
    struct Position
    {
        double glide { 0.0 };
        int slide { 64 };
    };

    /** One pointer sample. An empty area means that the device gave no contact area. */
    struct Sample
    {
        juce::Point<float> position;
        juce::int64 time { 0 }; // event time in ms
        float pressure { 0.0f }; // JUCE pressure. A value outside (0, 1) is not valid.
        std::optional<float> area; // contact area from 0 to 1
    };

    PianoGestureTracker() = default;
    ~PianoGestureTracker() override;

    /** Sets the one callback for all actions. An empty callback drops each action. */
    void setCallback(PianoGestureCallback callback);
    /** Sets the millisecond clock of the Press ramp. An empty function selects the JUCE high-resolution counter. */
    void setRampClock(std::function<double()> clock);

    /**
     * Starts a gesture and sends Start. The action gives the ID, pointer,
     * note, Glide, and Slide. The tracker sets Strike and Press from the
     * sample. The unit is the width of one semitone of Lift speed. A pointer
     * with an active gesture starts nothing and returns false.
     */
    bool start(PianoGestureAction action, const Sample& sample, float unit);
    /**
     * Updates a gesture. It sends Update only when Press, Glide, or Slide
     * changed. A pointer without a gesture does nothing and returns false.
     */
    bool move(int pointer, const Sample& sample, Position position);
    /**
     * Ends a gesture and sends End. A cancel sends Lift 0. A pointer without a
     * gesture does nothing and returns false.
     */
    bool end(int pointer, juce::Point<float> position, juce::int64 time, bool cancel = false);
    /** Ends each gesture with End and stops the ramp clock. */
    void releaseAll();
    /** Sends an Update for each gesture whose ramp Press increased. A test can call it to step the timer. */
    void advancePressRamp();

    /** Returns the gesture state of a pointer, or nullptr. The pointer is valid until the next change. */
    const PianoGestureAction* find(int pointer) const noexcept;
    /** Returns the start position of a pointer gesture. A pointer without a gesture gives the origin. */
    juce::Point<float> origin(int pointer) const noexcept;
    /** Returns the count of active gestures. */
    int count() const noexcept { return static_cast<int>(gestures_.size()); }
    /** Returns true while a gesture holds the note. */
    bool isNoteDown(int note) const noexcept;
    /** Returns the pointers of the active gestures in start order. */
    std::vector<int> pointers() const;

private:
    enum class PressSource
    {
        Pressure,
        Area,
        Ramp
    };

    struct HistorySample
    {
        juce::int64 time;
        juce::Point<float> position;
    };

    struct Gesture
    {
        PianoGestureAction state;
        juce::Point<float> origin;
        float unit { 0.0f };
        double rampStart { 0.0 };
        PressSource source { PressSource::Ramp };
        std::vector<HistorySample> history;
    };

    Gesture* findGesture(int pointer) noexcept;
    double rampNow() const;
    int rampPress(const Gesture& gesture) const;
    bool isRamping() const noexcept;
    void startRampTimer();
    int liftFor(const Gesture& gesture) const;
    void send(const PianoGestureAction& action);
    void timerCallback() override;

    PianoGestureCallback callback_;
    std::function<double()> rampClock_;
    std::vector<Gesture> gestures_;
};
} // namespace solstice::ui
