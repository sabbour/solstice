#pragma once

#include "components/ValueControl.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace solstice::ui
{
/**
 * Numeric value control with a text field. It shows the label, the value and
 * unit in the field, step arrows, and the error text. A click or Return opens
 * the text editor. Return or a focus change sends Commit with the typed value.
 * Escape in the editor sends Cancel. The arrow keys and the step arrows send
 * Commit. Delete sends Reset.
 *
 * Text that is not a number sends Cancel. A typed value outside the range is
 * clamped to the range.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event. It does not
 * store the committed value. The owner sends a new model. It cannot fail and
 * writes no disk state.
 */
class NumberEditor final : public juce::Component, public juce::SettableTooltipClient, public HelpTarget
{
public:
    /** Construction cannot fail. */
    NumberEditor();
    /** Destruction cannot fail. */
    ~NumberEditor() override;

    /** Shows a model. The model ID is the component ID. The label is the accessible title. */
    void setModel(ControlModel model);
    /** Returns the last model. */
    const ControlModel& model() const noexcept { return control_.model(); }
    /** Sets the one callback for all events. */
    void setEventCallback(ControlEventCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;

    /** Opens the text editor. If the model refuses input, it does nothing. Call it on the message thread. */
    void beginEdit();
    /** Returns true while the text editor is open. */
    bool isEditing() const;
    /** Sends Commit for typed text, or Cancel if the text is not a number. It closes the editor. */
    void finishEdit(const juce::String& text);
    /** Sends Cancel and closes the editor. */
    void cancelEdit();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Passes a wheel event to the parent unless the inner control sent it. JUCE calls it on the message thread. */
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /** Handles the value keys and Return. JUCE and the inner field call it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;
    /** A click on the field opens the editor or steps the value. JUCE calls it on the message thread. */
    void mouseUp(const juce::MouseEvent&) override;
    /** JUCE calls this method on the message thread. The inner field holds the accessible value. A disabled control gives its help here (see makePrimitiveAccessibility). */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    /** Returns the help of the model with the current value text. Call it on the JUCE message thread. It sends no event. */
    std::optional<HelpModel> helpModel() const override;

private:
    class Field;

    juce::Rectangle<int> fieldBounds() const;
    juce::Rectangle<int> arrowBounds() const;
    juce::String valueText() const;
    void sync();

    ValueControl control_;
    std::unique_ptr<Field> field_;
    std::unique_ptr<KeyForwarder> keys_;

    HoverRepaint hover_ { *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NumberEditor)
};
} // namespace solstice::ui
