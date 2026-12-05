#include "components/Announcement.h"

namespace solstice::ui
{
namespace
{
class StateText final : public juce::AccessibilityTextValueInterface
{
public:
    explicit StateText(std::function<juce::String()> text) : text_(std::move(text)) {}

    // The arrow, Space, and amount keys change the state. A free text value has no meaning here.
    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return text_(); }
    void setValueAsString(const juce::String&) override {}

private:
    std::function<juce::String()> text_;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> makeAnnouncedHandler(juce::Component& target,
                                                                 juce::AccessibilityRole role,
                                                                 std::function<juce::String()> text)
{
    return std::make_unique<juce::AccessibilityHandler>(
        target,
        role,
        juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<StateText>(std::move(text)) });
}

void announceStateChange(juce::Component& target)
{
    if (auto* handler = target.getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}
} // namespace solstice::ui
