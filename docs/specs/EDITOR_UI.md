# Editor interface

You can use the same layout and gestures in Solstice that you use to shape a sound in Equator2. The controls stay in familiar places as you move between sound sources, routing, effects, and the preset browser.

## Background

Equator2 2.5.1 defines the screens, section order, control order, labels, value text, units, and interactions. [DESIGN.md](../../DESIGN.md) defines the Solstice palette, typography, icons, and control states. Solstice ships no ROLI art. The Equator2 captures stay local.

[Field values](FIELD_VALUES.md) defines value text, units, ranges, and choice lists. The [control matrix](CONTROL_MATRIX.md) lists the stored fields. A control uses its Equator2 label, not the name of its stored field. This spec defines editor layout and gestures. [Preset editing](PRESET_EDITING.md) and the [preset library](PRESET_LIBRARY.md) define file ownership, format support, and save rules.

## Behavior

### Editor canvas

The editor shows one fixed canvas with the top bar, active page, lower workspace, and open overlay. Resize scales the whole canvas. The top bar stays on one row. The panels keep their positions and sizes relative to each other. The page has no scrollbars. A list can scroll inside its own panel.

At the smallest window size, all editor controls remain visible. Pointer and keyboard actions work at each scale. Closing an overlay returns focus to the control that opened it.

### Top bar

`ONBOARDING` opens on first launch for [setup and patching](ONBOARDING.md). After setup, the same top bar stays above each editor page and the preset browser. Its reference controls are in this order from left to right:

| Label or icon | Type | Action |
| --- | --- | --- |
| Solstice wordmark | Button | Open `About Solstice`. This takes the place of the ROLI logo. |
| `SYNTH`, `ROUTING`, `EFFECTS` | Icon tabs | Click to change the top panel. The active tab has a selected state. |
| `GLOBAL` | Button | Open `GLOBAL PRESET SETTINGS` over the current view. |
| `<`, `>` | Buttons | Load the previous or next preset in the filtered list or active playlist. Ask before leaving an edited preset. |
| Preset type icon and preset name | Button | Open the preset browser. All three editor tabs show as unselected while the browser is open. |
| `SAVE` | Button | Save changes to the current editable file. The button appears when the preset has edits and supports Save. |
| `SAVE AS` | Button | Open the form for a name, description, and tags. |
| `NEW` | Button | Start a preset from a blank preset or a template. |
| Undo arrow, redo arrow | Buttons | Undo or redo a preset edit. Undo becomes available after an edit. Redo becomes available after an undo. |
| Waveform icon | Toggle | Replace the expanded source in the `SYNTH` center panel with the waveform and spectrum analyzer. |
| `MASTER` | Knob | Set the app output level. Solstice stores this setting outside the preset. |
| Diamond icon | Button | Send a MIDI reset to stop held notes. |
| Menu icon | Button | Open app commands for audio and MIDI settings, the manual, support, and animation. Solstice also keeps an `Open` command for a file outside the library. |

The preset name gains a trailing `*` after a preset edit. Playback, live macro moves, and a change to `MASTER` do not add the marker. Solstice keeps its `INSTALL` entry and the VST3 status and recovery action separate from the reference controls.

The top bar opens four related surfaces. Their control groups are in this order:

| Surface | Controls in order | Types and actions |
| --- | --- | --- |
| `About Solstice` | Banner, `Close`, version, build, credits and `Licenses`, feedback and `GitHub Issues`, trademark note | The banner shows the wordmark. The text lines are read-only. The two links open in the browser. `Close` and Esc close the window and return focus to the wordmark. |
| App menu | `Open…`, `Audio and MIDI Settings…`, `Animation`, `Manual`, `Support` | The first two items open a file chooser and the settings modal. `Animation` toggles interface motion. `Manual` and `Support` open in the browser. |
| Audio and MIDI settings | `AUDIO OUTPUT`: driver, device, sample rate, buffer size, `Play Test Tone`, meter. `MIDI INPUTS`: checkbox and `MPE` or `Standard` badge for each input. Then `Reset to Defaults` and `Done`. | Select the output settings and play a tone to see its level. Use the checkboxes to enable inputs. A dot shows incoming notes. `Done` closes the modal. |
| New preset | `Blank preset`, `TEMPLATES`, unsaved note, `Cancel`, `Create` | `Blank preset` is selected first and uses `init MPE`. A template row shows its type. `Create` asks before it replaces unsaved edits. `Cancel` keeps the current preset. |

The app menu opens under its icon without a scrim. The settings and New preset modals stay over the active page.

`About Solstice` is a modal panel over the active page. It tells the user which build runs, which licenses apply, and where to send feedback. Its accessible name is `About Solstice`. The banner at the top is [`assets/about/solstice-about-banner.svg`](../../assets/about/README.md). It carries the `SOLSTICE` wordmark, so the panel has no separate title. `Close` is an icon button in the top-right corner of the banner. Under the banner, the panel shows these lines in this order, centered:

| Line | Text | Link |
| --- | --- | --- |
| Version | `Version <version>` | — |
| Build | `Build <commit>` | — |
| Credits | `Created with JUCE. Solstice is MIT licensed. Licenses` | `Licenses` opens `https://github.com/sabbour/solstice/blob/<commit>/THIRD_PARTY_NOTICES.md`. |
| Feedback | `Send feedback or report a problem in GitHub Issues.` | `GitHub Issues` opens `https://github.com/sabbour/solstice/issues`. |
| Trademarks | `ROLI, Equator2, and Studio Player are trademarks of their owners. Solstice is not affiliated with ROLI.` | — |

`<version>` is the full version from `SolsticeVersion.h`, for example `0.1.0-alpha.4`. `<commit>` is the seven-character Git commit of the build, for example `54fb69e`. The notices link uses the same commit, so it shows the notices that apply to this build. If the build has no Git commit, the panel hides the build line and the notices link uses `main`. The [mock](../../.impeccable/mocks/README.md#about) shows the text styles.

Solstice edits files for ROLI apps, but it is not a ROLI product. The trademark line tells the user this.

### Gestures and feedback

Controls accept the following gestures throughout the editor. Value text uses [Field values](FIELD_VALUES.md#value-model). A control gives its accessible name, value, and state.

| Control | Pointer | Keyboard |
| --- | --- | --- |
| Knob | Click to grab without changing the value. Drag vertically to change it. The value replaces the label during hover or drag. Turn the wheel for small steps. Right-click a modulation target to open its connections. | Use the arrow keys to step the value. Use the keyboard context-menu action to open the same connections. |
| Toggle, button, or tab | Click to change state, do the action, or show the page. | Press Space or Enter to activate. Use Left and Right to move between the top-bar tabs. |
| Selector | Click to open the choices. Click a choice to select it. | Press Up or Down to step through the choices without opening the menu. Stop at the first and last choices. |
| Graph or X/Y pad | Drag a point or handle to change its value. | Focus a point or handle and use the arrow keys to move it. |
| Text field or scrollable list | Click a field to type. Turn the wheel to scroll a list. Click a preset row once to load it. | Use Tab and Shift+Tab to move focus. Use the arrow keys to move through lists. |

Double-click on an editable Solstice knob resets the value. A focus ring shows the control that gets the next action. A powered-off module stays visible and dim. The controls of a powered-off source still accept edits that the preset supports.

The editor distinguishes a dimmed module from a disabled, read-only, or invalid control. If a field has a stored value and no display transform, Solstice identifies the value as stored. If a field is absent from the preset, the editor does not show a substitute value. [Tooltips and context help](HELP.md) explains the state and the control.

### Equator2 interaction record

The table records actions on Equator2 2.5.1. The [gesture rules](#gestures-and-feedback) describe Solstice behavior. They do not supply missing observations. No preset was saved.

`Not recorded` means that the action did not give an observable result or that the session did not reach it. For every control in the table, hover and drag cursor shape, hover and press visuals, and the mouse wheel step are not recorded. The pointer mark in the capture belongs to the tool. Drag direction, full-range travel, fine modifier and ratio, and the placement and hiding of drag values are also not recorded.

For every control in the table, double-click, Ctrl+click, Alt+click, keyboard focus and arrow steps, and right-click menu items are not recorded. The rows call out the selection and drag results that need separate evidence.

| Control | Gesture | Observed result |
| --- | --- | --- |
| Knob | Right-click Source 1 `Coarse` | Not recorded. The tool sent a click, but no menu result was available. |
| Knob | Drag or reset | Not recorded |
| Fader | Use the macro mode button, then drag a fader | Not recorded. The tool sent clicks to the mode button, but the captured end state showed dials. |
| Stepper or arrow selector | Click an octave arrow | Not recorded. The `GLOBAL` card showed the two arrows and `+0 Oct`. |
| Toggle | Click the waveform button | The center showed the waveform and spectrum display. |
| Toggle | Click a source power or a sync toggle | Not recorded |
| Dropdown | Click `Poly` in `GLOBAL` | The list opened under the field. `Poly` had a highlight above `Mono Retrigger` and `Mono Legato`. |
| Dropdown | Reselect `Poly` | The list closed and the field stayed at `Poly`. |
| X/Y pad | Drag the handle | Not recorded |
| Wavetable content row | Click | Not recorded |
| Wavetable content row | Double-click, Enter, or drag to reorder | Not recorded |
| Mod Matrix row | Click | Not recorded |
| Mod Matrix row | Double-click, Enter, or drag to assign | Not recorded |
| Preset browser row | Click, double-click, or Enter | Not recorded. The browser opener accepted a click, but the tool could not read the browser state. |
| Tabs | Click `ROUTING`, `EFFECTS`, or `SYNTH` | The chosen tab and its top panel appeared in the next observation. Frame timing is not recorded. |
| Curve node | Press or drag | Not recorded |
| Envelope node | Press or drag | Not recorded |
| Routing cell or diagram | Click or drag | Not recorded. The routing page showed send knobs and filter configuration diagrams. |
| Piano or Keytracking note strip | Click or drag a note | Not recorded |
| Button | Click `GLOBAL` or its close icon | `GLOBAL` opened its card over the editor. The close button removed the card. |
| Button | Click the top bar menu and `Preferences` | The menu opened at the right edge. `Preferences` replaced the menu contents and showed a Zoom field at `100%`. |
| Effect slot | Drag and drop to reorder | Not recorded |

Hardware MPE behavior needs a separate test with a compatible controller. These desktop actions do not give hardware evidence.

### SYNTH

The top panel has three columns. Sources `1` to `3` sit at the left. The center holds the selected source or the waveform and spectrum analyzer. Sources `4` to `6` sit at the right. `FILTER 1` and `FILTER 2` run below the three columns.

On first entry to `SYNTH`, Source 1 is expanded and the analyzer is off.

The analyzer uses the same center panel as the expanded source. It shows two graphs in order:

| Label | Type | Content |
| --- | --- | --- |
| `WAVEFORM` | Read-only graph | Shows the output signal over time. |
| `SPECTRUM` | Read-only graph | Shows signal level in dB and frequency in Hz or kHz. |

The source rows, filters, and lower workspace stay in place while the analyzer is open. The expanded source accent returns when the analyzer closes.

#### Source rows

Each row has a header and a sound control row. The right column mirrors the left. The content selector opens a small browser for the current source type.

| Row | Left column, in order | Right column, in order | Types and actions |
| --- | --- | --- | --- |
| Header | Power, source type, content name, `<`, `>`, number, `M`, `S` | `M`, `S`, number, power, source type, content name, `<`, `>` | Power, `M`, and `S` are toggles. The two selectors choose the source type and content. The arrow buttons step through content. Click the number badge or the row background to expand the source. |
| Sound controls for wavetable, sampler, and granular | `Coarse`, `Fine`, keyboard icon, `<>` icon, waveform or sample graph, `Pan`, `Level` | `Level`, `Pan`, graph, keyboard icon, `<>` icon, `Coarse`, `Fine` | The named sound controls are knobs. The stacked icons are toggles for pitch keytracking and Pitch Bend or Glide. The graph shows the sound source. |
| Sound controls for noise | `Width`, `Density`, graph, `Pan`, `Level` | `Level`, `Pan`, graph, `Width`, `Density` | The named sound controls are knobs. The header content selector shows the noise type. The row has no content arrows or pitch controls. |

The type selector shows `WAVETABLE`, `SAMPLER`, `NOISE`, or `GRANULAR` in its closed state. The menu order is `Wavetable`, `Sampler`, `Noise`, `Granular`. The noise choices are `White`, `Pink`, and `Crackle`. `M` mutes a source before it reaches routing but leaves it available for cross-modulation. `S` solos a source. The expanded row has an accent on its number badge and its left edge.

Sampler and granular sources keep their type and content visible. The [V1 source boundary](../../PRODUCT.md#capabilities-and-constraints) still applies to edits and external audio assets.

For a Wavetable or Noise source, the type selector can switch between those two types. The source row and the center panel use the new type together. The selected source stays selected.

The content browser lists wavetables from the base library and installed Soundpacks. Choose a wavetable in the browser or step with `<` and `>`. The choice updates the content name and waveform together. The one-click choice keeps the content browser open. A reference for missing content shows its stored name or a missing-content message.

#### Expanded wavetable source

The center panel shows controls for one source at a time. The rows in the table start at the top of the wavetable panel:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Wavetable | Waveform, `WT Pos`, `MORPH`, `Detune`, `Unison`, `Symmetry`, `Spread` | The graph shows the wave. The knobs set position and voice shape. `MORPH` toggles interpolation between cycles. |
| `FM` | First modulator, `Amount 1`, second modulator, `Amount 2` | Each modulator is a selector that starts with `None`. Each amount is a knob. |
| `RING MOD` | Ring mod source, `Amount` | The selector shows a source name, such as `Source 1`. The amount knob sets depth. The ring mod signal has its own routing sends. |
| `FILTER` | Power, response graph with type selector, `Cut`, `Res`, `Drive`, `Key`, `TONE` power, `<-`, `->`, `HPF`, `LPF` | Power and `TONE` are toggles. The arrows choose tone position. The knobs shape the response. An off filter is dimmed. |

The type-specific panel keeps the source row in view. The content selector takes the place of a permanent wavetable slot list above the sources. The expanded state also has a layout for Noise and for unsupported source types:

| Source type | Controls in order | Types and actions |
| --- | --- | --- |
| `NOISE` | Noise graph, noise type, `Width`, `Density`, `FILTER` | The graph shows the source signal. A selector chooses the noise type. Two knobs set its width and density. The source filter uses the same controls as the wavetable source filter. |
| `SAMPLER`, `GRANULAR` | Type and content name, `READ-ONLY` badge, reason, source controls | The type and content stay visible. The controls use the read-only state. The reason names the V1 source boundary. |

#### Shared filter strips

The two filter strips use the same controls. `FILTER 1` sits to the left of `FILTER 2`. The controls read left to right:

| Position | Label or icon | Type and action |
| --- | --- | --- |
| 1 | Power and `FILTER 1` or `FILTER 2` | Toggle the filter. |
| 2 | Response graph and type, for example `LP12` | Show the response and open the [filter type tile grid](FIELD_VALUES.md#filters-and-keytracking). |
| 3 | `Cut`, `Res`, `Drive`, `Key` | Knobs for cutoff, resonance, drive, and the amount of pitch tracking. |
| 4 | `TONE`, `PRE`, `POST` | Toggle the tone stage and select its position. |
| 5 | `HPF`, `LPF` | Knobs for the high-pass and low-pass cutoff in the tone stage. |

### ROUTING

The top panel puts Sources `1` to `3` on the left and Sources `4` to `6` on the right. The center shows filter topology above ring modulation. The last row shows filter sends and output gains. The [lower workspace](#lower-workspace) stays below this panel, as it does in Equator2.

The source rows reuse the [source header](#source-rows) without its expansion control. A source number identifies the row. The rows omit the sound graph and pitch controls. Noise still uses its noise type selector in place of content and arrows.

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Source rows | Power, type, content, `<`, `>`, source number, `M`, `S` on the left. `M`, `S`, source number, power, type, content, `<`, `>` on the right. Each row has `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, `Dry`. | Use the header as in `SYNTH`. Drag the five send knobs to set the level into each path. |
| `FILTER CONFIGURATION` | `SERIAL`, `PARALLEL`, `SUMMED`, `MIXED` | Four selectable diagrams. Click a tile to choose how the two filters connect. |
| `RING MOD` | `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, `Dry` | Five knobs for the summed ring mod signal. |
| `FILTER 1` | `FX 1`, `FX 2`, `Dry` | Three knobs for the first filter output. |
| `OUTPUTS (VCAS)` | `FX 1`, `FX 2`, `Dry` | Three knobs for the levels of the summed signals before the effects or dry output. |
| `FILTER 2` | `FX 1`, `FX 2`, `Dry` | Three knobs for the second filter output. The section dims when the filter is off. |

Filter sends, FX and dry sends, and modulated knobs have distinct ring states. Solstice uses its own visual tokens for these states. The [routing values](FIELD_VALUES.md#routing) give the gain scale for every send.

### EFFECTS

The top panel puts chain settings along the top, lane inputs on the left, slots in the center, and the selected slot on the right. The lower workspace stays available while you edit effects. The controls follow this order:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Chain header | `EFFECTS BYPASS`, `CONFIGURATION`, `Load...`, save icon | Toggle bypass for all effects. Select the chain routing. Click `Load...` or the icon to load or save a chain preset. |
| Lane inputs | `FX 1`, `FX 2`, `DRY` | Three gain knobs. Use the [routing value format](FIELD_VALUES.md#routing). |
| Slots | `1` to `6` in the `FX 1` row, `7` to `12` in the `FX 2` and dry row | Select a slot to show its effect in the inspector. Each slot shows its effect name or `EMPTY` and a chevron. Its small power toggle enables or bypasses that slot. |
| Selected slot | Power, effect type, `Load...`, save icon, effect controls | The power toggle controls the selected slot. Choose a type to load its settings or `Empty` to remove the effect. The load selector and save icon act on one effect preset. |
| `Bitcrusher` controls | `Drive`, `Reduce`, `Crush`, `Tone`, `Level`, `Dry / Wet` | Knobs for saturation, sample-rate reduction, bit depth, low-pass tone, output level, and blend. |

The Bitcrusher knobs form three staggered rows on the right. Other types show their own controls in the same slot panel. [Field values](FIELD_VALUES.md#effects) gives the effect type order. The [routing table](FIELD_VALUES.md#routing) gives the chain choices, including the two feedback modes.

Drag a loaded slot to another position in either lane. The drop highlight shows the destination. A drop on an empty slot moves the effect. A drop on a loaded slot swaps the two effects. The slot menu offers the same move by keyboard. The selected effect and its keyboard focus follow the move. The selected slot stays in place when you change its type. If that change removes routed settings, the inspector names the affected routes and offers **Apply** and **Cancel**.

The lane grid and the inspector keep their fixed positions on the [#66 canvas](https://github.com/sabbour/solstice/pull/102). A type choice replaces the inspector controls, not the surrounding panels. The editor keeps the same arrangement at full scale and at the 75% floor. The type menu, route pop-up, and curve gestures use the same canvas coordinates as their controls.

### Lower workspace

One lower workspace stays under `SYNTH`, `ROUTING`, and `EFFECTS`. It keeps the same values, selected tabs, and modulation source as you move between those pages. This lets you adjust a send or an effect without losing your place in the modulation controls. The browser replaces this workspace with its own piano.

#### First row

`MACROS` is on the left, the modulation tabs are in the center, and Math and Random are on the right. The controls in each group are in this order:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| `MACROS` | Reset icon, `Macro 1`, `Macro 2`, `Macro 3`, `Macro X`, X/Y pad, `Macro Y`, fader/dial icon | Reset the macros with the icon. Drag a knob or the pad handle to play the sound. The last icon switches between fader and dial layouts. |
| Modulation tabs | `MOD PANELS`, `MOD MATRIX` | Click to switch the center area between expression curves and connections. |
| `MOD PANELS` header | `MPE`, `STANDARD`, gear icon, expand icon | Switch the source set for the five expression curves. Open note settings with the gear. Open a larger view with the expand icon. |
| Expression curves | `STRIKE`, `GLIDE`, `SLIDE`, `PRESS`, `LIFT` | Each curve has a source dot, load icon, save icon, a selector with four squares, and a graph. Click a square to choose a curve. Drag a point to edit it. |
| `MOD MATRIX` | Source, destination, amount, curve, and `DELETE` for each connection. `ADD NEW CONNECTION` after the rows. | Choose both ends of a new route. Remove an existing route with `DELETE`. The matrix and the destination pop-up show the same connections. |
| Math and Random tabs | `MATH 1`, `MATH 2`, `MATH 3`, `MATH 4`, `RANDOM` | Click a tab to show its controls. The dot identifies a modulation source. |
| Math controls | Operation selector, `Source 1`, `Source 2`, `Scale Factor` | Choose the operation, such as `Add`. Turn the three knobs to set the two inputs and the output scale. |
| Random controls | `RANDOM 1`, `RANDOM 2`, `RANDOM 3`, `RANDOM 4`, `FLIP FLOP` | Each source has a source dot and a polarity selector. The choices are `Bipolar` and `Unipolar`. |

The fader layout replaces the five macro knobs with vertical faders. Each fader shows its value above the control. The X/Y pad stays in the same control group.

The `STANDARD` curves use neutral colors. The curve groups read `VELOCITY`, `PITCHBEND`, `MOD WHEEL`, `PRESSURE`, and `NOTE OFF`. They use the same control types and order as the MPE curves.

The gear opens `NOTE CONFIGURATION`. The panel has these controls:

| Label | Type |
| --- | --- |
| `MPE`, `STANDARD` | Mode tabs |
| `GLOBAL CHANNEL`, `NUMBER OF CHANNELS`, `PER NOTE PITCHBEND RANGE`, `GLOBAL PITCHBEND RANGE` | Selectors in the `MPE` tab |
| Close | Icon button |

The expanded expression view covers the first and second rows of the lower workspace. It keeps the modulation tabs, mode tabs, gear, and curve controls. Larger graphs take the place of the small graphs. A collapse button takes the place of the expand button. The footer stays visible.

Select a modulation source with its dot or handle. Then drag the outer ring of a destination control to set the amount. The dot marks the active source. [Field values](FIELD_VALUES.md#macros-math-and-random) defines Math choices and macro and Random values. The five macros respond to MIDI CC 107, 109, 111, 113, and 114 in order. The pad and `Macro X` and `Macro Y` show the same live positions.

#### Second row

The envelope group is on the left, and the LFO and Multi-mod group is on the right. Each group shows one selected instance:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Envelope tabs | `AMP ENV`, `ENV 2`, `ENV 3`, `ENV 4`, `ENV 5`, expand icon | Select an envelope or open its larger view. The colored dot selects a modulation source. |
| Envelope controls | Mode selector, `SYNC`, `A`, `D`, `S`, `R`, `Level`, envelope graph | Choose `ADS-R`, `ADR`, `ADADR`, or `ADS-PR`. Toggle between time and beat divisions. Drag a knob or graph point to change the envelope. |
| LFO and Multi-mod tabs | `LFO 1`, `LFO 2`, `LFO 3`, `LFO 4`, `LFO 5`, `MULTI-MOD 1`, `MULTI-MOD 2`, expand icon | Select an instance or open its larger view. The colored dot selects a modulation source. |
| LFO controls | Wave selector, `SYNC`, `TRIGGER`, `POLARITY` with `UNI` and `BI`, `Fade`, `Freq`, `Level`, waveform graph | Click to open the wave menu. `SYNC` selects rate in time or beat divisions. `TRIGGER` restarts the LFO for each new note. `UNI` and `BI` select the output polarity. The three knobs set fade, rate, and level. |
| Multi-mod controls | Mode selector, `SYNC`, `TRIGGER`, `RELEASE`, `POLARITY` with `UNI` and `BI`, `Freq`, `Level`, node graph, `LOOP START`, `SUSTAIN`, `LOOP END` | The three switches set sync, trigger, and release. The polarity buttons set the output polarity. The knobs set frequency and level. The graph has handles for the three named positions. |

The wave menu shows seven waveform buttons in [wave order](FIELD_VALUES.md#lfos-and-multi-mod), with the selected wave marked. The waveform graph shows the selected shape. [Field values](FIELD_VALUES.md#envelopes) defines envelope display units and mode values.

`ENVELOPES 1-5` shows all five envelopes in the expanded view. Each shows its name and source dot, mode selector, `SYNC`, graph, and `A`, `D`, `S`, `R`, and `Level` knobs. The expanded LFO group has tabs for `LFOS 1-5`, `MULTI-MOD 1`, and `MULTI-MOD 2`. The first tab shows the controls for all five LFOs without their graphs. Each Multi-mod tab shows one larger node graph beside its controls. Both groups have a collapse button. The footer stays visible.

#### Footer

The left footer tells you which voice and slide modes are active. The right footer puts the Keytracking curve on the same note span as the piano:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Info panel | `VOICE MODE`, `PRESET SLIDE MODE` | Read-only mode values. When you point to a control, the panel shows its help instead. |
| `KEYTRACKING` | Source dot, four instance squares, mode selector, curve and piano | Select the source or the curve instance. Choose a mode, such as `Add`. Edit the curve over the `C-2` to `C8` note span. Play the keys with the pointer or press Space on a focused key. |

The [MPE piano](MPE_PIANO.md) defines note input and feedback. Its notes and gesture marks stay available in a read-only preset. A curve edit is separate from a piano gesture.

The curve and piano share the note axis but have separate hit areas. Double-click the curve to add a point. Drag a point to move it. With keyboard focus in the graph, `Insert` adds a point and the arrow keys move the selected point. `Delete` removes the selected interior point. The graph shows focus, pitch, and amount for the selected point. Escape cancels a drag. The piano sends notes without editing the curve.

### GLOBAL PRESET SETTINGS

`GLOBAL` opens a modal below the top bar. The underlying view stays in place. The title is `GLOBAL PRESET SETTINGS`, with a close `X` at the right. The rows read from left to right:

| Row | Controls in order | Types and actions |
| --- | --- | --- |
| 1 | `CLOCK` with `EXTERNAL` and `INTERNAL`, `TEMPO` with `<` and `>`, `TAP` | Select the clock source. Drag the tempo value or use the arrow buttons to set the internal rate. Click `TAP` repeatedly at the beat to set that rate. |
| 2 | `OCTAVE SWITCH` with `<` and `>`, `GLOBAL PRESET ADJUSTMENTS` with `Fine`, `Coarse`, `Level` | Step the octave for all sources. Use the three knobs to change cents, semitones, and preset output level. |
| 3 | `VOICE MODE`, `FX MOD`, `PRESET SLIDE MODE`, voice count | Select the voice behavior, which notes drive FX modulation, the slide behavior, and how many voices play in `Poly`. |
| 4 | `PORTAMENTO DURATION` with `Time`, `TIME SYNC` | Use the knob to set the glide time. Toggle between seconds and beat divisions. Both controls dim in `Poly`. |

In `Poly`, the voice count shows a choice such as `16 Voices`. Press Down on `Poly` to select `Mono Retrigger`. The voice count disappears in mono mode and the portamento controls become available. [Global values](FIELD_VALUES.md#global) gives the preset value formats. Click `X` or press Escape to close the modal and return focus to `GLOBAL`.

### Preset browser

Click the preset name to replace the top panel and lower workspace with the browser. The top bar stays visible. Four columns let you narrow the library, choose a preset, and see its details. The columns read from left to right:

| Column | Controls in order | Types and actions |
| --- | --- | --- |
| Library and Soundpacks | Library icon, `Search`, clear `X`, reload icon, pack tiles, `Want to explore more sounds?`, `VISIT THE SOUNDPACK STORE` | Open the library, type to narrow the tiles, clear the search, or reload the library. Click a tile to filter by pack. The last button opens the store. Pack tiles show a name and art from the local library or Solstice. |
| `FILTERS` | Active filter count and clear `X`, then `TYPE`, `ENGINE`, `LOCATION`, `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` | Click a chip to toggle its filter. Clear the active filters with `X`. |
| Preset list | `PRESETS`, `PLAYLISTS`, `EDIT PLAYLIST`, search field, clear `X`, sort icon, heart icon, dice icon, preset rows | Switch tabs, search, sort by date modified or name, show favorites, or select a random result. Drag a preset into the playlist editor to add it. |
| `PRESET INFO` | `LAST MODIFIED`, preset name, folder icon and path, `TAGS`, `MACROS`, `VOICE MODE`, `PRESET SLIDE MODE` | Read the date, name, tags, and modes. Click the folder icon to reveal the file. Play `Macro 1`, `Macro 2`, `Macro 3`, `Macro X`, and `Macro Y`. |

`SAVE AS` uses the same type and tag labels. The [filter and tag contract](#filter-and-tag-chips) gives the order of the chips.

If `AUTO DETECT` is on, the notes you play select the `MPE` or `Standard` filter. Selected chips have a selected state. The preset row shows the type icon, the user icon for a user preset, the name, and the favorite heart in that order.

One click on a preset row loads it into the hosted plugin and shows its values in the editor. If the current preset has edits, the [unsaved dialog](#unsaved-dialog) opens before the load. The heart adds or removes a favorite without a load.

The browser shows three Soundpack tiles per row. The details show dates in day, abbreviated month, and year order, for example `05 DEC 2026`. A `C-2` to `C8` piano spans the bottom. You can audition with the piano or an external MIDI controller.

The [preset library](PRESET_LIBRARY.md) defines which files Solstice can list, play, or edit. An unavailable engine or library source does not become playable because the browser shows its filter. Solstice keeps its keyboard audition path: Up and Down audition a highlight, Enter keeps it, and Escape restores the prior preset. An audition that replaces an edited preset first opens the unsaved dialog.

### SAVE AS

The panel opens over the editor. The tags sit on the left so you can classify the preset before you write a copy. The name, description, and actions sit on the right:

| Side | Controls in order | Types and actions |
| --- | --- | --- |
| Left | `TYPE` with `MPE`, `Standard`, and `AUTO DETECT`, then `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` | Click to choose the type or toggle auto detect. Click to select or clear the tag chips. The groups use the browser tag order. `Uncategorized` is the initial instrument tag for a preset with no instrument tag. |
| Right | Name, description, cancel, save | Type in the two fields. The name starts with the current preset name. Cancel closes the panel and keeps the draft. Save writes the copy. If the name matches an existing preset in the target folder, the action changes from `Save As` to `Update`. |

Solstice shows the target in My presets and asks before it replaces a file. If the save succeeds, the editor returns with the saved name and no `*`. If the write fails, the current preset and its edits stay open. Factory files stay unchanged. The [preset library](PRESET_LIBRARY.md#edit-and-save) defines the save folder, type default, and save availability.

### Unsaved dialog

If the current preset has edits, the dialog opens before a browser load, `<` or `>` navigation, `NEW`, or `Open`. The title is `Unsaved preset`. The message is `Save the current preset before this action?`. The close button sits at the top right. The action buttons read from left to right:

| Label or icon | Type | Action |
| --- | --- | --- |
| `X` | Close button at the top right | Does the same as `Cancel`. Escape also closes the dialog. |
| `Save` | Button | Writes the edits and continues the requested action after the save succeeds. |
| `Discard` | Button | Drops the edits and continues the requested action. |
| `Cancel` | Button | Stops the requested action and keeps the current preset and its edits. |

`Cancel` gets initial focus. If the save fails or the user cancels the save, Solstice keeps the current preset and its edits. File replacement uses a separate confirmation.

### Right-click modulation pop-up

Right-click a modulation target knob or use its keyboard context action to open the pop-up. A close `X` sits at the top right. The header names the source, destination, and amount columns. Each existing connection to the target gets one row. `ADD NEW CONNECTION` opens the source selector in the empty row. The rows read from left to right:

| Column or action | Type | Action |
| --- | --- | --- |
| Modulation source | Selector | Choose the source for this connection. Selecting a source in the empty row adds a connection. |
| Destination | Read-only name | Show the target knob for all rows. |
| Amount | Knob or slider | Drag to set the modulation depth. |
| `DELETE` | Button | Remove the connection. |

Click `X` or press Escape to close the pop-up and return focus to the knob. After removal, focus moves to the next row or to `ADD NEW CONNECTION` if no row follows. The pop-up, `MOD MATRIX`, and destination ring update from the same committed route list.

### INSTALL

`INSTALL` remains a Solstice page. It shows a pack library, the selected pack's details and cover art, preset selection, and the install target. The library offers New, Duplicate, Delete, and Import. Search for presets, select the rows with checkboxes, and choose `MPE` or `Standard` for each preset.

The **PACK DETAILS** and **INSTALL** groups use these controls:

| Group | Control | Type | Behavior |
| --- | --- | --- | --- |
| PACK DETAILS | `Name` | Text field | Edits the pack name. |
| PACK DETAILS | `Pack ID` | Text field | Edits the manifest ID. |
| PACK DETAILS | `Version` | Text field | Edits the manifest version. |
| PACK DETAILS | `Author` | Text field | Edits the author. |
| PACK DETAILS | `Description` | Multiline text field | Edits the description. |
| PACK DETAILS | `COVER ART` | Preview | Shows the current crop. |
| PACK DETAILS | `Select Image` | Button | Opens the image chooser. |
| PACK DETAILS | `Crop` | Button | Opens the crop modal. |
| PACK DETAILS | `Save Pack` | Button | Marks the active draft revision as saved. |
| INSTALL | `Target` | Read-only text | Shows the resolved Public Documents Soundpacks root. |
| INSTALL | `On Collision` | Selector | Changes the collision policy for the active pack. |
| INSTALL | `Install Selected` | Button | Starts validation for the checked packs. |

The page shows a package preview for the active pack and validation across the checked packs. Under **ROLI STUDIO PLAYER**, it shows the patch state of the Studio Player EXE and VST3 as read-only badges. Onboarding owns the patch. [Soundpack installation](SOUNDPACKS.md) defines how Solstice installs and restores packs.

**Crop** opens the **Crop Cover Art** modal over `INSTALL`. The image well shows the full source image and a square crop frame. Drag inside the square to move it. The part outside the square is dim, and the two previews show the square at the pack details size and the library row size. The modal uses these controls in Tab order:

| Control | Type | Behavior |
| --- | --- | --- |
| Corner handles | Crop handles | Drag a corner to resize the square. The opposite corner stays fixed. Arrow keys move the square. `+` and `−` change the zoom. |
| `Zoom` | Slider | Changes the square size from 100 % to 250 % and keeps the center of the square. |
| `Reset Crop` | Button | Selects the largest centered square in the source image. |
| `Cancel` | Button | Closes the modal and keeps the draft crop. |
| `Apply Crop` | Button | Saves the crop to the draft and closes the modal. |
| `Close` | Icon button | Closes the modal and keeps the draft crop. |

The square always stays inside the source image. Escape closes the modal and keeps the draft crop. When the modal closes, `Crop` gets the focus again.

## Cross-panel interactions

The table separates live observations from requirements. The last column states the result that Solstice must give. A requirement with no live observation is a Solstice rule, not evidence of Equator2 parity.

| ID | Trigger | Affected panel | Equator2 2.5.1 result | Solstice result |
| --- | --- | --- | --- | --- |
| CP01 | Select a source row | SYNTH center and source stack | Source 1 lit its row badge. The center replaced the analyzer with source controls. Source 3 and the other source types are not recorded. | Show the selected source and its type controls in the center. Mark its row. |
| CP02 | Turn on the analyzer | SYNTH center | Waveform and spectrum controls replaced the expanded source. The surrounding panels stayed visible. Turning it off again is not recorded. | Replace the center contents without moving its frame. Restore the selected source on close. |
| CP03 | Select a filter or filter type | Shared filter and SYNTH center | Not recorded | Update the selected filter response and type. Keep the expanded source in the center. |
| CP04 | Select an envelope tab | Envelope group | Not recorded | Show the selected envelope values and graph. Keep the rest of the page in place. |
| CP05 | Select an LFO or Multi-mod tab | LFO and Multi-mod group | Not recorded | Show the selected instance and its graph. Keep the rest of the page in place. |
| CP06 | Select a macro source dot or an expression source | Source indicators and destination knobs | Destination highlights and activation order are not recorded. | Mark the active source and highlight its known destinations. Keep each destination value unchanged. |
| CP07 | Choose a wavetable from the source content browser | Source row and SYNTH center | Not recorded | Update its content name, preview, and expanded source panel. |
| CP08 | Expand or collapse expression, envelopes, or LFOs | First and second lower rows | Not recorded | The expanded view replaces the lower rows. Collapse restores their tabs and selections. The footer stays in place. |
| CP09 | Point to or focus a control | Footer help and mode readout | The footer showed a tab help sentence in one capture. The return to mode text was visible in a later capture. Focus and timing are not recorded. | Show control help. Restore the voice and slide readout after the control loses pointer and focus. |
| CP10 | Assign modulation by drag | Destination knob ring and matrix | Not recorded. On-screen help says to select a source and drag the destination ring. | A selected source and destination ring set the amount in the shared connection model. Direct source-to-knob drag parity needs evidence. |
| CP11 | Open a target context menu and edit a connection | Modulation pop-up, matrix, and ring | Not recorded | Show the target connections and update the matrix and ring from the same committed edits. |
| CP12 | Move a macro fader or the X/Y pad | Macro controls and destination feedback | Not recorded | Keep the paired X/Y values in step and send live modulation without editing preset bytes. |
| CP13 | Edit Keytracking or play a note | Keytracking curve and piano | The capture showed one aligned note strip. Playable piano and curve edits are not recorded. | Share the note axis. A curve edit changes the preset. A piano action sends a note. |
| CP14 | Switch between SYNTH and ROUTING | Source controls, center and lower workspace | ROUTING replaced the top panel with sends. The lower workspace stayed in place. Send edits and source selection after the round trip are not recorded. | Keep the same source values and the remembered SYNTH selection. |
| CP15 | Switch to EFFECTS and back | Top panel and lower workspace | The Effects lanes and inspector replaced the top panel. The normal lower workspace stayed visible. Other selection states are not recorded. | Keep shared tab, curve, modulator, and macro state. Restore the page selection and valid focus. |
| CP16 | Select an effect slot | Effect inspector | Not recorded | Show that slot in the inspector. Keep the other slots and the lower workspace in place. |
| CP17 | Open or close GLOBAL | Overlay and underlying editor | The card and scrim covered the editor. Close removed the card. Focus return is not recorded. | Keep the underlying state. Restore focus to `GLOBAL` on close. |

### Editor state

`SYNTH` owns a selected source ID and a center choice of source or analyzer. `ROUTING` uses the same source IDs to show sends and retains the selected SYNTH source. `EFFECTS` has a selected slot ID. None of these selections writes a preset field.

The lower workspace owns the selected envelope, LFO or Multi-mod, expression bank and curve, Math or Random tab, active modulation source, and expanded panel. The three editor pages share these selections. The browser owns its own selection and piano. Opening the browser keeps the editor selections and releases notes from the editor piano.

The shell tracks the active page, the focused control by stable ID, and an overlay opener. A page switch retains valid focus in shared panels. If a control leaves the view, focus goes to the selected page tab. An overlay keeps focus until close and gives it back to its opener.

## Equator2 geometry

The Windows standalone app reported version 2.5.1 and Zoom 100%. The client rectangle was `(80, 78, 2192, 1458)` in Windows screen px. The capture showed a single top bar, all editor bands, and no page scrollbar at that size. Maximize was unavailable. The resize drag did not complete. The native logical dimensions, resize behavior and limits, and reflow during resize are **not recorded**.

The tables use `(x, y, width, height)`. The origin is the top left of the client area, below the Windows title bar. The Solstice canvas uses a 1.5 divisor to normalize the capture. The divisor is not a claim about Windows DPI. For accessibility bounds, subtract the client origin and divide each edge by 1.5. Then round the edges and subtract them to get each size.

Rows marked **Image** use visible edges from the capture and the same normalization. The capture shows 1536 image px across the 2192 screen px client width. Image estimates guide the mock comparison. The ±2 canvas px bound check applies to rows marked **Bounds**. Rows marked **Not recorded** need a measured rectangle before the slice adds a parity check.

### SYNTH and shell

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| All | Client canvas | `(0, 0, 1461, 972)` | Bounds |
| All | Top bar | `(0, 0, 1461, 30)` | Bounds |
| All | Reference tab group, preset group, monitor group | `(0, 0, 493, 30)`, `(493, 0, 474, 30)`, `(968, 0, 493, 30)` | Bounds |
| Analyzer | All six source rows and center | `(0, 30, 1461, 339)` | Bounds |
| Analyzer | Sources 1–3 stack | `(0, 30, 493, 339)` | Bounds |
| Analyzer | Source 1, Source 2, Source 3 | `(0, 30, 492, 112)`, `(0, 143, 492, 112)`, `(0, 256, 492, 112)` | Bounds |
| Analyzer | Sources 4–6 stack | `(968, 30, 493, 339)` | Bounds |
| Analyzer | Source 4, Source 5, Source 6 | `(968, 30, 492, 112)`, `(968, 143, 492, 112)`, `(968, 256, 492, 112)` | Bounds |
| Analyzer | Center | `(493, 30, 474, 338)` | Bounds |
| Analyzer | Analyzer tabs, upper graph, lower graph | `(493, 30, 474, 22)`, `(493, 56, 474, 140)`, `(493, 196, 474, 142)` | Bounds |
| Source 1 expanded | Center | `(493, 30, 474, 338)` | Bounds |
| Source expanded | Wavetable, FM, Ring Mod, local Filter | Not recorded | — |
| Noise, Sampler, Granular expanded | Center panels and sub-panels | Not recorded | — |
| Analyzer | Filter 1 | `(0, 369, 730, 114)` | Bounds |
| Analyzer | Filter 2 | `(731, 369, 730, 114)` | Image |
| Analyzer | Response wells, knob groups, and tone strips | Not recorded | — |

### ROUTING

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| Routing | Top panel | `(0, 30, 1461, 452)` | Bounds |
| Routing | Left stack | `(0, 30, 493, 339)` | Bounds |
| Routing | Center | `(493, 30, 474, 334)` | Bounds |
| Routing | Filter configuration tiles | `(497, 57, 110, 168)`, `(616, 57, 110, 168)`, `(733, 57, 110, 168)`, `(852, 57, 111, 168)` | Bounds |
| Routing | Ring Mod sends | `(493, 254, 474, 110)` | Bounds |
| Routing | Filter 1 output | `(0, 369, 492, 114)` | Bounds |
| Routing | Individual source row and send group bounds, right stack, Outputs and Filter 2 output | Not recorded | — |

### EFFECTS

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| All slots empty | Top panel | `(0, 30, 1461, 452)` | Bounds |
| All slots empty | Chain and lanes | `(0, 30, 1139, 452)` | Bounds |
| All slots empty | Chain header controls | `(219, 58, 705, 22)` | Image |
| All slots empty | Input rail | `(14, 111, 85, 359)` | Image |
| All slots empty | Slots 1–6 lane | `(192, 127, 913, 123)` | Image |
| All slots empty | Slots 7–12 lane | `(192, 283, 913, 124)` | Image |
| All slots empty | Inspector and inspector header | `(1140, 30, 321, 452)`, `(1140, 30, 321, 22)` | Bounds |
| Empty and loaded | Each slot card, loaded type controls, Bitcrusher layout | Not recorded | — |

### Shared lower workspace

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| MPE with dials | Macros | `(4, 486, 350, 205)` | Bounds |
| MPE with dials | X/Y pad track | `(142, 607, 75, 74)` | Image |
| MPE with dials | Mod Panels | `(357, 486, 747, 205)` | Image |
| MPE with dials | Strike, Glide, Slide, Press, Lift panels | `(363, 535, 142, 155)`, `(510, 535, 145, 155)`, `(659, 535, 145, 155)`, `(808, 535, 145, 155)`, `(956, 535, 146, 155)` | Image |
| Math 1 | Math and Random panel | `(1107, 486, 350, 205)` | Bounds |
| AMP ENV, LFO 1 | Envelope and LFO groups | `(4, 695, 724, 192)`, `(732, 695, 725, 192)` | Bounds |
| AMP ENV, LFO 1 | Envelope graph and LFO graph | `(332, 719, 394, 166)`, `(1059, 728, 384, 148)` | Bounds |
| Shared | Info and Keytracking panels | `(4, 890, 247, 79)`, `(255, 890, 1202, 79)` | Image |
| Shared | Keytracking note strip | `(368, 902, 1078, 61)` | Image |
| Shared | Playable piano key bounds | Not recorded | — |
| Faders, Standard, Random, Mod Matrix, expanded expression | Main panels and sub-panels for each state | Not recorded | — |
| ENV 2–5, LFO 2–5, Multi-mod 1–2, expanded envelopes and LFOs | Instance controls and graph bounds | Not recorded | — |

### Browser and overlays

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| GLOBAL Poly | Visible card and title strip | `(493, 30, 474, 338)`, `(493, 30, 474, 20)` | Bounds |
| GLOBAL Poly | Clock and tempo row | `(493, 51, 474, 66)` | Bounds |
| GLOBAL Poly | Octave and preset adjustments row | `(493, 118, 474, 66)` | Bounds |
| GLOBAL Poly | Mode row and portamento row | `(493, 185, 474, 116)`, `(493, 302, 474, 66)` | Bounds for modes, Image for portamento |
| About | Visible card | `(489, 316, 480, 340)` | Bounds |
| App menu | Menu body | `(1259, 24, 197, 210)` | Bounds |
| Preferences | Menu body | `(1276, 24, 180, 372)` | Bounds |
| GLOBAL mono, note configuration, modulation pop-up, selectors | Cards and internal panels | Not recorded | — |
| Browser, playlists, Save As, New, Unsaved, Audio and MIDI Settings | Page or card and internal panels | Not recorded | — |

## Layout contract

The tables specify the controls that the layout test compares. Each row gives one control in its panel. The order of rows within a panel is the order of its controls. A slash in a region name separates a panel from a group inside that panel.

`All` applies to every state of the named surface. Each fixture names the applicable states, such as `Normal`, `Dials`, `Expression`, and `MPE` for a normal MPE view with macro dials. The test keeps the rows for those states in table order. A `+` in the page or state column supplies the row to each named page or state.

A numbered occurrence identifies a repeated panel. A range includes both endpoints. For example, `1–3` gives three panels, each with the listed controls. `Each` repeats a panel for the ordered items in the fixture. `—` means the panel occurs once. The test reads all controls in one occurrence before it moves to the next occurrence.

Text in backticks gives the visible label with exact case. For a control without a fixed visible label, the row gives the accessible name. Values that come from a preset or a fixture stay separate from the fixed label. A fixture supplies its actual names and values in its typed model. A disabled or read-only control keeps its type in the contract.

### Shell and shell overlays

The shell reads in table order at every scale. `Dirty` shows `SAVE` for a preset that supports Save. `Host error` shows `Select VST3`.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Shell | All | Wordmark | Left | — | `SOLSTICE` | Button |
| Shell | All | Editor tabs | Left | — | `SYNTH` | Icon tab |
| Shell | All | Editor tabs | Left | — | `ROUTING` | Icon tab |
| Shell | All | Editor tabs | Left | — | `EFFECTS` | Icon tab |
| Shell | All | Global | Left | — | `GLOBAL` | Button |
| Shell | All | Preset navigation | Center | — | Previous preset | Icon button |
| Shell | All | Preset navigation | Center | — | Next preset | Icon button |
| Shell | All | Preset navigation | Center | — | Preset name | Button |
| Shell | Dirty | File actions | Center | — | `SAVE` | Button |
| Shell | All | File actions | Center | — | `SAVE AS` | Button |
| Shell | All | File actions | Center | — | `NEW` | Button |
| Shell | All | History | Right | — | Undo | Icon button |
| Shell | All | History | Right | — | Redo | Icon button |
| Shell | All | Monitor | Right | — | Waveform analyzer | Icon toggle |
| Shell | All | Monitor | Right | — | `MASTER` | Knob |
| Shell | All | Monitor | Right | — | MIDI reset | Icon button |
| Shell | All | App menu | Right | — | Menu | Icon button |
| Shell | All | Install and host | Right | — | `INSTALL` | Button |
| Shell | Host loading | Install and host | Right | — | `VST3 Loading` | Status badge |
| Shell | Host ready | Install and host | Right | — | `VST3 Ready` | Status badge |
| Shell | Host error | Install and host | Right | — | `VST3 Error` | Status badge |
| Shell | Host error | Host recovery | Right | — | `Select VST3` | Button |
| About | All | Banner | Center | — | Solstice banner | Image |
| About | All | Banner | Right | — | `Close` | Icon button |
| About | All | Version | Center | — | Version | Read-only text |
| About | All | Version | Center | — | Build | Read-only text |
| About | All | Credits | Center | — | Credits | Read-only text |
| About | All | Credits | Center | — | `Licenses` | Link |
| About | All | Feedback | Center | — | Feedback | Read-only text |
| About | All | Feedback | Center | — | `GitHub Issues` | Link |
| About | All | Trademarks | Center | — | Trademark note | Read-only text |
| App menu | All | Commands | Right | — | `Open…` | Menu item |
| App menu | All | Commands | Right | — | `Audio and MIDI Settings…` | Menu item |
| App menu | All | Commands | Right | — | `Animation` | Toggle |
| App menu | All | Commands | Right | — | `Manual` | Menu item |
| App menu | All | Commands | Right | — | `Support` | Menu item |
| Audio and MIDI settings | All | Audio output | Center | — | Driver type | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Output device | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Sample rate | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Buffer size | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | `Play Test Tone` | Button |
| Audio and MIDI settings | All | Audio output | Center | — | Output level | Meter |
| Audio and MIDI settings | All | MIDI inputs | Center | Each input | Enable MIDI input | Checkbox |
| Audio and MIDI settings | All | MIDI inputs | Center | Each input | MIDI input type | Status badge |
| Audio and MIDI settings | All | Actions | Center | — | `Reset to Defaults` | Button |
| Audio and MIDI settings | All | Actions | Center | — | `Done` | Button |
| New preset | All | Preset type | Center | — | `Blank preset` | Selectable row |
| New preset | All | Templates | Center | Each template | Template name and type | Selectable row |
| New preset | Dirty | Actions | Center | — | Unsaved changes note | Read-only text |
| New preset | All | Actions | Center | — | `Cancel` | Button |
| New preset | All | Actions | Center | — | `Create` | Button |

### SYNTH and ROUTING sources

The left source stack, center panel, and right source stack keep that order at both widths. `SYNTH + ROUTING` supplies the rows to both pages. `Pitched` covers Wavetable, Sampler, and Granular. `Noise` replaces the content and pitch rows for that source. The source badge selects an expanded source on `SYNTH`. On `ROUTING` it identifies the source.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| SYNTH + ROUTING | All | Source/Header | Left | 1–3 | Power | Toggle |
| SYNTH + ROUTING | All | Source/Header | Left | 1–3 | Source type | Selector |
| SYNTH + ROUTING | Pitched | Source/Header | Left | 1–3 | Content name | Selector |
| SYNTH + ROUTING | Pitched | Source/Header | Left | 1–3 | Previous content | Icon button |
| SYNTH + ROUTING | Pitched | Source/Header | Left | 1–3 | Next content | Icon button |
| SYNTH + ROUTING | Noise | Source/Header | Left | 1–3 | Noise type | Selector |
| SYNTH | All | Source/Header | Left | 1–3 | Source number | Selectable badge |
| ROUTING | All | Source/Header | Left | 1–3 | Source number | Read-only badge |
| SYNTH + ROUTING | All | Source/Header | Left | 1–3 | `M` | Toggle |
| SYNTH + ROUTING | All | Source/Header | Left | 1–3 | `S` | Toggle |
| SYNTH | Pitched | Source/Sound | Left | 1–3 | `Coarse` | Knob |
| SYNTH | Pitched | Source/Sound | Left | 1–3 | `Fine` | Knob |
| SYNTH | Pitched | Source/Sound | Left | 1–3 | Pitch keytracking | Icon toggle |
| SYNTH | Pitched | Source/Sound | Left | 1–3 | Pitch Bend or Glide | Icon toggle |
| SYNTH | Noise | Source/Sound | Left | 1–3 | `Width` | Knob |
| SYNTH | Noise | Source/Sound | Left | 1–3 | `Density` | Knob |
| SYNTH | All | Source/Sound | Left | 1–3 | Source waveform | Read-only graph |
| SYNTH | All | Source/Sound | Left | 1–3 | `Pan` | Knob |
| SYNTH | All | Source/Sound | Left | 1–3 | `Level` | Knob |
| ROUTING | All | Source/Sends | Left | 1–3 | `Filter 1` | Knob |
| ROUTING | All | Source/Sends | Left | 1–3 | `Filter 2` | Knob |
| ROUTING | All | Source/Sends | Left | 1–3 | `FX 1` | Knob |
| ROUTING | All | Source/Sends | Left | 1–3 | `FX 2` | Knob |
| ROUTING | All | Source/Sends | Left | 1–3 | `Dry` | Knob |
| SYNTH + ROUTING | All | Source/Header | Right | 4–6 | `M` | Toggle |
| SYNTH + ROUTING | All | Source/Header | Right | 4–6 | `S` | Toggle |
| SYNTH | All | Source/Header | Right | 4–6 | Source number | Selectable badge |
| ROUTING | All | Source/Header | Right | 4–6 | Source number | Read-only badge |
| SYNTH + ROUTING | All | Source/Header | Right | 4–6 | Power | Toggle |
| SYNTH + ROUTING | All | Source/Header | Right | 4–6 | Source type | Selector |
| SYNTH + ROUTING | Pitched | Source/Header | Right | 4–6 | Content name | Selector |
| SYNTH + ROUTING | Pitched | Source/Header | Right | 4–6 | Previous content | Icon button |
| SYNTH + ROUTING | Pitched | Source/Header | Right | 4–6 | Next content | Icon button |
| SYNTH + ROUTING | Noise | Source/Header | Right | 4–6 | Noise type | Selector |
| SYNTH | All | Source/Sound | Right | 4–6 | `Level` | Knob |
| SYNTH | All | Source/Sound | Right | 4–6 | `Pan` | Knob |
| SYNTH | All | Source/Sound | Right | 4–6 | Source waveform | Read-only graph |
| SYNTH | Pitched | Source/Sound | Right | 4–6 | Pitch keytracking | Icon toggle |
| SYNTH | Pitched | Source/Sound | Right | 4–6 | Pitch Bend or Glide | Icon toggle |
| SYNTH | Pitched | Source/Sound | Right | 4–6 | `Coarse` | Knob |
| SYNTH | Pitched | Source/Sound | Right | 4–6 | `Fine` | Knob |
| SYNTH | Noise | Source/Sound | Right | 4–6 | `Width` | Knob |
| SYNTH | Noise | Source/Sound | Right | 4–6 | `Density` | Knob |
| ROUTING | All | Source/Sends | Right | 4–6 | `Filter 1` | Knob |
| ROUTING | All | Source/Sends | Right | 4–6 | `Filter 2` | Knob |
| ROUTING | All | Source/Sends | Right | 4–6 | `FX 1` | Knob |
| ROUTING | All | Source/Sends | Right | 4–6 | `FX 2` | Knob |
| ROUTING | All | Source/Sends | Right | 4–6 | `Dry` | Knob |

### SYNTH center and filter strips

The `Analyzer` state replaces the expanded source. The source filter appears in the expanded wavetable and expanded Noise states. The two shared filter strips remain below the top panel in every state.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | Waveform | Read-only graph |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `WT Pos` | Knob |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `MORPH` | Toggle |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `Detune` | Knob |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `Unison` | Knob |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `Symmetry` | Knob |
| SYNTH | Expanded wavetable | Expanded source/Wavetable | Center | — | `Spread` | Knob |
| SYNTH | Expanded wavetable | Expanded source/FM | Center | — | First modulator | Selector |
| SYNTH | Expanded wavetable | Expanded source/FM | Center | — | `Amount 1` | Knob |
| SYNTH | Expanded wavetable | Expanded source/FM | Center | — | Second modulator | Selector |
| SYNTH | Expanded wavetable | Expanded source/FM | Center | — | `Amount 2` | Knob |
| SYNTH | Expanded wavetable | Expanded source/Ring mod | Center | — | Ring mod source | Selector |
| SYNTH | Expanded wavetable | Expanded source/Ring mod | Center | — | `Amount` | Knob |
| SYNTH | Expanded Noise | Expanded source/Noise | Center | — | Noise waveform | Read-only graph |
| SYNTH | Expanded Noise | Expanded source/Noise | Center | — | Noise type | Selector |
| SYNTH | Expanded Noise | Expanded source/Noise | Center | — | `Width` | Knob |
| SYNTH | Expanded Noise | Expanded source/Noise | Center | — | `Density` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | Power | Toggle |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | Filter response | Read-only graph |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | Filter type | Selector |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `Cut` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `Res` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `Drive` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `Key` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `TONE` | Toggle |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | Previous tone position | Icon button |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | Next tone position | Icon button |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `HPF` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise | Expanded source/Filter | Center | — | `LPF` | Knob |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Source type | Read-only selector |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Content name | Read-only selector |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | `READ-ONLY` | Status badge |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Read-only reason | Read-only text |
| SYNTH | Analyzer | Analyzer | Center | — | `WAVEFORM` | Read-only graph |
| SYNTH | Analyzer | Analyzer | Center | — | `SPECTRUM` | Read-only graph |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | Power | Toggle |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | Filter response | Read-only graph |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | Filter type | Selector |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `Cut` | Knob |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `Res` | Knob |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `Drive` | Knob |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `Key` | Knob |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `TONE` | Toggle |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `PRE` | Segment button |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `POST` | Segment button |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `HPF` | Knob |
| SYNTH | All | Shared filter | 1 left, 2 right | 1–2 | `LPF` | Knob |

### ROUTING center and output row

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| ROUTING | All | Filter configuration | Center | — | `SERIAL` | Diagram tile |
| ROUTING | All | Filter configuration | Center | — | `PARALLEL` | Diagram tile |
| ROUTING | All | Filter configuration | Center | — | `SUMMED` | Diagram tile |
| ROUTING | All | Filter configuration | Center | — | `MIXED` | Diagram tile |
| ROUTING | All | Ring mod | Center | — | `Filter 1` | Knob |
| ROUTING | All | Ring mod | Center | — | `Filter 2` | Knob |
| ROUTING | All | Ring mod | Center | — | `FX 1` | Knob |
| ROUTING | All | Ring mod | Center | — | `FX 2` | Knob |
| ROUTING | All | Ring mod | Center | — | `Dry` | Knob |
| ROUTING | All | Filter 1 output | Left | — | Filter 1 power | Toggle |
| ROUTING | All | Filter 1 output | Left | — | `FX 1` | Knob |
| ROUTING | All | Filter 1 output | Left | — | `FX 2` | Knob |
| ROUTING | All | Filter 1 output | Left | — | `Dry` | Knob |
| ROUTING | All | Outputs (VCAs) | Center | — | `FX 1` | Knob |
| ROUTING | All | Outputs (VCAs) | Center | — | `FX 2` | Knob |
| ROUTING | All | Outputs (VCAs) | Center | — | `Dry` | Knob |
| ROUTING | All | Filter 2 output | Right | — | Filter 2 power | Toggle |
| ROUTING | All | Filter 2 output | Right | — | `FX 1` | Knob |
| ROUTING | All | Filter 2 output | Right | — | `FX 2` | Knob |
| ROUTING | All | Filter 2 output | Right | — | `Dry` | Knob |

### EFFECTS

The slot grid keeps its lane and occurrence order at both widths. The selected effect adds its effect controls in the inspector. The `Bitcrusher` fixture includes six knobs.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| EFFECTS | All | Chain header | Full | — | `EFFECTS BYPASS` | Toggle |
| EFFECTS | All | Chain header | Full | — | `CONFIGURATION` | Selector |
| EFFECTS | All | Chain header | Full | — | `Load...` | Selector |
| EFFECTS | All | Chain header | Full | — | Save chain preset | Icon button |
| EFFECTS | All | Lane inputs | Left | — | `FX 1` | Knob |
| EFFECTS | All | Lane inputs | Left | — | `FX 2` | Knob |
| EFFECTS | All | Lane inputs | Left | — | `DRY` | Knob |
| EFFECTS | All | FX 1/Slot | Center | 1–6 | Effect slot | Selectable card |
| EFFECTS | All | FX 1/Slot | Center | 1–6 | Slot power | Toggle |
| EFFECTS | All | FX 2 and dry/Slot | Center | 7–12 | Effect slot | Selectable card |
| EFFECTS | All | FX 2 and dry/Slot | Center | 7–12 | Slot power | Toggle |
| EFFECTS | All | Inspector | Right | — | Power | Toggle |
| EFFECTS | All | Inspector | Right | — | Effect type | Selector |
| EFFECTS | All | Inspector | Right | — | `Load...` | Selector |
| EFFECTS | All | Inspector | Right | — | Save effect preset | Icon button |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Drive` | Knob |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Reduce` | Knob |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Crush` | Knob |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Tone` | Knob |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Level` | Knob |
| EFFECTS | Bitcrusher | Inspector | Right | — | `Dry / Wet` | Knob |

### Lower workspace

These rows apply under `SYNTH`, `ROUTING`, and `EFFECTS`. A normal fixture uses `Dials` or `Faders`, one modulation tab, one Math or Random tab, and one LFO or Multi-mod tab. An expression fixture uses `MPE` or `Standard`. `Expanded expression`, `Expanded envelopes`, and `Expanded LFO` replace the first and second workspace rows. Each keeps the footer. `Expanded Multi-mod` uses the expanded LFO tabs and the Multi-mod controls.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Lower workspace | Normal | Macros | Left | — | Reset macros | Icon button |
| Lower workspace | Dials | Macros | Left | — | `Macro 1` | Knob |
| Lower workspace | Faders | Macros | Left | — | `Macro 1` | Vertical fader |
| Lower workspace | Dials | Macros | Left | — | `Macro 2` | Knob |
| Lower workspace | Faders | Macros | Left | — | `Macro 2` | Vertical fader |
| Lower workspace | Dials | Macros | Left | — | `Macro 3` | Knob |
| Lower workspace | Faders | Macros | Left | — | `Macro 3` | Vertical fader |
| Lower workspace | Dials | Macros | Left | — | `Macro X` | Knob |
| Lower workspace | Faders | Macros | Left | — | `Macro X` | Vertical fader |
| Lower workspace | Normal | Macros | Left | — | X/Y pad | X/Y pad |
| Lower workspace | Dials | Macros | Left | — | `Macro Y` | Knob |
| Lower workspace | Faders | Macros | Left | — | `Macro Y` | Vertical fader |
| Lower workspace | Normal | Macros | Left | — | Fader or dial layout | Icon toggle |
| Lower workspace | Normal + Expanded expression | Modulation/Tabs | Center | — | `MOD PANELS` | Tab |
| Lower workspace | Normal + Expanded expression | Modulation/Tabs | Center | — | `MOD MATRIX` | Tab |
| Lower workspace | Expression | Modulation/Expression header | Center | — | `MPE` | Segment button |
| Lower workspace | Expression | Modulation/Expression header | Center | — | `STANDARD` | Segment button |
| Lower workspace | Expression | Modulation/Expression header | Center | — | Note configuration | Icon button |
| Lower workspace | Normal expression | Modulation/Expression header | Center | — | Expand expression curves | Icon button |
| Lower workspace | Expanded expression | Modulation/Expression header | Center | — | Collapse expression curves | Icon button |
| Lower workspace | MPE | Modulation/Expression curves | Center | 1 | `STRIKE` | Read-only text |
| Lower workspace | MPE | Modulation/Expression curves | Center | 2 | `GLIDE` | Read-only text |
| Lower workspace | MPE | Modulation/Expression curves | Center | 3 | `SLIDE` | Read-only text |
| Lower workspace | MPE | Modulation/Expression curves | Center | 4 | `PRESS` | Read-only text |
| Lower workspace | MPE | Modulation/Expression curves | Center | 5 | `LIFT` | Read-only text |
| Lower workspace | Standard | Modulation/Expression curves | Center | 1 | `VELOCITY` | Read-only text |
| Lower workspace | Standard | Modulation/Expression curves | Center | 2 | `PITCHBEND` | Read-only text |
| Lower workspace | Standard | Modulation/Expression curves | Center | 3 | `MOD WHEEL` | Read-only text |
| Lower workspace | Standard | Modulation/Expression curves | Center | 4 | `PRESSURE` | Read-only text |
| Lower workspace | Standard | Modulation/Expression curves | Center | 5 | `NOTE OFF` | Read-only text |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Select modulation source | Source dot |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Load curve | Icon button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Save curve | Icon button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Curve 1 | Square selector button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Curve 2 | Square selector button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Curve 3 | Square selector button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Curve 4 | Square selector button |
| Lower workspace | Expression | Modulation/Expression curves | Center | 1–5 | Expression curve | Editable graph |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `SOURCE` | Selector |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `DESTINATION` | Selector |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `AMOUNT` | Bipolar slider |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `CURVE` | Curve selector |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `DELETE` | Button |
| Lower workspace | Matrix | Modulation/Add connection | Center | — | `ADD NEW CONNECTION` | Button |
| Lower workspace | Normal | Math and Random/Tabs | Right | — | `MATH 1` | Source tab |
| Lower workspace | Normal | Math and Random/Tabs | Right | — | `MATH 2` | Source tab |
| Lower workspace | Normal | Math and Random/Tabs | Right | — | `MATH 3` | Source tab |
| Lower workspace | Normal | Math and Random/Tabs | Right | — | `MATH 4` | Source tab |
| Lower workspace | Normal | Math and Random/Tabs | Right | — | `RANDOM` | Source tab |
| Lower workspace | Math | Math and Random/Math | Right | — | Operation | Selector |
| Lower workspace | Math | Math and Random/Math | Right | — | `Source 1` | Knob |
| Lower workspace | Math | Math and Random/Math | Right | — | `Source 2` | Knob |
| Lower workspace | Math | Math and Random/Math | Right | — | `Scale Factor` | Knob |
| Lower workspace | Random | Math and Random/Random | Right | 1 | `RANDOM 1` | Source dot |
| Lower workspace | Random | Math and Random/Random | Right | 2 | `RANDOM 2` | Source dot |
| Lower workspace | Random | Math and Random/Random | Right | 3 | `RANDOM 3` | Source dot |
| Lower workspace | Random | Math and Random/Random | Right | 4 | `RANDOM 4` | Source dot |
| Lower workspace | Random | Math and Random/Random | Right | 5 | `FLIP FLOP` | Source dot |
| Lower workspace | Random | Math and Random/Random | Right | 1–5 | Output polarity | Selector |
| Note configuration | All | Mode | Center | — | `MPE` | Tab |
| Note configuration | All | Mode | Center | — | `STANDARD` | Tab |
| Note configuration | MPE | Channel settings | Center | — | `GLOBAL CHANNEL` | Selector |
| Note configuration | MPE | Channel settings | Center | — | `NUMBER OF CHANNELS` | Selector |
| Note configuration | MPE | Pitch bend settings | Center | — | `PER NOTE PITCHBEND RANGE` | Selector |
| Note configuration | MPE | Pitch bend settings | Center | — | `GLOBAL PITCHBEND RANGE` | Selector |
| Note configuration | All | Actions | Center | — | Close | Icon button |

The normal envelope and LFO groups show controls for the selected instance. In a normal state, `Envelope side` is `Left`, `LFO side` is `Right`, and each uses one occurrence. In an expanded state, both use `Full`. The expanded envelope and LFO layouts each use occurrences 1–5. The expanded LFO overview has no waveform graph.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | `AMP ENV` | Source tab |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | `ENV 2` | Source tab |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | `ENV 3` | Source tab |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | `ENV 4` | Source tab |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | `ENV 5` | Source tab |
| Lower workspace | Normal | Envelopes/Tabs | Left | — | Expand envelopes | Icon button |
| Lower workspace | Expanded envelopes | Envelopes/Header | Full | — | Collapse envelopes | Icon button |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 1 | `AMP ENV` | Source dot |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 2 | `ENV 2` | Source dot |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 3 | `ENV 3` | Source dot |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 4 | `ENV 4` | Source dot |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 5 | `ENV 5` | Source dot |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | Envelope mode | Selector |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `SYNC` | Toggle |
| Lower workspace | Expanded envelopes | Envelopes/Instance | Full | 1–5 | Envelope graph | Editable graph |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `A` | Knob |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `D` | Knob |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `S` | Knob |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `R` | Knob |
| Lower workspace | Normal envelope + Expanded envelopes | Envelopes/Instance | Envelope side | Envelope instances | `Level` | Knob |
| Lower workspace | Normal envelope | Envelopes/Instance | Left | — | Envelope graph | Editable graph |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `LFO 1` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `LFO 2` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `LFO 3` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `LFO 4` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `LFO 5` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `MULTI-MOD 1` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | `MULTI-MOD 2` | Source tab |
| Lower workspace | Normal | LFO and Multi-mod/Tabs | Right | — | Expand LFO and Multi-mod | Icon button |
| Lower workspace | Expanded LFO + Expanded Multi-mod | LFO and Multi-mod/Tabs | Full | — | `LFOS 1-5` | Tab |
| Lower workspace | Expanded LFO + Expanded Multi-mod | LFO and Multi-mod/Tabs | Full | — | `MULTI-MOD 1` | Tab |
| Lower workspace | Expanded LFO + Expanded Multi-mod | LFO and Multi-mod/Tabs | Full | — | `MULTI-MOD 2` | Tab |
| Lower workspace | Expanded LFO + Expanded Multi-mod | LFO and Multi-mod/Tabs | Full | — | Collapse LFO and Multi-mod | Icon button |
| Lower workspace | Expanded LFO | LFO and Multi-mod/LFO | Full | 1 | `LFO 1` | Source dot |
| Lower workspace | Expanded LFO | LFO and Multi-mod/LFO | Full | 2 | `LFO 2` | Source dot |
| Lower workspace | Expanded LFO | LFO and Multi-mod/LFO | Full | 3 | `LFO 3` | Source dot |
| Lower workspace | Expanded LFO | LFO and Multi-mod/LFO | Full | 4 | `LFO 4` | Source dot |
| Lower workspace | Expanded LFO | LFO and Multi-mod/LFO | Full | 5 | `LFO 5` | Source dot |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | Wave shape | Selector |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `SYNC` | Toggle |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `TRIGGER` | Toggle |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `UNI` | Segment button |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `BI` | Segment button |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `Fade` | Knob |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `Freq` | Knob |
| Lower workspace | Normal LFO + Expanded LFO | LFO and Multi-mod/LFO | LFO side | LFO instances | `Level` | Knob |
| Lower workspace | Normal LFO | LFO and Multi-mod/LFO | Right | — | Waveform | Read-only graph |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | Multi-mod mode | Selector |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `SYNC` | Toggle |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `TRIGGER` | Toggle |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `RELEASE` | Toggle |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `UNI` | Segment button |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `BI` | Segment button |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `Freq` | Knob |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | `Level` | Knob |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod graph | LFO side | — | Multi-mod curve | Editable graph |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod graph | LFO side | — | `LOOP START` | Graph handle |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod graph | LFO side | — | `SUSTAIN` | Graph handle |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod graph | LFO side | — | `LOOP END` | Graph handle |
| Lower workspace | Mode readout | Footer/Info | Left | — | `VOICE MODE` | Read-only value |
| Lower workspace | Mode readout | Footer/Info | Left | — | `PRESET SLIDE MODE` | Read-only value |
| Lower workspace | Control help | Footer/Info | Left | — | Control help | Read-only text |
| Lower workspace | All | Footer/Keytracking | Right | — | Select Keytracking source | Source dot |
| Lower workspace | All | Footer/Keytracking | Right | — | Curve 1 | Square selector button |
| Lower workspace | All | Footer/Keytracking | Right | — | Curve 2 | Square selector button |
| Lower workspace | All | Footer/Keytracking | Right | — | Curve 3 | Square selector button |
| Lower workspace | All | Footer/Keytracking | Right | — | Curve 4 | Square selector button |
| Lower workspace | All | Footer/Keytracking | Right | — | Keytracking mode | Selector |
| Lower workspace | All | Footer/Keytracking | Right | — | Keytracking curve | Editable graph |
| Lower workspace | All | Footer/Keytracking | Right | — | Keytracking piano | Piano |

### Global settings and modulation pop-up

The voice count occurs in `Poly`. The Time and `TIME SYNC` controls stay in the `Poly` layout in their dimmed state. The modulation pop-up fixture covers one connection and one empty add row.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Global | All | Title | Right | — | Close | Icon button |
| Global | All | Clock | Left | — | `EXTERNAL` | Segment button |
| Global | All | Clock | Left | — | `INTERNAL` | Segment button |
| Global | All | Tempo | Right | — | Previous tempo | Icon button |
| Global | All | Tempo | Right | — | `TEMPO` | Draggable value |
| Global | All | Tempo | Right | — | Next tempo | Icon button |
| Global | All | Tempo | Right | — | `TAP` | Button |
| Global | All | Octave switch | Left | — | Previous octave | Icon button |
| Global | All | Octave switch | Left | — | `OCTAVE SWITCH` | Read-only value |
| Global | All | Octave switch | Left | — | Next octave | Icon button |
| Global | All | Preset adjustments | Right | — | `Fine` | Knob |
| Global | All | Preset adjustments | Right | — | `Coarse` | Knob |
| Global | All | Preset adjustments | Right | — | `Level` | Knob |
| Global | All | Modes | Full | — | `VOICE MODE` | Selector |
| Global | All | Modes | Full | — | `FX MOD` | Selector |
| Global | All | Modes | Full | — | `PRESET SLIDE MODE` | Selector |
| Global | Poly | Modes | Full | — | Voice count | Selector |
| Global | All | Portamento | Left | — | `Time` | Knob |
| Global | All | Portamento | Right | — | `TIME SYNC` | Toggle |
| Modulation pop-up | All | Title | Right | — | Close | Icon button |
| Modulation pop-up | All | Connections | Center | Each connection | Modulation source | Selector |
| Modulation pop-up | All | Connections | Center | Each connection | Destination | Read-only value |
| Modulation pop-up | All | Connections | Center | Each connection | Amount | Bipolar slider |
| Modulation pop-up | All | Connections | Center | Each connection | `DELETE` | Button |
| Modulation pop-up | All | Add connection | Center | — | `ADD NEW CONNECTION` | Button |
| Modulation pop-up | Add connection open | Add connection | Center | — | Modulation source | Selector |

### Preset browser and Save As

The left library and the filter groups come before the results. The preset details and the full-width audition piano come after the results. The `Presets`, `Playlists`, and `Edit playlist` states show different results panels. An unreadable row replaces the selectable preset row in the same position. In `Playlists`, each open playlist contains its own preset rows in playlist order.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Preset browser | All | Library | Left | — | Library | Icon button |
| Preset browser | All | Library | Left | — | `Search` | Search field |
| Preset browser | All | Library | Left | — | Clear library search | Icon button |
| Preset browser | All | Library | Left | — | Reload library | Icon button |
| Preset browser | All | Library/Packs | Left | Each pack | Soundpack name | Selectable tile |
| Preset browser | All | Library | Left | — | `VISIT THE SOUNDPACK STORE` | Button |
| Preset browser | All | Filters | Center left | — | Active filter count | Read-only text |
| Preset browser | All | Filters | Center left | — | Clear filters | Icon button |
| Preset browser | All | Results/Tabs | Center right | — | `PRESETS` | Tab |
| Preset browser | All | Results/Tabs | Center right | — | `PLAYLISTS` | Tab |
| Preset browser | All | Results/Tabs | Center right | — | `EDIT PLAYLIST` | Tab |
| Preset browser | Presets + Playlists | Results/Search | Center right | — | Search results | Search field |
| Preset browser | Presets + Playlists | Results/Search | Center right | — | Clear results search | Icon button |
| Preset browser | Presets | Results/Tools | Center right | — | Sort presets | Icon button |
| Preset browser | Presets | Results/Tools | Center right | — | Show favorites | Icon toggle |
| Preset browser | Presets | Results/Tools | Center right | — | Random preset | Icon button |
| Preset browser | Presets + Playlists | Results/Preset row | Center right | Each readable result | Preset name | Load row |
| Preset browser | Presets + Playlists | Results/Preset row | Center right | Each readable result | Favorite preset | Icon toggle |
| Preset browser | Read error | Results/Preset row | Center right | Each unreadable result | File name and read error | Read-only row |
| Preset browser | Read error | Results/Scan footer | Center right | — | Scan summary | Read-only text |
| Preset browser | Read error | Results/Scan footer | Center right | — | `Refresh` | Button |
| Preset browser | Playlists | Results/Playlist | Center right | Each playlist | Playlist name and count | Expandable row |
| Preset browser | Playlists | Results/Playlist footer | Center right | — | Step caption | Read-only text |
| Preset browser | Playlists | Results/Playlist footer | Center right | — | `New Playlist` | Button |
| Preset browser | Edit playlist | Results/Playlist name | Center right | — | Playlist name | Text field |
| Preset browser | Edit playlist | Results/Playlist name | Center right | — | `Delete` | Button |
| Preset browser | Edit playlist | Results/Playlist order | Center right | Each preset | Reorder preset | Drag handle |
| Preset browser | Edit playlist | Results/Playlist order | Center right | Each preset | Playlist preset name | Read-only row |
| Preset browser | Edit playlist | Results/Playlist order | Center right | Each preset | Remove preset | Icon button |
| Preset browser | Edit playlist | Results/Playlist footer | Center right | — | `Drag a preset here to add it` | Drop target |
| Preset browser | Edit playlist | Results/Playlist footer | Center right | — | `Done` | Button |
| Preset browser | Selected preset | Info | Right | — | `LAST MODIFIED` | Read-only value |
| Preset browser | Selected preset | Info | Right | — | Preset name | Read-only text |
| Preset browser | Selected preset | Info | Right | — | Reveal preset file | Icon button |
| Preset browser | Selected preset | Info | Right | — | Preset path | Read-only value |
| Preset browser | Selected preset | Info | Right | — | `TAGS` | Read-only value |
| Preset browser | Selected preset | Info/Macros | Right | — | `Macro 1` | Knob |
| Preset browser | Selected preset | Info/Macros | Right | — | `Macro 2` | Knob |
| Preset browser | Selected preset | Info/Macros | Right | — | `Macro 3` | Knob |
| Preset browser | Selected preset | Info/Macros | Right | — | `Macro X` | Knob |
| Preset browser | Selected preset | Info/Macros | Right | — | `Macro Y` | Knob |
| Preset browser | Selected preset | Info | Right | — | `VOICE MODE` | Read-only value |
| Preset browser | Selected preset | Info | Right | — | `PRESET SLIDE MODE` | Read-only value |
| Preset browser | All | Footer | Full | — | Audition piano | Piano |
| Shell | Factory read-only + Play-only | Preset banner | Full | — | Preset source and version | Status banner |
| Shell | Factory read-only | Preset banner | Full | — | `Save As` | Button |
| SAVE AS | All | Form | Right | — | Name | Text field |
| SAVE AS | All | Form | Right | — | Description | Multiline text field |
| SAVE AS | All | Form | Right | — | Target path | Read-only value |
| SAVE AS | Existing name | Form | Right | — | Replacement warning | Read-only text |
| SAVE AS | All | Actions | Right | — | `Cancel` | Button |
| SAVE AS | New name | Actions | Right | — | `Save As` | Button |
| SAVE AS | Existing name | Actions | Right | — | `Update` | Button |

### Filter and tag chips

The browser places these groups in `FILTERS` at center left. `SAVE AS` puts the shared groups on the left. `Filter or tag side` refers to those positions. `ENGINE` and `LOCATION` belong to the browser.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Preset browser + SAVE AS | All | TYPE | Filter or tag side | — | `MPE` | Chip |
| Preset browser + SAVE AS | All | TYPE | Filter or tag side | — | `Standard` | Chip |
| Preset browser + SAVE AS | All | TYPE | Filter or tag side | — | `AUTO DETECT` | Toggle |
| Preset browser | All | ENGINE | Center left | — | `Equator` | Chip |
| Preset browser | All | ENGINE | Center left | — | `Equator2` | Chip |
| Preset browser | All | LOCATION | Center left | — | `Soundpacks` | Chip |
| Preset browser | All | LOCATION | Center left | — | `Factory` | Chip |
| Preset browser | All | LOCATION | Center left | — | `User` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Acoustic` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Analog` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Digital` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Electric` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Granular` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Hybrid` | Chip |
| Preset browser + SAVE AS | All | SOURCE | Filter or tag side | — | `Wavetable` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Bass` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Bells` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Brass` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Combination` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Drums` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Effect` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Guitar` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Keys` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Lead` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Mallet` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Orchestral` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Organ` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Pad` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Percussion` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Piano` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Pluck` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Split` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Strings` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Synth` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Texture` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Vocal` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Woodwind` | Chip |
| Preset browser + SAVE AS | All | INSTRUMENT | Filter or tag side | — | `Uncategorized` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Absolute Slide` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Attack` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Bow` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Breath` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Chord` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Complex` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Glitch` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Layered` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Motion` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Percussive` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Plucked` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Sharp` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Soft Attack` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Struck` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Sustained` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Tempo-Sync` | Chip |
| Preset browser + SAVE AS | All | ARTICULATION | Filter or tag side | — | `Unison` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Aggressive` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Airy` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Ambient` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Atmospheric` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Bright` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Buzzy` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Cold` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Complex` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Dark` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Detuned` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Dissonant` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Distorted` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Ethnic` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Fat` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Formant` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Glassy` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Membrane` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Metallic` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Noisy` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Resonant` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Rich` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Sharp` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Soft` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Vintage` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Warm` | Chip |
| Preset browser + SAVE AS | All | TIMBRE | Filter or tag side | — | `Wood` | Chip |

### Unsaved warning

This dialog keeps the requested action pending until the user chooses how to handle the edits.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Unsaved dialog | All | Title | Right | — | `X` | Icon button |
| Unsaved dialog | All | Message | Center | — | `Save the current preset before this action?` | Read-only text |
| Unsaved dialog | All | Actions | Center | — | `Save` | Button |
| Unsaved dialog | All | Actions | Center | — | `Discard` | Button |
| Unsaved dialog | All | Actions | Center | — | `Cancel` | Button |

### Selector menus

An open selector uses a menu anchored to its control. A text list gets one item for each documented choice in [Field values](FIELD_VALUES.md). The list keeps the order in that spec. The filter grid and LFO waveform menu use buttons rather than menu items.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Selector menu | Text list | Choices | Anchor | Each documented choice | Choice label | Menu item |
| Selector menu | Filter grid | Choices | Anchor | 1 | `LP12` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 2 | `LP24` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 3 | `BP` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 4 | `NOTCH` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 5 | `HP12` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 6 | `HP24` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 7 | `COMB` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 8 | `SV LP12` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 9 | `SV BP12` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 10 | `SV HP12` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 11 | `SV LP24` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 12 | `SV BP24` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 13 | `SV HP24` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 14 | `SATURATION` | Filter tile |
| Selector menu | Filter grid | Choices | Anchor | 15 | `WAVEFOLDER` | Filter tile |
| Selector menu | LFO waves | Choices | Anchor | 1 | `Square` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 2 | `Rising Sawtooth` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 3 | `Falling Sawtooth` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 4 | `Sine` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 5 | `Triangle` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 6 | `Random` | Waveform button |
| Selector menu | LFO waves | Choices | Anchor | 7 | `Random SH` | Waveform button |

### INSTALL and crop

`INSTALL` and the crop modal keep their Soundpack layout. The table records their existing control groups. The Soundpack spec defines install confirmation, progress, and recovery.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| INSTALL | All | Pack library | Left | — | `New` | Button |
| INSTALL | All | Pack library | Left | — | `Duplicate` | Button |
| INSTALL | All | Pack library | Left | — | `Delete` | Button |
| INSTALL | All | Pack library | Left | — | `Import` | Button |
| INSTALL | All | Pack library | Left | Each pack | Pack name | Selectable row |
| INSTALL | All | Pack details | Right | — | `Name` | Text field |
| INSTALL | All | Pack details | Right | — | `Pack ID` | Text field |
| INSTALL | All | Pack details | Right | — | `Version` | Text field |
| INSTALL | All | Pack details | Right | — | `Author` | Text field |
| INSTALL | All | Pack details | Right | — | `Description` | Multiline text field |
| INSTALL | All | Pack details/Cover art | Right | — | `COVER ART` | Preview |
| INSTALL | All | Pack details/Cover art | Right | — | `Select Image` | Button |
| INSTALL | All | Pack details/Cover art | Right | — | `Crop` | Button |
| INSTALL | All | Pack details | Right | — | `Save Pack` | Button |
| INSTALL | All | Presets | Left | — | Search presets | Search field |
| INSTALL | All | Presets/Preset row | Left | Each preset | Include preset | Checkbox |
| INSTALL | All | Presets/Preset row | Left | Each preset | Preset type | Selector |
| INSTALL | All | Install target | Right | — | `Target` | Read-only text |
| INSTALL | All | Install target | Right | — | `On Collision` | Selector |
| INSTALL | All | Install target | Right | — | `Install Selected` | Button |
| INSTALL | All | ROLI STUDIO PLAYER | Right | — | Studio Player EXE state | Status badge |
| INSTALL | All | ROLI STUDIO PLAYER | Right | — | Studio Player VST3 state | Status badge |
| Crop Cover Art | All | Crop frame | Center | 1 | Top left corner | Crop handle |
| Crop Cover Art | All | Crop frame | Center | 2 | Top right corner | Crop handle |
| Crop Cover Art | All | Crop frame | Center | 3 | Bottom right corner | Crop handle |
| Crop Cover Art | All | Crop frame | Center | 4 | Bottom left corner | Crop handle |
| Crop Cover Art | All | Zoom | Center | — | `Zoom` | Slider |
| Crop Cover Art | All | Actions | Center | — | `Reset Crop` | Button |
| Crop Cover Art | All | Actions | Center | — | `Cancel` | Button |
| Crop Cover Art | All | Actions | Center | — | `Apply Crop` | Button |
| Crop Cover Art | All | Title | Right | — | `Close` | Icon button |

## Rules

Solstice generates schema-owned controls from `preset-schema/2.0.11.document.json`. The [control matrix](CONTROL_MATRIX.md) is the reader view of the same data. Both appearances of a control use the same field and preset state. Routing a source or editing a modulator must not create a second copy of its value.

A read-only selector keeps its selector shape and shows the known choice label. The editor and Help use that label even when the user cannot change the choice. If the preset contains a value with no known choice, Solstice shows its stored value. If the field is absent, Solstice does not show a choice.

Solstice uses native JUCE controls for hit testing, focus, and accessibility. SVG is for fixed icons and static art, as [DESIGN.md](../../DESIGN.md#native-control-rule) specifies. Reusable controls receive typed view models and send typed actions. Services own files, plugin calls, and install jobs. This lets the editor and gallery run with fixture data.

## Acceptance

1. In a normal-width window, each page and modal shows the controls in the order in this spec. Its labels, choices, and values match the tables and [Field values](FIELD_VALUES.md).
2. Select a lower workspace tab and a modulation source on `SYNTH`. Switch to `ROUTING` and `EFFECTS`. The same tabs, source, and values stay selected.
3. Expand a wavetable source, adjust one of its sends on `ROUTING`, and return to `SYNTH`. The source remains selected, and both pages use the same source state.
4. Open a knob's modulation pop-up, add a connection, adjust its amount, then delete it. The matrix and destination ring show each change.
5. Click a browser result once to load it. If the current preset has edits, the dialog offers `Save`, `Discard`, and `Cancel`. Check that `Cancel` and a failed save keep the current edits. Check that `Save` writes the edits before the load and that `Discard` loads without a write. Save a copy and check that its name has no `*`.
6. At full scale and at the 75% floor, panels keep the same canvas bounds. The editor canvas does not reflow or scroll. Reach the same controls in the same order with visible focus. Closing a modal returns focus to its opener.
7. The component gallery and its tests cover normal, hover, focus, disabled, read-only, invalid, compact, and loading states.
8. Choose an effect type, change a setting, and move the effect with the pointer and keyboard. The selected effect and focus follow the move at both scales.
9. Switch a source type and choose a wavetable. The source row and center panel agree. Add, move, and remove a Keytracking point using the pointer and keyboard. Playing the piano leaves the curve unchanged.

## Delivery

Phase 2 supplies native controls, fixture pages, and the gallery. Phase 4 connects preset state and value edits. The replica uses those controls and gives each shared view one state across its pages.

| Phase or issue | Design | What it adds |
| --- | --- | --- |
| Phase 2 [#4](https://github.com/sabbour/solstice/issues/4) | [Reusable JUCE UI](../design/phase-2-editor-ui.md) | Native controls, fixture views, and gallery |
| Phase 4 [#6](https://github.com/sabbour/solstice/issues/6) | [Preset control wiring](../design/phase-4-preset-wiring.md) | Value states, document actions, and live performance |
| [#66](https://github.com/sabbour/solstice/issues/66) | [Equator2 layout replica](../design/equator2-replica.md) | Replica layout, controls, and editor gestures |
| [#108](https://github.com/sabbour/solstice/issues/108) | [Structural editing](../design/structural-editing.md) | Effect settings and slot moves, route edits, source choices, and Keytracking points |
| [#48](https://github.com/sabbour/solstice/issues/48) | [Lower workspace](#lower-workspace) | Equator2 shows the workspace on `ROUTING`. Solstice uses the same workspace there and on `SYNTH` and `EFFECTS`. |
| [#57](https://github.com/sabbour/solstice/issues/57) | [Preset library](PRESET_LIBRARY.md) | Folder scan, audition, read-only presets, and saves into My presets |

## Related documents

- [Solstice design system](../../DESIGN.md): Appearance and native control states.
- [Solstice mock gallery](../../.impeccable/mocks/README.md): Visual references for Solstice and its control library.
- [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure): The shell and component boundary.
