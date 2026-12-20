#include "components/PianoKeyboard.h"

#include "components/Announcement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace solstice::ui
{
namespace
{
constexpr int notesPerOctave { 12 };
constexpr int whiteKeysPerOctave { 7 };
// The ROLI names put C3 at note 60, so octave numbers start at -2.
constexpr int firstOctave { -2 };

// Black keys are narrower and shorter than white keys, so the lower part of each white key stays free to press.
constexpr float blackWidthRatio { 0.6f };
constexpr float blackHeightRatio { 0.62f };

// Position of each pitch class among the seven white keys of an octave. Black keys use their lower white neighbour.
constexpr std::array<int, notesPerOctave> whiteOrder { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
constexpr std::array<int, whiteKeysPerOctave> whiteNotes { 0, 2, 4, 5, 7, 9, 11 };

// Centre of each black key from the white key boundary under it, in white key widths. A real
// piano spreads the black keys of each group apart: C# and F# sit left, D# and A# sit right.
constexpr std::array<float, notesPerOctave> blackOffsets { 0.0f, -0.1f, 0.0f, 0.1f, 0.0f, 0.0f,
                                                           -0.12f, 0.0f, 0.0f, 0.0f, 0.12f, 0.0f };

const std::array<const char*, notesPerOctave> pitchNames { "C", "C#", "D", "D#", "E", "F",
                                                           "F#", "G", "G#", "A", "A#", "B" };

// Pointer mapping from the Phase 4 design.
constexpr int midiMax { 127 };
constexpr int centreSlide { 64 };

bool inRange(int note)
{
    return note >= pianoLowestNote && note <= pianoHighestNote;
}

int whiteIndex(int note)
{
    return note / notesPerOctave * whiteKeysPerOctave + whiteOrder[static_cast<std::size_t>(note % notesPerOctave)];
}

int keyHeight(bool compact)
{
    return compact ? tokens::size::compactPianoKeyHeight : tokens::size::pianoKeyHeight;
}

int toMidi(double fraction, int low)
{
    return juce::jlimit(low, midiMax, juce::roundToInt(fraction * midiMax));
}

int slideAt(juce::Rectangle<float> key, float y)
{
    if (key.getHeight() <= 0.0f)
        return centreSlide;

    return toMidi((key.getBottom() - y) / key.getHeight(), 0);
}

// JUCE event times use the wall clock. The Lift window compares samples from events, so it uses this clock too.
juce::int64 eventNowMs()
{
    return juce::Time::currentTimeMillis();
}

juce::int64 eventMs(const juce::MouseEvent& event)
{
    return event.eventTime.toMilliseconds();
}

juce::String inputName(PianoInput input)
{
    return input == PianoInput::Local ? "Piano" : "MIDI";
}
} // namespace

bool PianoKeyboard::isBlackKey(int note) noexcept
{
    const auto pitch = ((note % notesPerOctave) + notesPerOctave) % notesPerOctave;
    return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
}

juce::String PianoKeyboard::noteName(int note)
{
    const auto pitch = ((note % notesPerOctave) + notesPerOctave) % notesPerOctave;
    // Floor division keeps the octave right for negative notes.
    const auto octave = static_cast<int>(std::floor(static_cast<double>(note) / notesPerOctave)) + firstOctave;
    return juce::String(pitchNames[static_cast<std::size_t>(pitch)]) + juce::String(octave);
}

int PianoKeyboard::keyCentsOf(const std::array<int, 12>& keyCents, int note) noexcept
{
    return keyCents[static_cast<std::size_t>(((note % notesPerOctave) + notesPerOctave) % notesPerOctave)];
}

bool PianoKeyboard::hasKeyCents(const std::array<int, 12>& keyCents) noexcept
{
    return std::any_of(keyCents.begin(), keyCents.end(), [](int cents) { return cents != 0; });
}

juce::String PianoKeyboard::centsLabel(int cents)
{
    const auto sign = cents < 0 ? juce::String(juce::CharPointer_UTF8("\xe2\x88\x92")) : juce::String("+");
    return sign + juce::String(std::abs(cents)) + juce::String(juce::CharPointer_UTF8("\xc2\xa2"));
}

juce::String PianoKeyboard::centsSpoken(int cents)
{
    return juce::String(cents < 0 ? "minus " : "plus ") + juce::String(std::abs(cents)) + " cents";
}

PianoKeyboard::PianoKeyboard()
{
    setWantsKeyboardFocus(true);
    tracker_.setCallback([this](const PianoGestureAction& action)
    {
        if (callback_)
            callback_(action);
    });
    raised_.setGestureCallback([this](const PianoGestureAction& action)
    {
        if (callback_)
            callback_(action);
    });
    addChildComponent(raised_);
    setModel({});
}

PianoKeyboard::~PianoKeyboard() = default;

void PianoKeyboard::setModel(PianoKeyboardModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);

    if (!acceptsInput())
    {
        hovered_ = -1;
        releaseGestures();
    }

    updateRaisedRow();
    raised_.setVisible(model_.quarterTones);
    repaint();
}

int PianoKeyboard::raisedHeight() const noexcept
{
    if (!model_.quarterTones)
        return 0;
    // The label line sits over the cells, so the label covers no target.
    return tokens::type::status.lineHeight
         + (model_.compact ? tokens::size::compactQuarterToneRowHeight : tokens::size::quarterToneRowHeight)
         + tokens::space::xs;
}

int PianoKeyboard::tuningLabelHeight() const noexcept
{
    return hasKeyCents(model_.keyCents) ? tokens::type::caption.lineHeight : 0;
}

void PianoKeyboard::updateRaisedRow()
{
    const auto rowHeight = static_cast<float>(juce::jmax(0, raisedHeight() - tokens::space::xs));
    const auto labelHeight = static_cast<float>(model_.quarterTones ? tokens::type::status.lineHeight : 0);
    raised_.setBounds(0, 0, getWidth(), static_cast<int>(rowHeight));
    QuarterToneRowModel row;
    row.id = model_.id + ".quarterTones";
    row.label = model_.label + " +50 cents";
    row.enabled = model_.enabled;
    row.bendRange = model_.bendRange;
    const auto white = static_cast<float>(getWidth()) / static_cast<float>(whiteKeyCount);
    row.semitoneWidth = white * whiteKeysPerOctave / notesPerOctave;
    if (model_.quarterTones && getWidth() > 0)
    {
        // Each cell spans from the centre of its key to the centre of the next key, so it sits between the two pitches.
        for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        {
            const auto left = keyBounds(note).getCentreX();
            const auto right = note < pianoHighestNote ? keyBounds(note + 1).getCentreX() : static_cast<float>(getWidth());
            row.cells.push_back({ note, { left, labelHeight, right - left, rowHeight - labelHeight } });
        }
        row.captionBounds = { 0.0f, 0.0f, white * 2.0f, labelHeight };
    }
    raised_.setModel(std::move(row));
}

void PianoKeyboard::resized()
{
    updateRaisedRow();
}

void PianoKeyboard::setGestureCallback(PianoGestureCallback callback)
{
    callback_ = std::move(callback);
}

void PianoKeyboard::releaseGestures()
{
    repaint();
    tracker_.releaseAll();
    raised_.releaseGestures();
}

void PianoKeyboard::setFeedback(std::vector<PianoNoteFeedback> feedback)
{
    if (feedback == feedback_)
        return;

    raised_.setFeedback(feedback);
    feedback_ = std::move(feedback);
    repaint();
}

bool PianoKeyboard::isFeedbackVisible(const PianoNoteFeedback& note) const noexcept
{
    return !note.quarterTone && inRange(note.note) && (!note.released || note.releaseAgeMs < pianoLiftDisplayMs);
}

bool PianoKeyboard::hasVisibleFeedback(int note) const
{
    return std::any_of(feedback_.begin(), feedback_.end(),
                       [this, note](const PianoNoteFeedback& entry) { return entry.note == note && isFeedbackVisible(entry); });
}

PianoKeyboard::Lane PianoKeyboard::laneOf(std::size_t index) const
{
    if (index >= feedback_.size() || !isFeedbackVisible(feedback_[index]))
        return {};

    const auto note = feedback_[index].note;
    const auto order = [this](std::size_t item)
    { return std::make_tuple(feedback_[item].input, feedback_[item].voice, item); };

    // Notes on one key share it in lanes. The input and the voice set the order, so a lane keeps its place.
    Lane lane;
    for (std::size_t other = 0; other < feedback_.size(); ++other)
    {
        if (feedback_[other].note != note || !isFeedbackVisible(feedback_[other]))
            continue;

        ++lane.count;
        if (order(other) < order(index))
            ++lane.index;
    }

    return lane;
}

juce::Rectangle<float> PianoKeyboard::feedbackBounds(std::size_t index) const
{
    const auto lane = laneOf(index);

    if (lane.count == 0)
        return {};

    const auto note = feedback_[index].note;
    auto key = keyBounds(note);
    if (!isBlackKey(note))
        key = key.withTrimmedRight(tokens::size::hairline);

    const auto width = key.getWidth() / static_cast<float>(lane.count);
    return key.withX(key.getX() + width * static_cast<float>(lane.index)).withWidth(width);
}

void PianoKeyboard::setSelectedNote(int note)
{
    const auto next = juce::jlimit(pianoLowestNote, pianoHighestNote, note);

    if (next == selected_)
        return;

    selected_ = next;
    repaint();
    announceStateChange(*this);
}

bool PianoKeyboard::isNoteDown(int note) const noexcept
{
    return tracker_.isNoteDown(note);
}

juce::String PianoKeyboard::announcement() const
{
    auto text = noteName(selected_);
    if (const auto cents = keyCentsOf(model_.keyCents, selected_); cents != 0)
        text << ", " << centsSpoken(cents);
    text << ", note " << juce::String(selected_);

    if (!model_.enabled && model_.statusCaption.isNotEmpty())
        text << ", " << model_.statusCaption;

    std::vector<std::size_t> notes;
    for (std::size_t index = 0; index < feedback_.size(); ++index)
        if (feedback_[index].note == selected_ && isFeedbackVisible(feedback_[index]))
            notes.push_back(index);

    std::sort(notes.begin(), notes.end(), [this](std::size_t left, std::size_t right)
              { return feedbackBounds(left).getX() < feedbackBounds(right).getX(); });

    for (const auto index : notes)
    {
        const auto& entry = feedback_[index];
        text << ". " << inputName(entry.input) << " channel " << juce::String(entry.voice) << ": ";

        if (entry.released)
            text << "lift " << juce::String(entry.lift);
        else
            text << "strike " << juce::String(entry.strike) << ", press " << juce::String(entry.press) << ", glide "
                 << juce::String(entry.glide, 1) << " semitones, slide " << juce::String(entry.slide);
    }

    return text;
}

bool PianoKeyboard::acceptsInput() const noexcept
{
    return model_.enabled;
}

bool PianoKeyboard::isHighlighted(int note) const
{
    return std::find(model_.highlightedNotes.begin(), model_.highlightedNotes.end(), note) != model_.highlightedNotes.end();
}

juce::Rectangle<float> PianoKeyboard::keysArea() const
{
    // The keytracking bar, a gap of the same height, and the tuning label line sit above the keys.
    return { 0.0f, static_cast<float>(raisedHeight() + tokens::space::xs * 2 + tuningLabelHeight()), static_cast<float>(getWidth()),
             static_cast<float>(keyHeight(model_.compact)) };
}

juce::Rectangle<float> PianoKeyboard::keyBounds(int note) const
{
    if (!inRange(note))
        return {};

    const auto keys = keysArea();
    const auto white = keys.getWidth() / static_cast<float>(whiteKeyCount);

    if (!isBlackKey(note))
        return { keys.getX() + white * static_cast<float>(whiteIndex(note)), keys.getY(), white, keys.getHeight() };

    // A black key sits on the boundary after its lower white neighbour, moved by its offset.
    const auto pitch = static_cast<std::size_t>(note % notesPerOctave);
    const auto centre = keys.getX() + white * (static_cast<float>(whiteIndex(note) + 1) + blackOffsets[pitch]);
    const auto width = white * blackWidthRatio;
    return { centre - width * 0.5f, keys.getY(), width, keys.getHeight() * blackHeightRatio };
}

int PianoKeyboard::noteAt(juce::Point<float> position) const
{
    const auto keys = keysArea();

    if (!keys.contains(position))
        return -1;

    // Black keys cover the top of the white keys, so test them first.
    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        if (isBlackKey(note) && keyBounds(note).contains(position))
            return note;

    const auto white = keys.getWidth() / static_cast<float>(whiteKeyCount);
    const auto index = juce::jlimit(0, whiteKeyCount - 1, static_cast<int>((position.x - keys.getX()) / white));
    return index / whiteKeysPerOctave * notesPerOctave + whiteNotes[static_cast<std::size_t>(index % whiteKeysPerOctave)];
}

int PianoKeyboard::preferredHeight() const
{
    return raisedHeight() + tokens::space::xs * 2 + tuningLabelHeight() + keyHeight(model_.compact)
         + (model_.compact ? 0 : tokens::type::caption.lineHeight);
}

int pianoPointerId(const juce::MouseInputSource& source) noexcept
{
    auto type = 0;
    if (source.isPen())
        type = 1;
    else if (source.isTouch())
        type = 2;

    return type * pianoPointerTypeStride + source.getIndex();
}

void PianoKeyboard::setRampClock(std::function<double()> clock)
{
    tracker_.setRampClock(std::move(clock));
}

void PianoKeyboard::setSpaceKeyState(std::function<bool()> isSpaceDown)
{
    isSpaceDown_ = std::move(isSpaceDown);
}

void PianoKeyboard::startGesture(int pointer, int note, juce::Point<float> position, juce::int64 time, float pressure)
{
    PianoGestureAction action;
    action.id = model_.id;
    action.pointer = pointer;
    action.note = note;
    const auto key = keyBounds(note);
    action.slide = pointer == pianoSpacePointer ? centreSlide : slideAt(key, position.y);
    repaint();
    tracker_.start(action, { position, time, pressure, std::nullopt }, key.getWidth());
}

void PianoKeyboard::moveGesture(int pointer, juce::Point<float> position, juce::int64 time, float pressure)
{
    const auto* state = tracker_.find(pointer);
    if (state == nullptr)
        return;

    // One width of the starting key is one semitone. A black key is narrower, so it bends faster.
    const auto key = keyBounds(state->note);
    const auto origin = tracker_.origin(pointer);
    const auto bend = juce::jmax(0.0, model_.bendRange);
    PianoGestureTracker::Position next { state->glide, slideAt(key, position.y) };
    if (key.getWidth() > 0.0f)
        next.glide = juce::jlimit(-bend, bend, static_cast<double>((position.x - origin.x) / key.getWidth()));
    tracker_.move(pointer, { position, time, pressure, std::nullopt }, next);
}

void PianoKeyboard::endGesture(int pointer, juce::Point<float> position, juce::int64 time)
{
    if (tracker_.find(pointer) == nullptr)
        return;
    repaint();
    tracker_.end(pointer, position, time);
}

void PianoKeyboard::endSpaceGesture()
{
    endGesture(pianoSpacePointer, {}, eventNowMs());
}

void PianoKeyboard::advancePressRamp()
{
    tracker_.advancePressRamp();
}

void PianoKeyboard::drawKey(juce::Graphics& graphics, int note) const
{
    using namespace tokens::colour;
    const auto black = isBlackKey(note);
    // A key with feedback keeps its normal fill, so the gesture marks stay clear.
    const auto lit = (isNoteDown(note) || isHighlighted(note)) && !hasVisibleFeedback(note);
    const auto inside = note >= juce::jmin(model_.rangeLow, model_.rangeHigh) && note <= juce::jmax(model_.rangeLow, model_.rangeHigh);
    std::uint32_t fill {};

    if (!model_.enabled)
        fill = black ? chrome : activeTrack;
    else if (lit)
        fill = information;
    else if (note == hovered_)
        fill = caption;
    else if (black)
        fill = chrome;
    else
        fill = inside ? primaryInk : secondaryInk;

    // The white key keeps a hairline gap on its right, so the chrome background draws the key borders.
    const auto bounds = black ? keyBounds(note) : keyBounds(note).withTrimmedRight(tokens::size::hairline);
    graphics.setColour(colour(fill));
    graphics.fillRect(bounds);

    if (note != selected_)
        return;

    const auto diameter = juce::jmin(tokens::size::statusDot, bounds.getWidth() - tokens::size::hairline * 2.0f);
    const auto centre = juce::Point<float>(bounds.getCentreX(),
                                           bounds.getBottom() - static_cast<float>(tokens::space::xs) - diameter * 0.5f);
    graphics.setColour(colour(lit ? chrome : model_.enabled ? information : caption));
    graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(centre));
}

void PianoKeyboard::drawPress(juce::Graphics& graphics, std::size_t index) const
{
    const auto lane = feedbackBounds(index);
    const auto& entry = feedback_[index];

    if (lane.isEmpty() || entry.released)
        return;

    const auto level = juce::jlimit(0.0f, 1.0f, static_cast<float>(entry.press) / static_cast<float>(midiMax));
    graphics.setColour(colour(dimensionColour(MpeDimension::Press)));
    graphics.fillRect(lane.withTrimmedTop(lane.getHeight() * (1.0f - level)));
}

void PianoKeyboard::drawMarks(juce::Graphics& graphics, std::size_t index) const
{
    const auto lane = feedbackBounds(index);

    if (lane.isEmpty())
        return;

    const auto& entry = feedback_[index];
    const auto slot = laneOf(index);
    const auto outline = colour(tokens::colour::chrome);

    if (slot.index > 0)
    {
        graphics.setColour(outline);
        graphics.fillRect(lane.withWidth(tokens::size::hairline));
    }

    const auto line = tokens::size::indicatorWidth;
    const auto mark = juce::jmin(tokens::size::statusDot, lane.getWidth());
    const auto centreX = lane.getCentreX();
    const auto fraction = [](int value) { return juce::jlimit(0.0f, 1.0f, static_cast<float>(value) / static_cast<float>(midiMax)); };

    if (entry.released)
    {
        // Lift: an up arrow from the key bottom. Its length gives the release velocity.
        const auto length = juce::jmax(mark, lane.getHeight() * fraction(entry.lift));
        const auto tip = lane.getBottom() - length;
        juce::Path arrow;
        arrow.addTriangle(centreX, tip, centreX - mark * 0.5f, tip + mark, centreX + mark * 0.5f, tip + mark);
        arrow.addRectangle(centreX - line * 0.5f, tip + mark, line, juce::jmax(0.0f, length - mark));
        graphics.setColour(colour(dimensionColour(MpeDimension::Lift)));
        graphics.fillPath(arrow);
        graphics.setColour(outline);
        graphics.strokePath(arrow, juce::PathStrokeType(tokens::size::hairline));
        return;
    }

    // Glide: a line from the lane centre to the bent pitch, with a tick at its end. Twelve semitones span seven
    // white keys. Each lane has its own line height, so the lines of two notes on one key do not overlap.
    const auto keys = keysArea();
    const auto semitone = keys.getWidth() / static_cast<float>(whiteKeyCount) * whiteKeysPerOctave / notesPerOctave;
    const auto glideEnd = juce::jlimit(keys.getX(), keys.getRight(), centreX + static_cast<float>(entry.glide) * semitone);
    const auto middle = lane.getY() + lane.getHeight() * static_cast<float>(slot.index + 1) / static_cast<float>(slot.count + 1);
    graphics.setColour(colour(dimensionColour(MpeDimension::Glide)));
    graphics.fillRect(juce::Rectangle<float>(juce::jmin(centreX, glideEnd), middle - line * 0.5f,
                                             std::abs(glideEnd - centreX), line));
    graphics.fillRect(juce::Rectangle<float>(line, tokens::size::statusDot).withCentre({ glideEnd, middle }));

    // Slide: a diamond at the slide height. The top of the key is 127.
    const auto half = mark * 0.5f;
    const auto slideY = juce::jlimit(lane.getY() + half, lane.getBottom() - half,
                                     lane.getBottom() - lane.getHeight() * fraction(entry.slide));
    juce::Path diamond;
    diamond.addQuadrilateral(centreX, slideY - half, centreX + half, slideY, centreX, slideY + half, centreX - half, slideY);
    graphics.setColour(colour(dimensionColour(MpeDimension::Slide)));
    graphics.fillPath(diamond);
    graphics.setColour(outline);
    graphics.strokePath(diamond, juce::PathStrokeType(tokens::size::hairline));

    // Strike: a bar at the key top. Its width gives the note-on velocity.
    const auto strikeWidth = juce::jmax(line, lane.getWidth() * fraction(entry.strike));
    graphics.setColour(colour(dimensionColour(MpeDimension::Strike)));
    graphics.fillRect(juce::Rectangle<float>(centreX - strikeWidth * 0.5f, lane.getY(), strikeWidth, tokens::size::trackWidth));
}

void PianoKeyboard::paint(juce::Graphics& graphics)
{
    const auto keys = keysArea();
    const auto bar = juce::Rectangle<float>(keys.getX(), static_cast<float>(raisedHeight()), keys.getWidth(),
                                            static_cast<float>(tokens::space::xs));
    const auto low = keyBounds(juce::jlimit(pianoLowestNote, pianoHighestNote, juce::jmin(model_.rangeLow, model_.rangeHigh)));
    const auto high = keyBounds(juce::jlimit(pianoLowestNote, pianoHighestNote, juce::jmax(model_.rangeLow, model_.rangeHigh)));

    graphics.setColour(colour(tokens::colour::activeTrack));
    graphics.fillRoundedRectangle(bar, bar.getHeight() * 0.5f);
    graphics.setColour(colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::caption));
    graphics.fillRoundedRectangle(bar.withLeft(low.getX()).withRight(high.getRight()), bar.getHeight() * 0.5f);

    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(keys);

    // White keys and their Press fills first, so the black keys paint over them.
    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        if (!isBlackKey(note))
            drawKey(graphics, note);

    for (std::size_t index = 0; index < feedback_.size(); ++index)
        if (!isBlackKey(feedback_[index].note))
            drawPress(graphics, index);

    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        if (isBlackKey(note))
            drawKey(graphics, note);

    for (std::size_t index = 0; index < feedback_.size(); ++index)
        if (isBlackKey(feedback_[index].note))
            drawPress(graphics, index);

    // The point marks go over all keys, so a black key does not hide a mark on a white key.
    for (std::size_t index = 0; index < feedback_.size(); ++index)
        drawMarks(graphics, index);

    drawTuningLabels(graphics);

    if (!model_.enabled && model_.statusCaption.isNotEmpty())
    {
        const auto badgeWidth = juce::jmin(keys.getWidth() - static_cast<float>(tokens::space::md),
                                           textWidth(model_.statusCaption, tokens::type::status)
                                               + static_cast<float>(tokens::space::lg));
        const auto badgeHeight = static_cast<float>(tokens::type::status.lineHeight + tokens::space::xs);
        const auto badge = juce::Rectangle<float>(badgeWidth, badgeHeight).withCentre(keys.getCentre());
        graphics.setColour(colour(tokens::colour::controlWell));
        graphics.fillRoundedRectangle(badge, tokens::size::controlRadius);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.drawRoundedRectangle(badge, tokens::size::controlRadius, tokens::size::hairline);
        drawText(graphics, model_.statusCaption, badge.getSmallestIntegerContainer(), tokens::type::status,
                 colour(tokens::colour::secondaryInk), juce::Justification::centred);
    }

    if (model_.compact)
        return;

    const auto labelInk = colour(model_.enabled ? tokens::type::caption.colour : tokens::colour::disabledInk);

    for (int note = pianoLowestNote; note <= pianoHighestNote; note += notesPerOctave)
    {
        const auto text = noteName(note);
        const auto width = std::ceil(textWidth(text, tokens::type::caption));
        // A label starts under its C key. The last label moves left so that C8 does not clip at the right edge.
        const auto x = juce::jmin(keyBounds(note).getX(), keys.getRight() - width);
        drawText(graphics, text,
                 juce::Rectangle<float>(x, keys.getBottom(), width, static_cast<float>(tokens::type::caption.lineHeight))
                     .getSmallestIntegerContainer(),
                 tokens::type::caption, labelInk, juce::Justification::centredLeft);
    }
}

void PianoKeyboard::drawTuningLabels(juce::Graphics& graphics) const
{
    const auto height = tuningLabelHeight();
    if (height == 0)
        return;
    const auto keys = keysArea();
    const auto ink = colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);
    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
    {
        const auto cents = keyCentsOf(model_.keyCents, note);
        if (cents == 0)
            continue;
        const auto text = centsLabel(cents);
        const auto width = std::ceil(textWidth(text, tokens::type::caption));
        // The label is wider than a key, so it centres over the key and stays inside the keyboard at both ends.
        const auto x = juce::jlimit(keys.getX(), keys.getRight() - width, keyBounds(note).getCentreX() - width * 0.5f);
        drawText(graphics, text,
                 juce::Rectangle<float>(x, keys.getY() - static_cast<float>(height), width, static_cast<float>(height))
                     .getSmallestIntegerContainer(),
                 tokens::type::caption, ink, juce::Justification::centred);
    }
}

void PianoKeyboard::mouseMove(const juce::MouseEvent& event)
{
    const auto next = acceptsInput() ? noteAt(event.position) : -1;

    if (next != hovered_)
    {
        hovered_ = next;
        repaint();
    }
}

void PianoKeyboard::mouseExit(const juce::MouseEvent&)
{
    hovered_ = -1;
    repaint();
}

void PianoKeyboard::mouseDown(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);

    if (tracker_.find(pointer) != nullptr)
        return;

    const auto note = noteAt(event.position);

    if (note < 0)
        return;

    setSelectedNote(note);

    if (acceptsInput())
        startGesture(pointer, note, event.position, eventMs(event), event.pressure);
}

void PianoKeyboard::mouseDrag(const juce::MouseEvent& event)
{
    moveGesture(pianoPointerId(event.source), event.position, eventMs(event), event.pressure);
}

void PianoKeyboard::mouseUp(const juce::MouseEvent& event)
{
    endGesture(pianoPointerId(event.source), event.position, eventMs(event));
}

bool PianoKeyboard::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    auto next = selected_;

    if (code == juce::KeyPress::leftKey)
        --next;
    else if (code == juce::KeyPress::rightKey)
        ++next;
    else if (code == juce::KeyPress::upKey)
        next += notesPerOctave;
    else if (code == juce::KeyPress::downKey)
        next -= notesPerOctave;
    else if (code == juce::KeyPress::spaceKey)
    {
        // Key repeat sends more Space presses while the key is down. Only the first press starts a gesture.
        if (tracker_.find(pianoSpacePointer) == nullptr && acceptsInput())
            startGesture(pianoSpacePointer, selected_, keyBounds(selected_).getCentre(), eventNowMs(), 0.0f);
        return true;
    }
    else
        return false;

    endSpaceGesture();
    setSelectedNote(next);
    return true;
}

bool PianoKeyboard::keyStateChanged(bool)
{
    if (tracker_.find(pianoSpacePointer) == nullptr)
        return false;

    const auto spaceDown = isSpaceDown_ ? isSpaceDown_() : juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey);
    if (!spaceDown)
        endSpaceGesture();

    return false;
}

void PianoKeyboard::focusLost(FocusChangeType)
{
    releaseGestures();
}

void PianoKeyboard::visibilityChanged()
{
    if (!isVisible())
        releaseGestures();
}

juce::String PianoKeyboard::getTooltip()
{
    if (!model_.enabled && model_.statusCaption.isNotEmpty())
        return model_.statusCaption;
    if (hovered_ < 0)
        return model_.label;
    const auto cents = keyCentsOf(model_.keyCents, hovered_);
    return cents != 0 ? noteName(hovered_) + " " + centsLabel(cents) : noteName(hovered_);
}

std::unique_ptr<juce::AccessibilityHandler> PianoKeyboard::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}
} // namespace solstice::ui
