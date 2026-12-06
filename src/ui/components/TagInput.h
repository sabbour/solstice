#pragma once

#include "components/FieldFrame.h"
#include "components/IconButton.h"
#include "components/WorkflowModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

namespace solstice::ui
{
/**
 * Tag list control. It shows the label, one chip for each tag, and a native
 * text editor after the chips. Chips wrap onto more lines when the width is
 * too small.
 *
 * Return, a comma, or focus loss sends Add for the typed text. Pasted text
 * with commas sends one Add for each part. Backspace in an empty editor
 * sends Remove for the last tag. The remove button of a chip sends Remove for
 * its tag. Escape clears the typed text. Empty text and a tag that the model
 * already has send no event.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event and shows no
 * editor or remove buttons. It does not store the tags. The owner sends a new
 * model. It cannot fail and writes no disk state.
 */
class TagInput final : public juce::Component, public juce::SettableTooltipClient
{
public:
    /** Construction cannot fail. */
    TagInput();
    /** Removes the editor hooks before the editor is destroyed. Focus loss during destruction sends no event. */
    ~TagInput() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible name of the editor. */
    void setModel(TagInputModel model);
    /** Returns the last model. */
    const TagInputModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(TagEventCallback callback);
    /** Returns the height for a width. A width of 0 gives the height of one line of chips. */
    int preferredHeight(int width) const;
    /** Returns the height for the current width. */
    int preferredHeight() const { return preferredHeight(getWidth()); }

    /** Returns the typed text that is not a tag yet. */
    juce::String pendingText() const;
    /** Sends Add for the typed text and clears the editor. */
    void addPending();
    /** Sends Remove for one tag of the model. An unknown tag sends no event. */
    void removeTag(const juce::String& tag);

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. The inner editor holds the accessible text. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class Chip;
    struct Layout
    {
        std::vector<juce::Rectangle<int>> chips;
        juce::Rectangle<int> editorLine;
        int wellHeight { 0 };
    };

    bool acceptsInput() const noexcept;
    Layout layout(int width) const;
    void addTag(const juce::String& text);
    void edited();
    void sync();

    TagInputModel model_;
    TagEventCallback callback_;
    FieldEditor editor_;
    std::vector<std::unique_ptr<Chip>> chips_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TagInput)
};
} // namespace solstice::ui
