#include "panels/MathEditor.h"

namespace solstice::ui
{
// Math has no graph. The tile puts the primary controls in one grid at the full width.
MathEditor::MathEditor() : editor_("Math", { "Math 1", "Math 2", "Math 3", "Math 4" })
{
    editor_.setActionCallback([this](const EditorAction& action)
    {
        if (callback_)
            callback_(action);
    });
    addAndMakeVisible(editor_);
}

void MathEditor::setActionCallback(EditorActionCallback callback)
{
    callback_ = std::move(callback);
}

void MathEditor::resized()
{
    editor_.setBounds(getLocalBounds());
}
} // namespace solstice::ui
