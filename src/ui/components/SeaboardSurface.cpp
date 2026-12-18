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
} // namespace

SeaboardSurface::SeaboardSurface()
{
    setWantsKeyboardFocus(true);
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

void SeaboardSurface::setModel(const MpePianoModel& model)
{
    auto next = model;
    next.firstNote = clampSeaboardFirstNote(next.firstNote);
    // The notes under the fingers change with the range, so the old notes end before the new range shows.
    if (next.firstNote != model_.firstNote || !next.keyboard.enabled)
        releaseGestures();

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

    feedback_ = std::move(feedback);
    ++feedbackRepaints_;
    repaint();
}

bool SeaboardSurface::isVisibleFeedback(const PianoNoteFeedback& note) const noexcept
{
    return !note.released || note.releaseAgeMs < pianoLiftDisplayMs;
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
              + PianoKeyboard::noteName(lastNote()) + ". " + PianoKeyboard::noteName(selected_) + ", note "
              + juce::String(selected_);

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

void SeaboardSurface::focusLost(FocusChangeType)
{
    releaseGestures();
}

void SeaboardSurface::visibilityChanged()
{
    if (!isVisible())
        releaseGestures();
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

void SeaboardSurface::drawRibbon(juce::Graphics& graphics, juce::Rectangle<float> ribbon) const
{
    using namespace tokens::colour;
    const auto strip = ribbon.reduced(0.0f, tokens::size::hairline);
    graphics.setColour(colour(controlWell));
    graphics.fillRoundedRectangle(strip, tokens::size::controlRadius);
    graphics.setColour(colour(hairline));
    graphics.drawRoundedRectangle(strip, tokens::size::controlRadius, tokens::size::hairline);

    // A tick at each C keeps the octave readable on the ribbon.
    graphics.setColour(colour(caption));
    for (auto note = firstNote(); note <= lastNote(); ++note)
        if (note % notesPerOctave == 0)
            graphics.fillRect(juce::Rectangle<float>(tokens::size::hairline, strip.getHeight())
                                  .withCentre({ centreOf(note), strip.getCentreY() }));
}

void SeaboardSurface::drawKeywaves(juce::Graphics& graphics) const
{
    using namespace tokens::colour;
    const auto field = fieldBounds();
    const auto width = cellWidth();
    graphics.setColour(colour(controlWell));
    graphics.fillRect(field);

    for (auto note = firstNote(); note <= lastNote(); ++note)
    {
        const auto cell = cellBounds(note).withY(field.getY()).withHeight(field.getHeight());
        const auto sharp = PianoKeyboard::isBlackKey(note);
        const auto crest = cell.withSizeKeepingCentre(
            width * (sharp ? tokens::size::seaboardRidgeWidth : tokens::size::seaboardCrestWidth),
            cell.getHeight() - tokens::size::hairline * 2.0f);

        // The trough between two keywaves stays dark. The crest rises from it, and a sharp ridge rises higher.
        graphics.setColour(colour(sharp ? activeTrack : raisedControl));
        graphics.fillRoundedRectangle(crest, crest.getWidth() * 0.5f);
        if (sharp)
        {
            graphics.setColour(colour(model_.keyboard.enabled ? secondaryInk : caption));
            graphics.fillRoundedRectangle(crest.withHeight(tokens::size::indicatorWidth), tokens::size::hairline);
        }

        if (note == selected_)
        {
            const auto diameter = juce::jmin(tokens::size::statusDot, crest.getWidth());
            graphics.setColour(colour(model_.keyboard.enabled ? information : caption));
            graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter)
                                     .withCentre({ cell.getCentreX(), cell.getBottom() - static_cast<float>(tokens::space::xs)
                                                                          - diameter * 0.5f }));
        }
        else if (note % notesPerOctave == 0)
        {
            const auto text = PianoKeyboard::noteName(note);
            const auto line = static_cast<float>(tokens::type::caption.lineHeight);
            drawText(graphics, text,
                     juce::Rectangle<float>(cell.getX(), cell.getBottom() - line, cell.getWidth(), line)
                         .getSmallestIntegerContainer(),
                     tokens::type::caption,
                     colour(model_.keyboard.enabled ? tokens::type::caption.colour : disabledInk),
                     juce::Justification::centred);
        }
    }
}

void SeaboardSurface::drawFeedback(juce::Graphics& graphics, std::size_t index) const
{
    const auto position = feedbackPosition(index);
    if (!position)
        return;

    const auto& entry = feedback_[index];
    const auto field = fieldBounds();
    const auto width = cellWidth();
    const auto outline = colour(tokens::colour::chrome);
    const auto outside = entry.note < firstNote() || entry.note > lastNote();
    const auto origin = juce::jlimit(0.0f, static_cast<float>(getWidth()), centreOf(entry.note));
    const auto light = tokens::size::seaboardLightDiameter;

    if (entry.released)
    {
        // Lift: a ring at the last position. A faster release gives a larger ring. It fades over the Lift time.
        auto alpha = 1.0f - static_cast<float>(entry.releaseAgeMs) / static_cast<float>(pianoLiftDisplayMs);
        if (model_.reducedMotion)
            alpha = 1.0f;
        const auto diameter = light + (tokens::size::seaboardLiftDiameter - light) * fraction(entry.lift);
        graphics.setColour(colour(dimensionColour(MpeDimension::Lift)).withMultipliedAlpha(juce::jlimit(0.0f, 1.0f, alpha)));
        graphics.drawEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(*position), tokens::size::indicatorWidth);
        return;
    }

    // Glide: a line on both ribbons from the original note to a tick at the current pitch.
    graphics.setColour(colour(dimensionColour(MpeDimension::Glide)));
    for (const auto ribbon : { upperRibbon(), lowerRibbon() })
    {
        const auto y = ribbon.getCentreY();
        graphics.fillRect(juce::Rectangle<float>(juce::jmin(origin, position->x), y - tokens::size::hairline,
                                                 std::abs(position->x - origin), tokens::size::indicatorWidth));
        graphics.fillRect(juce::Rectangle<float>(tokens::size::indicatorWidth, ribbon.getHeight()).withCentre({ position->x, y }));
    }
    if (outside || entry.note + entry.glide < firstNote() - 0.5 || entry.note + entry.glide > lastNote() + 0.5)
    {
        // A pitch outside the range points to the nearer edge.
        const auto left = entry.note + entry.glide < firstNote();
        const auto edge = left ? 0.0f : static_cast<float>(getWidth());
        const auto back = left ? edge + light : edge - light;
        juce::Path arrow;
        arrow.addTriangle(edge, field.getCentreY(), back, field.getCentreY() - light * 0.5f, back,
                          field.getCentreY() + light * 0.5f);
        graphics.fillPath(arrow);
        return;
    }

    // Slide: a vertical trail from the field bottom to the light at the Slide height.
    const auto slide = colour(dimensionColour(MpeDimension::Slide));
    graphics.setColour(slide.withMultipliedAlpha(0.5f));
    graphics.fillRect(juce::Rectangle<float>(position->x - tokens::size::hairline, position->y, tokens::size::indicatorWidth,
                                             field.getBottom() - position->y));

    // Press: a halo that grows from the light to the half width of a keywave.
    const auto halo = light + (width - light) * fraction(entry.press);
    graphics.setColour(colour(dimensionColour(MpeDimension::Press)));
    graphics.drawEllipse(juce::Rectangle<float>(halo, halo).withCentre(*position), tokens::size::indicatorWidth);

    graphics.setColour(slide);
    graphics.fillEllipse(juce::Rectangle<float>(light, light).withCentre(*position));
    graphics.setColour(outline);
    graphics.drawEllipse(juce::Rectangle<float>(light, light).withCentre(*position), tokens::size::hairline);

    // Strike: a flash on the first frame, brighter for a harder strike. Reduced motion shows a fixed bar.
    const auto strike = colour(dimensionColour(MpeDimension::Strike));
    if (model_.reducedMotion)
    {
        const auto bar = juce::jmax(tokens::size::indicatorWidth, width * fraction(entry.strike));
        graphics.setColour(strike);
        graphics.fillRect(juce::Rectangle<float>(bar, tokens::size::trackWidth)
                              .withCentre({ origin, field.getY() + tokens::size::trackWidth * 0.5f }));
    }
    else if (entry.attack)
    {
        const auto flash = tokens::size::seaboardFlashDiameter;
        graphics.setColour(strike.withMultipliedAlpha(fraction(entry.strike)));
        graphics.fillEllipse(juce::Rectangle<float>(flash, flash).withCentre(*position));
    }
}

void SeaboardSurface::paint(juce::Graphics& graphics)
{
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.fillRect(getLocalBounds());
    drawKeywaves(graphics);
    drawRibbon(graphics, upperRibbon());
    drawRibbon(graphics, lowerRibbon());

    for (std::size_t index = 0; index < feedback_.size(); ++index)
        drawFeedback(graphics, index);

    if (!model_.keyboard.enabled)
    {
        graphics.setColour(colour(tokens::colour::inactiveVeil));
        graphics.fillRect(getLocalBounds());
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
