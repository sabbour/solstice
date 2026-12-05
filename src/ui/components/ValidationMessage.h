#pragma once

#include "components/WorkflowModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * One validation result: a tone icon, a text line, an optional detail line,
 * and an optional status word at the right end. The icon shape and the text
 * give the result, so the message does not rely on color alone. A compact
 * message shows one line.
 *
 * Its parent owns it. Construct, update, and paint it on the JUCE message
 * thread. It sends no events. It cannot fail and writes no disk state.
 */
class ValidationMessage final : public juce::Component
{
public:
    /** Construction cannot fail. */
    ValidationMessage();

    /** Shows a model. The model ID is the component ID. The text is the accessible title. */
    void setModel(ValidationModel model);
    /** Returns the last model. */
    const ValidationModel& model() const noexcept { return model_; }
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a static text handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    bool showsDetail() const noexcept;

    ValidationModel model_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ValidationMessage)
};

/** Returns the icon for a status tone. Any thread can call it. It cannot fail. */
Icon toneIcon(StatusTone tone);
} // namespace solstice::ui
