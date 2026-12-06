#pragma once

#include "components/FieldFrame.h"
#include "components/WorkflowModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * Path display with a folder button. It shows the label, the model path in a
 * well, and the detail caption under it, for example a file type filter. A
 * click on the well, Return, or Space sends one BrowseRequested. The control
 * never opens a dialog. The owner opens the dialog and sends a new model with
 * the chosen path.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no request. It cannot
 * fail and writes no disk state.
 */
class FileSelector final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** Construction cannot fail. */
    FileSelector();
    /** Destruction cannot fail. */
    ~FileSelector() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible name. */
    void setModel(TextModel model);
    /** Returns the last model. */
    const TextModel& model() const noexcept { return model_; }
    /** Sets the one callback for browse requests. An empty callback drops each request. */
    void setBrowseCallback(BrowseCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Sends BrowseRequested with the model path if the model accepts input. */
    void requestBrowse();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. The inner well holds the accessible button. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class Well;

    bool acceptsInput() const noexcept;

    TextModel model_;
    BrowseCallback callback_;
    std::unique_ptr<Well> well_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FileSelector)
};
} // namespace solstice::ui
