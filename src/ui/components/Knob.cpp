#include "components/Knob.h"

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
    slider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    // A 270 degree sweep leaves the gap at the bottom, the same as a hardware dial.
    slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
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
    return diameter() + tokens::space::xs + tokens::type::controlValue.lineHeight + labelRole(model()).lineHeight
         + errorLineHeight(model());
}

void Knob::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, slider_));
    auto area = getLocalBounds().withTrimmedTop(diameter() + tokens::space::xs);
    drawValueText(graphics,
                  control_.valueText(binding_.shownValue(), 3),
                  current.unit,
                  area.removeFromTop(tokens::type::controlValue.lineHeight),
                  palette.ink,
                  juce::Justification::centred);
    const auto& role = labelRole(current);
    drawControlLabel(graphics, current, area.removeFromTop(role.lineHeight), role, palette.labelInk,
                     juce::Justification::centred);
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centred);
}

void Knob::resized()
{
    const auto size = diameter();
    // The slider is only the dial square, so the focus ring circles the dial and not the text.
    slider_.setBounds(getLocalBounds().removeFromTop(size).withSizeKeepingCentre(size, size));
}

void Knob::mouseDoubleClick(const juce::MouseEvent&)
{
    binding_.reset();
}

void Knob::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner control. A wheel event from it was already handled once.
    if (event.eventComponent == this)
        juce::Component::mouseWheelMove(event, wheel);
}

bool Knob::keyPressed(const juce::KeyPress& key)
{
    return binding_.handleKey(key);
}

std::unique_ptr<juce::AccessibilityHandler> Knob::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
