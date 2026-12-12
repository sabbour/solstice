#include "EditorScale.h"

#include "theme/Tokens.h"

#include <algorithm>
#include <cmath>

namespace solstice::editor
{
double canvasFitScale(const juce::Rectangle<int> freeArea) noexcept
{
    if (freeArea.isEmpty())
        return 0.0;
    return std::min(static_cast<double>(freeArea.getWidth()) / ui::tokens::canvas::width,
                    static_cast<double>(freeArea.getHeight()) / ui::tokens::canvas::height);
}

juce::Point<int> canvasSize(const double scale) noexcept
{
    return { static_cast<int>(std::floor(ui::tokens::canvas::width * scale)),
             static_cast<int>(std::floor(ui::tokens::canvas::height * scale)) };
}

double restoredCanvasScale(const double stored, const juce::Rectangle<int> freeArea) noexcept
{
    const auto minimum = ui::tokens::canvas::minimumScale;
    auto maximum = maximumCanvasScale;
    if (const auto fit = canvasFitScale(freeArea); fit >= minimum)
        maximum = std::min(maximum, fit);
    const auto requested = std::isfinite(stored) ? stored : ui::tokens::canvas::largeDisplayMinimumScale;
    return std::clamp(requested, minimum, maximum);
}
} // namespace solstice::editor