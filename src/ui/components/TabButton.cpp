#include "components/TabButton.h"

#include "components/FocusGroup.h"
#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
const tokens::TypeRole& labelRole(const TabModel& model)
{
    return model.compact ? tokens::type::compactButton : tokens::type::button;
}

// The width of the icon and the gap after it, or zero without an icon.
int iconSpan(const TabModel& model)
{
    return model.icon ? iconSize(model.compact) + tokens::space::xs : 0;
}

class TabAccessibility final : public juce::AccessibilityHandler
{
public:
    explicit TabAccessibility(TabButton& tab)
        : juce::AccessibilityHandler(tab,
                                     juce::AccessibilityRole::radioButton,
                                     juce::AccessibilityActions {}.addAction(juce::AccessibilityActionType::press,
                                                                             [&tab] { tab.select(); })),
          tab_(tab)
    {
    }

    juce::AccessibleState getCurrentState() const override
    {
        // A radio button reports its selection as the checked state.
        auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
        return tab_.model().selected ? state.withChecked() : state;
    }

private:
    TabButton& tab_;
};
} // namespace

TabButton::TabButton()
{
    setWantsKeyboardFocus(true);
    // A click selects the tab. The focus ring is for keyboard use, as with ActionButton.
    setMouseClickGrabsKeyboardFocus(false);
    setModel({});
}

void TabButton::setModel(TabModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setTooltip(model_.label);
    setEnabled(model_.enabled);
    setControlFlags(*this, false, false, false, model_.compact);
    repaint();
}

void TabButton::setEventCallback(ItemEventCallback callback)
{
    callback_ = std::move(callback);
}

int TabButton::preferredHeight() const
{
    return model_.compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

int TabButton::preferredWidth() const
{
    return preferredWidth(model_.compact ? tokens::space::md : tokens::space::lg);
}

int TabButton::preferredWidth(int horizontalPadding) const
{
    return iconSpan(model_) + static_cast<int>(std::ceil(textWidth(model_.label, labelRole(model_))))
         + horizontalPadding * 2;
}

void TabButton::select()
{
    if (model_.enabled && callback_)
        callback_({ model_.id, ItemGesture::Select, true });
}

void TabButton::paint(juce::Graphics& graphics)
{
    const auto state = controlState(*this);
    auto area = getLocalBounds().toFloat();

    if (model_.selected || state.hover)
    {
        graphics.setColour(colour(model_.selected ? tokens::colour::selected : tokens::colour::raisedControl));
        graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    }

    if (model_.selected)
    {
        // The bar sits inside the bottom edge, so the tab keeps its height in a top bar.
        const auto bar = area.removeFromBottom(tokens::size::indicatorWidth);
        graphics.setColour(colour(model_.enabled ? tokens::colour::primaryInk : tokens::colour::caption));
        graphics.fillRect(bar);
    }

    const auto ink = !model_.enabled                    ? tokens::colour::disabledInk
                     : model_.selected || state.hover   ? tokens::colour::primaryInk
                                                        : tokens::colour::secondaryInk;
    if (!model_.icon)
    {
        drawText(graphics, model_.label, getLocalBounds(), labelRole(model_), colour(ink), juce::Justification::centred);
        return;
    }

    // The icon and the label are one centred group.
    const auto size = iconSize(model_.compact);
    const auto labelWidth = static_cast<int>(std::ceil(textWidth(model_.label, labelRole(model_))));
    auto group = getLocalBounds().withSizeKeepingCentre(iconSpan(model_) + labelWidth, getHeight());
    drawIcon(graphics, *model_.icon, group.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(), colour(ink));
    group.removeFromLeft(tokens::space::xs);
    drawText(graphics, model_.label, group, labelRole(model_), colour(ink), juce::Justification::centredLeft);
}

void TabButton::mouseUp(const juce::MouseEvent& event)
{
    if (event.mouseWasClicked() && getLocalBounds().contains(event.getPosition()))
        select();
}

bool TabButton::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey))
    {
        select();
        return true;
    }

    // Left and Right wrap at the ends of the group. Home and End use an offset of the group size without wrap.
    TabButton* target = nullptr;
    const auto groupSize = getParentComponent() != nullptr ? getParentComponent()->getNumChildComponents() : 0;

    if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey))
        target = groupSibling<TabButton>(*this, key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 1, true);
    else if (key.isKeyCode(juce::KeyPress::homeKey) || key.isKeyCode(juce::KeyPress::endKey))
        target = groupSibling<TabButton>(*this, key.isKeyCode(juce::KeyPress::homeKey) ? -groupSize : groupSize, false);
    else
        return false;

    // Arrow movement also selects the tab. This is the automatic activation pattern for tabs.
    if (target != nullptr && target != this)
    {
        target->grabKeyboardFocus();
        target->select();
    }

    return true;
}

std::unique_ptr<juce::AccessibilityHandler> TabButton::createAccessibilityHandler()
{
    return std::make_unique<TabAccessibility>(*this);
}
} // namespace solstice::ui
