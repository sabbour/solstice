#include "components/PianoKeyboard.h"

#include "components/Announcement.h"

#include <algorithm>
#include <array>
#include <cmath>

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

PianoKeyboard::PianoKeyboard()
{
    setWantsKeyboardFocus(true);
    setModel({});
}

void PianoKeyboard::setModel(PianoKeyboardModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);

    if (!acceptsInput())
    {
        releaseAll();
        hovered_ = -1;
    }

    repaint();
}

void PianoKeyboard::setEventCallback(NoteEventCallback callback)
{
    callback_ = std::move(callback);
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

juce::String PianoKeyboard::announcement() const
{
    return noteName(selected_) + ", note " + juce::String(selected_);
}

bool PianoKeyboard::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly;
}

bool PianoKeyboard::isHighlighted(int note) const
{
    return std::find(model_.highlightedNotes.begin(), model_.highlightedNotes.end(), note) != model_.highlightedNotes.end();
}

juce::Rectangle<float> PianoKeyboard::keysArea() const
{
    // The keytracking bar and a gap of the same height sit above the keys.
    return { 0.0f, static_cast<float>(tokens::space::xs * 2), static_cast<float>(getWidth()),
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
    return tokens::space::xs * 2 + keyHeight(model_.compact) + (model_.compact ? 0 : tokens::type::caption.lineHeight);
}

void PianoKeyboard::drawKey(juce::Graphics& graphics, int note) const
{
    using namespace tokens::colour;
    const auto black = isBlackKey(note);
    const auto lit = isNoteDown(note) || isHighlighted(note);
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

void PianoKeyboard::paint(juce::Graphics& graphics)
{
    const auto keys = keysArea();
    const auto bar = juce::Rectangle<float>(keys.getX(), 0.0f, keys.getWidth(), static_cast<float>(tokens::space::xs));
    const auto low = keyBounds(juce::jlimit(pianoLowestNote, pianoHighestNote, juce::jmin(model_.rangeLow, model_.rangeHigh)));
    const auto high = keyBounds(juce::jlimit(pianoLowestNote, pianoHighestNote, juce::jmax(model_.rangeLow, model_.rangeHigh)));

    graphics.setColour(colour(tokens::colour::activeTrack));
    graphics.fillRoundedRectangle(bar, bar.getHeight() * 0.5f);
    graphics.setColour(colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::caption));
    graphics.fillRoundedRectangle(bar.withLeft(low.getX()).withRight(high.getRight()), bar.getHeight() * 0.5f);

    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(keys);

    // White keys first, so the black keys paint over them.
    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        if (!isBlackKey(note))
            drawKey(graphics, note);

    for (int note = pianoLowestNote; note <= pianoHighestNote; ++note)
        if (isBlackKey(note))
            drawKey(graphics, note);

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
    // One pointer plays at a time. A second touch waits for the first to end, so each NoteOn keeps its NoteOff.
    if (mouseActive_ && event.source.getIndex() != mouseSource_)
        return;

    const auto note = noteAt(event.position);

    if (note < 0)
        return;

    setSelectedNote(note);

    if (!acceptsInput())
        return;

    mouseActive_ = true;
    mouseSource_ = event.source.getIndex();

    if (note != mouseNote_)
    {
        release(mouseNote_);
        press(mouseNote_, note);
    }
}

void PianoKeyboard::mouseDrag(const juce::MouseEvent& event)
{
    if (!mouseActive_ || event.source.getIndex() != mouseSource_)
        return;

    const auto note = noteAt(event.position);
    hovered_ = note;

    if (note == mouseNote_)
        return;

    // A slide across the keys plays each key in turn. Outside the keys no note sounds.
    release(mouseNote_);

    if (note >= 0)
    {
        setSelectedNote(note);
        press(mouseNote_, note);
    }

    repaint();
}

void PianoKeyboard::mouseUp(const juce::MouseEvent& event)
{
    if (!mouseActive_ || event.source.getIndex() != mouseSource_)
        return;

    mouseActive_ = false;
    release(mouseNote_);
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
        // Key repeat sends more Space presses while the key is down. Only the first press sends NoteOn.
        if (keyNote_ < 0 && acceptsInput())
            press(keyNote_, selected_);
        return true;
    }
    else
        return false;

    release(keyNote_);
    setSelectedNote(next);
    return true;
}

bool PianoKeyboard::keyStateChanged(bool)
{
    if (keyNote_ >= 0 && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey))
        release(keyNote_);

    return false;
}

void PianoKeyboard::focusLost(FocusChangeType)
{
    releaseAll();
}

juce::String PianoKeyboard::getTooltip()
{
    return hovered_ >= 0 ? noteName(hovered_) : model_.label;
}

std::unique_ptr<juce::AccessibilityHandler> PianoKeyboard::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}

void PianoKeyboard::press(int& slot, int note)
{
    // The mouse and Space can hold the same note. The owner gets one NoteOn and one NoteOff for it.
    const auto alreadyDown = isNoteDown(note);
    slot = note;

    if (!alreadyDown)
        send(NoteAction::NoteOn, note);

    repaint();
}

void PianoKeyboard::release(int& slot)
{
    const auto note = slot;
    slot = -1;

    if (note >= 0 && !isNoteDown(note))
        send(NoteAction::NoteOff, note);

    repaint();
}

void PianoKeyboard::releaseAll()
{
    mouseActive_ = false;
    release(mouseNote_);
    release(keyNote_);
}

void PianoKeyboard::send(NoteAction action, int note)
{
    // NoteOff always goes out, so a note that started before a disable does not stay on.
    if (!callback_ || (action == NoteAction::NoteOn && !acceptsInput()))
        return;

    callback_({ model_.id, action, note });
}
} // namespace solstice::ui
