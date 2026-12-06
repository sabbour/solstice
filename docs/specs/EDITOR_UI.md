# Editor interface

You can use the same layout and gestures in Solstice that you use to shape a sound in Equator2. The controls stay in familiar places as you move between sound sources, routing, effects, and the preset browser.

## Background

Equator2 2.0.11 defines the screens, section order, control order, labels, value text, units, and interactions. [DESIGN.md](../../DESIGN.md) defines the Solstice palette, typography, icons, and control states. Solstice ships no ROLI art. The Equator2 captures stay local.

[Field values](FIELD_VALUES.md) defines value text, units, ranges, and choice lists. The [control matrix](CONTROL_MATRIX.md) lists the stored fields. A control uses its Equator2 label, not the name of its stored field. This spec defines editor layout and gestures. [Preset editing](PRESET_EDITING.md) and the [preset library](PRESET_LIBRARY.md) define file ownership, format support, and save rules.

## Behavior

### Top bar

`ONBOARDING` opens on first launch for [setup and patching](ONBOARDING.md). After setup, the same top bar stays above each editor page and the preset browser. Its reference controls are in this order from left to right:

| Label or icon | Type | Action |
| --- | --- | --- |
| Solstice wordmark | Button | Open version and credits. This takes the place of the ROLI logo. |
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
| `ABOUT SOLSTICE` | Version, `LICENSE`, `CREDITS`, `THIRD-PARTY LICENSES`, `Manual`, `Close` | The version and credits are text. Use the license links to read the Solstice license and third-party notices. `Manual` opens the manual. `Close` returns focus to the wordmark. |
| App menu | `Open…`, `Audio and MIDI Settings…`, `Animation`, `Manual`, `Support` | The first two items open a file chooser and the settings modal. `Animation` toggles interface motion. `Manual` and `Support` open in the browser. |
| Audio and MIDI settings | `AUDIO OUTPUT`: driver, device, sample rate, buffer size, `Play Test Tone`, meter. `MIDI INPUTS`: checkbox and `MPE` or `Standard` badge for each input. Then `Reset to Defaults` and `Done`. | Select the output settings and play a tone to see its level. Use the checkboxes to enable inputs. A dot shows incoming notes. `Done` closes the modal. |
| New preset | `Blank preset`, `TEMPLATES`, unsaved note, `Cancel`, `Create` | `Blank preset` is selected first and uses `init MPE`. A template row shows its type. `Create` asks before it replaces unsaved edits. `Cancel` keeps the current preset. |

The app menu opens under its icon without a scrim. The settings and New preset modals stay over the active page.

### Gestures and feedback

Controls accept the following gestures throughout the editor. Value text uses [Field values](FIELD_VALUES.md#value-model). A control gives its accessible name, value, and state.

| Control | Pointer | Keyboard |
| --- | --- | --- |
| Knob | Click to grab without changing the value. Drag vertically to change it. The value replaces the label during hover or drag. Turn the wheel for small steps. Right-click a modulation target to open its connections. | Use the arrow keys to step the value. Use the keyboard context-menu action to open the same connections. |
| Toggle, button, or tab | Click to change state, do the action, or show the page. | Press Space or Enter to activate. Use Left and Right to move between the top-bar tabs. |
| Selector | Click to open the choices. Click a choice to select it. | Press Up or Down to step through the choices without opening the menu. Stop at the first and last choices. |
| Graph or X/Y pad | Drag a point or handle to change its value. | Focus a point or handle and use the arrow keys to move it. |
| Text field or scrollable list | Click a field to type. Turn the wheel to scroll a list. Double-click a preset row to load it. | Use Tab and Shift+Tab to move focus. Use the arrow keys to move through lists. |

Double-click on a preset row is a load action. Double-click on an editable Solstice knob resets the value. A focus ring shows the control that gets the next action. A powered-off module stays visible and dim. The controls of a powered-off source still accept edits that the preset supports.

The editor distinguishes a dimmed module from a disabled, read-only, or invalid control. If a field has a stored value and no display transform, Solstice identifies the value as stored. If a field is absent from the preset, the editor does not show a substitute value. [Tooltips and context help](HELP.md) explains the state and the control.

### SYNTH

The top panel has three columns. Sources `1` to `3` sit at the left. The center holds the selected source or the waveform and spectrum analyzer. Sources `4` to `6` sit at the right. `FILTER 1` and `FILTER 2` run below the three columns. At narrow widths, the left source column, center panel, and right source column stack in that order.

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

#### Expanded wavetable source

The center panel shows controls for one source at a time. The rows in the table start at the top of the wavetable panel:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Wavetable | Waveform, `WT Pos`, `MORPH`, `Detune`, `Unison`, `Symmetry`, `Spread` | The graph shows the wave. The knobs set position and voice shape. `MORPH` toggles interpolation between cycles. |
| `FM` | First modulator, `Amount 1`, second modulator, `Amount 2` | Each modulator is a selector that starts with `None`. Each amount is a knob. |
| `RING MOD` | Ring mod source, `Amount` | The selector shows a source name, such as `Source 1`. The amount knob sets depth. The ring mod signal has its own routing sends. |
| `FILTER` | Power, response graph with type selector, `Cut`, `Res`, `Drive`, `Key`, `TONE` power, `<-`, `->`, `HPF`, `LPF` | Power and `TONE` are toggles. The arrows choose tone position. The knobs shape the response. An off filter is dimmed. |

At normal width, the type-specific panel keeps the source row in view. The content selector takes the place of a permanent wavetable slot list above the sources. The expanded state also has a layout for Noise and for unsupported source types:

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

The top panel puts Sources `1` to `3` on the left and Sources `4` to `6` on the right. The center shows filter topology above ring modulation. The last row shows filter sends and output gains. At narrow widths, the left sources, center panel, and right sources stack in that order. The [lower workspace](#lower-workspace) stays below this panel, as it does in Equator2.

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
| Slots | `1` to `6` in the `FX 1` row, `7` to `12` in the `FX 2` and dry row | Click a slot to select it. Each slot shows its effect name or `EMPTY` and a chevron. Its small power toggle enables or bypasses that slot. |
| Selected slot | Power, effect type, `Load...`, save icon, effect controls | The power toggle controls the selected slot. The type selector starts with `Empty` and `Bitcrusher`. The load selector and save icon act on one effect preset. |
| `Bitcrusher` controls | `Drive`, `Reduce`, `Crush`, `Tone`, `Level`, `Dry / Wet` | Knobs for saturation, sample-rate reduction, bit depth, low-pass tone, output level, and blend. |

The Bitcrusher knobs form three staggered rows on the right. Other types show their own controls in the same slot panel. [Field values](FIELD_VALUES.md#effects) gives the effect type order. The [routing table](FIELD_VALUES.md#routing) gives the chain choices, including the two feedback modes.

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
| `MOD MATRIX` | Source, destination, amount, and curve for each connection | Select a source or destination and adjust its amount. The matrix and the destination pop-up show the same connections. |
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
| `KEYTRACKING` | Source dot, four instance squares, mode selector, curve and piano | Select the source or the curve instance. Choose a mode, such as `Add`. Drag the curve over the `C-2` to `C8` note span. Play the keys with the pointer or press Space on a focused key. |

The [MPE piano](MPE_PIANO.md) defines note input and feedback. Its notes and gesture marks stay available in a read-only preset. A curve edit is separate from a piano gesture.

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

`SAVE AS` uses the same type and tag labels. The browser chips read in this order:

| Group | Choices in order |
| --- | --- |
| `TYPE` | `MPE`, `Standard`, `AUTO DETECT` toggle |
| `ENGINE` | `Equator`, `Equator2` |
| `LOCATION` | `Soundpacks`, `Factory`, `User` |
| `SOURCE` | `Acoustic`, `Analog`, `Digital`, `Electric`, `Granular`, `Hybrid`, `Wavetable` |
| `INSTRUMENT` | `Bass`, `Bells`, `Brass`, `Combination`, `Drums`, `Effect`, `Guitar`, `Keys`, `Lead`, `Mallet`, `Orchestral`, `Organ`, `Pad`, `Percussion`, `Piano`, `Pluck`, `Split`, `Strings`, `Synth`, `Texture`, `Vocal`, `Woodwind`, `Uncategorized` |
| `ARTICULATION` | `Absolute Slide`, `Attack`, `Bow`, `Breath`, `Chord`, `Complex`, `Glitch`, `Layered`, `Motion`, `Percussive`, `Plucked`, `Sharp`, `Soft Attack`, `Struck`, `Sustained`, `Tempo-Sync`, `Unison` |
| `TIMBRE` | `Aggressive`, `Airy`, `Ambient`, `Atmospheric`, `Bright`, `Buzzy`, `Cold`, `Complex`, `Dark`, `Detuned`, `Dissonant`, `Distorted`, `Ethnic`, `Fat`, `Formant`, `Glassy`, `Membrane`, `Metallic`, `Noisy`, `Resonant`, `Rich`, `Sharp`, `Soft`, `Vintage`, `Warm`, `Wood` |

If `AUTO DETECT` is on, the notes you play select the `MPE` or `Standard` filter. Selected chips have a selected state. The preset row shows the type icon, the user icon for a user preset, the name, and the favorite heart in that order. Click the row to select it. Double-click to load it. Click the heart to add or remove a favorite.

The browser shows three Soundpack tiles per row at normal width. The details show dates in day, abbreviated month, and year order, for example `05 DEC 2026`. A `C-2` to `C8` piano spans the bottom. You can audition with the piano or an external MIDI controller.

The [preset library](PRESET_LIBRARY.md) defines which files Solstice can list, play, or edit. An unavailable engine or library source does not become playable because the browser shows its filter. Solstice keeps its keyboard audition path: Up and Down audition a highlight, Enter keeps it, and Escape restores the prior preset. An audition that replaces an edited preset first opens the unsaved dialog.

### SAVE AS

The panel opens over the editor. The tags sit on the left so you can classify the preset before you write a copy. The name, description, and actions sit on the right:

| Side | Controls in order | Types and actions |
| --- | --- | --- |
| Left | `TYPE` with `MPE`, `Standard`, and `AUTO DETECT`, then `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` | Click to choose the type or toggle auto detect. Click to select or clear the tag chips. The groups use the browser tag order. `Uncategorized` is the initial instrument tag for a preset with no instrument tag. |
| Right | Name, description, cancel, save | Type in the two fields. The name starts with the current preset name. Cancel closes the panel and keeps the draft. Save writes the copy. If the name matches an existing preset in the target folder, the action changes from `Save As` to `Update`. |

Solstice shows the target in My presets and asks before it replaces a file. If the save succeeds, the editor returns with the saved name and no `*`. If the write fails, the current preset and its edits stay open. Factory files stay unchanged. The [preset library](PRESET_LIBRARY.md#edit-and-save) defines the save folder, type default, and save availability.

### Unsaved dialog

The dialog protects edits before a preset change. It opens when you try to load another preset from the browser or with `<` or `>`. The title is `CHANGES WILL BE UNSAVED`. It shows the text `Are you sure you want to proceed? All changes will be lost.` The reference controls read from top to bottom:

| Label or icon | Type | Action |
| --- | --- | --- |
| `X` | Close button at the top right | Close the dialog and keep the current preset and its edits. Escape does the same. |
| `CANCEL` | Left button | Keep the current preset and its edits. |
| `OK` | Right button | Discard the current edits and continue the requested preset change. |
| `IGNORE WARNINGS` | Toggle, off by default | Opt out of the warning for later preset navigation. `CANCEL` and `X` leave this setting unchanged. |

`IGNORE WARNINGS` applies to preset navigation. File replacement still requires confirmation. `NEW` and `Open` also protect the current edits. Cancel the dialog and use `SAVE` to keep edits before you switch. If a save fails, Solstice keeps the current preset and its edits.

### Right-click modulation pop-up

Right-click a modulation target knob to open a modal at the center of the window. A close `X` sits at the top right. The header names the source, destination, and amount columns. Each existing connection to the target gets one row. An empty row at the end lets you add a connection. The rows read from left to right:

| Column or action | Type | Action |
| --- | --- | --- |
| Modulation source | Selector | Choose the source for this connection. Selecting a source in the empty row adds a connection. |
| Destination | Read-only name | Show the target knob for all rows. |
| Amount | Knob or slider | Drag to set the modulation depth. |
| `DELETE` | Button | Remove the connection. |

Click `X` or press Escape to close the modal and return focus to the knob. Changes appear in `MOD MATRIX` and on the destination ring.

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

## Rules

Solstice generates schema-owned controls from `preset-schema/2.0.11.document.json`. The [control matrix](CONTROL_MATRIX.md) is the reader view of the same data. Both appearances of a control use the same field and preset state. Routing a source or editing a modulator must not create a second copy of its value.

A read-only selector keeps its selector shape and shows the known choice label. The editor and Help use that label even when the user cannot change the choice. If the preset contains a value with no known choice, Solstice shows its stored value. If the field is absent, Solstice does not show a choice.

Solstice uses native JUCE controls for hit testing, focus, and accessibility. SVG is for fixed icons and static art, as [DESIGN.md](../../DESIGN.md#native-control-rule) specifies. Reusable controls receive typed view models and send typed actions. Services own files, plugin calls, and install jobs. This lets the editor and gallery run with fixture data.

## Acceptance

1. In a normal-width window, each page and modal shows the controls in the order in this spec. Its labels, choices, and values match the tables and [Field values](FIELD_VALUES.md).
2. Select a lower workspace tab and a modulation source on `SYNTH`. Switch to `ROUTING` and `EFFECTS`. The same tabs, source, and values stay selected.
3. Expand a wavetable source, adjust one of its sends on `ROUTING`, and return to `SYNTH`. The source remains selected, and both pages use the same source state.
4. Open a knob's modulation pop-up, add a connection, adjust its amount, then delete it. The matrix and destination ring show each change.
5. Select a browser result with one click and load it with two. If the preset has edits, cancel first and check that those edits remain. Save a copy and check that its name has no `*`.
6. At normal and narrow widths, reach the controls with the keyboard and see visible focus. Narrow groups reflow or scroll without overlap. Closing a modal returns focus to its opener.
7. The component gallery and its tests cover normal, hover, focus, disabled, read-only, invalid, compact, and loading states.

## Delivery

Phase 2 supplies native controls, fixture pages, and the gallery. Phase 4 connects preset state and value edits. The replica uses those controls and gives each shared view one state across its pages.

| Phase or issue | Design | What it adds |
| --- | --- | --- |
| Phase 2 [#4](https://github.com/sabbour/solstice/issues/4) | [Reusable JUCE UI](../design/phase-2-editor-ui.md) | Native controls, fixture views, and gallery |
| Phase 4 [#6](https://github.com/sabbour/solstice/issues/6) | [Preset control wiring](../design/phase-4-preset-wiring.md) | Value states, document actions, and live performance |
| [#66](https://github.com/sabbour/solstice/issues/66) | [Equator2 layout replica](../design/equator2-replica.md) | Replica layout, controls, and editor gestures |
| [#48](https://github.com/sabbour/solstice/issues/48) | [Lower workspace](#lower-workspace) | Equator2 shows the workspace on `ROUTING`. Solstice uses the same workspace there and on `SYNTH` and `EFFECTS`. |
| [#57](https://github.com/sabbour/solstice/issues/57) | [Preset library](PRESET_LIBRARY.md) | Folder scan, audition, read-only presets, and saves into My presets |

## Related documents

- [Solstice design system](../../DESIGN.md): Appearance and native control states.
- [Solstice mock gallery](../../.impeccable/mocks/README.md): Visual references for Solstice and its control library.
- [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure): The shell and component boundary.
