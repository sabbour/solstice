#include "components/PianoGestureTracker.h"

#include <algorithm>

namespace solstice::ui
{
namespace
{
constexpr int midiMax { 127 };
constexpr int defaultStrike { 100 };
constexpr int spaceLift { 64 };
constexpr double pressRampMs { 250.0 };
constexpr juce::int64 liftWindowMs { 80 };
constexpr double liftMaxUnitsPerSecond { 4.0 };
constexpr int rampTickMs { 16 };

int toMidi(double fraction, int low)
{
    return juce::jlimit(low, midiMax, juce::roundToInt(fraction * midiMax));
}

bool pressureValid(float pressure)
{
    // The same test as juce::MouseEvent::isPressureValid. A mouse reports 0.
    return pressure > 0.0f && pressure < 1.0f;
}

int areaPress(float area)
{
    return toMidi(juce::jlimit(0.0, 1.0, static_cast<double>(area)), 0);
}

// The newest sample at or before the window start stays, so the window has its first position.
template <typename History>
std::size_t windowFirst(const History& history, juce::int64 windowStart)
{
    std::size_t first = 0;
    for (std::size_t index = 0; index < history.size(); ++index)
        if (history[index].time <= windowStart)
            first = index;
    return first;
}
} // namespace

PianoGestureTracker::~PianoGestureTracker()
{
    stopTimer();
}

void PianoGestureTracker::setCallback(PianoGestureCallback callback)
{
    callback_ = std::move(callback);
}

void PianoGestureTracker::setRampClock(std::function<double()> clock)
{
    rampClock_ = std::move(clock);
}

bool PianoGestureTracker::start(PianoGestureAction action, const Sample& sample, float unit)
{
    if (findGesture(action.pointer) != nullptr)
        return false;

    Gesture gesture;
    gesture.origin = sample.position;
    gesture.unit = unit;
    gesture.rampStart = rampNow();
    gesture.source = pressureValid(sample.pressure) ? PressSource::Pressure
                   : sample.area.has_value()       ? PressSource::Area
                                                    : PressSource::Ramp;
    gesture.history.push_back({ sample.time, sample.position });

    action.phase = PianoGesturePhase::Start;
    action.strike = gesture.source == PressSource::Pressure ? toMidi(sample.pressure, 1) : defaultStrike;
    action.press = gesture.source == PressSource::Pressure ? toMidi(sample.pressure, 0)
                 : gesture.source == PressSource::Area     ? areaPress(*sample.area)
                                                          : 0;
    gesture.state = action;
    gestures_.push_back(std::move(gesture));
    startRampTimer();
    send(action);
    return true;
}

bool PianoGestureTracker::move(int pointer, const Sample& sample, Position position)
{
    auto* gesture = findGesture(pointer);
    if (gesture == nullptr)
        return false;

    auto& history = gesture->history;
    history.push_back({ sample.time, sample.position });
    history.erase(history.begin(),
                  history.begin() + static_cast<std::ptrdiff_t>(windowFirst(history, sample.time - liftWindowMs)));

    auto next = gesture->state;
    next.phase = PianoGesturePhase::Update;
    next.glide = position.glide;
    next.slide = position.slide;
    if (gesture->source == PressSource::Pressure && pressureValid(sample.pressure))
        next.press = toMidi(sample.pressure, 0);
    else if (gesture->source == PressSource::Area && sample.area.has_value())
        next.press = areaPress(*sample.area);
    else if (gesture->source == PressSource::Ramp)
        next.press = rampPress(*gesture);

    const auto& last = gesture->state;
    if (next.glide == last.glide && next.slide == last.slide && next.press == last.press)
        return true;

    gesture->state = next;
    startRampTimer();
    send(next);
    return true;
}

bool PianoGestureTracker::end(int pointer, juce::Point<float> position, juce::int64 time, bool cancel)
{
    const auto found = std::find_if(gestures_.begin(), gestures_.end(),
                                    [pointer](const Gesture& gesture) { return gesture.state.pointer == pointer; });
    if (found == gestures_.end())
        return false;

    auto gesture = std::move(*found);
    gestures_.erase(found);
    gesture.history.push_back({ time, position });

    auto action = gesture.state;
    action.phase = PianoGesturePhase::End;
    action.lift = cancel ? 0 : pointer == pianoSpacePointer ? spaceLift : liftFor(gesture);

    if (!isRamping())
        stopTimer();
    send(action);
    return true;
}

void PianoGestureTracker::releaseAll()
{
    // The callback can change the surface, so the list leaves the tracker before the first End goes out.
    auto ending = std::move(gestures_);
    gestures_.clear();
    stopTimer();

    const auto now = juce::Time::currentTimeMillis();
    for (auto& gesture : ending)
    {
        auto action = gesture.state;
        action.phase = PianoGesturePhase::End;
        if (action.pointer != pianoSpacePointer && !gesture.history.empty())
        {
            const auto last = gesture.history.back();
            gesture.history.push_back({ juce::jmax(last.time, now), last.position });
        }
        action.lift = action.pointer == pianoSpacePointer ? spaceLift : liftFor(gesture);
        send(action);
    }
}

void PianoGestureTracker::advancePressRamp()
{
    // Press increases over the hold time also when the pointer does not move.
    std::vector<PianoGestureAction> actions;
    for (auto& gesture : gestures_)
    {
        if (gesture.source != PressSource::Ramp || gesture.state.press >= midiMax)
            continue;

        const auto press = rampPress(gesture);
        if (press == gesture.state.press)
            continue;

        gesture.state.press = press;
        gesture.state.phase = PianoGesturePhase::Update;
        actions.push_back(gesture.state);
    }

    if (!isRamping())
        stopTimer();

    // The callback can end gestures, so the actions are copies that go out after the loop.
    for (const auto& action : actions)
        send(action);
}

const PianoGestureAction* PianoGestureTracker::find(int pointer) const noexcept
{
    const auto found = std::find_if(gestures_.begin(), gestures_.end(),
                                    [pointer](const Gesture& gesture) { return gesture.state.pointer == pointer; });
    return found == gestures_.end() ? nullptr : &found->state;
}

juce::Point<float> PianoGestureTracker::origin(int pointer) const noexcept
{
    const auto found = std::find_if(gestures_.begin(), gestures_.end(),
                                    [pointer](const Gesture& gesture) { return gesture.state.pointer == pointer; });
    return found == gestures_.end() ? juce::Point<float>() : found->origin;
}

bool PianoGestureTracker::isNoteDown(int note) const noexcept
{
    return std::any_of(gestures_.begin(), gestures_.end(),
                       [note](const Gesture& gesture) { return gesture.state.note == note; });
}

std::vector<int> PianoGestureTracker::pointers() const
{
    std::vector<int> result;
    for (const auto& gesture : gestures_)
        result.push_back(gesture.state.pointer);
    return result;
}

PianoGestureTracker::Gesture* PianoGestureTracker::findGesture(int pointer) noexcept
{
    const auto found = std::find_if(gestures_.begin(), gestures_.end(),
                                    [pointer](const Gesture& gesture) { return gesture.state.pointer == pointer; });
    return found == gestures_.end() ? nullptr : &*found;
}

double PianoGestureTracker::rampNow() const
{
    return rampClock_ ? rampClock_() : juce::Time::getMillisecondCounterHiRes();
}

int PianoGestureTracker::rampPress(const Gesture& gesture) const
{
    // A clock step back must not lower Press, so the ramp keeps its highest value.
    return juce::jmax(gesture.state.press, toMidi((rampNow() - gesture.rampStart) / pressRampMs, 0));
}

bool PianoGestureTracker::isRamping() const noexcept
{
    return std::any_of(gestures_.begin(), gestures_.end(), [](const Gesture& gesture)
                       { return gesture.source == PressSource::Ramp && gesture.state.press < midiMax; });
}

void PianoGestureTracker::startRampTimer()
{
    if (isRamping() && !isTimerRunning())
        startTimer(rampTickMs);
}

int PianoGestureTracker::liftFor(const Gesture& gesture) const
{
    const auto& history = gesture.history;
    if (history.size() < 2 || gesture.unit <= 0.0f)
        return 0;

    // The pointer stays at a sample until the next sample, so the window starts at the last sample before it.
    const auto first = windowFirst(history, history.back().time - liftWindowMs);
    auto distance = 0.0f;
    for (auto index = first + 1; index < history.size(); ++index)
        distance += history[index - 1].position.getDistanceFrom(history[index].position);

    const auto unitsPerSecond = static_cast<double>(distance / gesture.unit) * 1000.0 / static_cast<double>(liftWindowMs);
    return toMidi(unitsPerSecond / liftMaxUnitsPerSecond, 0);
}

void PianoGestureTracker::send(const PianoGestureAction& action)
{
    if (callback_)
        callback_(action);
}

void PianoGestureTracker::timerCallback()
{
    advancePressRamp();
}
} // namespace solstice::ui
