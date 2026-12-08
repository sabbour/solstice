#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace solstice::ui
{
/**
 * Fixed icons from assets/icons. Each icon is a 24 px square SVG with black
 * strokes and fills. The theme replaces black with a token color when it draws
 * the icon. Any thread can read the enum. It cannot fail.
 */
enum class Icon
{
    Add,
    Remove,
    Duplicate,
    Import,
    Folder,
    Search,
    Clear,
    Close,
    Menu,
    Check,
    Warning,
    Error,
    Information,
    Chevron,
    Reset,
    Expand,
    Collapse,
    Settings,
    Save,
    Faders
};

/** All icons in enum order. Static data. Any thread can read it. */
const juce::Array<Icon>& allIcons();

/**
 * Returns the parsed drawable of an icon. The first call for an icon parses
 * the embedded SVG. The process keeps the drawable until it exits. The
 * reference stays valid for that time. Call it on the JUCE message thread.
 * If the SVG does not parse, it returns nullptr and a debug build asserts.
 */
const juce::Drawable* iconDrawable(Icon icon);

/**
 * Draws an icon centred in an area, with black replaced by a color. Call it on
 * the JUCE message thread. If the icon does not load, it draws nothing.
 */
void drawIcon(juce::Graphics& graphics, Icon icon, juce::Rectangle<float> area, juce::Colour ink);

/** Returns the icon size token for a density. Any thread can call it. It cannot fail. */
int iconSize(bool compact);
} // namespace solstice::ui
