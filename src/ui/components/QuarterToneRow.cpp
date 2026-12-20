#include "components/QuarterToneRow.h"

#include "components/Announcement.h"
#include "components/PianoKeyboard.h"

#include <algorithm>
#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int midiMax { 127 };
constexpr int centreSlide { 64 };
constexpr int notesPerOctave { 12 };

juce::int64 eventNowMs()
{
    return juce::Time::currentTimeMillis();
}

float fraction(int value)
{
    return juce::jlimit(0.0f, 1.0f, static_cast<float>(value) / static_cast<float>(midiMax));
}
} // namespace

juce::String QuarterToneRow::caption()
{
    return juce::String(juce::CharPointer_UTF8("+50\xc2\xa2"));
}

QuarterToneRow::QuarterToneRow()
{
    setWantsKeyboardFocus(true);
    // A click keeps the focus where it is, so a held note on the instrument beside the row continues.
    setMouseClickGrabsKeyboardFocus(false);
    getProperties().set(property::ownFocusCue, true);
    tracker_.setCallback([this](const PianoGestureAction& action)
    {
        if (callback_)
            callback_(action);
    });
}

QuarterToneRow::~QuarterToneRow() = default;

void QuarterToneRow::setModel(QuarterToneRowModel model)
{
    const auto sameNotes = std::equal(model.cells.begin(), model.cells.end(), model_.cells.begin(), model_.cells.end(),
                                      [](const QuarterToneCell& a, const QuarterToneCell& b) { return a.note == b.note; });
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);
    // The notes under the fingers change, so each note ends before the new range.
    if (!acceptsInput() || !sameNotes)
    {
        hovered_ = -1;
        releaseGestures();
    }
    if (model_.cells.empty())
        selected_ = -1;
    else if (cellIndex(selected_) < 0)
        selected_ = model_.cells[model_.cells.size() / 2].note;
    repaint();
}

void QuarterToneRow::setGestureCallback(PianoGestureCallback callback)
{
    callback_ = std::move(callback);
}

void QuarterToneRow::setRampClock(std::function<double()> clock)
{
    tracker_.setRampClock(std::move(clock));
}

void QuarterToneRow::setSpaceKeyState(std::function<bool()> isSpaceDown)
{
    isSpaceDown_ = std::move(isSpaceDown);
}

void QuarterToneRow::advancePressRamp()
{
    tracker_.advancePressRamp();
}

void QuarterToneRow::releaseGestures()
{
    repaint();
    tracker_.releaseAll();
}

void QuarterToneRow::setFeedback(std::vector<PianoNoteFeedback> feedback)
{
    if (feedback == feedback_)
        return;
    feedback_ = std::move(feedback);
    repaint();
}

bool QuarterToneRow::acceptsInput() const noexcept
{
    return model_.enabled && !model_.cells.empty();
}

bool QuarterToneRow::isFeedbackVisible(const PianoNoteFeedback& note) const noexcept
{
    return note.quarterTone && cellIndex(note.note) >= 0 && (!note.released || note.releaseAgeMs < pianoLiftDisplayMs);
}

int QuarterToneRow::cellIndex(int note) const noexcept
{
    for (std::size_t index = 0; index < model_.cells.size(); ++index)
        if (model_.cells[index].note == note)
            return static_cast<int>(index);
    return -1;
}

void QuarterToneRow::setSelectedNote(int note)
{
    if (model_.cells.empty())
        return;
    const auto next = juce::jlimit(model_.cells.front().note, model_.cells.back().note, note);
    if (next == selected_ || cellIndex(next) < 0)
        return;
    selected_ = next;
    repaint();
    announceStateChange(*this);
}

int QuarterToneRow::noteAt(juce::Point<float> position) const
{
    for (const auto& cell : model_.cells)
        if (cell.bounds.contains(position))
            return cell.note;
    return -1;
}

juce::Rectangle<float> QuarterToneRow::cellBounds(int note) const
{
    const auto index = cellIndex(note);
    return index < 0 ? juce::Rectangle<float>() : model_.cells[static_cast<std::size_t>(index)].bounds;
}

juce::String QuarterToneRow::announcement() const
{
    if (selected_ < 0)
        return model_.label;
    auto text = PianoKeyboard::noteName(selected_) + " +50 cents, note " + juce::String(selected_);
    for (const auto& entry : feedback_)
        if (entry.note == selected_ && isFeedbackVisible(entry))
        {
            text << ". Channel " << juce::String(entry.voice) << ": ";
            if (entry.released)
                text << "lift " << juce::String(entry.lift);
            else
                text << "strike " << juce::String(entry.strike) << ", press " << juce::String(entry.press);
        }
    return text;
}

void QuarterToneRow::startGesture(int pointer, int note, juce::Point<float> position, juce::int64 time, float pressure)
{
    const auto cell = cellBounds(note);
    PianoGestureAction action;
    action.id = model_.id;
    action.pointer = pointer;
    action.note = note;
    action.quarterTone = true;
    action.slide = pointer == pianoSpacePointer || cell.getHeight() <= 0.0f
        ? centreSlide
        : juce::jlimit(0, midiMax, juce::roundToInt((cell.getBottom() - position.y) / cell.getHeight() * midiMax));
    repaint();
    tracker_.start(action, { position, time, pressure, std::nullopt }, model_.semitoneWidth);
}

void QuarterToneRow::endSpaceGesture()
{
    if (tracker_.find(pianoSpacePointer) == nullptr)
        return;
    repaint();
    tracker_.end(pianoSpacePointer, {}, eventNowMs());
}

void QuarterToneRow::paint(juce::Graphics& graphics)
{
    using namespace tokens::colour;
    for (const auto& cell : model_.cells)
    {
        const auto lit = isNoteDown(cell.note);
        const auto fill = !model_.enabled ? activeTrack
                        : lit             ? information
                        : cell.note == hovered_ ? tokens::colour::caption
                                                : raisedControl;
        const auto key = cell.bounds.withTrimmedRight(tokens::size::hairline);
        graphics.setColour(colour(fill));
        graphics.fillRoundedRectangle(key, tokens::size::controlRadius);
    }

    for (const auto& entry : feedback_)
    {
        if (!isFeedbackVisible(entry))
            continue;
        const auto key = cellBounds(entry.note).withTrimmedRight(tokens::size::hairline);
        if (entry.released)
        {
            const auto width = juce::jmax(tokens::size::indicatorWidth, key.getWidth() * fraction(entry.lift));
            graphics.setColour(colour(dimensionColour(MpeDimension::Lift)));
            graphics.fillRect(juce::Rectangle<float>(width, tokens::size::trackWidth)
                                  .withCentre({ key.getCentreX(), key.getBottom() - tokens::size::trackWidth * 0.5f }));
            continue;
        }
        graphics.setColour(colour(dimensionColour(MpeDimension::Press)));
        graphics.fillRect(key.withTrimmedTop(key.getHeight() * (1.0f - fraction(entry.press))));
        const auto width = juce::jmax(tokens::size::indicatorWidth, key.getWidth() * fraction(entry.strike));
        graphics.setColour(colour(dimensionColour(MpeDimension::Strike)));
        graphics.fillRect(juce::Rectangle<float>(key.getCentreX() - width * 0.5f, key.getY(), width, tokens::size::trackWidth));
    }

    if (!model_.captionBounds.isEmpty())
    {
        const auto text = caption();
        const auto badgeWidth = juce::jmin(model_.captionBounds.getWidth(),
                                           textWidth(text, tokens::type::status) + static_cast<float>(tokens::space::sm));
        const auto badge = model_.captionBounds.withSizeKeepingCentre(
            badgeWidth, juce::jmin(model_.captionBounds.getHeight(), static_cast<float>(tokens::type::status.lineHeight)));
        graphics.setColour(colour(controlWell));
        graphics.fillRoundedRectangle(badge, tokens::size::controlRadius);
        drawText(graphics, text, badge.getSmallestIntegerContainer(), tokens::type::status,
                 colour(model_.enabled ? secondaryInk : disabledInk), juce::Justification::centred);
    }

    if (hasKeyboardFocus(false) && model_.enabled && selected_ >= 0)
        drawFocusRing(graphics, cellBounds(selected_).reduced(tokens::size::hairline), false);
}

void QuarterToneRow::mouseMove(const juce::MouseEvent& event)
{
    const auto next = acceptsInput() ? noteAt(event.position) : -1;
    if (next != hovered_)
    {
        hovered_ = next;
        repaint();
    }
}

void QuarterToneRow::mouseExit(const juce::MouseEvent&)
{
    hovered_ = -1;
    repaint();
}

void QuarterToneRow::mouseDown(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    if (tracker_.find(pointer) != nullptr)
        return;
    const auto note = noteAt(event.position);
    if (note < 0)
        return;
    setSelectedNote(note);
    if (acceptsInput())
        startGesture(pointer, note, event.position, event.eventTime.toMilliseconds(), event.pressure);
}

void QuarterToneRow::mouseDrag(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    const auto* state = tracker_.find(pointer);
    if (state == nullptr)
        return;
    const auto cell = cellBounds(state->note);
    PianoGestureTracker::Position next { state->glide, state->slide };
    const auto bend = juce::jmax(0.0, model_.bendRange);
    if (model_.semitoneWidth > 0.0f)
        next.glide = juce::jlimit(-bend, bend,
                                  static_cast<double>((event.position.x - tracker_.origin(pointer).x) / model_.semitoneWidth));
    if (cell.getHeight() > 0.0f)
        next.slide = juce::jlimit(0, midiMax, juce::roundToInt((cell.getBottom() - event.position.y) / cell.getHeight() * midiMax));
    tracker_.move(pointer, { event.position, event.eventTime.toMilliseconds(), event.pressure, std::nullopt }, next);
}

void QuarterToneRow::mouseUp(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    if (tracker_.find(pointer) == nullptr)
        return;
    repaint();
    tracker_.end(pointer, event.position, event.eventTime.toMilliseconds());
}

bool QuarterToneRow::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (selected_ < 0)
        return false;
    auto next = selected_;
    if (code == juce::KeyPress::leftKey)
        --next;
    else if (code == juce::KeyPress::rightKey)
        ++next;
    else if (code == juce::KeyPress::upKey)
        next += notesPerOctave;
    else if (code == juce::KeyPress::downKey)
        next -= notesPerOctave;
    else if (code == juce::KeyPress::escapeKey)
    {
        releaseGestures();
        return true;
    }
    else if (code == juce::KeyPress::spaceKey)
    {
        // Key repeat sends more Space presses while the key is down. Only the first press starts a gesture.
        if (tracker_.find(pianoSpacePointer) == nullptr && acceptsInput())
            startGesture(pianoSpacePointer, selected_, cellBounds(selected_).getCentre(), eventNowMs(), 0.0f);
        return true;
    }
    else
        return false;

    endSpaceGesture();
    setSelectedNote(next);
    return true;
}

bool QuarterToneRow::keyStateChanged(bool)
{
    if (tracker_.find(pianoSpacePointer) == nullptr)
        return false;
    const auto spaceDown = isSpaceDown_ ? isSpaceDown_() : juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey);
    if (!spaceDown)
        endSpaceGesture();
    return false;
}

void QuarterToneRow::focusGained(FocusChangeType)
{
    repaint();
}

void QuarterToneRow::focusLost(FocusChangeType)
{
    endSpaceGesture();
    repaint();
}

void QuarterToneRow::visibilityChanged()
{
    if (!isVisible())
        releaseGestures();
}

void QuarterToneRow::enablementChanged()
{
    if (!isEnabled())
        releaseGestures();
}

juce::String QuarterToneRow::getTooltip()
{
    return hovered_ >= 0 ? PianoKeyboard::noteName(hovered_) + " +50 cents" : model_.label;
}

std::unique_ptr<juce::AccessibilityHandler> QuarterToneRow::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}
} // namespace solstice::ui
