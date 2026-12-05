#include "components/ComboBox.h"

namespace solstice::ui
{
namespace
{
// Without labels, each integer in the range gets an item.
// The limit stops a wrong range from making a very long list.
constexpr int maximumGeneratedOptions { 64 };

int boxHeight(const ControlModel& model)
{
    return model.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}
} // namespace

ComboBox::ComboBox()
{
    box_.setWantsKeyboardFocus(true);
    box_.onChange = [this]
    {
        // The list sends this callback. If the owner sends no new model, sync shows the old selection again.
        const auto index = box_.getSelectedItemIndex();

        if (index >= 0 && index != selectedIndex())
            control_.commit(model().minimum + index);

        sync();
    };
    addAndMakeVisible(box_);
    setModel({});
}

void ComboBox::setModel(ControlModel model)
{
    // The items depend only on the range and the labels. A value change keeps the items.
    const auto countChanged = juce::roundToInt(model.maximum - model.minimum) != juce::roundToInt(this->model().maximum - this->model().minimum)
                           || model.minimum != this->model().minimum;
    control_.setModel(std::move(model));

    if (countChanged || box_.getNumItems() == 0)
        rebuildItems();

    sync();
    resized();
}

void ComboBox::setOptions(juce::StringArray options)
{
    options_ = std::move(options);
    rebuildItems();
    sync();
}

void ComboBox::setEventCallback(ControlEventCallback callback)
{
    control_.setEventCallback(std::move(callback));
}

int ComboBox::optionCount() const
{
    if (!options_.isEmpty())
        return options_.size();

    return juce::jlimit(1, maximumGeneratedOptions, juce::roundToInt(model().maximum - model().minimum) + 1);
}

int ComboBox::selectedIndex() const
{
    return juce::jlimit(0, optionCount() - 1, juce::roundToInt(model().value - model().minimum));
}

void ComboBox::rebuildItems()
{
    box_.clear(juce::dontSendNotification);

    for (int index = 0; index < optionCount(); ++index)
        box_.addItem(index < options_.size() ? options_[index] : formatValue(model().minimum + index, 0), index + 1);
}

void ComboBox::sync()
{
    box_.setSelectedItemIndex(selectedIndex(), juce::dontSendNotification);
    applyModel(*this, box_, control_, model().valueText.isNotEmpty() ? model().valueText : box_.getText());
}

int ComboBox::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + boxHeight(model()) + errorLineHeight(model());
}

void ComboBox::paint(juce::Graphics& graphics)
{
    const auto& current = model();
    const auto palette = controlPalette(primitiveState(*this, box_));
    auto area = getLocalBounds();
    drawControlLabel(graphics, current, area.removeFromTop(tokens::type::controlLabel.lineHeight),
                     tokens::type::controlLabel, palette.labelInk, juce::Justification::centredLeft);
    area.removeFromTop(tokens::space::xs + boxHeight(current));
    drawControlError(graphics, current, area.removeFromTop(errorLineHeight(current)), juce::Justification::centredLeft);
}

void ComboBox::resized()
{
    box_.setBounds(getLocalBounds()
                       .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                       .withHeight(boxHeight(model())));
}

bool ComboBox::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();

    // Return and Space open the list. A control that refuses input uses the key, so the list stays closed.
    // A double-click also opens the list, so Delete is the only reset.
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::spaceKey)
        return !control_.acceptsInput();

    // In a list, Down moves to the next item, so Down and Right increase the index.
    auto mapped = key;
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        mapped = juce::KeyPress(code == juce::KeyPress::upKey ? juce::KeyPress::downKey : juce::KeyPress::upKey,
                                key.getModifiers(), key.getTextCharacter());

    if (!control_.handleKey(mapped, 1.0, 1.0))
        return false;

    sync();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> ComboBox::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
