#include "components/HorizontalSlider.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
int trackHeight(const ControlModel& model)
{
    // A compact track is the thumb height plus a small margin.
    return model.compact ? static_cast<int>(tokens::size::thumbDiameter) + tokens::space::xs
                         : tokens::size::compactControlHeight;
}
} // namespace

HorizontalSlider::HorizontalSlider()
{
    slider_.setSliderStyle(juce::Slider::LinearHorizontal);
    addAndMakeVisible(slider_);
    setModel({});
}

void HorizontalSlider::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    binding_.sync();
    applyModel(*this, slider_, control_, control_.valueText(binding_.shownValue(), 3));
    resized();
}

void HorizontalSlider::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int HorizontalSlider::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + trackHeight(model()) + errorLineHeight(model());
}

void HorizontalSlider::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, slider_));
    auto area = getLocalBounds();
    const auto header = area.removeFromTop(tokens::type::controlLabel.lineHeight);
    const auto value = control_.valueText(binding_.shownValue(), 3);
    if (current.valueLine)
    {
        const auto track = slider_.getBounds();
        drawText(graphics, value, track.withLeft(track.getRight()).withRight(getWidth()),
                 tokens::type::compactButton, palette.ink, juce::Justification::centredRight);
        return;
    }
    const auto valueWidth = juce::roundToInt(std::ceil(textWidth(value, tokens::type::controlValue)
                                                       + textWidth(current.unit, tokens::type::caption)))
                          + tokens::space::xs;
    // The label gets the space that the value text does not use.
    drawControlLabel(graphics, current, header.withTrimmedRight(valueWidth + tokens::space::sm),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);
    drawValueText(graphics, value, current.unit, header, palette.ink, juce::Justification::centredRight);
    area.removeFromTop(tokens::space::xs + trackHeight(current));
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void HorizontalSlider::resized()
{
    // The gap under the label row keeps the focus ring off the label text.
    slider_.setBounds(getLocalBounds()
                          .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                          .withTrimmedRight(model().valueLine ? tokens::size::modulationValueWidth : 0)
                          .withHeight(trackHeight(model())));
}

void HorizontalSlider::mouseDoubleClick(const juce::MouseEvent&)
{
    binding_.reset();
}

void HorizontalSlider::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner control. A wheel event from it was already handled once.
    if (event.eventComponent == this)
        juce::Component::mouseWheelMove(event, wheel);
}

bool HorizontalSlider::keyPressed(const juce::KeyPress& key)
{
    return binding_.handleKey(key);
}

std::unique_ptr<juce::AccessibilityHandler> HorizontalSlider::createAccessibilityHandler()
{
    return makePrimitiveAccessibility(*this, control_, [this] { return control_.exactValueText(binding_.shownValue(), 3); });
}

std::optional<HelpModel> HorizontalSlider::helpModel() const
{
    return control_.help(control_.exactValueText(binding_.shownValue(), 3));
}
} // namespace solstice::ui
