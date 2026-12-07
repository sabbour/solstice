#include "components/Knob.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
const tokens::TypeRole& labelRole(const ControlModel& model)
{
    return model.compact ? tokens::type::caption : tokens::type::controlLabel;
}
} // namespace

Knob::Knob()
{
    // EDITOR_UI.md: a vertical drag changes the value. A click grabs the knob and keeps the value.
    slider_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    // The drag uses local coordinates, so the same canvas travel covers the full range at each canvas scale.
    slider_.setMouseDragSensitivity(tokens::size::knobDragTravel);
    // A 270 degree sweep leaves the gap at the bottom, the same as a hardware dial.
    slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    // The knob sets the wheel step itself, so the slider passes each wheel event to the knob.
    slider_.setScrollWheelEnabled(false);
    // AppShell draws a round focus ring around the dial.
    slider_.getProperties().set(property::focusRound, true);
    addAndMakeVisible(slider_);
    setModel({});
}

void Knob::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    binding_.sync();
    applyModel(*this, slider_, control_, control_.valueText(binding_.shownValue(), 3));
    resized();
}

void Knob::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int Knob::diameter() const
{
    return model().compact ? tokens::size::compactKnobDiameter : tokens::size::knobDiameter;
}

int Knob::preferredHeight() const
{
    return diameter() + tokens::space::xs + labelRole(model()).lineHeight + errorLineHeight(model());
}

bool Knob::showsValue() const
{
    return control_.gestureActive() || slider_.hasKeyboardFocus(false) || primitiveState(*this, slider_).hover;
}

void Knob::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, slider_));
    auto area = getLocalBounds().withTrimmedTop(diameter() + tokens::space::xs);
    const auto& role = labelRole(current);
    const auto line = area.removeFromTop(role.lineHeight);

    // The value takes the place of the label while the user points at, drags, or focuses the knob.
    if (showsValue())
        drawValueText(graphics, control_.valueText(binding_.shownValue(), 3), current.unit, line, palette.ink,
                      juce::Justification::centred);
    else
        drawControlLabel(graphics, current, line, role, palette.labelInk, juce::Justification::centred);

    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centred);
}

void Knob::resized()
{
    const auto size = diameter();
    // The slider is only the dial square, so the focus ring circles the dial and not the text.
    slider_.setBounds(getLocalBounds().removeFromTop(size).withSizeKeepingCentre(size, size));
}

void Knob::mouseEnter(const juce::MouseEvent&)
{
    repaint();
}

void Knob::mouseExit(const juce::MouseEvent&)
{
    repaint();
}

void Knob::mouseDoubleClick(const juce::MouseEvent&)
{
    binding_.reset();
}

void Knob::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner slider. The slider then sends one wheel event to the knob twice:
    // once as a listener call and once as its parent. The knob uses only the parent call.
    if (event.eventComponent != this)
        return;

    const auto amount = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
    const auto direction = (wheel.isReversed ? -amount : amount) > 0.0f ? 1.0 : -1.0;

    // A knob that refuses input gives the wheel to the page, so the page can scroll.
    if (!control_.acceptsInput() || amount == 0.0f)
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    // During a drag the mouse sets the value.
    if (control_.gestureActive())
        return;

    control_.step(direction * (event.mods.isShiftDown() ? fineStep(model()) : coarseStep(model())));
    binding_.sync();
}

bool Knob::keyPressed(const juce::KeyPress& key)
{
    return binding_.handleKey(key);
}

void Knob::focusOfChildComponentChanged(FocusChangeType)
{
    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> Knob::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
