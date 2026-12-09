#include "components/Toggle.h"

namespace solstice::ui
{
Toggle::Toggle(Style style) : style_(style)
{
    // The owner sets the button state through the next model.
    button_.setClickingTogglesState(false);
    button_.setWantsKeyboardFocus(true);
    button_.getProperties().set(property::style, style_ == Style::Checkbox ? "checkbox" : "switch");
    // A switch gets a round focus ring. A checkbox keeps the square ring.
    button_.getProperties().set(property::focusRound, style_ == Style::Switch);
    button_.onClick = [this] { toggle(); };
    addAndMakeVisible(button_);
    setModel({});
}

void Toggle::setModel(ControlModel model)
{
    control_.setModel(std::move(model));
    sync();
    resized();
}

void Toggle::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

bool Toggle::isOn() const
{
    // A value at or above the middle of the range is on. Fixture values that are not exactly 0 or 1 still work.
    return model().value >= (model().minimum + model().maximum) * 0.5;
}

int Toggle::rowHeight() const
{
    return model().compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

int Toggle::preferredHeight() const
{
    return rowHeight() + errorLineHeight(model());
}

juce::String Toggle::valueText() const
{
    if (model().valueText.isNotEmpty())
        return model().valueText;

    return isOn() ? "On" : "Off";
}

void Toggle::toggle()
{
    // The toggle commits the other end of the range, so it works for any range with two values.
    control_.commit(isOn() ? model().minimum : model().maximum);
    sync();
}

void Toggle::sync()
{
    button_.setToggleState(isOn(), juce::dontSendNotification);
    applyModel(*this, button_, control_, valueText());
}

void Toggle::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, button_));
    auto area = getLocalBounds();
    auto row = area.removeFromTop(rowHeight()).withTrimmedLeft(button_.getRight() + tokens::space::sm);
    drawControlLabel(graphics, current, row, tokens::type::controlLabel, palette.ink, juce::Justification::centredLeft);
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void Toggle::resized()
{
    const auto width = style_ == Style::Switch ? tokens::size::switchWidth : tokens::size::checkboxSize;
    const auto height = style_ == Style::Switch ? tokens::size::switchHeight : tokens::size::checkboxSize;
    button_.setBounds(getLocalBounds().removeFromTop(rowHeight()).removeFromLeft(width).withSizeKeepingCentre(width, height));
}

void Toggle::mouseUp(const juce::MouseEvent& event)
{
    // A click on the label also toggles, the same as a native checkbox.
    if (event.eventComponent == this && event.mouseWasClicked() && getLocalBounds().contains(event.getPosition()))
        toggle();
}

bool Toggle::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
    {
        toggle();
        return true;
    }

    // A double-click would toggle twice, so a toggle has no double-click reset. Delete is the only reset.
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        control_.reset();
        sync();
        return true;
    }

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> Toggle::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}

std::optional<HelpModel> Toggle::helpModel() const
{
    return control_.help(valueText());
}
} // namespace solstice::ui
