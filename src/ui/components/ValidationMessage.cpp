#include "components/ValidationMessage.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
Icon toneIcon(StatusTone tone)
{
    switch (tone)
    {
        case StatusTone::Success:
            return Icon::Check;
        case StatusTone::Warning:
            return Icon::Warning;
        case StatusTone::Error:
            return Icon::Error;
        case StatusTone::Information:
        case StatusTone::Caption:
            return Icon::Information;
    }

    return Icon::Information;
}

ValidationMessage::ValidationMessage()
{
    setInterceptsMouseClicks(false, false);
}

void ValidationMessage::setModel(ValidationModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    // Screen readers read the title and then the description. The status word goes first so the result is heard early.
    setTitle(model_.statusText.isNotEmpty() ? model_.statusText + ": " + model_.text : model_.text);
    setDescription(showsDetail() ? model_.detail : juce::String());
    repaint();
}

bool ValidationMessage::showsDetail() const noexcept
{
    return !model_.compact && model_.detail.isNotEmpty();
}

int ValidationMessage::preferredHeight() const
{
    const auto lines = showsDetail() ? 2 : 1;
    return tokens::type::controlLabel.lineHeight * lines;
}

void ValidationMessage::paint(juce::Graphics& graphics)
{
    const auto toneInk = colour(toneColour(model_.tone));
    const auto size = iconSize(model_.compact);
    auto area = getLocalBounds();
    // The icon centres on the first text line, so a two-line message keeps it next to the result text.
    const auto firstLine = area.withHeight(tokens::type::controlLabel.lineHeight);
    drawIcon(graphics, toneIcon(model_.tone),
             firstLine.withWidth(size).withSizeKeepingCentre(size, size).toFloat(), toneInk);
    area.removeFromLeft(size + tokens::space::sm);

    if (model_.statusText.isNotEmpty())
    {
        const auto width = static_cast<int>(std::ceil(textWidth(model_.statusText, tokens::type::status)));
        drawText(graphics, model_.statusText,
                 area.removeFromRight(width).withHeight(tokens::type::controlLabel.lineHeight),
                 tokens::type::status, toneInk);
        area.removeFromRight(tokens::space::sm);
    }

    drawText(graphics, model_.text, area.removeFromTop(tokens::type::controlLabel.lineHeight),
             model_.compact ? tokens::type::detail : tokens::type::controlLabel, colour(tokens::colour::primaryInk));

    if (showsDetail())
        drawText(graphics, model_.detail, area.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);
}

std::unique_ptr<juce::AccessibilityHandler> ValidationMessage::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}
} // namespace solstice::ui
