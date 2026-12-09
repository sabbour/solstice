#include "components/Tooltip.h"

#include "theme/Tokens.h"

namespace solstice::ui
{
juce::String tooltipText(const ControlModel& model, const juce::String& valueText)
{
    auto text = model.label + ": " + valueText;

    if (model.unit.isNotEmpty())
        text << " " << model.unit;

    if (model.note.isNotEmpty())
        text << "\n" << model.note;

    if (model.invalid && model.errorText.isNotEmpty())
        text << "\n" << model.errorText;

    return text;
}

std::optional<juce::Rectangle<int>> placeTooltip(juce::Point<int> size,
                                                 juce::Rectangle<int> anchor,
                                                 juce::Rectangle<int> area,
                                                 const std::vector<juce::Rectangle<int>>& avoid)
{
    const auto gap = tokens::space::xs;
    const auto clampX = [&](int x) { return juce::jlimit(area.getX(), juce::jmax(area.getX(), area.getRight() - size.x), x); };
    const auto clampY = [&](int y) { return juce::jlimit(area.getY(), juce::jmax(area.getY(), area.getBottom() - size.y), y); };
    const auto centreX = clampX(anchor.getCentreX() - size.x / 2);
    const auto centreY = clampY(anchor.getCentreY() - size.y / 2);

    const std::array<juce::Rectangle<int>, 4> candidates {
        juce::Rectangle<int>(centreX, anchor.getBottom() + gap, size.x, size.y),
        juce::Rectangle<int>(centreX, anchor.getY() - gap - size.y, size.x, size.y),
        juce::Rectangle<int>(anchor.getRight() + gap, centreY, size.x, size.y),
        juce::Rectangle<int>(anchor.getX() - gap - size.x, centreY, size.x, size.y),
    };

    for (const auto& candidate : candidates)
    {
        if (!area.contains(candidate) || candidate.intersects(anchor))
            continue;
        if (std::none_of(avoid.begin(), avoid.end(), [&candidate](const auto& other) { return candidate.intersects(other); }))
            return candidate;
    }
    return std::nullopt;
}

Tooltip::Tooltip()
{
    // The bubble must not block the mouse for the controls under it.
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    // The control description already has this text, so a screen reader must not read it a second time.
    setAccessible(false);
}

void Tooltip::setText(juce::String text)
{
    text_ = std::move(text);
    repaint();
}

juce::Rectangle<int> Tooltip::preferredBounds()
{
    const auto unbounded = juce::Rectangle<int>(0, 0, std::numeric_limits<int>::max() / 4, std::numeric_limits<int>::max() / 4);
    // getTooltipBounds also puts the bubble near the mouse. This method uses only its size.
    return getLookAndFeel().getTooltipBounds(text_, {}, unbounded).withPosition(0, 0);
}

void Tooltip::paint(juce::Graphics& graphics)
{
    getLookAndFeel().drawTooltip(graphics, text_, getWidth(), getHeight());
}
} // namespace solstice::ui
