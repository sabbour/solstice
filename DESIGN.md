# Solstice Design System

## Visual authority

Solstice uses a native Windows JUCE interface in the GRAB studio control-room grammar. GRAB is a visual reference. Do not copy its source, fonts, art, or proprietary assets.

The interface supports operation, not presentation. Dense synth controls must stay scanable, predictable, keyboard accessible, and stable during rapid editing.

The `SEABOARD` page is the one exception. It shows the instrument as a physical object, so the player sees each touch land on the dark rubber of the hardware. No other page uses the Seaboard tokens.

## Tokens

The shared editor uses slate surfaces with a slight violet tint. Raised controls catch more light than the panels. Warm white text and pale lavender labels contrast with the recessed graphs. The five gesture colors keep their meanings.

| Role | Value |
| --- | --- |
| Chrome | `#22232e` |
| Window | `#292a36` |
| Display | `#1d1e29` |
| Panel | `#323341` |
| Control well | `#252632` |
| Raised control | `#404052` |
| Active track | `#58576d` |
| Primary ink | `#f9f1ee` |
| Secondary ink | `#d7d0d9` |
| Caption | `#b5afc1` |
| Scrim | `#22232e` at 80% opacity |
| Inactive panel | `#191920` (panel under 50% black) |
| Inactive panel veil | 40% black over the surface and controls, except the power switch; active ink stays at 100%, inactive ink at 60% |
| Hairline | `#474759` |
| Strike | `#f0302f` |
| Glide | `#ff9a1f` |
| Slide | `#a8dc3c` |
| Press | `#27cbdd` |
| Lift | `#7b6dff` |
| Source, analyzer and filter traces | `#aa8aff` |
| Envelope traces | `#ff7378` |
| LFO traces | `#ff9659` |
| Seaboard body | `#29292a` |
| Keywave shadow | `#161617` |
| Keywave crest | `#303031` |
| Keywave highlight | `#38383a` |
| Seaboard shadow | Black at 25% opacity |

## Typography

Use one family across every mock and screen: **Red Hat Display**. Solstice embeds Red Hat Display from `assets/fonts/RedHatDisplay` under the SIL Open Font License 1.1. If the face is unavailable while you compose a mock, use `Segoe UI` as a temporary fallback and label the mock unapproved.

| Role | Size | Weight | Color | Use |
| --- | ---: | ---: | --- | --- |
| Wordmark | 18 px | 700 | `#f2f2ef` | `SOLSTICE` in the top bar |
| Page name | 11.5 px | 400 | `#f2f2ef` | Current page in the top bar |
| Page title | 22 px | 600 | `#f2f2ef` | Screen and modal title |
| Page subtitle | 12 px | 400 | `#b8b8b4` | One line under the page title |
| Section title | 10.5 px | 600 | `#f2f2ef` | Tile headers and groups |
| Item title | 12.5 px | 500 | `#f2f2ef` | List row titles |
| Control label | 11 px | 500 | `#b8b8b4` | Parameter names |
| Control value | 12 px | 500 | `#f2f2ef` | Numeric and enum values |
| Detail | 10.5 px | 400 | `#b8b8b4` | Paths, row status, and notes |
| Caption | 10 px | 400 | `#8c8c88` | Units and hints |
| Status | 10 px | 600 | token-specific | Badges and readiness text |
| Button | 11.5 px | 500 | token-specific | Action button labels |
| Compact button | 10 px | 500 | token-specific | Button labels inside rows and banners |

Use uppercase only for the wordmark, section titles, compact navigation labels, and fixed technical badges. Track the top bar wordmark at 0.5 em and section titles at 0.22 em. Do not track other text. Do not add a second display face.

## Brand

The Solstice mark is a half sun on the horizon. A short open path above the sun carries a dot at its highest point. The dot is the solstice, the day when the sun reaches its highest point. The path stops well above the horizon, so the mark does not close into a dome. The sun and the dot use Glide `#ff9a1f`. The path and the horizon use primary ink `#f2f2ef` on a dark surface and window `#131315` on a light surface. The mark must not look like ROLI or Equator branding.

`assets/solstice-app-icon.svg` is the source of the app icon. It puts the mark on a window `#131315` tile with 224 px corners on a 1024 px grid. The build renders this SVG into `solstice.ico` at 16, 24, 32, 48, 64, and 256 px with `tools/app-icon` and links the icon into `Solstice.exe`. Windows shows it in Explorer, the title bar, and the taskbar. Edit the SVG, not the generated icon. At 16 px, the dot, the sun, and the horizon stay separate shapes, and the path becomes a faint halo.

`assets/solstice-wordmark.svg` is the lockup for the README and the release pages. It puts the mark to the left of `SOLSTICE` in Red Hat Display Bold with 0.2 em tracking, and the horizon sits on the text baseline. The letters are outlines, so the file needs no installed font.

The top bar draws `SOLSTICE` as live text with the wordmark type role. It keeps 0.5 em tracking because small capitals need more space between letters than the large lockup. On the editor canvas, the mark stands before the letters at the 16 px icon size, and its horizon sits on the text baseline, as in the lockup. The top bar draws the mark from `assets/solstice-app-icon.svg` and gives the tile color to the chrome surface, so only the mark shows. The flow top bar of the component gallery keeps the letters alone.

`assets/about/solstice-about-banner.svg` is the banner of the About Solstice window. It tells the solstice story at banner size: a low Glide sun on a long primary-ink horizon, light bands and sun paths around the sun, and the solstice dot at the top of the highest path. The `SOLSTICE` letters are the wordmark outlines. The banner uses only the token colors and draws in JUCE as a `Drawable`.

## Semantic colors

| State | Color |
| --- | --- |
| Success | `#46cb75` |
| Warning | `#f7b84c` |
| Error | `#f0302f` |
| Information and focus | `#27cbdd` |
| Selected surface | `#2c2c31` |
| Disabled text | `#8c8c88` |

Use the 5D dimension hues only for their named MPE dimensions in synth, modulation, and graph contexts. Use the semantic colors for status. They are separate from the dimension hues; never use a blue-only selection system.

A 5D curve draws its trace and nodes in the dimension hue. The dimension name is above the curve in the same hue. A disabled curve uses the disabled colors and keeps its name.

The keytracking piano draws the gestures of each sounding note on its key. Each dimension has its hue and its own shape, so color is not the only cue. Press is a fill from the bottom of the key. Strike is a bar at the top. Its width shows the velocity. Glide is a line from the key centre to the bent pitch, with a tick at its end. Slide is a diamond at its height on the key. After release, the key shows only Lift as an up arrow for 200 ms. Two notes on one key split the key into lanes.

The `SEABOARD` page shows the Seaboard Block as one object on the page. The `window` color fills the page area under the top bar, as on the other pages, so the page has no light background. The page has no text, panel, or card. One compact preset selector box sits 32 px above the body, centred over the seven centre keywaves. It has no label line, so the stage stays clear. The body is a dark rounded rectangle with a 20 px radius and the 2:1 shape of the hardware. One soft `seaboardShadow` falls 24 px below it with a 48 px blur.

The [body artwork](assets/seaboard/README.md) shows the hardware from the front. The rubber of the body and the two smooth glide ribbons has the `seaboardBody` color. A soft `keywaveHighlight` band runs along the top edge, the left edge falls into shadow, and the right edge takes the light. The playing surface has 25 keywaves with the centres of the 25 equal hit cells. Ten sharp ridges rise over the upper half of the field in groups of two and three. Each ridge is lit in `keywaveCrest` with a `keywaveHighlight` top, and a crisp 4 px `secondaryInk` light line runs down its centre. A `keywaveShadow` strip falls at the left side of each ridge. Under the curved shoulder of the ridge, the strip bends right and continues as the groove of the sharp keywave, between the wider lit crests of the natural keywaves. Each light and each shadow fades smoothly at its edges, with no hard line. JUCE `Drawable` has no blur, so each soft shape is a stack of round strokes whose opacity follows a smooth curve. The two subtle `secondaryInk` chevrons in the side bezels change the octave.

The gesture marks keep the dimension hues and use other shapes than the piano marks. Each mark is soft and dreamy, and each change fades out. Press is a soft circle that grows with pressure up to 72 px. It is faint at its centre, brightest just inside its edge, and clear at the edge. Slide is a light with a vertical trail that fades out toward the bottom of the field. Glide is a line on both ribbons from the original note to a tick at the current pitch. Strike is a red bloom that opens out from the touch and fades out over 700 ms, brighter for a harder strike. Lift is a violet ripple that grows from the Press circle and fades out over 900 ms, larger for a faster release, while the Press circle and the light dissolve. Each mark has a soft glow in its hue, from half opacity at its edge to zero at twice its radius. Each ring, line, and tick draws over a `chrome` underlay 2 px wider, so the hue keeps its contrast on a crest. With reduced motion, nothing animates: a fixed Strike bar and a fixed Lift ring replace the bloom and the ripple. The selected note shows as a `focus` dot in the lower ribbon only while the surface has keyboard focus.

### Seaboard key contrast

The `Keys` selector at the upper right offers `Dark` and `Contrast`.
Dark keeps the original rubber artwork.
Contrast uses `keywaveContrastCrest` on the same curved strokes that light the natural keywaves in Dark.
The dark ridge shoulders blend into the wider natural crests below them.
The original highlights, valley shadows, and fades into both glide ribbons keep the rubber continuous.
The straight touch cell boundaries stay invisible.
The selector uses the same compact segmented control as View.

Contrast uses `primaryInk` for tuning labels on the crests and in the grooves.
Pressure circles keep their soft fill and add a Press ring over a wider `chrome` stroke.
The keyboard focus ring also has a `chrome` underlay.
These outlines remain visible as the player crosses a crest.

## Shape and spacing

Sizes are 1x logical pixels. The mocks show the 1x window at a 1.5x scale. `src/ui/theme/Tokens.h` holds every value in this document as constexpr data. UI code reads only those tokens.

- Tile radius: 4 px
- Control radius: 3 px
- Inset radius: 4 px
- Hairline border: 1 px
- Gutter: 12 px
- Tile padding: 16 px horizontal and 12 px vertical
- Row padding: 14 px horizontal and 12 px vertical
- Control height: 32 px
- Compact control height: 24 px
- Dense row height: 32 px
- Status dot: 8 px
- Top bar: 40 px
- Status bar: 28 px
- Page content: 832 px maximum width, 44 px top padding, 24 px minimum side margin
- Focus ring: 2 px with a 2 px offset
- Knob: 44 px diameter, 32 px compact diameter
- Slider track and knob arc: 4 px
- Slider thumb: 12 px diameter
- Knob pointer: 2 px
- Switch: 36 px by 20 px
- Checkbox: 16 px
- Vertical slider: 96 px track, 64 px compact track
- Tooltip: 240 px maximum width
- Graph: 112 px display well, 2 px trace
- Graph node: 8 px diameter, 12 px slider thumb diameter when selected, 12 px hit radius
- Routing cell: 24 px, 18 px compact
- X/Y pad: 128 px square, 88 px compact
- Piano white key: 64 px high, 40 px compact
- Seaboard Block: 1264 by 632 px body with a 20 px radius, 32 px side bezels, a 12 px top bezel, and a 32 px bottom bezel. 56 px glide ribbons and 48 px keywaves. Sharp ridges cover the upper half of the keywave field. 4 px light lines. 24 px chevron buttons. 12 px Slide light, 72 px largest Press circle, 48 px Strike bloom, 64 px largest Lift ripple. 48 px shadow blur with a 24 px offset
- Cover art well: 128 px square
- Icon: 16 px, 12 px compact
- Control column: 96 px minimum width of an effect slot. A generated stepper adds one control height.
- Instance tab: 96 px maximum width for one segment of an instance selector
- Split panel: 640 px minimum content width for a graph beside its controls. A narrower composite puts the graph under the controls.
- Curve thumbnail: 48 px wide, compact control height
- Analyzer: the SYNTH center panel, with a 140 px `WAVEFORM` graph over a 142 px `SPECTRUM` graph
- Modal panel: 720 px maximum width. The scrim covers the window behind it.

### Editor canvas

The [Equator2 replica](docs/design/equator2-replica.md#scale-one-fixed-editor-canvas) gives the editor one fixed canvas. The [geometry table](docs/specs/EDITOR_UI.md#equator2-geometry) owns the reference bounds. The shell scales the canvas, its single top bar row, and its overlays together. A smaller window keeps the same composition.

The editor gets its own density tokens in `Tokens.h`. The form and workflow tokens stay the same. These editor values fill the reference bands without the padding of the generic forms:

| Editor role | Current source token | Replica value |
| --- | --- | --- |
| Gap between large panels | `gutter`: 12 px | 4 px |
| Gap between adjacent source rows | `gutter`: 12 px | 1 px |
| Panel padding | `tilePaddingX` / `tilePaddingY`: 16 / 12 px | 4 / 4 px |
| Control row padding | `rowPaddingX` / `rowPaddingY`: 14 / 12 px | 4 / 2 px |
| Top bar | `topBarHeight`: 40 px | 30 px |
| Button, selector, or stepper height | `controlHeight` / `compactControlHeight`: 32 / 24 px | 22 / 20 px |
| Knob diameter | `knobDiameter` / `compactKnobDiameter`: 44 / 32 px | 46 / 32 px |
| X/Y pad track | `xyPad`: 128 px | 77 px |

The top bar keeps the 24 px compact controls on its 30 px row. Its tabs show the `synth`, `routing`, and `effects` icons before their labels. The `SEABOARD` tab starts the center group and shows the `seaboard` keywave icon before its label. Its icon buttons use the 16 px icons from `assets/icons`. The dialogs that the top bar opens use the `dialogWidth` token of 480 px, and About Solstice uses the measured 480 × 340 px card.

The values come from the Equator2 window at 100% zoom on the 1461 × 972 canvas. Source knobs are 46 px, compact knobs and dials 32 px, selectors 22 px, and header buttons 20 px. Lower workspace panels sit 3 to 4 px apart and keep a 4 px inset. Source rows sit 1 px apart. Control row padding is a Solstice target. Keep the type ladder, focus ring, contrast, and accessible names readable at the 68% scale floor that a small display can reach.

## Value control states

Each value primitive draws its states from the same rules:

| State | Knob body | Field | Value fill | Text |
| --- | --- | --- | --- | --- |
| Normal | Raised control | Control well | Secondary ink | Primary ink |
| Hover and active | Active track | Raised control | Primary ink | Primary ink |
| Disabled | Control well | Window | Active track | Disabled text |
| Read-only | Control well | Control well | Caption | Secondary ink |
| Invalid | Error outline | Error outline | Error | Error text under the control |
| Busy | Control well | Control well | Caption | Information dot before the label |
| Compact | Compact knob | Compact height | Same as normal | No error line |

A bipolar value fills from zero. Other values fill from the minimum. `AppShell` draws the focus ring. A knob and a switch get a round ring.

## Native control rule

Use native JUCE `Component` objects for every interactive control. Use SVG only for fixed icons and static illustration. Sliders, knobs, menus, piano keys, graphs, buttons, fields, crop handles, and file selectors stay native for hit testing, focus, accessibility, automation IDs, and test hooks.

## Primitive controls

The shared primitive library contains:

- Rotary and horizontal/vertical linear controls
- Toggle, checkbox, segmented selector, combo box
- Numeric editor, stepper, text field, tag input, search field
- File selector, path field, icon button, action button
- Status badge, validation message, tooltip
- Section tile, list row, tab button, progress bar
- Reusable curve, envelope, LFO, routing, and spectrum graph bases

Every primitive receives a typed view model and exposes:

- stable schema or automation ID;
- visible label and accessible name;
- value, unit, range, options, and reset behavior;
- preview, commit, cancel, and reset actions;
- hover, focus, active, selected, disabled, read-only, invalid, empty, busy, and compact states.

## Domain composites

Compose primitives into these domain controls:

- `SourceCard`
- `SourcePanel`
- `FilterCard`
- `EnvelopeEditor`
- `LfoEditor`
- `ModulationEditor`
- `EffectChain`
- `MacroPad`
- `GlobalSettings`
- `PianoKeytracking`
- `SeaboardSurface`
- `SeaboardPage`
- `PresetList`
- `SoundpackLibrary`
- `InstallTarget`

A composite owns layout and grouping. It does not open files, call a plugin, patch binaries, or install a Soundpack.

## Screen grammar

- `ONBOARDING`: verify EXE and VST3 state, patch as one explicit transaction, confirm preset and Soundpack folders, continue only when ready.
- `SYNTH`: six compact source rows around one center panel, as in the [SYNTH mock](.impeccable/mocks/01-synth.png). Sources 1 to 3 sit at the left, and Sources 4 to 6 mirror them at the right. Each row has a header with power, type, content, the content arrows, the number badge, `M`, and `S`, and one line of sound controls around the source waveform. The center shows the expanded source of the selected row: the Wavetable, `FM`, `RING MOD`, and local filter groups, the Noise group, or the read-only Sampler and Granular group. With no selected row, the center shows the `WAVEFORM` and `SPECTRUM` analyzer. A content selector in the row replaces the permanent wavetable slot list. `FILTER 1` and `FILTER 2` run under the three columns. The lower workspace holds the macros, math, modulation, envelopes, LFOs, and full-width piano keytracking.
- `ROUTING`: the same six source rows and center column as `SYNTH`, as in the [ROUTING mock](.impeccable/mocks/02-routing.png). Each row keeps the source header on one line with a read-only number badge and replaces the sound controls with the `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry` send knobs. The center shows the four `FILTER CONFIGURATION` diagram tiles above the `RING MOD` sends. `FILTER 1`, `OUTPUTS (VCAS)`, and `FILTER 2` run under the three columns. The sends of a source or filter that is off use the disabled state. In `SERIAL`, the sends to `Filter 2` also use the disabled state. Filter sends have a bright arc, and FX and dry sends have a grey arc. A dashed ring marks a send with a modulation connection.
- `EFFECTS`: FX 1, FX 2, dry input, 12 effect slots, and the selected effect inspector. The type panel opens beside the slot header. It switches sides near the right edge and stays inside the visible canvas.
- `SEABOARD`: one centered Seaboard Block on the dark page under the top bar, as in the [Seaboard Block mock](.impeccable/mocks/seaboard-block.png). The block has 25 keywaves, 10 sharp ridges, two glide ribbons, two octave chevrons, and the live gesture marks. The preset selector above the body loads a preset and keeps the page open. The page has no other control, text, panel, or lower workspace.
- `GLOBAL`: a modal panel over the current page. It holds tempo, tuning, level, voice mode, FX modulation, slide mode, portamento, and sync.
- `INSTALL`: multi-pack library, pack metadata, cover art, preset selection, package preview, validation, target, collision policy, and Install Selected.

## Motion

Motion remains short and functional. Use it for focus, press feedback, dialog entry, validation appearance, and progress. Do not animate persistent parameter values on the audio thread. Respect the Windows reduced-motion setting.

## Accessibility

- Every control has a keyboard operation and visible focus.
- The five MPE dimensions use names and labels, not color alone.
- Dialog focus returns to the opening control.
- Custom XY, graph, crop, and piano controls provide keyboard equivalents and announced state.
- Status and error text remains readable at the smallest editor scale.

## Impeccable references

Use [the mock gallery](.impeccable/mocks/README.md) for visual previews and text contracts. Use [`manifest.json`](.impeccable/mocks/manifest.json) for machine-readable mock goals, regions, states, and issue ownership. Do not infer state or component behavior from the PNG alone.

The screen mocks define composition. The component sheets define control families and interaction states. Both inherit the tokens in this document.

## Component gallery

A non-production `solstice-component-gallery` target renders production components with deterministic fixtures. Editor snapshots use the full canvas and a 75% scale. Workflow snapshots keep their width fixtures. The gallery covers native states, focus order, keyboard actions, and pixel snapshots. It links no VST3 host, patch helper, or installer service.
