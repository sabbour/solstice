#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Centred page title and subtitle. Its page owns it. Construct and use it on
 * the JUCE message thread. It cannot fail and writes no disk state.
 */
class PageHeader : public juce::Component
{
public:
    /** Copies the strings. They are also the accessibility title and description. */
    PageHeader(juce::String title, juce::String subtitle);

    /** Returns the header height. */
    static int preferredHeight();

    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread. It returns a static text handler. */
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::String title_;
    juce::String subtitle_;
};

/** Left and right column areas. */
struct PageColumns
{
    juce::Rectangle<int> left;
    juce::Rectangle<int> right;
};

/**
 * Returns the centred page column: the token maximum width, the token minimum
 * margins, and the token top padding. Any thread can call it. It cannot fail.
 */
juce::Rectangle<int> pageBodyBounds(juce::Rectangle<int> page);

/** Splits an area into two equal columns with the token gutter. Any thread can call it. It cannot fail. */
PageColumns splitColumns(juce::Rectangle<int> area);
} // namespace solstice::ui
