#include "components/ProgressBar.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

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
    if (isIndeterminate())
    {
        stopTimer();
        invalidateAccessibilityHandler();
    }
    value_ = juce::jlimit(0.0, 1.0, progress);
    repaint();
}

void ProgressBar::setIndeterminate()
{
    if (isIndeterminate())
        return;
    phase_ = 0.25f;
    startTimerHz(30);
    invalidateAccessibilityHandler();
    repaint();
}

void ProgressBar::timerCallback()
{
    if (!isShowing())
        return;
    phase_ = std::fmod(phase_ + 1.0f / 60.0f, 1.0f);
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
    if (isIndeterminate())
    {
        const auto segment = track.withWidth(track.getWidth() * 0.2f);
        const auto position = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase_);
        graphics.fillRoundedRectangle(segment.translated((track.getWidth() - segment.getWidth()) * position, 0), radius);
    }
    else
        graphics.fillRoundedRectangle(track.withWidth(track.getWidth() * static_cast<float>(value_)), radius);
}

std::unique_ptr<juce::AccessibilityHandler> ProgressBar::createAccessibilityHandler()
{
    if (isIndeterminate())
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::progressBar);
    return std::make_unique<juce::AccessibilityHandler>(
        *this,
        juce::AccessibilityRole::progressBar,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<ProgressValue>(*this) });
}
} // namespace solstice::ui
