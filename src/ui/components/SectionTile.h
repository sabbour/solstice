#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Outlined page section with an uppercase title. It can show a selection
 * outline and a modified marker. Its parent owns it and its children.
 * Construct and use it on the JUCE message thread. It cannot fail and writes
 * no disk state.
 */
class SectionTile : public juce::Component
{
public:
    /** Copies the title. The title is also the accessibility title. */
    explicit SectionTile(juce::String title);

    /** Returns the area below the title, inside the padding, in local coordinates. */
    juce::Rectangle<int> contentBounds() const;
    /** Returns the tile height for a content height. */
    static int heightForContent(int contentHeight);

    /** Shows or hides the selection outline. It repaints. It cannot fail. */
    void setSelected(bool selected);
    /** Returns true if the tile shows the selection outline. */
    bool isSelected() const noexcept { return selected_; }
    /**
     * Shows or hides the modified marker: a warning dot and "Modified" at the
     * right of the title row. It repaints. It cannot fail.
     */
    void setModified(bool modified);
    /** Returns true if the tile shows the modified marker. */
    bool isModified() const noexcept { return modified_; }

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a group handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String title_;
    bool selected_ { false };
    bool modified_ { false };
};
} // namespace solstice::ui
