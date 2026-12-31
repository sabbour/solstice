#pragma once

#include <array>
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
inline constexpr std::uint32_t chrome { 0xff22232e };
inline constexpr std::uint32_t window { 0xff292a36 };
inline constexpr std::uint32_t display { 0xff1d1e29 };
inline constexpr std::uint32_t panel { 0xff323341 };
inline constexpr std::uint32_t controlWell { 0xff252632 };
inline constexpr std::uint32_t raisedControl { 0xff404052 };
inline constexpr std::uint32_t activeTrack { 0xff58576d };
inline constexpr std::uint32_t hairline { 0xff474759 };
inline constexpr std::uint32_t primaryInk { 0xfff9f1ee };
inline constexpr std::uint32_t secondaryInk { 0xffd7d0d9 };
inline constexpr std::uint32_t caption { 0xffb5afc1 };
/** Chrome at 80% opacity. It covers the window behind a modal panel. */
inline constexpr std::uint32_t scrim { 0xcc22232e };
/** The panel surface under 50% black. */
inline constexpr std::uint32_t inactivePanel { 0xff191920 };
/** Black at 40% opacity leaves inactive controls at 60% of their active brightness. */
inline constexpr std::uint32_t inactiveVeil { 0x66000000 };
/** Black at 7% and at 70% opacity. Studio Player and Equator2 shade a pack card from top to bottom with these values. */
inline constexpr std::uint32_t coverShadeTop { 0x12000000 };
inline constexpr std::uint32_t coverShadeBottom { 0xb3000000 };
/**
 * The SEABOARD page. Both drawings in assets/seaboard use these colors: the charcoal rubber of the body
 * and the ribbons, the shadows in the grooves, the lit crests, and the highlight on the ridge tops and the top edge.
 * The page behind the body is the window color, and the body casts a black shadow at 25% opacity on it. No other
 * page uses these colors.
 */
inline constexpr std::uint32_t seaboardBody { 0xff29292a };
inline constexpr std::uint32_t keywaveShadow { 0xff161617 };
inline constexpr std::uint32_t keywaveCrest { 0xff303031 };
inline constexpr std::uint32_t keywaveContrastCrest { 0xff68686a };
inline constexpr std::uint32_t keywaveHighlight { 0xff38383a };
inline constexpr std::uint32_t seaboardShadow { 0x40000000 };

inline constexpr std::uint32_t strike { 0xfff0302f };
inline constexpr std::uint32_t glide { 0xffff9a1f };
inline constexpr std::uint32_t slide { 0xffa8dc3c };
inline constexpr std::uint32_t press { 0xff27cbdd };
inline constexpr std::uint32_t lift { 0xff7b6dff };

inline constexpr std::uint32_t signalTrace { 0xffaa8aff };
inline constexpr std::uint32_t envelopeTrace { 0xffff7378 };
inline constexpr std::uint32_t lfoTrace { 0xffff9659 };

inline constexpr std::uint32_t success { 0xff46cb75 };
inline constexpr std::uint32_t warning { 0xfff7b84c };
inline constexpr std::uint32_t error { strike };
inline constexpr std::uint32_t information { press };
inline constexpr std::uint32_t focus { press };
/** Press at 20% opacity. It fills the marked clip on the PRISM waveform. */
inline constexpr std::uint32_t clipFill { 0x3327cbdd };
/** Primary ink at 12% opacity. It marks the grain window on the Granular sample display, as in Equator2. */
inline constexpr std::uint32_t grainWindow { 0x1ff9f1ee };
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
/** Width of the modulation span on the inner edge of a knob track. The value fill shows on the outer edge. */
inline constexpr float modulationSpanWidth { 2.0f };
/** Diameter of the moving modulation marker on a knob track. */
inline constexpr float modulationMarkerDiameter { 6.0f };
inline constexpr int modulationValueWidth { 48 };
inline constexpr int switchWidth { 36 };
inline constexpr int switchHeight { 20 };
inline constexpr int checkboxSize { 16 };
inline constexpr int verticalSliderLength { 96 };
inline constexpr int compactVerticalSliderLength { 64 };
/** Vertical drag that moves a fader through its full range, in canvas px. Equator2 moves 0.86% for each px. */
inline constexpr int faderDragTravel { 116 };
/** Part of the range that one wheel notch moves a fader. Equator2 moves 3.5% for each notch. */
inline constexpr double faderWheelStep { 0.035 };
inline constexpr int tooltipMaxWidth { 240 };
/** Time in ms that the pointer or the keyboard focus stays on a target before its tooltip shows. */
inline constexpr int tooltipDelayMs { 700 };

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
/**
 * The +50 cent row of the piano. It sits above the keytracking bar while Quarter tones is on, so the keys keep their
 * size. The row of a compact piano is shorter.
 */
inline constexpr int quarterToneRowHeight { 24 };
inline constexpr int compactQuarterToneRowHeight { 16 };
/**
 * Seaboard Block. Each glide ribbon has this height at the top and bottom of the playing surface. The keywaves,
 * the ridges, and the light lines come from the SVG files in assets/seaboard, which tools/ui/seaboard_art.py
 * writes from the same ribbon height and the surface bounds. The Slide light, the largest Press circle, the Strike
 * bloom, and the largest Lift ripple use the diameters. A Strike bloom and a Lift ripple fade out over their times.
 */
inline constexpr int seaboardRibbonHeight { 56 };
inline constexpr float seaboardLightDiameter { 12.0f };
inline constexpr float seaboardPressDiameter { 72.0f };
inline constexpr float seaboardFlashDiameter { 48.0f };
inline constexpr float seaboardLiftDiameter { 64.0f };
inline constexpr int seaboardStrikeFadeMs { 700 };
inline constexpr int seaboardLiftFadeMs { 900 };
/** The body corner radius and the blur and offset of the body shadow on the page. */
inline constexpr float seaboardBodyRadius { 20.0f };
inline constexpr int seaboardShadowRadius { 48 };
inline constexpr int seaboardShadowOffset { 24 };
/**
 * Glow of a gesture mark. The glow has this opacity at the edge of the mark and fades to zero at the spread times
 * the mark radius. A line glows to the half Slide light diameter on each side.
 */
inline constexpr float seaboardGlowAlpha { 0.5f };
inline constexpr float seaboardGlowSpread { 2.0f };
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
/**
 * Wide breakpoint of a workflow page. At this width or more, INSTALL puts its
 * tiles in three columns, so the 1461 px editor canvas shows Install Selected
 * and PRESETS with no scroll.
 */
inline constexpr int workflowWideWidth { 1440 };
/** Vertical drag that moves a knob through its full range, in canvas px. */
inline constexpr int knobDragTravel { 110 };
/** Width of the outer ring band of a knob dial. With an active source, a drag in the band sets a connection amount. */
inline constexpr float knobRingBand { 3.0f };
/** Connection amount, in percent, for each canvas px of vertical travel on the outer ring. */
inline constexpr double knobRingAmountPerPx { 0.9 };
/** Part of the range that one wheel notch moves a knob. Equator2 moves 3.5% for each notch. */
inline constexpr double knobWheelStep { 0.035 };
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
/** The maximum height of an open selector menu: 20 rows and the menu padding. A longer menu scrolls. */
inline constexpr int menuMaxHeight { 20 * menuRowHeight + 2 * space::xs };
/**
 * One tile of the filter type panel and the effect type panel, and the distance from one tile to the next in a row
 * and in a column.
 */
inline constexpr int filterTileWidth { 114 };
inline constexpr int filterTileHeight { 74 };
inline constexpr int filterTileStepX { 118 };
inline constexpr int filterTileStepY { 79 };
/** The effect icon on an effect type tile. It has the size of the icon on a slot card. */
inline constexpr int effectTileIcon { 24 };
/** Square button in a source header: the arrows, the number badge, M, and S. */
inline constexpr int headerButton { 20 };
/** Accent line at the top of the SYNTH center and at the left edge of the expanded source row. */
inline constexpr int selectionAccent { 3 };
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
/** The PRISM job tray below the top bar at the right edge of the canvas. */
inline constexpr int jobTrayWidth { 390 };
/** The PRISM page parts. The drop offsets are from the top of the drop target. */
namespace prism
{
/** The source column at the left of the page: the drop target, YouTube, and the recent sources. */
inline constexpr int sourceColumnWidth { 400 };
inline constexpr int dropHeight { 152 };
inline constexpr int dropIcon { 24 };
inline constexpr int dropIconCentre { 36 };
inline constexpr int dropTitleTop { 56 };
inline constexpr int dropButtonCentre { 96 };
inline constexpr int waveformHeight { 120 };
inline constexpr int timeLimitWidth { 112 };
inline constexpr int scoreGraphHeight { 180 };
inline constexpr int setupMinimumWidth { 320 };
inline constexpr int resultSelectorWidth { 224 };
/** The 16:9 still at the left of a YouTube result row. */
inline constexpr int thumbnailWidth { 64 };
inline constexpr int thumbnailHeight { 36 };
} // namespace prism
inline constexpr Bounds topBar { 0, 0, width, editor::topBarHeight };
/** The three top bar groups: the wordmark and the tabs, the preset, and the monitor and app commands. */
inline constexpr Bounds topBarLeft { 0, 0, 493, editor::topBarHeight };
inline constexpr Bounds topBarCenter { 493, 0, 474, editor::topBarHeight };
inline constexpr Bounds topBarRight { 968, 0, 493, editor::topBarHeight };
/** The About Solstice card. */
inline constexpr Bounds aboutCard { 489, 316, 480, 340 };
/**
 * The desktop app menu under the top bar at the right edge, with its nine rows. Each row has the appMenuRowHeight.
 * The plug-in menu omits desktop-only rows, so its card is shorter.
 * On a touch screen, the Touch Settings row adds one appMenuRowHeight to the card.
 */
inline constexpr Bounds appMenu { 1259, editor::topBarHeight, 197, 296 };
inline constexpr int appMenuRowHeight { 32 };
/** The width of a dialog card that the top bar opens, for example Audio and MIDI Settings and New preset. */
inline constexpr int dialogWidth { 480 };
/**
 * The preset banner under the top bar for a factory preset and a play-only
 * preset. The last row is its hairline. While the banner shows, the page and
 * the workspace move down by its height and the canvas grows by its height.
 * The text starts at presetBannerInset. Save As is at the right end.
 */
inline constexpr Bounds presetBanner { 0, editor::topBarHeight, width, 30 };
inline constexpr int presetBannerInset { space::lg };
inline constexpr Bounds presetBannerSaveAs { 1369, 34, 77, editor::controlHeight };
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

/** The analyzer in the SYNTH center: the WAVEFORM and SPECTRUM ANALYZER tabs, one half each, and the graph well. */
inline constexpr Bounds analyzerTabs { 493, 30, 474, 22 };
inline constexpr Bounds analyzerGraph { 493, 56, 474, 282 };
/** The groups of an expanded Wavetable source in the SYNTH center. */
inline constexpr Bounds wavetableGroup { 493, 33, 473, 121 };
inline constexpr Bounds wavetableDisplay { 497, 37, 219, 113 };
inline constexpr Bounds fmGroup { 497, 158, 290, 105 };
inline constexpr Bounds ringModGroup { 795, 158, 167, 105 };
inline constexpr Bounds sourceFilter { 493, 268, 473, 100 };
/** The display of an expanded Noise, Sampler, or Granular source, and the local filter under it. */
inline constexpr Bounds sourceDisplay { 493, 33, 474, 233 };
inline constexpr Bounds displaySourceFilter { 493, 267, 474, 101 };
/** The sample display of an expanded Granular source. The Granular control columns fill the rest of sourceDisplay. */
inline constexpr Bounds granularDisplay { 493, 33, 474, 73 };
/**
 * The three control columns of an expanded Granular source under granularDisplay, as in Equator2. The left column has
 * Sample Index, MODE, and Direction. The middle column has the scan, rate, and grain shape rows. The right column has
 * Stereo Width, UPDATE PITCH, and Rnd. Pitch.
 */
inline constexpr Bounds granularLeft { 493, 107, 115, 160 };
inline constexpr Bounds granularMiddle { 609, 107, 245, 160 };
inline constexpr Bounds granularRight { 855, 107, 112, 160 };
/** The grain shape preview between Shape and Tilt in the middle Granular column. */
inline constexpr int grainShapeWidth { 56 };
inline constexpr int grainShapeHeight { 34 };
/** The display and the control strip of an expanded Sampler source. */
inline constexpr Bounds samplerDisplay { 493, 33, 474, 139 };
inline constexpr Bounds samplerControls { 493, 173, 474, 94 };
/** Parts of the Filter 2 strip. Filter 1 uses the same offsets from its own corner. */
inline constexpr int filterHeaderHeight { 20 };
inline constexpr Bounds filterResponse { 737, 391, 142, 84 };
inline constexpr Bounds filterTypeLabel { 741, 453, 112, 22 };
/** The Cut knob of Filter 2. Res, Drive, and Key follow at the next x positions with the same size. */
inline constexpr Bounds filterKnob { 900, 403, 46, 60 };
inline constexpr int filterKnobX[] { 900, 973, 1047, 1121 };
inline constexpr Bounds filterTone { 1187, 403, 266, 60 };
inline constexpr Bounds filterTonePower { 1191, 408, 20, 20 };
/**
 * The filter type panel of Filter 1, measured. The panel of Filter 2 is derived: it has the same offset from its own
 * strip, (860, 371, 412, 470). Equator2 has no measured Filter 2 panel.
 */
inline constexpr Bounds filterTypePanel { 129, 371, 412, 470 };
/** The first tile in the Filter 1 type panel, measured. The other tiles follow at editor::filterTileStepX and Y. */
inline constexpr Bounds filterTypeTile { 159, 421, 114, 74 };

/**
 * ROUTING. The send group and the first send cell of Source 1. Each source row
 * uses the same offsets from its own corner. The five cells share the group
 * width in equal columns.
 */
inline constexpr Bounds sourceSends { 4, 50, 484, 92 };
inline constexpr Bounds sendCell { 29, 66, 46, 59 };
/** The ROUTING center: the filter configuration area with its four tiles, and the ring mod sends in five equal columns. */
inline constexpr Bounds routingCenter { 493, 30, 474, 334 };
inline constexpr Bounds filterConfiguration { 493, 53, 473, 176 };
inline constexpr Bounds configurationTiles[] { { 497, 57, 110, 168 },
                                               { 616, 57, 110, 168 },
                                               { 733, 57, 110, 168 },
                                               { 852, 57, 111, 168 } };
inline constexpr Bounds ringModSends { 493, 254, 474, 110 };
/** The ROUTING bottom row: the Filter 1 output, OUTPUTS (VCAS), and the Filter 2 output. */
inline constexpr Bounds filter1Output { 0, 369, 492, 114 };
inline constexpr Bounds vcaOutputs { 493, 369, 474, 113 };
inline constexpr Bounds filter2Output { 968, 369, 493, 113 };
/** The first cell of a filter output. The three cells spread across the group with the same inset at each end. */
inline constexpr Bounds filterOutputCell { 12, 393, 87, 85 };
/** The first cell of OUTPUTS (VCAS). The three cells share the group width. The inset of the first cell is also the gap between cells. */
inline constexpr Bounds vcaOutputCell { 501, 390, 147, 84 };

inline constexpr Bounds macros { 4, 486, 350, 205 };
inline constexpr Bounds modulationBody { 357, 508, 745, 183 };
inline constexpr Bounds math { 1107, 486, 350, 205 };
inline constexpr Bounds envelopes { 4, 695, 724, 192 };
inline constexpr Bounds lfos { 732, 695, 725, 192 };
inline constexpr Bounds info { 4, 891, 247, 77 };
inline constexpr Bounds keytracking { 255, 891, 1198, 77 };
} // namespace canvas

/**
 * The EFFECTS page in canvas px, from the EFFECTS geometry record and the
 * effect inspector table in docs/specs/EDITOR_UI.md. An "offset" rectangle has
 * its x and y from the top-left corner of its slot card.
 */
namespace canvas::effects
{
inline constexpr Bounds chainAndLanes { 0, 30, 1139, 452 };
/** The chain settings above the input rail and the lanes. */
inline constexpr Bounds chainHeader { 0, 30, 1139, 81 };
inline constexpr Bounds chainBypass { 217, 59, 117, 22 };
inline constexpr Bounds configurationCaption { 343, 59, 92, 22 };
inline constexpr Bounds configuration { 439, 59, 160, 22 };
inline constexpr Bounds chainLoad { 656, 59, 245, 22 };
inline constexpr Bounds chainSave { 905, 60, 20, 20 };

inline constexpr Bounds inputRail { 12, 111, 86, 359 };
/** FX 1, FX 2, and DRY. */
inline constexpr std::array<Bounds, 3> gainGroups { { { 12, 119, 86, 117 }, { 12, 236, 86, 117 }, { 12, 353, 86, 117 } } };
/** The name of each gain group, above its dial. The value shows under the dial. */
inline constexpr std::array<Bounds, 3> gainTitles { { { 12, 131, 86, 16 }, { 12, 248, 86, 16 }, { 12, 365, 86, 16 } } };
/** The dial of each gain knob. The knob text line is under it. */
inline constexpr std::array<Bounds, 3> gainKnobs { { { 12, 156, 86, 46 }, { 12, 273, 86, 46 }, { 12, 390, 86, 46 } } };

/** Slots 1 to 6, then slots 7 to 12. */
inline constexpr std::array<Bounds, 2> lanes { { { 185, 126, 926, 124 }, { 185, 282, 926, 124 } } };
inline constexpr std::array<int, 6> cardX { 191, 344, 497, 651, 804, 957 };
inline constexpr std::array<int, 6> cardWidth { 147, 147, 148, 147, 147, 148 };
inline constexpr int cardHeight { 124 };
/** The slot number badge at the bottom of each card. Its y is from the card top. It lights on the selected slot. */
inline constexpr std::array<int, 6> slotBadgeX { 253, 407, 561, 713, 867, 1021 };
inline constexpr int slotBadgeY { 108 };
inline constexpr int slotBadgeWidth { 20 };
inline constexpr int slotBadgeHeight { 16 };
/** The card header: the slot power toggle, then the effect name or EMPTY and the chevron. */
inline constexpr Bounds loadedPower { 0, 1, 20, 20 }; // offset
inline constexpr Bounds loadedType { 20, 0, 127, 22 }; // offset
/**
 * The signal paths around the lanes. Each path leaves the rail at the middle of its dial. The left and right columns
 * carry the paths between the rail, the lanes, and the output. The FX 1 path wraps back to FX 2 between the lanes. The
 * DRY path and the output run along the bottom.
 */
inline constexpr int flowLeftX { 150 };
inline constexpr int flowRightX { 1125 };
inline constexpr int flowWrapY { 266 };
inline constexpr int flowBottomY { 444 };
/** The effect icon of a loaded slot card, in the middle of the card. */
inline constexpr Bounds cardIcon { 62, 51, 24, 24 }; // offset

inline constexpr Bounds inspector { 1140, 30, 321, 452 };
inline constexpr Bounds inspectorHeader { 1140, 30, 321, 22 };
inline constexpr Bounds inspectorPower { 1140, 30, 20, 22 };
inline constexpr Bounds inspectorType { 1160, 30, 101, 22 };
inline constexpr Bounds effectLoad { 1261, 30, 176, 22 };
inline constexpr Bounds effectSave { 1437, 31, 20, 20 };
inline constexpr Bounds inspectorBody { 1140, 52, 321, 430 };
/** Drive, Reduce, Crush, Tone, Level, and Dry / Wet. Each cell holds a knob and its text line. */
inline constexpr std::array<Bounds, 6> bitcrusherKnobs { { { 1148, 217, 100, 64 },
                                                          { 1353, 217, 100, 64 },
                                                          { 1251, 282, 100, 64 },
                                                          { 1148, 307, 100, 64 },
                                                          { 1353, 307, 100, 64 },
                                                          { 1251, 371, 100, 64 } } };
/** The effect icon and the effect name at the top of the inspector body. */
inline constexpr Bounds inspectorTitle { 1148, 60, 305, 24 };
inline constexpr int inspectorTitleIcon { 24 };
/**
 * The first cell of the setting grid of an effect that is not a Bitcrusher.
 * The grid has three columns. Each cell holds a knob and its text line.
 */
inline constexpr Bounds settingCell { 1148, 92, 100, 64 };
inline constexpr int settingColumns { 3 };
inline constexpr int settingStepX { 103 };
inline constexpr int settingStepY { 64 };
/** The cells of the setting grid: three columns and six rows. Model Delay has the most settings, 16. */
inline constexpr int settingCount { 18 };
/** The SELECT EFFECT TYPE panel over the lanes, measured. Its title is in the space above the first tile. */
inline constexpr Bounds typePanel { 733, 149, 372, 507 };
/** The first tile of the effect type panel, measured. The other tiles follow at editor::filterTileStepX and Y. */
inline constexpr Bounds typeTile { 743, 178, 114, 74 };
} // namespace canvas::effects

/**
 * The GLOBAL modal in canvas px, from the GLOBAL geometry record in
 * docs/specs/EDITOR_UI.md. The record measures the card, the rows, the
 * arrows, the knob dials, the selectors, and the mono portamento controls.
 * The captions, the clock segments, and the frames of the octave and tempo
 * values have no measured bounds. They use the free space of their rows.
 */
namespace canvas::global
{
inline constexpr Bounds card { 493, 30, 474, 338 };
inline constexpr Bounds title { 493, 30, 474, 20 };
inline constexpr Bounds close { 947, 30, 20, 20 };

inline constexpr Bounds clockRow { 493, 51, 474, 66 };
inline constexpr Bounds clockCaption { 509, 62, 144, 16 };
inline constexpr std::array<Bounds, 2> clockSegments { { { 509, 84, 72, 20 }, { 581, 84, 72, 20 } } };
inline constexpr Bounds tempoCaption { 753, 62, 104, 16 };
inline constexpr Bounds tempoField { 753, 84, 104, 20 };
inline constexpr Bounds tempoPrevious { 759, 89, 10, 10 };
inline constexpr Bounds tempoNext { 843, 89, 10, 10 };
inline constexpr Bounds tap { 907, 57, 54, 54 };

inline constexpr Bounds tuningRow { 493, 118, 474, 66 };
inline constexpr Bounds octaveCaption { 505, 129, 101, 16 };
inline constexpr Bounds octaveField { 515, 151, 81, 20 };
inline constexpr Bounds octavePrevious { 520, 156, 10, 10 };
inline constexpr Bounds octaveNext { 581, 156, 10, 10 };
inline constexpr Bounds adjustmentsCaption { 621, 136, 148, 16 };
/** The dials of Fine, Coarse, and Level. The knob text line is under each dial. */
inline constexpr std::array<Bounds, 3> adjustmentKnobs { { { 777, 128, 39, 32 },
                                                          { 844, 128, 39, 32 },
                                                          { 909, 128, 39, 32 } } };

inline constexpr Bounds modesRow { 493, 185, 474, 116 };
/** VOICE MODE, FX MOD, and PRESET SLIDE MODE. The caption of each selector is above its box. */
inline constexpr std::array<Bounds, 3> modeSelectors { { { 497, 222, 151, 22 },
                                                        { 657, 222, 165, 22 },
                                                        { 829, 222, 133, 22 } } };
inline constexpr int modeCaptionY { 202 };
inline constexpr Bounds voiceCount { 497, 262, 151, 22 };

inline constexpr Bounds portamentoRow { 493, 302, 474, 66 };
/** The Time group and the TIME SYNC group. */
inline constexpr std::array<Bounds, 2> portamentoGroups { { { 497, 306, 230, 58 }, { 732, 306, 231, 58 } } };
inline constexpr Bounds portamentoCaption { 505, 312, 150, 32 };
inline constexpr Bounds portamentoTime { 664, 312, 32, 32 };
inline constexpr Bounds syncCaption { 740, 325, 112, 19 };
inline constexpr Bounds sync { 860, 325, 32, 19 };
} // namespace canvas::global

/**
 * The unsaved dialog in canvas px, from the Solstice unsaved dialog rows of
 * the geometry record in docs/specs/EDITOR_UI.md. The card keeps the
 * Equator2 margin around the body. The body is the visible tile.
 */
namespace canvas::unsaved
{
inline constexpr Bounds card { 583, 396, 295, 180 };
inline constexpr Bounds body { 603, 416, 255, 140 };
inline constexpr Bounds title { 603, 416, 255, 30 };
inline constexpr Bounds close { 837, 416, 20, 20 };
inline constexpr Bounds message { 613, 458, 235, 33 };
/** Save, Discard, and Cancel, from left to right. */
inline constexpr std::array<Bounds, 3> actions { { { 614, 503, 75, 20 }, { 693, 503, 75, 20 }, { 772, 503, 75, 20 } } };
} // namespace canvas::unsaved

/**
 * The preset browser in canvas px. The page replaces the top panel and the
 * lower workspace. The column, header, list, info, mode box, and piano
 * rectangles come from the Preset browser rows of the geometry record in
 * docs/specs/EDITOR_UI.md. The rectangles with a "derived" comment have no
 * measured bounds. They use the free space of the measured columns.
 */
namespace canvas::browser
{
inline constexpr Bounds page { 0, 30, 1461, 942 };

inline constexpr Bounds library { 11, 38, 43, 21 };
inline constexpr Bounds librarySearch { 87, 38, 162, 22 };
inline constexpr Bounds libraryClear { 255, 39, 20, 20 }; // derived
inline constexpr Bounds reload { 282, 39, 25, 20 };
inline constexpr Bounds packs { 7, 69, 312, 712 };
inline constexpr Bounds promotion { 39, 787, 240, 65 };
/** The caption and the store button in the promotion panel. */
inline constexpr Bounds promotionCaption { 39, 791, 240, 22 }; // derived
inline constexpr Bounds store { 39, 821, 240, 24 };            // derived
/** The gap between two pack tiles in a row and in a column. Three tiles fill one row. */
inline constexpr int packGap { 8 }; // derived

inline constexpr Bounds filters { 321, 69, 423, 809 };
/** The FILTERS caption, the active filter count, and the clear button above the groups. */
inline constexpr Bounds filtersCaption { 329, 71, 120, 20 }; // derived
inline constexpr Bounds filterCount { 560, 71, 150, 20 };    // derived
inline constexpr Bounds filterClear { 716, 71, 20, 20 };     // derived
/** TYPE, ENGINE, LOCATION, SOURCE, INSTRUMENT, ARTICULATION, and TIMBRE. */
inline constexpr std::array<Bounds, 7> groups { { { 321, 93, 240, 52 },
                                                  { 561, 93, 181, 52 },
                                                  { 321, 187, 422, 52 },
                                                  { 321, 280, 422, 76 },
                                                  { 321, 398, 422, 124 },
                                                  { 321, 563, 422, 100 },
                                                  { 321, 705, 422, 148 } } };
/** The group caption height at the top of a group. The chips fill the rest. */
inline constexpr int groupCaptionHeight { 22 }; // derived
inline constexpr int chipHeight { 20 };         // derived
inline constexpr int chipGap { 4 };             // derived

/** PRESETS, PLAYLISTS, and EDIT PLAYLIST. */
inline constexpr std::array<Bounds, 3> tabs { { { 753, 39, 57, 20 }, { 817, 39, 64, 20 }, { 889, 39, 84, 20 } } };
inline constexpr Bounds resultsSearch { 781, 77, 191, 22 };
inline constexpr Bounds resultsClear { 978, 78, 20, 20 }; // derived
inline constexpr Bounds sort { 1005, 78, 25, 20 };
inline constexpr Bounds favorites { 1038, 78, 25, 20 };
inline constexpr Bounds random { 1071, 78, 25, 20 };
inline constexpr Bounds list { 745, 108, 364, 770 };
/** The first preset or playlist row, the distance from one row to the next, and the footer under the rows. */
inline constexpr Bounds playlistList { 745, 108, 356, 736 };
inline constexpr Bounds firstRow { 755, 118, 336, 20 };
inline constexpr int rowStep { 24 };
inline constexpr Bounds footer { 745, 844, 364, 34 };          // derived
inline constexpr Bounds playlistName { 755, 118, 260, 22 };    // derived
inline constexpr Bounds playlistDelete { 1021, 118, 70, 22 };  // derived
inline constexpr Bounds playlistEntries { 755, 150, 336, 20 }; // derived: the first entry row

inline constexpr Bounds info { 1109, 69, 351, 243 };
inline constexpr Bounds macros { 1109, 549, 351, 216 };
inline constexpr Bounds modeBox { 1109, 766, 351, 112 };
inline constexpr Bounds piano { 3, 882, 1453, 86 };
} // namespace canvas::browser

/**
 * The content browser of a source row in canvas px, from the Source 1
 * content open rows of the geometry record in docs/specs/EDITOR_UI.md: a
 * 450 by 31 px header, a 220 px category column, and a 638 px list of 26 px rows.
 * The values with a "derived" comment come from the Equator2 captures of the
 * open browser at 150%.
 */
namespace canvas::contentBrowser
{
inline constexpr int width { 450 };
inline constexpr int headerHeight { 31 };
inline constexpr int categoryWidth { 220 };
inline constexpr int categoryHeight { 462 };
inline constexpr int listHeight { 638 };
inline constexpr int rowHeight { 26 };
inline constexpr int footerHeight { 31 };   // derived
inline constexpr int searchWidth { 158 };   // derived
inline constexpr int tabPadding { 10 };     // derived: the space at each side of a filter tab label
inline constexpr int rowTextInset { 12 };   // derived: the space before the text of a category or item row
inline constexpr float dropDash { 4.0f };   // derived: the dash and gap length of the drop target outline
/** The full height: the header, the list, and the footer. */
inline constexpr int height { headerHeight + listHeight + footerHeight };
} // namespace canvas::contentBrowser

/**
 * The SEABOARD page. The stage is the page area under the top bar. The body keeps the 2:1 shape of the hardware.
 * The playing surface sits inside the body with a 12 px top bezel, a 32 px bottom bezel, and 32 px side bezels. Each
 * octave chevron sits in a side bezel beside the upper ribbon, outside the playing surface. The preset selector box
 * sits 32 px above the body, over the seven centre keywaves, so it has the width of the keywaves under it.
 */
namespace canvas::seaboard
{
inline constexpr Bounds stage { 0, 30, width, 942 };
inline constexpr Bounds body { 98, 177, 1264, 632 };
inline constexpr Bounds surface { 130, 189, 1200, 588 };
inline constexpr Bounds octaveDown { 102, 205, 24, 24 };
inline constexpr Bounds octaveUp { 1334, 205, 24, 24 };
inline constexpr Bounds presets { 562, 121, 336, size::compactControlHeight };
/**
 * The +50 cent strip under the body while Quarter tones is on. It has the body width, so its 25 cells sit between
 * the keywave centres above them and the "+50¢" label sits under the left bezel. The body and the surface keep their
 * bounds.
 */
inline constexpr Bounds quarterTones { 98, 833, 1264, 56 };
/**
 * The Seaboard and Perform switch. The SEABOARD page and the PERFORM view put it at the same place, so one click
 * moves between the instrument and its performance settings. It is the temporary link between the two views.
 */
inline constexpr Bounds viewSwitch { 12, 42, 192, 44 };
/**
 * The Tuning caption and button, 12 px right of the view switch on both views. It ends 12 px before Key on the
 * PERFORM view, so no PERFORM control moves.
 */
inline constexpr Bounds tuningButton { 216, 42, 100, 44 };
/** The key appearance selector at the upper right, clear of the instrument and preset selector. */
inline constexpr Bounds keys { 1257, 42, 192, 44 };
/** Compact tuning occupies the free header space between Perform Scale and Clock. */
inline constexpr Bounds tuningPanel { 640, 42, 246, 52 };
inline constexpr int tuningModeWidth { 130 };
inline constexpr int tuningTonicWidth { 64 };
} // namespace canvas::seaboard

/**
 * The SAVE AS panel in canvas px. The tag column, its header, the groups, the
 * name field, the description, and the buttons come from the Save As rows of
 * the geometry record in docs/specs/EDITOR_UI.md. The rectangles with a
 * "derived" comment have no measured bounds. They use the free space around
 * the measured fields.
 */
namespace canvas::saveAs
{
inline constexpr Bounds page { 0, 30, 1461, 942 }; // derived: the canvas under the top bar
inline constexpr Bounds tagColumn { 0, 68, 493, 810 };
inline constexpr Bounds header { 0, 30, 492, 37 };
/** TYPE, SOURCE, INSTRUMENT, ARTICULATION, and TIMBRE. */
inline constexpr std::array<Bounds, 5> groups { { { 0, 109, 279, 52 },
                                                  { 0, 236, 492, 52 },
                                                  { 0, 363, 492, 100 },
                                                  { 0, 537, 492, 100 },
                                                  { 0, 712, 492, 124 } } };
inline constexpr Bounds nameCaption { 672, 209, 610, 20 };        // derived
inline constexpr Bounds name { 672, 231, 610, 22 };
inline constexpr Bounds target { 672, 259, 610, 16 };             // derived
inline constexpr Bounds warning { 672, 279, 610, 16 };            // derived
inline constexpr Bounds error { 672, 299, 610, 16 };              // derived
inline constexpr Bounds descriptionCaption { 647, 318, 660, 20 }; // derived
inline constexpr Bounds description { 647, 340, 660, 229 };
/** Cancel and the save button, from left to right. */
inline constexpr std::array<Bounds, 2> actions { { { 877, 799, 95, 20 }, { 981, 799, 95, 20 } } };
} // namespace canvas::saveAs

/**
 * The controls of the lower workspace in canvas px. The panel and graph
 * rectangles come from the geometry record in docs/specs/EDITOR_UI.md. The
 * other rectangles put the controls in those panels. A rectangle with an
 * "offset" comment has its x, or its x and y, from the left or top edge of
 * its own panel or row. A "step" is the distance from one repeated item to
 * the next.
 */
namespace canvas::lower
{
/** Equator2 centers the MACROS title in the panel header. */
inline constexpr Bounds macrosTitle { 119, 486, 120, 28 };
inline constexpr Bounds macroReset { 10, 490, 20, 20 };
inline constexpr Bounds macroRename { 251, 488, 72, 24 };
inline constexpr Bounds macroLayout { 330, 490, 20, 20 };
/** Macro 1, Macro 2, Macro 3, Macro X, and Macro Y in the dial layout. */
inline constexpr std::array<Bounds, 5> macroDials { { { 8, 528, 110, 64 },
                                                      { 123, 528, 111, 64 },
                                                      { 239, 528, 110, 64 },
                                                      { 8, 612, 110, 64 },
                                                      { 239, 612, 110, 64 } } };
/**
 * Macro 1, Macro 2, Macro 3, Macro X, and Macro Y in the fader layout. The pad is between Macro X and Macro Y. Four
 * faders share the space left of the measured pad.
 */
inline constexpr std::array<Bounds, 5> macroFaders { { { 5, 530, 41, 140 },
                                                       { 46, 530, 41, 140 },
                                                       { 87, 530, 41, 140 },
                                                       { 128, 530, 41, 140 },
                                                       { 307, 530, 46, 140 } } };
inline constexpr Bounds dialPad { 140, 606, 77, 77 };
inline constexpr Bounds faderPad { 171, 520, 135, 134 };

inline constexpr Bounds modulationTabs { 581, 484, 298, 22 };
inline constexpr Bounds panelsTab { 581, 484, 149, 22 };
inline constexpr Bounds matrixTab { 730, 484, 149, 22 };
inline constexpr Bounds modulationHint { 363, 484, 214, 22 };
inline constexpr Bounds expressionHeader { 357, 508, 745, 26 };
inline constexpr Bounds bankMpe { 363, 511, 64, 20 };
inline constexpr Bounds bankStandard { 427, 511, 84, 20 };
inline constexpr Bounds noteSettings { 1056, 511, 20, 20 };
inline constexpr Bounds expandExpression { 1078, 511, 20, 20 };
inline constexpr Bounds expandedModulation { 4, 508, 1449, 379 };
inline constexpr Bounds expandedExpressionHeader { 4, 508, 1449, 28 };
inline constexpr Bounds expandedBankMpe { 10, 512, 64, 20 };
inline constexpr Bounds expandedBankStandard { 74, 512, 84, 20 };
inline constexpr Bounds expandedNoteSettings { 1405, 512, 20, 20 };
inline constexpr Bounds collapseExpression { 1427, 512, 20, 20 };

/** The STRIKE panel. The other four follow at curveStep. The last panel is lastCurveWidth wide. */
inline constexpr Bounds curvePanel { 361, 534, 144, 153 };
inline constexpr int curveStep { 148 };
inline constexpr int lastCurveWidth { 145 };
inline constexpr Bounds curveGraph { 2, 554, 140, 131 }; // x offset, and the width is less than the panel by 2 x
inline constexpr std::array<int, 5> expandedCurveX { 9, 299, 588, 877, 1165 };
inline constexpr Bounds expandedCurvePanel { 0, 536, 281, 345 }; // x offset
inline constexpr Bounds expandedCurveGraph { 0, 554, 281, 263 }; // x offset
inline constexpr Bounds curveDot { 3, 4, 12, 12 };               // offset
inline constexpr Bounds curveTitle { 16, 1, 52, 18 };            // offset
inline constexpr Bounds curveSquare { 70, 6, 7, 7 };             // offset
inline constexpr int curveSquareStep { 9 };
/** The load and save icons. The x is from the right edge of the panel. */
inline constexpr Bounds curveLoad { 38, 1, 18, 18 };
inline constexpr Bounds curveSave { 19, 1, 18, 18 };

inline constexpr Bounds matrixViewport { 357, 530, 745, 159 };
inline constexpr int matrixCaptionY { 510 };
inline constexpr int matrixCaptionHeight { 16 };
inline constexpr int matrixContentTop { 530 };
/** The draft stays above the scrolling connections. */
inline constexpr Bounds matrixDraft { 357, 534, 745, 24 };
inline constexpr Bounds matrixSearch { 887, 510, 209, 20 };
/** The first connection row in the scroll area. */
inline constexpr Bounds matrixRow { 357, 540, 745, 24 };
inline constexpr int matrixRowStep { 30 };
inline constexpr Bounds matrixSource { 363, 0, 170, 24 };      // y offset
inline constexpr Bounds matrixDestination { 539, 0, 190, 24 }; // y offset
inline constexpr Bounds matrixAmount { 735, 0, 212, 24 };      // y offset
inline constexpr Bounds matrixCurve { 953, 1, 68, 22 };        // y offset
inline constexpr Bounds matrixDelete { 1027, 1, 66, 22 };      // y offset
inline constexpr Bounds addConnection { 363, 1, 180, 22 };     // y offset

inline constexpr Bounds mathTabs { 1107, 486, 350, 22 };
/** MATH 1. MATH 2 to MATH 4 and RANDOM follow at mathTabStep. */
inline constexpr Bounds mathTab { 1107, 486, 70, 22 };
inline constexpr int mathTabStep { 70 };
inline constexpr Bounds mathBody { 1111, 512, 342, 175 };
inline constexpr Bounds mathOperation { 1119, 524, 160, 24 };
/** The Lag amount or the Quantise resolution. */
inline constexpr Bounds mathExtra { 1339, 514, 110, 64 };
inline constexpr Bounds mathKnob { 1115, 600, 110, 64 };
inline constexpr int mathKnobStep { 112 };
/** RANDOM 1. The other rows follow at randomStep. */
inline constexpr Bounds randomRow { 1111, 512, 342, 35 };
inline constexpr int randomStep { 35 };
inline constexpr Bounds randomDot { 1117, 8, 200, 19 };      // y offset
inline constexpr Bounds randomPolarity { 1375, 6, 70, 24 }; // y offset

inline constexpr Bounds envelopeTabs { 4, 695, 724, 22 };
/** AMP ENV. ENV 2 to ENV 5 follow at envelopeTabStep. */
inline constexpr Bounds envelopeTab { 8, 697, 134, 20 };
inline constexpr int envelopeTabStep { 138 };
inline constexpr Bounds expandEnvelopes { 704, 697, 20, 20 };
inline constexpr Bounds envelopeInstance { 4, 717, 724, 170 };
inline constexpr Bounds envelopeMode { 10, 723, 122, 24 };
inline constexpr Bounds envelopeSync { 140, 723, 80, 24 };
inline constexpr Bounds envelopeGraph { 332, 719, 394, 166 };
/** The knob row: A, D, S, R, and Level. Each knob gets a fifth of the width less knobGap. */
inline constexpr Bounds envelopeKnobs { 8, 800, 320, 64 };
/** The first ADS-PR knob row: A, D, S, and R in the first four columns. PO and Width follow at envelopePluckRowStep. */
inline constexpr Bounds envelopePluckKnobs { 8, 754, 320, 64 };
inline constexpr int envelopePluckRowStep { 66 };
inline constexpr int knobGap { 2 };

/** The row of an expanded envelope or LFO group, and its header. */
inline constexpr Bounds expandedRow { 4, 695, 1453, 192 };
inline constexpr Bounds expandedHeader { 4, 695, 1453, 22 };
inline constexpr Bounds envelopesTitle { 12, 695, 200, 22 };
inline constexpr Bounds collapseEnvelopes { 1435, 697, 20, 20 };
/** The five panels of an expanded envelope or LFO row. */
inline constexpr std::array<Bounds, 5> expandedPanels { { { 5, 719, 286, 166 },
                                                          { 296, 719, 287, 166 },
                                                          { 587, 719, 286, 166 },
                                                          { 877, 719, 287, 166 },
                                                          { 1168, 719, 287, 166 } } };
inline constexpr Bounds expandedDot { 4, 721, 92, 20 };            // x offset
inline constexpr Bounds expandedEnvelopeMode { 98, 721, 104, 24 }; // x offset
inline constexpr Bounds expandedEnvelopeSync { 206, 721, 76, 24 }; // x offset
inline constexpr Bounds expandedEnvelopeGraph { 2, 747, 148, 134 }; // x offset
/** The knob grid in the first row: three or four columns. The second row follows at expandedKnobRowStep. */
inline constexpr Bounds expandedEnvelopeKnobs { 154, 749, 132, 56 }; // x offset
inline constexpr int expandedKnobRowStep { 66 };

inline constexpr Bounds lfoTabs { 732, 695, 725, 22 };
/** LFO 1. The other LFO and Multi-mod tabs follow at lfoTabStep. */
inline constexpr Bounds lfoTab { 736, 697, 95, 20 };
inline constexpr int lfoTabStep { 99 };
inline constexpr Bounds expandLfos { 1433, 697, 20, 20 };
inline constexpr Bounds lfosAllTab { 4, 695, 452, 22 };
inline constexpr Bounds multiModTab1 { 456, 695, 489, 22 };
inline constexpr Bounds multiModTab2 { 945, 695, 491, 22 };
inline constexpr Bounds collapseLfos { 1437, 695, 20, 20 };
inline constexpr Bounds lfoInstance { 732, 717, 725, 170 };
inline constexpr Bounds lfoWave { 738, 723, 128, 24 };
inline constexpr Bounds lfoSync { 872, 723, 80, 24 };
inline constexpr Bounds lfoTrigger { 956, 723, 100, 24 };
inline constexpr Bounds lfoPolarity { 738, 756, 96, 24 };
/** Fade. Freq and Level follow at lfoKnobStep. */
inline constexpr Bounds lfoKnob { 736, 800, 100, 64 };
inline constexpr int lfoKnobStep { 104 };
inline constexpr Bounds lfoWaveform { 1059, 728, 384, 148 };
inline constexpr Bounds expandedLfoWave { 4, 745, 278, 24 };     // x offset
inline constexpr Bounds expandedLfoSync { 4, 773, 90, 24 };      // x offset
inline constexpr Bounds expandedLfoTrigger { 100, 773, 110, 24 }; // x offset
inline constexpr Bounds expandedLfoPolarity { 4, 799, 128, 24 }; // x offset
/** Fade, Freq, and Level share the width in three columns. */
inline constexpr Bounds expandedLfoKnobs { 4, 827, 278, 56 }; // x offset

inline constexpr Bounds multiModControls { 732, 717, 362, 170 };
inline constexpr Bounds multiModGraphArea { 1095, 717, 362, 170 };
inline constexpr Bounds multiModMode { 738, 723, 140, 24 };
inline constexpr Bounds multiModSync { 884, 723, 80, 24 };
inline constexpr Bounds multiModTrigger { 968, 723, 100, 24 };
inline constexpr Bounds multiModRelease { 738, 753, 100, 24 };
inline constexpr Bounds multiModPolarity { 846, 753, 96, 24 };
inline constexpr Bounds multiModLoad { 1036, 753, 24, 24 };
inline constexpr Bounds multiModSave { 1064, 753, 24, 24 };
inline constexpr Bounds multiModFreq { 736, 800, 100, 64 };
inline constexpr Bounds multiModLevel { 840, 800, 100, 64 };
inline constexpr Bounds multiModGraph { 1097, 719, 358, 166 };
inline constexpr Bounds expandedMultiModControls { 4, 717, 404, 170 };
inline constexpr Bounds expandedMultiModGraphArea { 410, 717, 1047, 170 };
inline constexpr Bounds expandedMultiModMode { 8, 723, 196, 24 };
inline constexpr Bounds expandedMultiModLoad { 350, 723, 24, 24 };
inline constexpr Bounds expandedMultiModSave { 378, 723, 24, 24 };
inline constexpr Bounds expandedMultiModSync { 8, 753, 80, 24 };
inline constexpr Bounds expandedMultiModTrigger { 96, 753, 100, 24 };
inline constexpr Bounds expandedMultiModRelease { 204, 753, 100, 24 };
inline constexpr Bounds expandedMultiModPolarity { 8, 783, 112, 24 };
inline constexpr Bounds expandedMultiModFreq { 8, 814, 100, 64 };
inline constexpr Bounds expandedMultiModLevel { 112, 814, 100, 64 };
inline constexpr Bounds expandedMultiModGraph { 412, 719, 1043, 166 };

inline constexpr Bounds voiceMode { 14, 899, 110, 40 };
inline constexpr Bounds slideMode { 132, 899, 116, 40 };

inline constexpr Bounds keytrackingTitle { 261, 894, 104, 16 };
inline constexpr Bounds keytrackingDot { 261, 914, 12, 12 };
/** Curve 1. Curves 2 to 4 follow at keytrackingSquareStep. */
inline constexpr Bounds keytrackingSquare { 279, 916, 8, 8 };
inline constexpr int keytrackingSquareStep { 10 };
inline constexpr Bounds keytrackingMode { 261, 936, 104, 24 };
/** The shared note axis: the curve row over the piano. */
inline constexpr Bounds keytrackingStrip { 369, 896, 1079, 67 };
inline constexpr Bounds keytrackingCurve { 376, 896, 1065, 22 };
inline constexpr Bounds keytrackingPiano { 376, 918, 1065, 45 };

inline constexpr Bounds noteCard { 739, 492, 340, 247 };
inline constexpr Bounds noteTitle { 759, 512, 240, 20 };
inline constexpr Bounds noteModes { 759, 536, 300, 28 };
inline constexpr Bounds noteMpe { 771, 540, 138, 20 };
inline constexpr Bounds noteStandard { 909, 540, 138, 20 };
inline constexpr Bounds noteChannels { 759, 566, 300, 60 };
inline constexpr Bounds noteBends { 759, 626, 300, 60 };
/** GLOBAL CHANNEL and its selector. The other three settings follow at noteSettingStep. */
inline constexpr Bounds noteLabel { 771, 568, 214, 22 };
inline constexpr Bounds noteSelector { 993, 567, 49, 24 };
inline constexpr int noteSettingStep { 30 };
inline constexpr Bounds noteActions { 1027, 508, 28, 28 };
inline constexpr Bounds noteClose { 1031, 512, 20, 20 };
} // namespace canvas::lower

/**
 * The modulation pop-up in canvas px, from the modulation pop-up rows of the
 * geometry record in docs/specs/EDITOR_UI.md. The card has a fixed x and
 * width. Its height follows the rows up to maxCardHeight, and it stays centred
 * on the canvas, so each new connection row makes the card grow up and down.
 * Then the rows scroll. A rectangle with
 * an "offset" comment has its x and y from the top-left corner of the card or
 * of its row.
 */
namespace canvas::modulation
{
inline constexpr int cardX { 329 };
inline constexpr int cardWidth { 800 };
inline constexpr Bounds title { 12, 0, 700, 28 }; // offset from the card
inline constexpr Bounds close { 776, 4, 20, 20 }; // offset from the card
/** The column header under the title row. */
inline constexpr int headerTop { 30 };
inline constexpr int headerHeight { 26 };
/** The first connection row. The next rows follow at rowHeight. The add row follows the last connection row. */
inline constexpr int rowsTop { 56 };
inline constexpr int rowHeight { 36 };
inline constexpr int addRowHeight { 30 };
inline constexpr Bounds source { 4, 7, 229, 22 };        // offset from a connection row
inline constexpr Bounds destination { 241, 7, 238, 22 }; // offset from a connection row
inline constexpr Bounds amount { 487, 9, 175, 18 };      // offset from a connection row
inline constexpr Bounds remove { 714, 8, 72, 20 };       // offset from a connection row
inline constexpr Bounds addSource { 4, 5, 229, 22 };     // offset from the add row
inline constexpr Bounds add { 241, 6, 160, 20 };         // offset from the add row
/** The source mode: the transfer function column replaces the SOURCE column. */
inline constexpr Bounds transferPreview { 4, 7, 30, 22 };  // offset from a connection row
inline constexpr Bounds transferEdit { 38, 7, 195, 22 };   // offset from a connection row
inline constexpr Bounds addDestination { 241, 5, 238, 22 }; // offset from the add row
inline constexpr Bounds addInAmount { 487, 6, 175, 20 };    // ADD NEW CONNECTION, offset from the add row
/** The transfer function editor under the add row. */
inline constexpr int curveEditorHeight { 180 };
/**
 * The largest card height. The connection rows scroll in the height that the
 * title, the column header, the add row, and an open transfer function editor
 * leave. This height shows four rows with the editor open.
 */
inline constexpr int maxCardHeight { rowsTop + 4 * rowHeight + addRowHeight + curveEditorHeight };
inline constexpr Bounds curveCaption { 12, 6, 480, 18 };  // offset from the editor
inline constexpr Bounds curveExport { 500, 4, 20, 20 };   // Export curve, offset from the editor
inline constexpr Bounds curveImport { 528, 4, 20, 20 };   // Import curve, offset from the editor
inline constexpr Bounds curveReset { 556, 4, 112, 20 };   // Reset curve, offset from the editor
inline constexpr Bounds curveCopy { 676, 4, 112, 20 };    // Copy curve, offset from the editor
inline constexpr Bounds curveGraph { 12, 28, 776, 144 };  // offset from the editor
} // namespace canvas::modulation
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
