#pragma once

#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/** Converts an ARGB token to a JUCE color. Any thread can call it. It cannot fail. */
juce::Colour colour(std::uint32_t argb);

/**
 * Makes the font for a type role. The font uses the embedded Red Hat Display
 * face that matches the role weight: 400 Regular, 500 Medium, 600 SemiBold,
 * or 700 Bold. The first call loads the four faces from binary data in
 * memory. The process keeps them until it exits.
 *
 * Call it on the JUCE message thread, after JUCE GUI initialization. If a face
 * does not load, the theme uses the Regular face and a debug build asserts. If
 * the Regular face does not load, JUCE uses its default sans-serif face.
 */
juce::Font font(const tokens::TypeRole& role);

/** Returns the width of one line of text in a type role. Call it on the message thread. It cannot fail. */
float textWidth(const juce::String& text, const tokens::TypeRole& role);

/** Draws one line of text in a type role and its token color. Call it on the message thread. It cannot fail. */
void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Justification justification = juce::Justification::centredLeft);

/** Draws one line of text in a type role and a different color. Call it on the message thread. It cannot fail. */
void drawText(juce::Graphics& graphics,
              const juce::String& text,
              juce::Rectangle<int> area,
              const tokens::TypeRole& role,
              juce::Colour textColour,
              juce::Justification justification = juce::Justification::centredLeft);

/** Draws a page section frame. Call it on the message thread. It cannot fail. */
void drawTileFrame(juce::Graphics& graphics, juce::Rectangle<float> area);

/** Draws a list row or message frame. Call it on the message thread. It cannot fail. */
void drawInsetFrame(juce::Graphics& graphics, juce::Rectangle<float> area);

/** Draws a status dot centred on a point. Call it on the message thread. It cannot fail. */
void drawStatusDot(juce::Graphics& graphics, juce::Point<float> centre, StatusTone tone);

/**
 * Returns the label role of a button. A button with the property
 * "solstice.compact" uses the compact role. Call it on the message thread. It cannot fail.
 */
const tokens::TypeRole& buttonRole(const juce::Button& button);

/**
 * Application look and feel. AppShell owns one instance and installs it on its
 * component tree. Construct and use it on the JUCE message thread. Drawing
 * cannot fail and writes no disk state.
 */
class SolsticeLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    /** Sets the token colors. Construction cannot fail. */
    SolsticeLookAndFeel();

    /** JUCE calls this method on the message thread for text layout. It cannot fail. */
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    /** JUCE calls this method on the message thread for painting. It cannot fail. */
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
};
} // namespace solstice::ui
