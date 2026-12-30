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
    Faders,
    ChevronLeft,
    Synth,
    Routing,
    Effects,
    Undo,
    Redo,
    Analyzer,
    MidiReset,
    Keys,         // piano keys with black keys: an MPE preset
    StandardKeys, // piano keys with no black keys: a Standard preset
    Book,
    External,
    File,
    EffectBitcrusher,
    EffectDistortion,
    EffectEq,
    EffectChorus,
    EffectDelay,
    EffectModelDelay,
    EffectGrainDelay,
    EffectRoomReverb,
    EffectBigReverb,
    EffectFilter,
    EffectCompressor,
    EffectModelDistortion,
    EffectFlanger,
    EffectPhaser,
    EffectNoiseGate,
    EffectUtility,
    Seaboard // a rounded body with three ridges: the SEABOARD page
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

/**
 * Draws the Solstice mark from assets/solstice-app-icon.svg centred in an
 * area. The mark keeps its aspect ratio. The app icon tile and the gap around
 * the solstice dot take the surface color, so the mark sits on any dark
 * surface. Call it on the JUCE message thread. If the SVG does not load, it
 * draws nothing.
 */
void drawSolsticeMark(juce::Graphics& graphics, juce::Rectangle<float> area, juce::Colour surface);
/** Returns the width of the mark at a height. Any thread can call it. It cannot fail. */
float solsticeMarkWidth(float height);

/**
 * Returns the parsed banner of About Solstice from
 * assets/about/solstice-about-banner.svg. The first call parses the SVG. The
 * process keeps the drawable until it exits. Call it on the JUCE message
 * thread. If the SVG does not parse, it returns nullptr and a debug build
 * asserts.
 */
const juce::Drawable* aboutBanner();

/**
 * Returns the Dark or Contrast Seaboard Block body from assets/seaboard.
 * The art fills the 1264 by 632 unit
 * view box of tokens::canvas::seaboard::body, and its keywaves have the
 * centres of the SeaboardSurface cells. The first call parses the SVG. The
 * process keeps the drawable until it exits. Call it on the JUCE message
 * thread. If the SVG does not parse, it returns nullptr and a debug build
 * asserts.
 */
const juce::Drawable* seaboardArt(bool contrast);
} // namespace solstice::ui
