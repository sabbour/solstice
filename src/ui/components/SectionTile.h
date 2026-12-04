#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Outlined page section with an uppercase title. Its parent owns it and its
 * children. Construct and use it on the JUCE message thread. It cannot fail
 * and writes no disk state.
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

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a group handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String title_;
};
} // namespace solstice::ui
