#include "components/SeaboardSurface.h"

#include "components/Announcement.h"
#include "components/PianoKeyboard.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace solstice::ui
{
namespace
{
constexpr int notesPerOctave { 12 };
constexpr int midiMax { 127 };
constexpr int centreSlide { 64 };

float fraction(int value)
{
    return juce::jlimit(0.0f, 1.0f, static_cast<float>(value) / static_cast<float>(midiMax));
}

juce::int64 eventNowMs()
{
    return juce::Time::currentTimeMillis();
}

juce::String inputName(PianoInput input)
{
    return input == PianoInput::Local ? "Piano" : "MIDI";
}

// The glow under a light or a flash: the glow opacity out to the mark edge, then a fade to clear at the spread.
void glowDisc(juce::Graphics& graphics, juce::Colour hue, juce::Point<float> centre, float radius, float alpha)
{
    const auto spread = radius * tokens::size::seaboardGlowSpread;
    const auto glow = hue.withMultipliedAlpha(tokens::size::seaboardGlowAlpha * alpha);
    juce::ColourGradient gradient(glow, centre, hue.withAlpha(0.0f), centre.translated(spread, 0.0f), true);
    gradient.addColour(1.0 / tokens::size::seaboardGlowSpread, glow);
    graphics.setGradientFill(gradient);
    graphics.fillEllipse(juce::Rectangle<float>(spread * 2.0f, spread * 2.0f).withCentre(centre));
}

// A ring with its glow band and its chrome underlay. The glow peaks at the ring and fades to clear on both sides.
void glowRing(juce::Graphics& graphics, juce::Colour hue, juce::Point<float> centre, float diameter, float alpha)
{
    const auto radius = diameter * 0.5f;
    const auto spread = radius * tokens::size::seaboardGlowSpread;
    juce::ColourGradient gradient(hue.withAlpha(0.0f), centre, hue.withAlpha(0.0f), centre.translated(spread, 0.0f), true);
    gradient.addColour(1.0 / tokens::size::seaboardGlowSpread, hue.withMultipliedAlpha(tokens::size::seaboardGlowAlpha * alpha));
    graphics.setGradientFill(gradient);
    graphics.fillEllipse(juce::Rectangle<float>(spread * 2.0f, spread * 2.0f).withCentre(centre));

    const auto ring = juce::Rectangle<float>(diameter, diameter).withCentre(centre);
    graphics.setColour(colour(tokens::colour::chrome).withMultipliedAlpha(alpha));
    graphics.drawEllipse(ring, tokens::size::indicatorWidth + tokens::size::hairline * 2.0f);
    graphics.setColour(hue.withMultipliedAlpha(alpha));
    graphics.drawEllipse(ring, tokens::size::indicatorWidth);
}

// A straight line with its glow band and its chrome underlay. The band reaches the half light diameter on each side.
void glowLine(juce::Graphics& graphics, juce::Colour hue, juce::Line<float> line)
{
    const auto vertical = std::abs(line.getEndX() - line.getStartX()) < std::abs(line.getEndY() - line.getStartY());
    const auto band = tokens::size::seaboardLightDiameter * 0.5f;
    const auto area = juce::Rectangle<float>(line.getStart(), line.getEnd()).expanded(vertical ? band : 0.0f,
                                                                                       vertical ? 0.0f : band);
    const auto glow = hue.withMultipliedAlpha(tokens::size::seaboardGlowAlpha);
    juce::ColourGradient gradient = vertical
        ? juce::ColourGradient(hue.withAlpha(0.0f), area.getX(), 0.0f, hue.withAlpha(0.0f), area.getRight(), 0.0f, false)
        : juce::ColourGradient(hue.withAlpha(0.0f), 0.0f, area.getY(), hue.withAlpha(0.0f), 0.0f, area.getBottom(), false);
    gradient.addColour(0.5, glow);
    graphics.setGradientFill(gradient);
    graphics.fillRect(area);

    graphics.setColour(colour(tokens::colour::chrome));
    graphics.drawLine(line, tokens::size::indicatorWidth + tokens::size::hairline * 2.0f);
    graphics.setColour(hue);
    graphics.drawLine(line, tokens::size::indicatorWidth);
}

// A smooth start and end, so a fade has no visible step.
float smooth(float value)
{
    const auto t = juce::jlimit(0.0f, 1.0f, value);
    return t * t * (3.0f - 2.0f * t);
}

// A soft disc in the hue. It is faint at its centre, brightest just inside its edge, and fades to clear at the edge,
// so its size reads at once without a hard outline.
void softCircle(juce::Graphics& graphics, juce::Colour hue, juce::Point<float> centre, float diameter, float alpha)
{
    const auto radius = diameter * 0.5f;
    juce::ColourGradient gradient(hue.withMultipliedAlpha(0.16f * alpha), centre, hue.withAlpha(0.0f),
                                  centre.translated(radius, 0.0f), true);
    gradient.addColour(0.72, hue.withMultipliedAlpha(0.28f * alpha));
    gradient.addColour(0.9, hue.withMultipliedAlpha(0.42f * alpha));
    graphics.setGradientFill(gradient);
    graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(centre));
}
} // namespace

SeaboardSurface::SeaboardSurface()
{
    setWantsKeyboardFocus(true);
    getProperties().set(property::ownFocusCue, true);
    tracker_.setCallback([this](const PianoGestureAction& action)
    {
        if (callback_)
            callback_(action);
    });
    MpePianoModel initial;
    initial.keyboard.id = "Seaboard Block";
    initial.keyboard.label = "Seaboard Block";
    setModel(initial);
}

SeaboardSurface::~SeaboardSurface() = default;

void SeaboardSurface::setAppearance(SeaboardAppearance appearance)
{
    if (appearance_ == appearance)
        return;
    appearance_ = appearance;
    repaint();
}

void SeaboardSurface::setModel(const MpePianoModel& model)
{
    auto next = model;
    next.firstNote = clampSeaboardFirstNote(next.firstNote);
    // The notes under the fingers change with the range, so the old notes end before the new range shows.
    if (next.firstNote != model_.firstNote || !next.keyboard.enabled)
        releaseGestures();

    // Reduced motion shows fixed marks, so no mark keeps fading.
    if (next.reducedMotion && !fades_.empty())
    {
        fades_.clear();
        stopTimer();
    }
    model_ = std::move(next);
    setComponentID(model_.keyboard.id);
    setTitle(model_.keyboard.label);
    setEnabled(model_.keyboard.enabled);
    selected_ = juce::jlimit(firstNote(), lastNote(), selected_);
    repaint();
}

void SeaboardSurface::setGestureCallback(PianoGestureCallback callback)
{
    callback_ = std::move(callback);
}

void SeaboardSurface::setContactArea(std::function<std::optional<float>(int pointer)> area)
{
    contactArea_ = std::move(area);
}

void SeaboardSurface::setRampClock(std::function<double()> clock)
{
    tracker_.setRampClock(std::move(clock));
}

void SeaboardSurface::setSpaceKeyState(std::function<bool()> isSpaceDown)
{
    isSpaceDown_ = std::move(isSpaceDown);
}

void SeaboardSurface::advancePressRamp()
{
    tracker_.advancePressRamp();
}

void SeaboardSurface::releaseGestures()
{
    if (tracker_.count() == 0)
        return;
    repaint();
    tracker_.releaseAll();
}

void SeaboardSurface::cancelPointer(int pointer)
{
    const auto* state = tracker_.find(pointer);
    if (state == nullptr)
        return;
    repaint();
    tracker_.end(pointer, tracker_.origin(pointer), eventNowMs(), true);
}

void SeaboardSurface::setFeedback(std::vector<PianoNoteFeedback> feedback)
{
    if (feedback == feedback_)
        return;

    auto previous = std::move(feedback_);
    feedback_ = std::move(feedback);
    startFades(previous);
    ++feedbackRepaints_;
    repaint();
}

void SeaboardSurface::setDisplayClock(std::function<double()> clock)
{
    displayClock_ = std::move(clock);
}

double SeaboardSurface::displayNow() const
{
    return displayClock_ ? displayClock_() : juce::Time::getMillisecondCounterHiRes();
}

float SeaboardSurface::pressDiameter(int press) const
{
    using namespace tokens::size;
    return seaboardLightDiameter + (seaboardPressDiameter - seaboardLightDiameter) * fraction(press);
}

void SeaboardSurface::startFades(const std::vector<PianoNoteFeedback>& previous)
{
    if (model_.reducedMotion || getWidth() <= 0 || getHeight() <= 0)
        return;

    const auto now = displayNow();
    const auto had = [&previous](const PianoNoteFeedback& note, bool attack, bool released)
    {
        return std::any_of(previous.begin(), previous.end(), [&](const PianoNoteFeedback& old)
        {
            return old.note == note.note && old.input == note.input && old.voice == note.voice
                && (!attack || old.attack) && (!released || old.released);
        });
    };
    const auto size = juce::Point<float>(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
    for (std::size_t index = 0; index < feedback_.size(); ++index)
    {
        const auto& note = feedback_[index];
        const auto position = feedbackPosition(index);
        if (!position || note.note < firstNote() || note.note > lastNote())
            continue;
        const juce::Point<float> place { position->x / size.x, position->y / size.y };
        if (note.attack && !had(note, true, false))
            fades_.push_back({ false, place, fraction(note.strike), 0.0f, now });
        // The ripple starts at the release, so a release seen late is already part way through its fade.
        if (note.released && !had(note, false, true))
            fades_.push_back({ true, place, fraction(note.lift), pressDiameter(note.press), now - note.releaseAgeMs });
    }
    if (!fades_.empty() && !isTimerRunning())
        startTimerHz(60);
}

void SeaboardSurface::advanceFades()
{
    const auto now = displayNow();
    const auto faded = [now](const Fade& fade)
    {
        const auto length = fade.lift ? tokens::size::seaboardLiftFadeMs : tokens::size::seaboardStrikeFadeMs;
        return now - fade.startMs >= length;
    };
    fades_.erase(std::remove_if(fades_.begin(), fades_.end(), faded), fades_.end());
    if (fades_.empty())
        stopTimer();
    repaint();
}

void SeaboardSurface::timerCallback()
{
    // A surface off the screen shows no fade, so it stops the timer at once.
    if (!isShowing())
    {
        fades_.clear();
        stopTimer();
        return;
    }
    advanceFades();
}

bool SeaboardSurface::isVisibleFeedback(const PianoNoteFeedback& note) const noexcept
{
    return !note.quarterTone && (!note.released || note.releaseAgeMs < pianoLiftDisplayMs);
}

SeaboardSurface::Lane SeaboardSurface::laneOf(std::size_t index) const
{
    if (index >= feedback_.size() || !isVisibleFeedback(feedback_[index]))
        return {};

    // Notes on one pitch get separate lanes. The input and the voice set the order, so a lane keeps its place.
    const auto note = feedback_[index].note;
    const auto order = [this](std::size_t item) { return std::make_tuple(feedback_[item].input, feedback_[item].voice, item); };
    Lane lane;
    for (std::size_t other = 0; other < feedback_.size(); ++other)
    {
        if (feedback_[other].note != note || !isVisibleFeedback(feedback_[other]))
            continue;
        ++lane.count;
        if (order(other) < order(index))
            ++lane.index;
    }
    return lane;
}

std::optional<juce::Point<float>> SeaboardSurface::feedbackPosition(std::size_t index) const
{
    const auto lane = laneOf(index);
    if (lane.count == 0)
        return std::nullopt;

    const auto& entry = feedback_[index];
    const auto field = fieldBounds();
    const auto offset = (static_cast<float>(lane.index) - static_cast<float>(lane.count - 1) * 0.5f)
                      * tokens::size::seaboardLightDiameter;
    const auto x = juce::jlimit(0.0f, static_cast<float>(getWidth()),
                                centreOf(entry.note + entry.glide) + offset);
    const auto y = field.getBottom() - field.getHeight() * fraction(entry.slide);
    return juce::Point<float>(x, y);
}

void SeaboardSurface::setSelectedNote(int note)
{
    const auto next = juce::jlimit(firstNote(), lastNote(), note);
    if (next == selected_)
        return;
    selected_ = next;
    repaint();
    announceStateChange(*this);
}

juce::String SeaboardSurface::announcement() const
{
    auto text = model_.keyboard.label + ", " + PianoKeyboard::noteName(firstNote()) + " to "
              + PianoKeyboard::noteName(lastNote()) + ". " + PianoKeyboard::noteName(selected_);
    if (const auto cents = PianoKeyboard::keyCentsOf(model_.keyboard.keyCents, selected_); cents != 0)
        text << ", " << PianoKeyboard::centsSpoken(cents);
    text << ", note " << juce::String(selected_);

    if (!model_.keyboard.enabled && model_.keyboard.statusCaption.isNotEmpty())
        text << ", " << model_.keyboard.statusCaption;

    for (std::size_t index = 0; index < feedback_.size(); ++index)
    {
        const auto& entry = feedback_[index];
        if (entry.note != selected_ || !isVisibleFeedback(entry))
            continue;
        text << ". " << inputName(entry.input) << " channel " << juce::String(entry.voice) << ": ";
        if (entry.released)
            text << "lift " << juce::String(entry.lift);
        else
            text << "strike " << juce::String(entry.strike) << ", press " << juce::String(entry.press) << ", glide "
                 << juce::String(entry.glide, 1) << " semitones, slide " << juce::String(entry.slide);
    }
    return text;
}

bool SeaboardSurface::acceptsInput() const noexcept
{
    return model_.keyboard.enabled;
}

float SeaboardSurface::cellWidth() const
{
    return static_cast<float>(getWidth()) / static_cast<float>(seaboardNoteCount);
}

float SeaboardSurface::centreOf(double note) const
{
    return cellWidth() * (static_cast<float>(note - firstNote()) + 0.5f);
}

juce::Rectangle<float> SeaboardSurface::upperRibbon() const
{
    return getLocalBounds().toFloat().withHeight(static_cast<float>(tokens::size::seaboardRibbonHeight));
}

juce::Rectangle<float> SeaboardSurface::lowerRibbon() const
{
    const auto height = static_cast<float>(tokens::size::seaboardRibbonHeight);
    return getLocalBounds().toFloat().withTrimmedTop(static_cast<float>(getHeight()) - height);
}

juce::Rectangle<float> SeaboardSurface::fieldBounds() const
{
    const auto height = static_cast<float>(tokens::size::seaboardRibbonHeight);
    return getLocalBounds().toFloat().withTrimmedTop(height).withTrimmedBottom(height);
}

juce::Rectangle<float> SeaboardSurface::cellBounds(int note) const
{
    if (note < firstNote() || note > lastNote())
        return {};
    const auto width = cellWidth();
    return { width * static_cast<float>(note - firstNote()), 0.0f, width, static_cast<float>(getHeight()) };
}

int SeaboardSurface::noteAt(juce::Point<float> position) const
{
    if (!getLocalBounds().toFloat().contains(position) || getWidth() <= 0)
        return -1;
    // The cells use floor, so a point on a boundary belongs to the higher cell.
    const auto index = juce::jlimit(0, seaboardNoteCount - 1, static_cast<int>(std::floor(position.x / cellWidth())));
    return firstNote() + index;
}

juce::Point<float> SeaboardSurface::clampToSurface(juce::Point<float> position) const
{
    return { juce::jlimit(0.0f, static_cast<float>(getWidth()), position.x),
             juce::jlimit(0.0f, static_cast<float>(getHeight()), position.y) };
}

int SeaboardSurface::slideAt(float y) const
{
    const auto field = fieldBounds();
    if (y < field.getY())
        return midiMax;
    if (y >= field.getBottom() || field.getHeight() <= 0.0f)
        return 0;
    return juce::jlimit(0, midiMax, juce::roundToInt((field.getBottom() - y) / field.getHeight() * midiMax));
}

PianoGestureTracker::Sample SeaboardSurface::sampleOf(const juce::MouseEvent& event) const
{
    const auto pointer = pianoPointerId(event.source);
    std::optional<float> area;
    if (contactArea_)
        area = contactArea_(pointer);
    return { clampToSurface(event.position), event.eventTime.toMilliseconds(), event.pressure, area };
}

void SeaboardSurface::mouseDown(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    if (tracker_.find(pointer) != nullptr)
        return;

    const auto note = noteAt(event.position);
    if (note < 0)
        return;

    // A touch or a click hides the keyboard position until the next key.
    keyboardCue_ = false;
    setSelectedNote(note);
    if (!acceptsInput())
        return;

    PianoGestureAction action;
    action.id = model_.keyboard.id;
    action.pointer = pointer;
    action.note = note;
    action.slide = slideAt(event.position.y);
    repaint();
    tracker_.start(action, sampleOf(event), cellWidth());
}

void SeaboardSurface::mouseDrag(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    const auto* state = tracker_.find(pointer);
    if (state == nullptr)
        return;

    // The gesture keeps its note across ridges and ribbons, so a drag never tests the cell again.
    const auto sample = sampleOf(event);
    const auto bend = juce::jmax(0.0, model_.keyboard.bendRange);
    const auto width = cellWidth();
    PianoGestureTracker::Position next { state->glide, slideAt(sample.position.y) };
    if (width > 0.0f)
        next.glide = juce::jlimit(-bend, bend,
                                  static_cast<double>((sample.position.x - tracker_.origin(pointer).x) / width));
    tracker_.move(pointer, sample, next);
}

void SeaboardSurface::mouseUp(const juce::MouseEvent& event)
{
    const auto pointer = pianoPointerId(event.source);
    if (tracker_.find(pointer) == nullptr)
        return;
    repaint();
    tracker_.end(pointer, clampToSurface(event.position), event.eventTime.toMilliseconds());
}

void SeaboardSurface::endSpaceGesture()
{
    if (tracker_.find(pianoSpacePointer) == nullptr)
        return;
    repaint();
    tracker_.end(pianoSpacePointer, {}, eventNowMs());
}

bool SeaboardSurface::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    auto next = selected_;
    const auto handled = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey
                      || code == juce::KeyPress::downKey || code == juce::KeyPress::escapeKey
                      || code == juce::KeyPress::spaceKey;
    if (handled && !keyboardCue_)
    {
        keyboardCue_ = true;
        repaint();
    }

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
        {
            PianoGestureAction action;
            action.id = model_.keyboard.id;
            action.pointer = pianoSpacePointer;
            action.note = selected_;
            action.slide = centreSlide;
            repaint();
            tracker_.start(action, { cellBounds(selected_).getCentre(), eventNowMs(), 0.0f, std::nullopt }, cellWidth());
        }
        return true;
    }
    else
        return false;

    endSpaceGesture();
    // An octave step outside the visible range keeps the selection, so the range never moves under the fingers.
    if (next >= firstNote() && next <= lastNote())
        setSelectedNote(next);
    return true;
}

bool SeaboardSurface::keyStateChanged(bool)
{
    if (tracker_.find(pianoSpacePointer) == nullptr)
        return false;
    const auto spaceDown = isSpaceDown_ ? isSpaceDown_() : juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey);
    if (!spaceDown)
        endSpaceGesture();
    return false;
}

void SeaboardSurface::focusGained(FocusChangeType cause)
{
    // Tab shows the keyboard position at once. A click or the page opening shows it after the first key.
    keyboardCue_ = cause == focusChangedByTabKey;
    repaint();
}

void SeaboardSurface::focusLost(FocusChangeType)
{
    keyboardCue_ = false;
    releaseGestures();
    repaint();
}

bool SeaboardSurface::showsFocusCue() const
{
    return keyboardCue_ && hasKeyboardFocus(false) && model_.keyboard.enabled;
}

void SeaboardSurface::visibilityChanged()
{
    if (isVisible())
        return;
    releaseGestures();
    fades_.clear();
    stopTimer();
}

void SeaboardSurface::enablementChanged()
{
    if (!isEnabled())
        releaseGestures();
}

juce::String SeaboardSurface::getTooltip()
{
    if (!model_.keyboard.enabled && model_.keyboard.statusCaption.isNotEmpty())
        return model_.keyboard.statusCaption;
    return model_.keyboard.label;
}

std::unique_ptr<juce::AccessibilityHandler> SeaboardSurface::createAccessibilityHandler()
{
    return makeAnnouncedHandler(*this, juce::AccessibilityRole::group, [this] { return announcement(); });
}

void SeaboardSurface::drawFeedback(juce::Graphics& graphics, std::size_t index) const
{
    using namespace tokens::size;
    const auto position = feedbackPosition(index);
    if (!position)
        return;

    const auto& entry = feedback_[index];
    const auto field = fieldBounds();
    const auto width = cellWidth();
    const auto outside = entry.note < firstNote() || entry.note > lastNote();
    const auto origin = juce::jlimit(0.0f, static_cast<float>(getWidth()), centreOf(entry.note));
    const auto light = seaboardLightDiameter;

    if (entry.released)
    {
        // Lift: the ripple in the fade list. With reduced motion, a fixed ring at the last position shows until the
        // Lift time ends. A faster release gives a larger ring.
        if (model_.reducedMotion)
            glowRing(graphics, colour(dimensionColour(MpeDimension::Lift)), *position,
                     light + (seaboardLiftDiameter - light) * fraction(entry.lift), 1.0f);
        return;
    }

    // Glide: a line on both ribbons from the original note to a tick at the current pitch.
    const auto glide = colour(dimensionColour(MpeDimension::Glide));
    for (const auto ribbon : { upperRibbon(), lowerRibbon() })
    {
        const auto y = ribbon.getCentreY();
        if (std::abs(position->x - origin) > hairline)
            glowLine(graphics, glide, { origin, y, position->x, y });
        const auto tick = ribbon.getHeight() * 0.25f;
        glowLine(graphics, glide, { position->x, y - tick, position->x, y + tick });
    }
    if (outside || entry.note + entry.glide < firstNote() - 0.5 || entry.note + entry.glide > lastNote() + 0.5)
    {
        // A pitch outside the range points to the nearer edge.
        const auto left = entry.note + entry.glide < firstNote();
        const auto edge = left ? 0.0f : static_cast<float>(getWidth());
        const auto back = left ? edge + light : edge - light;
        const juce::Point<float> tip { edge, field.getCentreY() };
        glowDisc(graphics, glide, tip, light * 0.5f, 1.0f);
        juce::Path arrow;
        arrow.addTriangle(edge, field.getCentreY(), back, field.getCentreY() - light * 0.5f, back,
                          field.getCentreY() + light * 0.5f);
        graphics.setColour(glide);
        graphics.fillPath(arrow);
        return;
    }

    // Slide: a trail that fades in from the field bottom to the light at the Slide height. The glow fades with it.
    const auto slide = colour(dimensionColour(MpeDimension::Slide));
    const auto bottom = field.getBottom();
    if (bottom - position->y > hairline)
    {
        const auto band = juce::Rectangle<float>(position->x - light * 0.5f, position->y, light, bottom - position->y);
        juce::ColourGradient across(slide.withAlpha(0.0f), band.getX(), 0.0f, slide.withAlpha(0.0f), band.getRight(), 0.0f, false);
        across.addColour(0.5, slide.withMultipliedAlpha(seaboardGlowAlpha));
        // A gradient fills one axis, so the trail glow fades down the field in steps of one light diameter.
        for (auto top = band.getY(); top < band.getBottom(); top += light)
        {
            const auto slice = band.withTop(top).withBottom(juce::jmin(top + light, band.getBottom()));
            juce::FillType fill(across);
            fill.setOpacity((bottom - slice.getCentreY()) / band.getHeight());
            graphics.setFillType(fill);
            graphics.fillRect(slice);
        }
        for (const auto& [ink, stroke] : { std::pair { colour(tokens::colour::chrome), indicatorWidth + hairline * 2.0f },
                                           std::pair { slide, indicatorWidth } })
        {
            graphics.setGradientFill(juce::ColourGradient::vertical(ink, position->y, ink.withAlpha(0.0f), bottom));
            graphics.fillRect(juce::Rectangle<float>(position->x - stroke * 0.5f, position->y, stroke, bottom - position->y));
        }
    }

    // Press: a soft circle that grows with pressure from the light to the largest Press circle.
    softCircle(graphics, colour(dimensionColour(MpeDimension::Press)), *position, pressDiameter(entry.press), 1.0f);
    if (appearance_ == SeaboardAppearance::Piano)
        glowRing(graphics, colour(dimensionColour(MpeDimension::Press)), *position, pressDiameter(entry.press), 1.0f);

    glowDisc(graphics, slide, *position, light * 0.5f, 1.0f);
    graphics.setColour(slide);
    graphics.fillEllipse(juce::Rectangle<float>(light, light).withCentre(*position));
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.drawEllipse(juce::Rectangle<float>(light, light).withCentre(*position), hairline);

    // Strike: the bloom in the fade list. Reduced motion shows a fixed bar, wider for a harder strike.
    if (model_.reducedMotion)
    {
        const auto strike = colour(dimensionColour(MpeDimension::Strike));
        const auto bar = juce::jmax(indicatorWidth, width * fraction(entry.strike));
        const auto area = juce::Rectangle<float>(bar, trackWidth).withCentre({ origin, field.getY() + trackWidth * 0.5f });
        glowLine(graphics, strike, { area.getX(), area.getCentreY(), area.getRight(), area.getCentreY() });
        graphics.setColour(strike);
        graphics.fillRect(area);
    }
}

void SeaboardSurface::drawFade(juce::Graphics& graphics, const Fade& fade, double now) const
{
    using namespace tokens::size;
    const juce::Point<float> centre { fade.position.x * static_cast<float>(getWidth()),
                                      fade.position.y * static_cast<float>(getHeight()) };
    const auto length = static_cast<float>(fade.lift ? seaboardLiftFadeMs : seaboardStrikeFadeMs);
    const auto age = juce::jlimit(0.0f, 1.0f, static_cast<float>(now - fade.startMs) / length);
    // Each fading mark grows quickly at first and then slows, while its light falls away on a smooth curve.
    const auto grow = 1.0f - (1.0f - age) * (1.0f - age);
    const auto alpha = 1.0f - smooth(age);

    if (!fade.lift)
    {
        // Strike: a soft bloom that opens out from the touch, brighter for a harder strike.
        const auto strike = colour(dimensionColour(MpeDimension::Strike));
        const auto radius = seaboardFlashDiameter * (0.6f + 0.65f * grow);
        juce::ColourGradient bloom(strike.withMultipliedAlpha(fade.strength * alpha), centre, strike.withAlpha(0.0f),
                                   centre.translated(radius, 0.0f), true);
        bloom.addColour(0.45, strike.withMultipliedAlpha(0.5f * fade.strength * alpha));
        graphics.setGradientFill(bloom);
        graphics.fillEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre));
        return;
    }

    // Lift: the Press circle and the light dissolve in the first half, and a ripple grows from the circle edge. A
    // faster release sends the ripple further.
    const auto dissolve = 1.0f - smooth(age * 2.0f);
    if (dissolve > 0.0f)
    {
        softCircle(graphics, colour(dimensionColour(MpeDimension::Press)), centre, fade.press, dissolve);
        if (appearance_ == SeaboardAppearance::Piano)
            glowRing(graphics, colour(dimensionColour(MpeDimension::Press)), centre, fade.press, dissolve);
        glowDisc(graphics, colour(dimensionColour(MpeDimension::Slide)), centre, seaboardLightDiameter * 0.5f, dissolve);
    }
    const auto start = juce::jmax(seaboardLightDiameter, fade.press);
    const auto reach = seaboardLiftDiameter * (0.35f + 0.65f * fade.strength);
    glowRing(graphics, colour(dimensionColour(MpeDimension::Lift)), centre, start + reach * grow, alpha);
}

void SeaboardSurface::paint(juce::Graphics& graphics)
{
    // The tuning labels lie under all marks at the top of the keywave field, clear of the glide ribbons.
    if (PianoKeyboard::hasKeyCents(model_.keyboard.keyCents))
    {
        const auto top = fieldBounds().getY() + tokens::size::trackWidth + static_cast<float>(tokens::space::xs);
        for (auto note = firstNote(); note <= lastNote(); ++note)
            if (const auto cents = PianoKeyboard::keyCentsOf(model_.keyboard.keyCents, note); cents != 0)
            {
                const auto light = appearance_ == SeaboardAppearance::Piano && !PianoKeyboard::isBlackKey(note);
                const auto ink = colour(light ? tokens::colour::chrome
                                             : model_.keyboard.enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);
                drawText(graphics, PianoKeyboard::centsLabel(cents),
                         cellBounds(note).withY(top).withHeight(static_cast<float>(tokens::type::caption.lineHeight))
                             .getSmallestIntegerContainer(),
                         tokens::type::caption, ink, juce::Justification::centred);
            }
    }

    // The fading marks lie under the live marks, so a new touch always shows on top.
    const auto now = displayNow();
    for (const auto& fade : fades_)
        drawFade(graphics, fade, now);
    for (std::size_t index = 0; index < feedback_.size(); ++index)
        drawFeedback(graphics, index);

    // The keyboard position shows only to a keyboard user, so a touch or mouse player sees the instrument alone. A ring
    // on the selected keywave replaces the shell ring around the whole surface.
    if (showsFocusCue())
    {
        const auto cell = cellBounds(selected_).reduced(tokens::size::focusRingOffset + tokens::size::focusRingWidth);
        if (appearance_ == SeaboardAppearance::Piano)
        {
            graphics.setColour(colour(tokens::colour::chrome));
            graphics.drawRoundedRectangle(cell.expanded(tokens::size::focusRingOffset + tokens::size::focusRingWidth * 0.5f),
                                          tokens::size::controlRadius + tokens::size::focusRingOffset,
                                          tokens::size::focusRingWidth + tokens::size::hairline * 2.0f);
        }
        drawFocusRing(graphics, cell, false);
        const auto diameter = tokens::size::statusDot;
        graphics.setColour(colour(tokens::colour::focus));
        graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter)
                                 .withCentre({ centreOf(selected_), lowerRibbon().getCentreY() }));
    }

    // A surface that refuses input shows its status, and the page dims the light lines. A veil would draw a dark panel
    // inside the body.
    if (!model_.keyboard.enabled)
    {
        if (model_.keyboard.statusCaption.isNotEmpty())
        {
            const auto area = getLocalBounds().toFloat();
            const auto badgeWidth = juce::jmin(area.getWidth() - static_cast<float>(tokens::space::md),
                                               textWidth(model_.keyboard.statusCaption, tokens::type::status)
                                                   + static_cast<float>(tokens::space::lg));
            const auto badgeHeight = static_cast<float>(tokens::type::status.lineHeight + tokens::space::xs);
            const auto badge = juce::Rectangle<float>(badgeWidth, badgeHeight).withCentre(area.getCentre());
            graphics.setColour(colour(tokens::colour::controlWell));
            graphics.fillRoundedRectangle(badge, tokens::size::controlRadius);
            graphics.setColour(colour(tokens::colour::hairline));
            graphics.drawRoundedRectangle(badge, tokens::size::controlRadius, tokens::size::hairline);
            drawText(graphics, model_.keyboard.statusCaption, badge.getSmallestIntegerContainer(), tokens::type::status,
                     colour(tokens::colour::secondaryInk), juce::Justification::centred);
        }
    }
}
} // namespace solstice::ui
