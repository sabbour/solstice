#pragma once

#include "components/ActionButton.h"
#include "components/TextField.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Editable path control. It is a TextField with a Browse button at its
 * right. Typed text sends the TextField events: Commit on Return or focus
 * loss, and Cancel on Escape. The Browse button sends one BrowseRequested.
 * The control never opens a dialog. The owner opens the dialog and sends a
 * new model with the chosen path.
 *
 * Its parent owns it. Construct, update, and use it on the JUCE message
 * thread. A disabled, read-only, or busy model sends no event or request. It
 * cannot fail and writes no disk state.
 */
class PathField final : public juce::Component
{
public:
    /** Construction cannot fail. */
    PathField();

    /** Shows a model. The model ID is the component ID. The text is the path. */
    void setModel(TextModel model);
    /** Returns the last model. */
    const TextModel& model() const noexcept { return field_.model(); }
    /** Sets the one callback for text events. An empty callback drops each event. */
    void setEventCallback(TextEventCallback callback);
    /** Sets the one callback for browse requests. An empty callback drops each request. */
    void setBrowseCallback(BrowseCallback callback);
    /** Returns the height for the current model. */
    int preferredHeight() const;
    /** Sends BrowseRequested with the path in the editor if the model accepts input. */
    void requestBrowse();

    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;

private:
    bool acceptsInput() const noexcept;

    TextField field_;
    ActionButton browse_ { "Browse", ActionButton::Variant::Secondary };
    BrowseCallback callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PathField)
};
} // namespace solstice::ui
