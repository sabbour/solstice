#include "theme/SolsticeTheme.h"

#include <SolsticeFonts.h>

namespace solstice::ui
{
namespace
{
struct EmbeddedFaces
{
    juce::Typeface::Ptr regular;
    juce::Typeface::Ptr medium;
    juce::Typeface::Ptr semiBold;
    juce::Typeface::Ptr bold;
};

juce::Typeface::Ptr loadFace(const char* data, int size)
{
    auto face = juce::Typeface::createSystemTypefaceFor(data, static_cast<std::size_t>(size));
    jassert(face != nullptr);
    return face;
}

const EmbeddedFaces& embeddedFaces()
{
    // Static process storage keeps the embedded faces alive for every JUCE font.
    static const auto faces = [] {
        EmbeddedFaces loaded {
            loadFace(SolsticeFonts::RedHatDisplayRegular_ttf, SolsticeFonts::RedHatDisplayRegular_ttfSize),
            loadFace(SolsticeFonts::RedHatDisplayMedium_ttf, SolsticeFonts::RedHatDisplayMedium_ttfSize),
            loadFace(SolsticeFonts::RedHatDisplaySemiBold_ttf, SolsticeFonts::RedHatDisplaySemiBold_ttfSize),
            loadFace(SolsticeFonts::RedHatDisplayBold_ttf, SolsticeFonts::RedHatDisplayBold_ttfSize),
        };

        for (auto* face : { &loaded.medium, &loaded.semiBold, &loaded.bold })
            if (*face == nullptr)
                *face = loaded.regular;

        return loaded;
    }();
    return faces;
}

juce::Typeface::Ptr faceFor(int weight)
{
    const auto& faces = embeddedFaces();

    if (weight >= 700)
        return faces.bold;

    if (weight >= 600)
        return faces.semiBold;

    return weight >= 500 ? faces.medium : faces.regular;
}

bool isSecondary(const juce::Button& button)
{
    return button.getProperties()["solstice.variant"].toString() == "secondary";
}
} // namespace

juce::Colour colour(std::uint32_t argb)
{
    return juce::Colour { argb };
}

juce::Font font(const tokens::TypeRole& role)
{
    const auto face = faceFor(role.weight);
    // FontOptions needs a valid face. A failed load falls back to JUCE fonts.
    const auto options = face != nullptr ? juce::FontOptions { face } : juce::FontOptions {};
    juce::Font result { options.withPointHeight(role.size) };
    // JUCE tracking is a fraction of the font height. The token is a fraction of the em size.
    return result.withExtraKerningFactor(role.tracking * role.size / result.getHeight());
}

float textWidth(const juce::String& text, const tokens::TypeRole& role)
{
    return juce::GlyphArrangement::getStringWidth(font(role), text);
}

void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Justification justification)
{
    drawText(graphics, text, area, role, colour(role.colour), justification);
}

void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Colour textColour,
              juce::Justification justification)
{
    graphics.setFont(font(role));
    graphics.setColour(textColour);
    graphics.drawText(text, area, justification, true);
}

void drawTileFrame(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    // Half a hairline keeps the stroke inside the component bounds.
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::window));
    graphics.fillRoundedRectangle(frame, tokens::size::tileRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::tileRadius, tokens::size::hairline);
}

void drawInsetFrame(juce::Graphics& graphics, juce::Rectangle<float> area)
{
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::controlWell));
    graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);
}

void drawStatusDot(juce::Graphics& graphics, juce::Point<float> centre, StatusTone tone)
{
    const auto dot = tokens::size::statusDot;
    graphics.setColour(colour(toneColour(tone)));
    graphics.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre(centre));
}

const tokens::TypeRole& buttonRole(const juce::Button& button)
{
    return button.getProperties()["solstice.compact"] ? tokens::type::compactButton : tokens::type::button;
}

ControlState controlState(const juce::Component& component)
{
    // The gallery sets the visualState property on a cell. Each control in the cell then draws
    // that state without a real mouse, so a static snapshot can show hover.
    juce::String forced;
    for (auto* item = &component; item != nullptr && forced.isEmpty(); item = item->getParentComponent())
        forced = item->getProperties()[property::visualState].toString();

    const auto& properties = component.getProperties();
    ControlState state;
    state.enabled = component.isEnabled();
    state.active = forced == "active" || (component.isMouseButtonDown(true) && state.enabled);
    state.hover = state.active || forced == "hover" || (component.isMouseOver(true) && state.enabled);
    state.readOnly = properties[property::readOnly];
    state.invalid = properties[property::invalid];
    state.busy = properties[property::busy];
    state.compact = properties[property::compact];
    return state;
}

void setControlFlags(juce::Component& component, bool readOnly, bool invalid, bool busy, bool compact)
{
    auto& properties = component.getProperties();
    properties.set(property::readOnly, readOnly);
    properties.set(property::invalid, invalid);
    properties.set(property::busy, busy);
    properties.set(property::compact, compact);
    component.repaint();
}

ControlPalette controlPalette(const ControlState& state)
{
    using namespace tokens::colour;

    // The order sets the priority: disabled first, then read-only or busy, then hover.
    // Invalid changes only the outline and the fill, so it shows on top of each other state.
    if (!state.enabled)
        return { colour(controlWell), colour(window),     colour(hairline),    colour(hairline),
                 colour(activeTrack), colour(caption),    colour(disabledInk), colour(disabledInk) };

    ControlPalette palette { colour(raisedControl), colour(controlWell), colour(hairline),   colour(activeTrack),
                             colour(secondaryInk),  colour(primaryInk),  colour(primaryInk), colour(secondaryInk) };

    if (state.readOnly || state.busy)
    {
        palette.body = colour(controlWell);
        palette.fill = colour(caption);
        palette.thumb = colour(secondaryInk);
        palette.ink = colour(secondaryInk);
    }
    else if (state.hover)
    {
        palette.body = colour(activeTrack);
        palette.field = colour(raisedControl);
        palette.outline = colour(caption);
        palette.fill = colour(primaryInk);
    }

    if (state.invalid)
    {
        palette.outline = colour(error);
        palette.fill = colour(error);
    }

    return palette;
}

void drawValueText(juce::Graphics& graphics,
                   const juce::String& value,
                   const juce::String& unit,
                   juce::Rectangle<int> area,
                   juce::Colour valueInk,
                   juce::Justification justification)
{
    if (unit.isEmpty())
    {
        drawText(graphics, value, area, tokens::type::controlValue, valueInk, justification);
        return;
    }

    const auto gap = static_cast<float>(tokens::space::xs);
    const auto valueWidth = textWidth(value, tokens::type::controlValue);
    const auto unitWidth = textWidth(unit, tokens::type::caption);
    // The value and the unit use two type roles. The pair is measured as one line, then aligned.
    const auto total = juce::jmin(static_cast<float>(area.getWidth()), valueWidth + gap + unitWidth);
    auto line = area.toFloat();

    if (justification.testFlags(juce::Justification::horizontallyCentred))
        line = line.withSizeKeepingCentre(total, line.getHeight());
    else if (justification.testFlags(juce::Justification::right))
        line = line.withTrimmedLeft(line.getWidth() - total);

    const auto valueArea = line.removeFromLeft(valueWidth).getSmallestIntegerContainer();
    line.removeFromLeft(gap);
    const auto vertical = juce::Justification(justification.getOnlyVerticalFlags() | juce::Justification::left);
    drawText(graphics, value, valueArea, tokens::type::controlValue, valueInk, vertical);
    drawText(graphics, unit, line.getSmallestIntegerContainer(), tokens::type::caption, vertical);
}

void drawFocusRing(juce::Graphics& graphics, juce::Rectangle<float> area, bool round)
{
    const auto ring = area.expanded(tokens::size::focusRingOffset + tokens::size::focusRingWidth * 0.5f);
    // A round ring uses half of the short side as the radius.
    // Around a square dial it is a circle. Around a switch it is a pill.
    const auto radius = round ? juce::jmin(ring.getWidth(), ring.getHeight()) * 0.5f
                              : tokens::size::controlRadius + tokens::size::focusRingOffset;
    graphics.setColour(colour(tokens::colour::focus));
    graphics.drawRoundedRectangle(ring, radius, tokens::size::focusRingWidth);
}

bool hasRoundFocusRing(const juce::Component& component)
{
    return component.getProperties()[property::focusRound];
}

SolsticeLookAndFeel::SolsticeLookAndFeel()
{
    // Text buttons use the look and feel as the one source of state colours.
    setColour(juce::ResizableWindow::backgroundColourId, colour(tokens::colour::window));
    setColour(juce::TextButton::buttonColourId, colour(tokens::colour::raisedControl));
    setColour(juce::TextButton::buttonOnColourId, colour(tokens::colour::activeTrack));
    setColour(juce::TextButton::textColourOffId, colour(tokens::colour::primaryInk));
    setColour(juce::TextButton::textColourOnId, colour(tokens::colour::primaryInk));

    setColour(juce::ComboBox::textColourId, colour(tokens::colour::primaryInk));
    setColour(juce::ComboBox::backgroundColourId, colour(tokens::colour::controlWell));
    setColour(juce::ComboBox::outlineColourId, colour(tokens::colour::hairline));
    setColour(juce::ComboBox::arrowColourId, colour(tokens::colour::secondaryInk));
    setColour(juce::PopupMenu::backgroundColourId, colour(tokens::colour::panel));
    setColour(juce::PopupMenu::textColourId, colour(tokens::colour::primaryInk));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, colour(tokens::colour::selected));
    setColour(juce::PopupMenu::highlightedTextColourId, colour(tokens::colour::primaryInk));

    setColour(juce::Label::textColourId, colour(tokens::colour::primaryInk));
    // Label backgrounds are clear. The primitive draws the field under the label.
    setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Label::backgroundWhenEditingColourId, colour(tokens::colour::controlWell));
    setColour(juce::Label::textWhenEditingColourId, colour(tokens::colour::primaryInk));
    setColour(juce::Label::outlineWhenEditingColourId, colour(tokens::colour::hairline));
    setColour(juce::TextEditor::backgroundColourId, colour(tokens::colour::controlWell));
    setColour(juce::TextEditor::textColourId, colour(tokens::colour::primaryInk));
    setColour(juce::TextEditor::highlightColourId, colour(tokens::colour::selected));
    setColour(juce::TextEditor::highlightedTextColourId, colour(tokens::colour::primaryInk));
    setColour(juce::TextEditor::outlineColourId, colour(tokens::colour::hairline));
    // The editor outline stays the same with focus. AppShell draws the focus ring.
    setColour(juce::TextEditor::focusedOutlineColourId, colour(tokens::colour::hairline));
    setColour(juce::CaretComponent::caretColourId, colour(tokens::colour::primaryInk));

    setColour(juce::TooltipWindow::backgroundColourId, colour(tokens::colour::raisedControl));
    setColour(juce::TooltipWindow::textColourId, colour(tokens::colour::primaryInk));
    setColour(juce::TooltipWindow::outlineColourId, colour(tokens::colour::hairline));
}

juce::Font SolsticeLookAndFeel::getTextButtonFont(juce::TextButton& button, int)
{
    return font(buttonRole(button));
}

void SolsticeLookAndFeel::drawButtonBackground(
    juce::Graphics& graphics,
    juce::Button& button,
    const juce::Colour&,
    bool isMouseOver,
    bool isButtonDown)
{
    const auto primary = !isSecondary(button) && button.isEnabled();
    auto fill = colour(primary ? tokens::colour::primaryInk : tokens::colour::raisedControl);

    if (button.isEnabled() && isButtonDown)
        fill = colour(primary ? tokens::colour::secondaryInk : tokens::colour::selected);
    else if (button.isEnabled() && isMouseOver)
        fill = primary ? fill.withMultipliedBrightness(0.92f) : colour(tokens::colour::selected);

    graphics.setColour(fill);
    graphics.fillRoundedRectangle(button.getLocalBounds().toFloat(), tokens::size::controlRadius);
}

void SolsticeLookAndFeel::drawButtonText(
    juce::Graphics& graphics,
    juce::TextButton& button,
    bool,
    bool)
{
    const auto primary = !isSecondary(button) && button.isEnabled();
    const auto ink = !button.isEnabled() ? tokens::colour::disabledInk
                     : primary           ? tokens::colour::chrome
                                         : tokens::colour::primaryInk;
    drawText(graphics,
             button.getButtonText(),
             button.getLocalBounds(),
             buttonRole(button),
             colour(ink),
             juce::Justification::centred);
}


namespace
{
juce::Point<float> pointOnCircle(juce::Point<float> centre, float radius, float angle)
{
    return centre.getPointOnCircumference(radius, angle);
}

juce::PathStrokeType trackStroke()
{
    return { tokens::size::trackWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded };
}

bool isBipolar(const juce::Slider& slider)
{
    return slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
}

// EDITOR_UI.md: the span of the modulation routes, a base value tick, and the marker of the moving value.
void drawModulationSpan(juce::Graphics& graphics,
                        const juce::Slider& slider,
                        const ControlState& state,
                        const ControlPalette& palette,
                        juce::Point<float> centre,
                        float arcRadius,
                        float bodyRadius,
                        float outerRadius,
                        float position,
                        float startAngle,
                        float endAngle)
{
    const auto& properties = slider.getProperties();
    if (!properties.contains(property::modulationMinimum))
        return;

    const auto angleAt = [&](const juce::var& offset)
    {
        const auto proportion = juce::jlimit(0.0f, 1.0f, position + static_cast<float>(static_cast<double>(offset)));
        return startAngle + proportion * (endAngle - startAngle);
    };
    const auto dimension = static_cast<MpeDimension>(static_cast<int>(properties[property::modulationDimension]));
    // A route with no dimension uses the ink that is not the value fill, so the span shows over the fill.
    const auto plainInk = palette.fill == colour(tokens::colour::primaryInk) ? colour(tokens::colour::secondaryInk)
                                                                             : colour(tokens::colour::primaryInk);
    const auto ink = !state.enabled || state.busy ? colour(tokens::colour::disabledInk)
                   : state.readOnly               ? colour(tokens::colour::secondaryInk)
                   : dimension == MpeDimension::None ? plainInk
                                                     : colour(dimensionColour(dimension));
    const auto low = angleAt(properties[property::modulationMinimum]);
    const auto high = angleAt(properties[property::modulationMaximum]);

    // The gap below the dial stays clear of the live marker, even at zero depth.
    graphics.setColour(ink);
    const auto dot = tokens::size::modulationMarkerDiameter;
    graphics.fillEllipse(juce::Rectangle<float>(dot, dot).withCentre({ centre.x, centre.y + bodyRadius }));

    // The span is a lane on the inner edge of the track. The value fill stays visible on the outer edge.
    if (high > low)
    {
        const auto laneRadius = arcRadius - (tokens::size::trackWidth - tokens::size::modulationSpanWidth) * 0.5f;
        juce::Path span;
        span.addCentredArc(centre.x, centre.y, laneRadius, laneRadius, 0.0f, low, high, true);
        graphics.setColour(ink);
        graphics.strokePath(span, { tokens::size::modulationSpanWidth, juce::PathStrokeType::curved,
                                    juce::PathStrokeType::butt });
    }

    // The base tick crosses the track and the gap, so the base value shows at each end of the span.
    const auto baseAngle = startAngle + position * (endAngle - startAngle);
    graphics.setColour(palette.thumb);
    graphics.drawLine({ pointOnCircle(centre, bodyRadius, baseAngle), pointOnCircle(centre, outerRadius, baseAngle) },
                      tokens::size::indicatorWidth);

    if (!properties.contains(property::modulationCurrent))
        return;

    const auto marker = juce::Rectangle<float>(tokens::size::modulationMarkerDiameter,
                                               tokens::size::modulationMarkerDiameter)
                            .withCentre(pointOnCircle(centre, arcRadius, angleAt(properties[property::modulationCurrent])));
    graphics.setColour(ink);
    graphics.fillEllipse(marker);
    graphics.setColour(colour(tokens::colour::chrome));
    graphics.drawEllipse(marker, tokens::size::hairline);
}

juce::TextLayout layoutTooltip(const juce::String& text, juce::Colour ink)
{
    juce::AttributedString attributed;
    attributed.setJustification(juce::Justification::topLeft);
    attributed.append(text, font(tokens::type::detail), ink);
    juce::TextLayout layout;
    // Balanced lines stop a two-line tooltip from putting one short word on the second line.
    layout.createLayoutWithBalancedLineLengths(
        attributed, static_cast<float>(tokens::size::tooltipMaxWidth - tokens::space::sm * 2));
    return layout;
}
} // namespace

void SolsticeLookAndFeel::drawRotarySlider(juce::Graphics& graphics,
                                           int x,
                                           int y,
                                           int width,
                                           int height,
                                           float position,
                                           float startAngle,
                                           float endAngle,
                                           juce::Slider& slider)
{
    const auto state = controlState(slider);
    auto palette = controlPalette(state);
    auto bright = false;
    for (const juce::Component* item = &slider; item != nullptr && !bright; item = item->getParentComponent())
        bright = item->getProperties()[property::brightArc];
    if (bright && state.enabled && !state.readOnly && !state.busy && !state.invalid)
        palette.fill = colour(tokens::colour::primaryInk);
    const auto diameter = static_cast<float>(juce::jmin(width, height));
    const auto area = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                             static_cast<float>(width), static_cast<float>(height))
                          .withSizeKeepingCentre(diameter, diameter);
    const auto centre = area.getCentre();
    // The arc is on the outer edge. The body sits inside it with a small gap.
    const auto arcRadius = (diameter - tokens::size::trackWidth) * 0.5f;

    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    graphics.setColour(palette.track);
    graphics.strokePath(track, trackStroke());

    // A bipolar range fills from zero, so a centre value shows no fill.
    const auto origin = isBipolar(slider) ? static_cast<float>(slider.valueToProportionOfLength(0.0)) : 0.0f;
    const auto originAngle = startAngle + origin * (endAngle - startAngle);
    const auto valueAngle = startAngle + position * (endAngle - startAngle);

    if (std::abs(valueAngle - originAngle) > 0.0f)
    {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            juce::jmin(originAngle, valueAngle), juce::jmax(originAngle, valueAngle), true);
        graphics.setColour(palette.fill);
        graphics.strokePath(value, trackStroke());
    }

    const auto bodyRadius = diameter * 0.5f - tokens::size::trackWidth - static_cast<float>(tokens::space::xs) * 0.5f;
    drawModulationSpan(graphics, slider, state, palette, centre, arcRadius, bodyRadius, diameter * 0.5f, position,
                       startAngle, endAngle);

    const auto body = juce::Rectangle<float>(bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre(centre);
    graphics.setColour(palette.body);
    graphics.fillEllipse(body);
    graphics.setColour(palette.outline);
    graphics.drawEllipse(body.reduced(tokens::size::hairline * 0.5f), tokens::size::hairline);

    // The pointer starts away from the centre so the body reads as a dial, not a clock hand.
    // With text in the middle, as on the Equator2 macro dials, the pointer starts outside the text.
    const auto cap = slider.getProperties()[property::capText].toString();
    if (cap.isNotEmpty())
        drawText(graphics, cap, body.toNearestInt(), tokens::type::compactButton, palette.thumb,
                 juce::Justification::centred);
    const auto inner = pointOnCircle(centre, bodyRadius * (cap.isEmpty() ? 0.35f : 0.65f), valueAngle);
    const auto outer = pointOnCircle(centre, bodyRadius - static_cast<float>(tokens::space::xs), valueAngle);
    graphics.setColour(palette.thumb);
    graphics.drawLine({ inner, outer }, tokens::size::indicatorWidth);
    graphics.fillEllipse(juce::Rectangle<float>(tokens::size::indicatorWidth, tokens::size::indicatorWidth)
                             .withCentre(outer));
    graphics.fillEllipse(juce::Rectangle<float>(tokens::size::indicatorWidth, tokens::size::indicatorWidth)
                             .withCentre(inner));
}

void SolsticeLookAndFeel::drawLinearSlider(juce::Graphics& graphics,
                                           int x,
                                           int y,
                                           int width,
                                           int height,
                                           float position,
                                           float,
                                           float,
                                           juce::Slider::SliderStyle,
                                           juce::Slider& slider)
{
    const auto palette = controlPalette(controlState(slider));
    const auto horizontal = slider.isHorizontal();
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    // JUCE gives a track that is inset by the thumb radius, so the thumb stays inside the bounds.
    const auto start = horizontal ? juce::Point<float>(area.getX(), area.getCentreY())
                                  : juce::Point<float>(area.getCentreX(), area.getBottom());
    const auto end = horizontal ? juce::Point<float>(area.getRight(), area.getCentreY())
                                : juce::Point<float>(area.getCentreX(), area.getY());
    const auto thumb = horizontal ? juce::Point<float>(position, area.getCentreY())
                                  : juce::Point<float>(area.getCentreX(), position);
    const auto originPosition = static_cast<float>(slider.getPositionOfValue(0.0));
    const auto origin = !isBipolar(slider) ? start
                        : horizontal       ? juce::Point<float>(originPosition, area.getCentreY())
                                           : juce::Point<float>(area.getCentreX(), originPosition);

    juce::Path track;
    track.startNewSubPath(start);
    track.lineTo(end);
    graphics.setColour(palette.track);
    graphics.strokePath(track, trackStroke());

    if (origin != thumb)
    {
        juce::Path value;
        value.startNewSubPath(origin);
        value.lineTo(thumb);
        graphics.setColour(palette.fill);
        graphics.strokePath(value, trackStroke());
    }

    const auto knob = juce::Rectangle<float>(tokens::size::thumbDiameter, tokens::size::thumbDiameter).withCentre(thumb);
    graphics.setColour(palette.thumb);
    graphics.fillEllipse(knob);
    graphics.setColour(palette.outline);
    graphics.drawEllipse(knob.reduced(tokens::size::hairline * 0.5f), tokens::size::hairline);
}

int SolsticeLookAndFeel::getSliderThumbRadius(juce::Slider&)
{
    return juce::roundToInt(tokens::size::thumbDiameter * 0.5f);
}

void SolsticeLookAndFeel::drawToggleButton(juce::Graphics& graphics, juce::ToggleButton& button, bool, bool)
{
    const auto state = controlState(button);
    const auto palette = controlPalette(state);
    const auto on = button.getToggleState();
    const auto bounds = button.getLocalBounds().toFloat();
    // A switch and a checkbox show hover with a lighter outline, not with a new fill.
    const auto outline = state.invalid ? palette.outline
                         : state.hover ? colour(tokens::colour::caption)
                                       : colour(tokens::colour::hairline);

    if (button.getProperties()[property::style].toString() == "checkbox")
    {
        const auto box = bounds.withSizeKeepingCentre(static_cast<float>(tokens::size::checkboxSize),
                                                      static_cast<float>(tokens::size::checkboxSize));
        graphics.setColour(on ? palette.thumb : palette.field);
        graphics.fillRoundedRectangle(box, tokens::size::controlRadius);
        // An empty box needs a visible edge on a dark well. The hairline is too faint, so it uses the caption ink.
        const auto emptyOutline = state.invalid || !state.enabled ? outline
                                  : state.hover                   ? colour(tokens::colour::secondaryInk)
                                                                  : colour(tokens::colour::caption);
        graphics.setColour(on && !state.invalid ? palette.thumb : emptyOutline);
        graphics.drawRoundedRectangle(box.reduced(tokens::size::hairline * 0.5f),
                                      tokens::size::controlRadius,
                                      tokens::size::hairline);

        if (on)
        {
            // The tick points are fractions of the box, so the mark scales with the token size.
            const auto mark = box.reduced(static_cast<float>(tokens::space::xs) * 0.75f);
            juce::Path tick;
            tick.startNewSubPath(mark.getX(), mark.getCentreY());
            tick.lineTo(mark.getX() + mark.getWidth() * 0.38f, mark.getBottom() - mark.getHeight() * 0.12f);
            tick.lineTo(mark.getRight(), mark.getY() + mark.getHeight() * 0.12f);
            graphics.setColour(colour(tokens::colour::chrome));
            graphics.strokePath(tick, { tokens::size::indicatorWidth, juce::PathStrokeType::curved,
                                        juce::PathStrokeType::rounded });
        }
        return;
    }

    const auto track = bounds.withSizeKeepingCentre(static_cast<float>(tokens::size::switchWidth),
                                                    static_cast<float>(tokens::size::switchHeight));
    const auto radius = track.getHeight() * 0.5f;
    graphics.setColour(on ? colour(state.enabled ? tokens::colour::activeTrack : tokens::colour::raisedControl)
                          : palette.field);
    graphics.fillRoundedRectangle(track, radius);
    graphics.setColour(outline);
    graphics.drawRoundedRectangle(track.reduced(tokens::size::hairline * 0.5f), radius, tokens::size::hairline);

    const auto thumbDiameter = track.getHeight() - static_cast<float>(tokens::space::xs);
    const auto inset = static_cast<float>(tokens::space::xs) * 0.5f + thumbDiameter * 0.5f;
    const auto centre = juce::Point<float>(on ? track.getRight() - inset : track.getX() + inset, track.getCentreY());
    graphics.setColour(on ? palette.thumb : (state.enabled ? colour(tokens::colour::caption) : palette.track));
    graphics.fillEllipse(juce::Rectangle<float>(thumbDiameter, thumbDiameter).withCentre(centre));
}

void SolsticeLookAndFeel::drawComboBox(juce::Graphics& graphics,
                                       int width,
                                       int height,
                                       bool,
                                       int,
                                       int,
                                       int,
                                       int,
                                       juce::ComboBox& box)
{
    const auto state = controlState(box);
    const auto palette = controlPalette(state);
    const auto area = juce::Rectangle<int>(width, height).toFloat().reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(palette.field);
    graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    graphics.setColour(palette.outline);
    graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

    // A read-only list cannot open, so it gets no arrow.
    if (state.readOnly)
        return;

    const auto chevron = juce::Rectangle<float>(static_cast<float>(tokens::space::sm), static_cast<float>(tokens::space::xs))
                             .withCentre({ area.getRight() - static_cast<float>(tokens::space::md + tokens::space::xs),
                                           area.getCentreY() });
    juce::Path arrow;
    arrow.startNewSubPath(chevron.getTopLeft());
    arrow.lineTo(chevron.getCentreX(), chevron.getBottom());
    arrow.lineTo(chevron.getTopRight());
    graphics.setColour(palette.labelInk);
    graphics.strokePath(arrow, { tokens::size::hairline * 1.5f, juce::PathStrokeType::curved,
                                 juce::PathStrokeType::rounded });
}

juce::Font SolsticeLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return font(tokens::type::controlValue);
}

void SolsticeLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    // The right trim keeps the text clear of the arrow. A leading icon has the icon size and a small gap at each side.
    const auto left = box.getProperties()[property::leadingIcon]
                        ? tokens::space::sm + tokens::size::icon + tokens::space::sm
                        : tokens::space::md;
    label.setBounds(box.getLocalBounds()
                        .withTrimmedLeft(left)
                        .withTrimmedRight(tokens::space::xl + tokens::space::sm));
    label.setBorderSize({});
    label.setFont(getComboBoxFont(box));
}

juce::Font SolsticeLookAndFeel::getPopupMenuFont()
{
    return font(tokens::type::controlValue);
}

juce::PopupMenu::Options SolsticeLookAndFeel::getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label)
{
    return LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box, label).withParentComponent(menuParent_);
}

juce::PopupMenu::Options popupMenuOptions(juce::Component& opener)
{
    auto* lookAndFeel = dynamic_cast<SolsticeLookAndFeel*>(&opener.getLookAndFeel());
    return juce::PopupMenu::Options()
        .withTargetComponent(&opener)
        .withParentComponent(lookAndFeel != nullptr ? lookAndFeel->menuParent() : nullptr);
}

void SolsticeLookAndFeel::drawPopupMenuBackground(juce::Graphics& graphics, int width, int height)
{
    graphics.fillAll(colour(tokens::colour::panel));
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRect(0, 0, width, height, static_cast<int>(tokens::size::hairline));
}

void SolsticeLookAndFeel::fillTextEditorBackground(juce::Graphics& graphics, int width, int height, juce::TextEditor& editor)
{
    graphics.setColour(editor.findColour(juce::TextEditor::backgroundColourId));
    graphics.fillRoundedRectangle(juce::Rectangle<int>(width, height).toFloat(), tokens::size::controlRadius);
}

void SolsticeLookAndFeel::drawTextEditorOutline(juce::Graphics& graphics, int width, int height, juce::TextEditor&)
{
    graphics.setColour(colour(tokens::colour::caption));
    graphics.drawRoundedRectangle(juce::Rectangle<int>(width, height).toFloat().reduced(tokens::size::hairline * 0.5f),
                                  tokens::size::controlRadius,
                                  tokens::size::hairline);
}

juce::Rectangle<int> SolsticeLookAndFeel::getTooltipBounds(const juce::String& text,
                                                           juce::Point<int> screenPosition,
                                                           juce::Rectangle<int> parentArea)
{
    const auto layout = layoutTooltip(text, colour(tokens::colour::primaryInk));
    const auto width = static_cast<int>(std::ceil(layout.getWidth())) + tokens::space::sm * 2;
    const auto height = static_cast<int>(std::ceil(layout.getHeight())) + tokens::space::xs * 2;
    const auto offset = tokens::space::md;
    // The bubble goes to the side of the mouse that has more room.
    const auto left = screenPosition.x > parentArea.getCentreX() ? screenPosition.x - width - offset
                                                                 : screenPosition.x + offset;
    const auto top = screenPosition.y > parentArea.getCentreY() ? screenPosition.y - height - offset
                                                                : screenPosition.y + offset;
    return juce::Rectangle<int>(left, top, width, height).constrainedWithin(parentArea);
}

void SolsticeLookAndFeel::drawTooltip(juce::Graphics& graphics, const juce::String& text, int width, int height)
{
    const auto area = juce::Rectangle<int>(width, height).toFloat().reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::raisedControl));
    graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    graphics.setColour(colour(tokens::colour::caption));
    graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);
    layoutTooltip(text, colour(tokens::colour::primaryInk))
        .draw(graphics, juce::Rectangle<int>(width, height)
                            .reduced(tokens::space::sm, tokens::space::xs)
                            .toFloat());
}
} // namespace solstice::ui
