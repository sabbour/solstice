#include "components/VerticalSlider.h"

#include <cmath>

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
    // EDITOR_UI.md: the value follows the drag distance, not the start point. A click keeps the value.
    slider_.setSliderSnapsToMousePosition(false);
    // The drag uses local coordinates, so the same canvas travel covers the full range at each canvas scale.
    slider_.setMouseDragSensitivity(tokens::size::faderDragTravel);
    // Ctrl+drag uses the JUCE velocity mode: the value follows the drag speed, and JUCE hides the pointer.
    // Only Ctrl swaps the mode, so Alt+click keeps the value.
    slider_.setVelocityModeParameters(1.0, 1, 0.0, true, juce::ModifierKeys::ctrlModifier);
    // The fader sets the wheel step itself, so the slider passes each wheel event to the fader.
    slider_.setScrollWheelEnabled(false);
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
    // EDITOR_UI.md: a fader shows its value above the track and its label under it.
    drawValueText(graphics,
                  control_.valueText(binding_.shownValue(), 3),
                  current.unit,
                  area.removeFromTop(tokens::type::controlValue.lineHeight),
                  palette.ink,
                  juce::Justification::centred);
    area.removeFromTop(tokens::space::xs + trackLength(current) + tokens::space::xs);
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centred);
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centred);
}

void VerticalSlider::resized()
{
    // The slider is a narrow column, so the focus ring wraps the track and not the labels.
    slider_.setBounds(getLocalBounds()
                          .withTrimmedTop(tokens::type::controlValue.lineHeight + tokens::space::xs)
                          .withHeight(trackLength(model()))
                          .withSizeKeepingCentre(tokens::size::compactControlHeight, trackLength(model())));
}

void VerticalSlider::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    // This component also listens to the inner slider. The slider then sends one wheel event to the fader twice:
    // once as a listener call and once as its parent. The fader uses only the parent call.
    if (event.eventComponent != this)
        return;

    const auto amount = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? -wheel.deltaX : wheel.deltaY;
    const auto direction = (wheel.isReversed ? -amount : amount) > 0.0f ? 1.0 : -1.0;

    // A fader that refuses input gives the wheel to the page, so the page can scroll.
    if (!control_.acceptsInput() || amount == 0.0f)
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }

    // During a drag the mouse sets the value.
    if (control_.gestureActive())
        return;

    // Equator2 uses the same notch with Shift or Ctrl.
    const auto& current = model();
    control_.step(direction * (current.maximum - current.minimum) * tokens::size::faderWheelStep);
    binding_.sync();
}

bool VerticalSlider::keyPressed(const juce::KeyPress& key)
{
    return binding_.handleKey(key);
}

std::unique_ptr<juce::AccessibilityHandler> VerticalSlider::createAccessibilityHandler()
{
    return makePrimitiveAccessibility(*this, control_, [this] { return control_.exactValueText(binding_.shownValue(), 3); });
}

std::optional<HelpModel> VerticalSlider::helpModel() const
{
    return control_.help(control_.exactValueText(binding_.shownValue(), 3));
}
} // namespace solstice::ui
