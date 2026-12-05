#include "components/ProgressBar.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
class ProgressValue final : public juce::AccessibilityRangedNumericValueInterface
{
public:
    explicit ProgressValue(const ProgressBar& bar)
        : bar_(bar)
    {
    }

    bool isReadOnly() const override { return true; }
    double getCurrentValue() const override { return bar_.getValue(); }
    void setValue(double) override {}
    AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; }

private:
    const ProgressBar& bar_;
};
} // namespace

ProgressBar::ProgressBar()
{
    setInterceptsMouseClicks(false, false);
}

void ProgressBar::setValue(double progress)
{
    value_ = juce::jlimit(0.0, 1.0, progress);
    repaint();
}

double ProgressBar::getValue() const
{
    return value_;
}

void ProgressBar::paint(juce::Graphics& graphics)
{
    // The token gap gives the value a compact track inside a full-height control.
    const auto track = getLocalBounds().toFloat().withSizeKeepingCentre(
        static_cast<float>(getWidth()), static_cast<float>(tokens::space::xs));
    const auto radius = track.getHeight() * 0.5f;
    graphics.setColour(colour(tokens::colour::activeTrack));
    graphics.fillRoundedRectangle(track, radius);
    graphics.setColour(colour(tokens::colour::information));
    graphics.fillRoundedRectangle(track.withWidth(track.getWidth() * static_cast<float>(value_)), radius);
}

std::unique_ptr<juce::AccessibilityHandler> ProgressBar::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        juce::AccessibilityRole::progressBar,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<ProgressValue>(*this) });
}
} // namespace solstice::ui
