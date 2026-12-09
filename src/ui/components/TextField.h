#pragma once

#include "components/FieldFrame.h"
#include "components/IconButton.h"
#include "components/WorkflowModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Text control. It shows the label, a native text editor in a well, a clear
 * button, and a line for the detail or the error text.
 *
 * An edit starts with the text that the field shows. Return or focus loss
 * sends one Commit if the text changed. Escape restores the start text and
 * sends Cancel if the text changed. The clear button empties the text and
 * sends Commit. The Search style adds a search icon and sends Preview after
 * each change. For the Search style, a Preview also counts as a change. The
 * Multiline style has a well of at least two control heights. A taller field
 * gives the extra height to the well. In it, Return adds a
 * line break, and Ctrl+Return or focus loss sends Commit with the line
 * breaks.
 *
 * An assistive tool can read and set the text through the value of the
 * editor element. A new value replaces the text and acts like typed text and
 * then Return: it sends one Commit if the text changed. A disabled,
 * read-only, or busy field reports a read-only value. The Focus and Press
 * actions of the element give the editor keyboard focus.
 *
 * The help of the model is the help of the field, with the text as its value.
 * The accessible description of the editor adds the help text after the
 * error text.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. During an
 * edit, a new model does not replace the typed text. It does not store the
 * committed text. The owner sends a new model. It cannot fail and writes no
 * disk state.
 */
class TextField : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Behavior and look of the field. */
    enum class Style
    {
        Text,
        Search,
        Multiline
    };

    /** Construction cannot fail. */
    explicit TextField(Style style = Style::Text);
    /** Removes the editor hooks before the editor is destroyed. Focus loss during destruction sends no event. */
    ~TextField() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible name of the editor. */
    void setModel(TextModel model);
    /** Returns the last model. */
    const TextModel& model() const noexcept { return model_; }
    /** Sets the one callback for all events. An empty callback drops each event. */
    void setEventCallback(TextEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Returns the style that the constructor set. */
    Style style() const noexcept { return style_; }
    /** Returns the well area in local coordinates. */
    juce::Rectangle<int> wellBounds() const;

    /** Returns the text in the editor. */
    juce::String text() const;
    /** Returns true if the editor text differs from the start text of the edit. */
    bool isDirty() const;
    /** Sends Commit if the text changed. The editor keeps focus and shows the committed text until the next model. */
    void commitEdit();
    /** Restores the start text and sends Cancel if the text changed. */
    void cancelEdit();
    /** Empties the text and sends Commit if the text changed. */
    void clear();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** JUCE calls this method on the message thread. The inner editor holds the accessible text. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the committed text as its value. Reading it sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    bool acceptsInput() const noexcept;
    bool hasChanges() const;
    void updateClearButton();
    void send(TextGesture gesture, const juce::String& text);
    void edited();
    void sync();

    Style style_;
    TextModel model_;
    TextEventCallback callback_;
    FieldEditor editor_;
    IconButton clearButton_;
    juce::String startText_;
    juce::String lastPreview_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TextField)
};
} // namespace solstice::ui
