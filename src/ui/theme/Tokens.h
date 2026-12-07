#pragma once

#include <cstdint>

/**
 * Design tokens from DESIGN.md. This header is the one source of colors, type
 * roles, spacing, radii, and control sizes. All values are constexpr data with
 * static lifetime. Any thread can read them. They cannot fail.
 *
 * Sizes are 1x logical pixels. The mocks show the 1x window at a 1.5x scale.
 */
namespace solstice::ui::tokens
{
/** ARGB color values. */
namespace colour
{
inline constexpr std::uint32_t chrome { 0xff0e0e10 };
inline constexpr std::uint32_t window { 0xff131315 };
inline constexpr std::uint32_t display { 0xff0c0c0e };
inline constexpr std::uint32_t panel { 0xff1b1b1e };
inline constexpr std::uint32_t controlWell { 0xff111113 };
inline constexpr std::uint32_t raisedControl { 0xff232327 };
inline constexpr std::uint32_t activeTrack { 0xff2c2c31 };
inline constexpr std::uint32_t hairline { 0xff222226 };
inline constexpr std::uint32_t primaryInk { 0xfff2f2ef };
inline constexpr std::uint32_t secondaryInk { 0xffb8b8b4 };
inline constexpr std::uint32_t caption { 0xff8c8c88 };
/** Chrome at 80% opacity. It covers the window behind a modal panel. */
inline constexpr std::uint32_t scrim { 0xcc0e0e10 };
/** Black at 7% and at 70% opacity. Studio Player and Equator2 shade a pack card from top to bottom with these values. */
inline constexpr std::uint32_t coverShadeTop { 0x12000000 };
inline constexpr std::uint32_t coverShadeBottom { 0xb3000000 };

inline constexpr std::uint32_t strike { 0xfff0302f };
inline constexpr std::uint32_t glide { 0xffff9a1f };
inline constexpr std::uint32_t slide { 0xffa8dc3c };
inline constexpr std::uint32_t press { 0xff27cbdd };
inline constexpr std::uint32_t lift { 0xff7b6dff };

inline constexpr std::uint32_t success { 0xff46cb75 };
inline constexpr std::uint32_t warning { 0xfff7b84c };
inline constexpr std::uint32_t error { strike };
inline constexpr std::uint32_t information { press };
inline constexpr std::uint32_t focus { press };
inline constexpr std::uint32_t selected { activeTrack };
inline constexpr std::uint32_t disabledInk { caption };
} // namespace colour

/** One text role. Size is the em size. Tracking is a fraction of the em size. */
struct TypeRole
{
    float size;
    int weight;
    std::uint32_t colour;
    float tracking;
    int lineHeight;
};

/** Text roles. */
namespace type
{
inline constexpr TypeRole wordmark { 18.0f, 700, colour::primaryInk, 0.5f, 24 };
inline constexpr TypeRole pageName { 11.5f, 400, colour::primaryInk, 0.0f, 16 };
inline constexpr TypeRole pageTitle { 22.0f, 600, colour::primaryInk, 0.0f, 28 };
inline constexpr TypeRole pageSubtitle { 12.0f, 400, colour::secondaryInk, 0.0f, 16 };
inline constexpr TypeRole sectionTitle { 10.5f, 600, colour::primaryInk, 0.22f, 16 };
inline constexpr TypeRole itemTitle { 12.5f, 500, colour::primaryInk, 0.0f, 16 };
inline constexpr TypeRole controlLabel { 11.0f, 500, colour::secondaryInk, 0.0f, 16 };
inline constexpr TypeRole controlValue { 12.0f, 500, colour::primaryInk, 0.0f, 16 };
inline constexpr TypeRole detail { 10.5f, 400, colour::secondaryInk, 0.0f, 16 };
inline constexpr TypeRole caption { 10.0f, 400, colour::caption, 0.0f, 16 };
inline constexpr TypeRole status { 10.0f, 600, colour::secondaryInk, 0.0f, 16 };
inline constexpr TypeRole button { 11.5f, 500, colour::primaryInk, 0.0f, 16 };
inline constexpr TypeRole compactButton { 10.0f, 500, colour::primaryInk, 0.0f, 16 };
/** Pack name on a host pack card. The line height is the step between two name lines. */
inline constexpr TypeRole coverName { 11.5f, 600, colour::primaryInk, 0.0f, 14 };
} // namespace type

/** Spacing scale and padding. */
namespace space
{
inline constexpr int xs { 4 };
inline constexpr int sm { 8 };
inline constexpr int md { 12 };
inline constexpr int lg { 16 };
inline constexpr int xl { 24 };
inline constexpr int xxl { 32 };

inline constexpr int gutter { 12 };
inline constexpr int tilePaddingX { 16 };
inline constexpr int tilePaddingY { 12 };
inline constexpr int rowPaddingX { 14 };
inline constexpr int rowPaddingY { 12 };
inline constexpr int pagePaddingTop { 44 };
inline constexpr int pageMinMargin { 24 };
} // namespace space

/** Shape and control sizes. */
namespace size
{
inline constexpr float tileRadius { 4.0f };
inline constexpr float controlRadius { 3.0f };
inline constexpr float insetRadius { 4.0f };
inline constexpr float hairline { 1.0f };
inline constexpr float focusRingWidth { 2.0f };
inline constexpr float focusRingOffset { 2.0f };
inline constexpr float statusDot { 8.0f };

inline constexpr int controlHeight { 32 };
inline constexpr int compactControlHeight { 24 };
inline constexpr int denseRowHeight { 32 };
inline constexpr int topBarHeight { 40 };
inline constexpr int statusBarHeight { 28 };
inline constexpr int pageMaxWidth { 832 };

inline constexpr int knobDiameter { 44 };
inline constexpr int compactKnobDiameter { 32 };
inline constexpr float trackWidth { 4.0f };
inline constexpr float thumbDiameter { 12.0f };
inline constexpr float indicatorWidth { 2.0f };
inline constexpr int switchWidth { 36 };
inline constexpr int switchHeight { 20 };
inline constexpr int checkboxSize { 16 };
inline constexpr int verticalSliderLength { 96 };
inline constexpr int compactVerticalSliderLength { 64 };
inline constexpr int tooltipMaxWidth { 240 };

inline constexpr int graphHeight { 112 };
inline constexpr float graphTraceWidth { 2.0f };
inline constexpr float graphNodeDiameter { 8.0f };
inline constexpr float graphNodeHitRadius { 12.0f };
inline constexpr int routingCell { 24 };
inline constexpr int compactRoutingCell { 18 };
inline constexpr int xyPad { 128 };
inline constexpr int compactXyPad { 88 };
inline constexpr int pianoKeyHeight { 64 };
inline constexpr int compactPianoKeyHeight { 40 };
inline constexpr int coverArt { 128 };
/** Studio Player 1.4.1 pack card. The centres of the last name line and of the author line are from the card top. */
inline constexpr int studioPlayerCardWidth { 84 };
inline constexpr int studioPlayerCardHeight { 114 };
inline constexpr float studioPlayerCardRadius { 6.0f };
inline constexpr int studioPlayerNameCentre { 88 };
inline constexpr int studioPlayerAuthorCentre { 102 };
/** Equator2 2.0.11 sound pack tile. The centre of the last name line is from the tile top. */
inline constexpr int equator2TileWidth { 92 };
inline constexpr int equator2TileHeight { 131 };
inline constexpr float equator2TileRadius { 16.0f };
inline constexpr int equator2NameCentre { 105 };

inline constexpr int icon { 16 };
inline constexpr int compactIcon { 12 };
/** Minimum width of an effect slot. A generated stepper adds one control height to it. */
inline constexpr int controlColumn { 96 };
/** Maximum width of one segment of an instance selector. */
inline constexpr int instanceTabWidth { 96 };
/** Minimum content width for a graph beside its controls. */
inline constexpr int splitPanelMinWidth { 640 };
/** Width of a curve preview in a modulation connection row. */
inline constexpr int curveThumbnailWidth { 48 };

/** Minimum width of a workflow page such as INSTALL. A narrower page scrolls horizontally. */
inline constexpr int workflowMinWidth { 600 };
/**
 * Narrow breakpoint of a workflow page and of the top bar outside the fixed
 * editor canvas. A narrower page puts its tiles in one column, and the top bar
 * uses compact tabs. The editor canvas has no breakpoint.
 */
inline constexpr int workflowNarrowWidth { 960 };
/** Vertical drag that moves a knob through its full range, in canvas px. */
inline constexpr int knobDragTravel { 110 };
/** Part of the range that one wheel notch moves a knob. Equator2 moves 3.5% for each notch. */
inline constexpr double knobWheelStep { 0.035 };
/** Minimum height of the analyzer display well on the SYNTH page. */
inline constexpr int analyzerHeight { 224 };
/** Maximum width of a modal panel, for example GLOBAL. */
inline constexpr int modalMaxWidth { 720 };
} // namespace size

/**
 * Editor density from the Equator2 window at 100% zoom. The SYNTH, ROUTING,
 * and EFFECTS panels and the lower workspace use these values. Workflow pages
 * keep the form tokens above.
 */
namespace editor
{
inline constexpr int panelGap { 4 };
inline constexpr int sourceRowGap { 1 };
inline constexpr int panelPaddingX { 4 };
inline constexpr int panelPaddingY { 4 };
inline constexpr int rowPaddingX { 4 };
inline constexpr int rowPaddingY { 2 };
inline constexpr int topBarHeight { 30 };
inline constexpr int controlHeight { 22 };
inline constexpr int compactControlHeight { 20 };
inline constexpr int knobDiameter { 46 };
inline constexpr int compactKnobDiameter { 32 };
inline constexpr int xyPad { 77 };
/** One row of a selector text list. Equator2 menu rows are 22 px high. */
inline constexpr int menuRowHeight { 22 };
/** One tile of the filter type panel, and the distance from one tile to the next in a row and in a column. */
inline constexpr int filterTileWidth { 114 };
inline constexpr int filterTileHeight { 74 };
inline constexpr int filterTileStepX { 118 };
inline constexpr int filterTileStepY { 79 };
} // namespace editor

/**
 * The fixed editor canvas. AppShell lays out the top bar, the editor page, the
 * lower workspace, and the overlays at this size in logical px. Then it
 * scales the canvas to the window. The rectangles use canvas coordinates from
 * the geometry record in docs/specs/EDITOR_UI.md.
 */
namespace canvas
{
/** One rectangle on the canvas: the top-left corner and the size. */
struct Bounds
{
    int x;
    int y;
    int width;
    int height;
};

inline constexpr int width { 1461 };
inline constexpr int height { 972 };
/** The scale floor. On a display that cannot show the canvas at this scale, the canvas scrolls. */
inline constexpr double minimumScale { 0.68 };
/** The smallest window on a display that has space for it. */
inline constexpr double largeDisplayMinimumScale { 0.75 };

inline constexpr Bounds client { 0, 0, width, height };
inline constexpr Bounds topBar { 0, 0, width, editor::topBarHeight };
/** The page panel above the lower workspace on SYNTH, ROUTING, and EFFECTS. */
inline constexpr Bounds topPanel { 0, 30, width, 452 };
inline constexpr Bounds workspace { 0, 482, width, 490 };

inline constexpr Bounds leftSources { 0, 30, 493, 339 };
inline constexpr Bounds rightSources { 968, 30, 493, 339 };
/** One source row in a source stack. The rows sit editor::sourceRowGap apart. */
inline constexpr int sourceRowWidth { 492 };
inline constexpr int sourceRowHeight { 112 };
inline constexpr Bounds synthCenter { 493, 30, 474, 338 };
inline constexpr Bounds filter1 { 0, 369, 730, 114 };
inline constexpr Bounds filter2 { 731, 369, 730, 113 };

inline constexpr Bounds macros { 4, 486, 350, 205 };
inline constexpr Bounds modulationBody { 357, 508, 745, 183 };
inline constexpr Bounds math { 1107, 486, 350, 205 };
inline constexpr Bounds envelopes { 4, 695, 724, 192 };
inline constexpr Bounds lfos { 732, 695, 725, 192 };
inline constexpr Bounds info { 4, 891, 247, 77 };
inline constexpr Bounds keytracking { 255, 891, 1198, 77 };
} // namespace canvas
} // namespace solstice::ui::tokens

namespace solstice::ui
{
/** Semantic tone for status dots and messages. Any thread can read it. It cannot fail. */
enum class StatusTone
{
    Success,
    Warning,
    Error,
    Information,
    Caption
};

/** Maps a tone to its ARGB color token. Any thread can call it. It cannot fail. */
constexpr std::uint32_t toneColour(StatusTone tone)
{
    switch (tone)
    {
        case StatusTone::Success:
            return tokens::colour::success;
        case StatusTone::Warning:
            return tokens::colour::warning;
        case StatusTone::Error:
            return tokens::colour::error;
        case StatusTone::Information:
            return tokens::colour::information;
        case StatusTone::Caption:
            return tokens::colour::caption;
    }

    return tokens::colour::caption;
}

/** One named MPE dimension, or None for every other source. Any thread can read it. It cannot fail. */
enum class MpeDimension
{
    None,
    Strike,
    Glide,
    Slide,
    Press,
    Lift
};

/**
 * Maps a dimension to its hue token. None gives secondary ink, so only the
 * five named dimensions get a hue. Any thread can call it. It cannot fail.
 */
constexpr std::uint32_t dimensionColour(MpeDimension dimension)
{
    switch (dimension)
    {
        case MpeDimension::Strike:
            return tokens::colour::strike;
        case MpeDimension::Glide:
            return tokens::colour::glide;
        case MpeDimension::Slide:
            return tokens::colour::slide;
        case MpeDimension::Press:
            return tokens::colour::press;
        case MpeDimension::Lift:
            return tokens::colour::lift;
        case MpeDimension::None:
            break;
    }

    return tokens::colour::secondaryInk;
}
} // namespace solstice::ui
