#include "components/ActionButton.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
ActionButton::ActionButton(juce::String text, Variant variant)
{
    setButtonText(text);
    setComponentID(text);
    setTitle(text);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setVariant(variant);
}

void ActionButton::setVariant(Variant variant)
{
    getProperties().set("solstice.variant", variant == Variant::Secondary ? "secondary" : "primary");
    repaint();
}

void ActionButton::setCompact(bool compact)
{
    getProperties().set("solstice.compact", compact);
    repaint();
}

int ActionButton::preferredHeight() const
{
    return getProperties()["solstice.compact"] ? tokens::size::compactControlHeight : tokens::size::controlHeight;
}

int ActionButton::preferredWidth(int horizontalPadding) const
{
    // Round up because JUCE places controls on integer-pixel bounds.
    return static_cast<int>(std::ceil(textWidth(getButtonText(), buttonRole(*this)))) + horizontalPadding * 2;
}
} // namespace solstice::ui
