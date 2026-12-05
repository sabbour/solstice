#include "components/VerticalSlider.h"

namespace solstice::ui
{
namespace
{
int trackLength(const ControlModel& model)
{
    return model.compact ? tokens::size::compactVerticalSliderLength : tokens::size::verticalSliderLength;
}
} // namespace

VerticalSlider::VerticalSlider()
{
    slider_.setSliderStyle(juce::Slider::LinearVertical);
    addAndMakeVisible(slider_);
    setModel({});
}

void VerticalSlider::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    binding_.sync();
    applyModel(*this, slider_, control_, control_.valueText(binding_.shownValue(), 3));
    resized();
}

void VerticalSlider::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int VerticalSlider::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + trackLength(model()) + tokens::space::xs
         + tokens::type::controlValue.lineHeight + errorLineHeight(model());
}

void VerticalSlider::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, slider_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centred);
    area.removeFromTop(tokens::space::xs + trackLength(current) + tokens::space::xs);
    drawValueText(graphics,
                  control_.valueText(binding_.shownValue(), 3),
                  current.unit,
                  area.removeFromTop(tokens::type::controlValue.lineHeight),
                  palette.ink,
                  juce::Justification::centred);
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centred);
}

void VerticalSlider::resized()
{
    // The slider is a narrow column, so the focus ring wraps the track and not the labels.
    slider_.setBounds(getLocalBounds()
                          .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                          .withHeight(trackLength(model()))
                          .withSizeKeepingCentre(tokens::size::compactControlHeight, trackLength(model())));
}

void VerticalSlider::mouseDoubleClick(const juce::MouseEvent&)
{
    binding_.reset();
}

void VerticalSlider::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner control. A wheel event from it was already handled once.
    if (event.eventComponent == this)
        juce::Component::mouseWheelMove(event, wheel);
}

bool VerticalSlider::keyPressed(const juce::KeyPress& key)
{
    return binding_.handleKey(key);
}

std::unique_ptr<juce::AccessibilityHandler> VerticalSlider::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
