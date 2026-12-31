# Editor interface

You can use the same layout and gestures in Solstice that you use to shape a sound in Equator2. The controls stay in familiar places as you move between sound sources, routing, effects, and the preset browser.

## Background

Equator2 2.5.1 defines the screens, section order, control order, labels, value text, units, and interactions. [DESIGN.md](../../DESIGN.md) defines the Solstice palette, typography, icons, and control states. Solstice ships no ROLI art. The Equator2 captures stay local.

[Field values](FIELD_VALUES.md) defines value text, units, ranges, and choice lists. The [control matrix](CONTROL_MATRIX.md) lists the stored fields. A control uses its Equator2 label, not the name of its stored field. This spec defines editor layout and gestures. [Preset editing](PRESET_EDITING.md) and the [preset library](PRESET_LIBRARY.md) define file ownership, format support, and save rules.

## Behavior

### Rename macros

In the Synth macro panel, select **Rename** to show the name fields for Macro 1, 2, 3, X, and Y. Enter a name and press Return. Escape cancels the current edit. Clear a name to show the default label. Select **Done** to return to the live controls. Names belong to the preset, so an audio device is not required.

Synth, Perform, and the loaded preset in the browser show the same labels. Undo and Redo restore each name. Saving and reopening the preset keeps the names, values, and modulation assignments. See [the rename design](../design/phase-923-macro-names.md).

### Editor canvas

The editor shows one fixed canvas with the top bar, active page, lower workspace, and open overlay. Resize scales the whole canvas, menus and tooltips included. The top bar stays on one row. The panels keep their positions and sizes relative to each other. The page has no scrollbars, except on a display too small for the 68% scale floor. There the window fills the work area and the canvas scrolls. A list can scroll inside its own panel.

Solstice opens in the largest 1461 by 972 client-ratio window that fits the work area of the monitor where Windows opens the app. The native title bar and taskbar stay visible, and the Maximize button stays disabled because native maximize would change the ratio. This rule applies to Onboarding because it has no separate window size.

At the smallest window size that the display allows, all editor controls remain visible or reachable by the canvas scroll. Pointer and keyboard actions work at each scale. Closing an overlay returns focus to the control that opened it.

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
| `SAVE AS` | Button | Open the form for a name, description, and tags. The [preset library](PRESET_LIBRARY.md#edit-and-save) defines when this action is available. |
| `NEW` | Button | Start a preset from a blank preset or a template. |
| Undo arrow, redo arrow | Buttons | Undo or redo a preset edit. Undo becomes available after an edit. Redo becomes available after an undo. |
| Waveform icon | Toggle | Show the waveform and spectrum analyzer in the `SYNTH` center panel and clear the source selection. The icon stays selected while the analyzer shows. A second click restores the last selected source, or Source 1 if none was selected. Selecting a source closes it. |
| `MASTER` | Knob | Set the app output level. Solstice stores this setting outside the preset. |
| Diamond icon | Button | Send a MIDI reset to stop held notes. |
| Menu icon | Button | Open app commands for audio and MIDI settings, the manual, and support. Solstice also keeps an `Open` command for a file outside the library. |

The preset name gains a trailing `*` after a preset edit. Playback, live macro moves, and a change to `MASTER` do not add the marker. Solstice keeps its `INSTALL` entry and the VST3 status and recovery action separate from the reference controls. They come after the menu icon at the right end of the bar. `INSTALL` is a button, and it shows the selected state while the `INSTALL` page shows. Solstice also adds the `SEABOARD` icon tab at the left end of the center group, before `<`. It opens the [Seaboard Block page](#seaboard-block-page) and shows the selected state while that page shows. The [Solstice VST3](SOLSTICE_VST3.md#what-the-daw-owns) plug-in shows the same top bar with the plug-in profile. It hides `INSTALL` and keeps its slot empty. Its badge reads `Engine Loading`, `Engine Ready`, or `Engine Error`, `Retry` takes the place of `Select VST3`, and the menu item is `MIDI Settings…`.

The bar has three groups with the measured rectangles of the reference: the wordmark, the tabs, and `GLOBAL` at the left, `SEABOARD` and the preset controls in the center, and the history, monitor, and app controls at the right. The left and right groups have no free space for a fourth page tab in every host state, so `SEABOARD` takes space from the preset name. The Solstice mark stands before the `SOLSTICE` letters. `SAVE` keeps its place while it hides, so an edit moves no control. A long preset name shortens inside its own slot, and the `*` marker stays visible. Tab moves through the left group, the preset banner, the page, the lower workspace, the center group, and the right group.

A factory preset, a preset that opens from an older format, and a play-only preset show the preset banner directly under the top bar. The banner tells the user what Save does, or why the preset is read-only, before the user tries an edit. It shows a tone dot, the source, the collection, and the version, for example `Equator2 Factory · Equator2 Fundamental · version 2.0.11`, and then the reason. A factory preset in version 2.0.11 is editable. Its banner says that Save replaces the factory file and that Save As keeps the original and saves a copy in My presets. It uses the information tone and has a banner `Save As` at the right end. This button sends the same action as `SAVE AS` in the top bar. A preset in format 2.0.6 through 2.0.10 opens as format 2.0.11. Its banner shows the source format, for example `version 2.0.9`, and says that Save writes format 2.0.11 and that a setting the older format does not store has no value until the user sets it. It uses the information tone. A play-only preset uses the warning tone and has no banner `Save As`. Another editable preset has no banner. The `INSTALL` page, the Seaboard Block page, and onboarding do not show the banner. While the banner shows, the canvas grows by the banner height and the page and lower workspace move down by the same height, so each panel keeps its measured size. The banner rectangles come from mocks 46 and 08, scaled by the mock width to the 1461 px canvas. The mocks draw a taller top bar than Equator2, so only the banner height and the right `Save As` rectangle come from the mocks. The banner starts at the Equator2 top bar edge.

Undo and redo step through the edits of the open preset. Each step is one committed preset edit. `NEW`, `Open`, and `SAVE AS` start a new history, because they replace the open preset. Solstice keeps the last 100 steps. An undo back to the saved bytes removes the `*` marker. A read-only preset has no history.

Some reference actions wait for the surface that supplies them. A click on the preset name opens the [preset browser](#preset-browser). Until the preset library supplies its list to the browser, `<` and `>` stay disabled, and their tooltip gives the reason.

The top bar opens four related surfaces. Their control groups are in this order:

| Surface | Controls in order | Types and actions |
| --- | --- | --- |
| `About Solstice` | Banner, `Close`, version, build, author, credits and `Licenses`, source code and the repository link, feedback and `GitHub Issues`, trademark note | The banner shows the wordmark. The text lines are read-only. The three links open in the browser. `Close` and Esc close the window and return focus to the control that opened it. |
| App menu | `Open…`, `Audio and MIDI Settings…`, `ROLI Setup`, `Solstice Engine`, `VST3 Engine`, `Select VST3…`, `Touch Settings`, `Manual`, `Support`, `Check for Updates`, `View Release`, `About Solstice` | The first two items open a file chooser and the settings modal. `ROLI Setup` opens the optional ROLI setup page. `Solstice Engine` and `VST3 Engine` change the [sound engine](VST3_HOST.md#change-the-engine), and a check mark shows the engine that plays. `Select VST3…` opens the VST3 file dialog. `Touch Settings` shows only when Windows reports a touch screen. It opens the Windows Settings page `ms-settings:devices-touch` and changes no setting. `Manual` and `Support` open in the browser. A Stable or Dev release build of the desktop app shows `Check for Updates`, and `View Release` after a check finds an [update](UPDATES.md). `About Solstice` replaces the menu with `About Solstice`. The plug-in menu has no ROLI Setup or engine items, because the plug-in owns neither ROLI setup nor the engine selection. The plug-in has no update items. |
| Audio and MIDI settings | `AUDIO OUTPUT`: driver, device, sample rate, buffer size, `Play Test Tone`, meter. `MIDI INPUTS`: `MPE`, `Zone`, `Member channels`, `Tuning mode`, `Maqam profile` and `Tonic` in Maqam, and a checkbox for each input. Then `Reset to Defaults`, `PRISM settings` and `Done`. | Select the output settings and play a tone to see its level. Set one MPE layout for all inputs. Use the checkboxes to enable inputs. A dot shows incoming notes. `PRISM settings` opens the [Hugging Face token controls](../../.impeccable/mocks/README.md#prism-settings). `Done` closes the modal. |
| New preset | `Blank preset`, `TEMPLATES`, unsaved note, `Cancel`, `Create` | `Blank preset` is selected first and uses `init MPE`. A template row shows its type. The first template is `init Standard`, the blank preset with the Standard type, as the `STANDARD` item of the Equator2 `NEW` menu. The other templates are the presets in the `Preset Templates` folder of the Equator2 Factory Library, which the `FROM TEMPLATE` item of Equator2 uses. The folder name gives the type. A template opens as a new unsaved preset with the template name and a new UUID. A template in an older format opens play-only. `Create` asks before it replaces unsaved edits. `Cancel` keeps the current preset. |

The app menu opens under its icon without a scrim. A click outside the menu, a click on the menu icon, and Esc close it. The settings and New preset modals stay over the active page. Esc closes each of them, and `Done` and `Cancel` close them too. Each surface gives the focus back to the control that opened it.

`Audio and MIDI Settings` sets one MPE layout for all MIDI inputs and the piano strip. ROLI Studio Player keeps one layout for all inputs too. A readback of its default state gives `mpeEnabled` on, `mpeZoneType` Lower, `mpeNumberOfChannels` 15, and `midiFirstChannel` and `midiLastChannel` 1. Solstice uses the same defaults. A lower zone has master channel 1 and member channels from 2. An upper zone has master channel 16 and member channels down from 15. `Member channels` sets 1 to 15 member channels, and `Zone` and `Member channels` are disabled while `MPE` is off. Solstice sends the MPE Configuration Message of the layout and sets the same `MPE Enabled`, `MPE Zone Type`, `MPE Number of Channels`, `MIDI First Channel`, and `MIDI Last Channel` parameters of the plugin, so the plugin keeps the same layout. With `MPE` off, the channel range is 1 to 16, so each input channel plays. A plain keyboard on channel 1 plays in the default lower zone. The settings file keeps the layout. `Tuning mode` sits under the MPE layout, because it applies with and without MPE. It selects `Standard`, `Quarter-tone keys`, or `Maqam`. In Maqam, `Maqam profile` and `Tonic` show under it with the text `50-cent approximation`, and the card grows by their row. The settings file keeps all three values, and `Reset to Defaults` restores Standard, Rast (Upper Rast), and C. While the hosted Studio Player plays, the selectors are disabled and show `Tuning modes require the Solstice engine`. [Quarter-tone mode](QUARTER_TONE.md) and [Maqam tuning](MAQAM_TUNING.md) give their behavior. The audio selectors stay disabled until the VST3 plugin is ready and the audio output is open.

`About Solstice` is a modal panel over the active page. The Solstice wordmark and the `About Solstice` menu item open it. It tells the user which build runs, who made Solstice, which licenses apply, where the source code is, and where to send feedback. Its accessible name is `About Solstice`. The banner at the top is [`assets/about/solstice-about-banner.svg`](../../assets/about/README.md). It carries the `SOLSTICE` wordmark, so the panel has no separate title. `Close` is an icon button in the top-right corner of the banner. Under the banner, the panel shows these lines in this order, centered:

| Line | Text | Link |
| --- | --- | --- |
| Version | `Version <version>` | — |
| Build | `Build <commit>` | — |
| Author | `Created by Ahmed Sabbour.` | — |
| Credits | `Made with JUCE. Solstice is MIT licensed. Licenses` | `Licenses` opens `https://github.com/sabbour/solstice/blob/<commit>/THIRD_PARTY_NOTICES.md`. |
| Source code | `Source code: github.com/sabbour/solstice` | `github.com/sabbour/solstice` opens `https://github.com/sabbour/solstice`. |
| Feedback | `Send feedback or report a problem in GitHub Issues.` | `GitHub Issues` opens `https://github.com/sabbour/solstice/issues`. |
| Trademarks | `ROLI, Equator2, and Studio Player are trademarks of their owners. Solstice is not affiliated with ROLI.` | — |

`<version>` is the full version from `SolsticeVersion.h`, for example `0.1.0-alpha.4`. `<commit>` is the seven-character Git commit of the build, for example `54fb69e`. The notices link uses the same commit, so it shows the notices that apply to this build. If the build has no Git commit, the panel hides the build line and the notices link uses `main`. The [mock](../../.impeccable/mocks/README.md#about) shows the text styles.

Solstice edits files for ROLI apps, but it is not a ROLI product. The trademark line tells the user this.

### Gestures and feedback

Controls accept the following gestures throughout the editor. Value text uses [Field values](FIELD_VALUES.md#value-model). A control gives its accessible name, value, and state.

| Control | Pointer | Keyboard |
| --- | --- | --- |
| Knob | Click to grab without changing the value. Drag up to increase and down to decrease. 110 canvas px of travel covers the full range. Horizontal travel does nothing. Ctrl+drag hides the pointer and changes the value by drag speed for fine steps. The value replaces the label during hover or drag. One wheel notch moves 3.5% of the range. Right-click a modulation target to open its connections. | Use the arrow keys to step the value. Press Shift+F10, the Windows keyboard context-menu action, to open the same connections. |
| Toggle, button, or tab | Click to change state, do the action, or show the page. | Press Space or Enter to activate. Use Left and Right to move between the top-bar tabs. |
| Selector | Click to open the choices. Click a choice to select it. | Press Up or Down to step through the choices without opening the menu. Stop at the first and last choices. |
| Fader | A click, a double-click, and Alt+click keep the value. Drag up to increase and down to decrease. 116 canvas px of travel covers the full range, and the change follows the drag distance, not the start point. Ctrl+drag hides the pointer and changes the value by drag speed for fine steps. One wheel notch moves 3.5% of the range. | Use the arrow keys to step the value. |
| Graph or X/Y pad | Drag a point or handle to change its value. | Focus a point or handle and use the arrow keys to move it. |
| Text field or scrollable list | Click a field to type. Turn the wheel to scroll a list. Click a preset row once to load it. | Use Tab and Shift+Tab to move focus. Use the arrow keys to move through lists. In the preset list, Up and Down load the previous or next preset, as the [preset navigation](#preset-browser) rules state. |

Alt+click on an editable Solstice knob resets the value to its default, as in Equator2. A double-click keeps the value. Equator2 knobs do not take keyboard focus. Solstice keeps keyboard focus and arrow steps on knobs for accessibility. A focus ring shows the control that gets the next action. A powered-off module stays visible and dim. The controls of a powered-off source still accept edits that the preset supports.

On `SYNTH` and `ROUTING`, powered-off sources and filter strips use the darker `inactivePanel` surface. The `inactiveVeil` keeps buttons, labels, graphs, and values at 60% brightness. Power switches and active controls stay at 100%. An expanded source and its local filter do not dim twice when both are off. Inactive modules on `PERFORM` also keep their power switches bright.

Controls that edit stored values still accept input. A dependent route or asset control that cannot work stays dim and rejects input. The source can still be selected, turned on, and edited where its stored value remains valid.

A knob with an active modulation route shows a movement span. The span starts and ends at the values that the route amount and transfer curve can produce. The base value stays visible as a tick. The Solstice engine shows a moving marker on supported destination knobs. [#237](https://github.com/sabbour/solstice/issues/237) tracks the remaining knobs. The VST3 engine shows only the static span because it exposes no per-destination value. The span uses the route source's dimension color and the existing control-state tokens.

An assistive tool, for example a screen reader, can read and set the text of each editable text field through the Windows UI Automation Value pattern. A new value acts like typed text and then Return, so the owner of the field gets the same commit. A read-only or disabled field reports a read-only value and keeps its text. A click from an assistive tool gives the field keyboard focus.

The editor distinguishes a dimmed module from a disabled, read-only, or invalid control. If a field has a stored value and no display transform, Solstice identifies the value as stored. If a field is absent from the preset, the editor does not show a substitute value. In an editable preset, for example an older preset that opens as format 2.0.11, an absent field shows `No value`. Its help tells the user to set a value, and the first edit adds the field to the preset. A source field is added only when it belongs to the current type of that source, so a Granular field of a Wavetable source has no control. [Tooltips and context help](HELP.md) explains the state and the control.

### Equator2 interaction record

The table records actions on Equator2 2.5.1 at 100% zoom and 144 DPI. The [gesture rules](#gestures-and-feedback) describe Solstice behavior. They do not supply missing observations. No preset was saved. Each test edit was undone, and the end state matched the start state.

The test sent pointer messages to the Equator2 window at the measured canvas points and pressed real modifier keys. Windows UI Automation gave the values, the focus, and the bounds. The cursor is the handle that Equator2 set for the point. A distance in canvas px is the distance at 100% zoom on the 1461 × 972 canvas.

The first session locked two times. A locked session covers every screen point, so Equator2 ignores pointer messages until the session unlocks. A second session with an unlocked screen used real pointer input and loaded factory presets to test loaded effects, the browser, and the unsaved dialog. Its edits were discarded, and `init MPE` was loaded again without a save. `Not recorded` entries give their own reason.

| Control | Gesture | Observed result |
| --- | --- | --- |
| Any control | Point at a control, then away | The background shows an arrow. A selector shows a pointing hand. The Info panel at the bottom left shows the help text of the control. Away from a control, the Info panel shows `VOICE MODE` and `PRESET SLIDE MODE` again. |
| Knob | Point at Source 1 `Level` | The pointer is an open hand. The value text, `-6 dB`, replaces the label. The left half of the knob cap gets lighter. |
| Knob | Press | The cap gets brighter. The value stays the same. Keyboard focus stays on the control that had it. |
| Knob | Drag | Drag up to increase and down to decrease. The value changes by 1/110 of the range for each canvas px, so 110 px covers the full range. A 20 px drag up moved `Level` from `-6 dB` to `-2.6 dB`. Only vertical travel changes the value. The pointer stays an open hand. The value text stays in the label slot during the drag and after release while the pointer stays on the knob. |
| Knob | Shift+drag | The rate is the same as a plain drag. |
| Knob | Ctrl+drag | The pointer hides. The change follows the drag speed, not the distance. A slow 5 px drag changed the value by 0.005% of the range. A plain 5 px drag changes it by 4.5%. |
| Knob | Alt+click | The value goes to its default. `Level` went from 0.6597 to 0.6615 of its range. Both values show as `-6 dB`. A drag after the Alt press leaves the value at the default. |
| Knob | Double-click, Ctrl+click, or Shift+click | No change |
| Knob | Mouse wheel | One notch up adds 3.5% of the range: `-6 dB` became `-5.3 dB`. One notch down subtracts 3.5%: `-6 dB` became `-6.8 dB`. The step is the same with Shift or Ctrl. |
| Knob | Arrow keys | A click on a knob does not move keyboard focus. The keys go to the control that has focus. With the Source 1 type selector in focus, Down changed `Wavetable` to `Sampler` in one undo step. |
| Knob | Right-click Source 1 `Level` | The modulation pop-up opens in the window over a dim editor. Its title is `Source 1 - Level`. It shows the `SOURCE`, `TRANSFER FUNCTION`, and `AMOUNT` columns, a `No Modulation` source selector, and `ADD NEW CONNECTION`. The close icon and a click outside the card close it. Esc does not close it. |
| Fader | Point at, click, wheel, and drag `Macro 1` in the fader layout | The pointer is an open hand. A drag up raises the value by 0.86% of the range for each canvas px, so the 116 px track covers the full range. The value follows the drag distance, not the start point: a drag that starts at the top, middle, or bottom of the track gives the same change. Shift+drag has the same rate. Ctrl+drag hides the pointer and did not change the value in a slow 40 px drag. A click, a double-click, and Alt+click keep the value. One wheel notch adds 3.5% of the range. |
| Stepper or arrow selector | Activate the `GLOBAL` octave arrows | Each arrow steps one octave: `+0 Oct` to `+1 Oct` and back. The tempo arrows step 1 BPM: `119 BPM` to `120 BPM` and back. UI Automation activated these arrows. Pointer clicks on them were not repeated, because UI Automation already showed the step. |
| Stepper or arrow selector | Click the source content arrows | The pointer is a pointing hand. `>` loads the next item in the content list: `Digital` became `Digital 1`. `<` loads the previous item. Each step is a preset edit with its own undo step. |
| Toggle | Click the waveform button | The center shows the analyzer, and the source selection clears. A second click keeps the analyzer. |
| Toggle | Click inside a powered-off source row | The click on Source 3 `Fine` turned Source 3 on, selected it, and showed it in the center. One undo step turned it off again. |
| Toggle | Click the Source 1 power toggle | The pointer is a pointing hand. The source turned off in one undo step. Sync toggles are not recorded. |
| Dropdown | Click the Source 1 type selector | A `SELECT ENGINE TYPE` panel opens in the window over the source header. It shows four 82 px tiles, `WAVETABLE`, `SAMPLER`, `GRANULAR`, and `NOISE`, and a close icon. The current type has the accent fill. |
| Dropdown | Click `Poly` in `GLOBAL` | The list opened under the field. `Poly` had a highlight above `Mono Retrigger` and `Mono Legato`. |
| Dropdown | Reselect `Poly` | The list closed and the field stayed at `Poly`. |
| Dropdown | Press Down, then Up, with `Poly` in focus | Down changed the value to `Mono Retrigger` without a menu. Up changed it back to `Poly`. |
| Dropdown | Click `NEW` in the top bar | A menu opens with `MPE`, `STANDARD`, and `FROM TEMPLATE`. Each row is 22 px high. A menu closes when Equator2 is not the active window. |
| X/Y pad | Drag the handle, then click in the pad | The pointer is a four-way arrow over the pad. A drag of 20 px right and 20 px up set `Macro X` to 30% and `Macro Y` to 32%, so about 66 px of travel covers the range. A click moves the handle to the point: a click at the pad centre set `Macro X` to 48% and `Macro Y` to 49%. The `Macro X` and `Macro Y` dials show the same values. |
| Wavetable content row | Click the content name, then a row | The name opens a minibrowser in the window. It shows `SOUNDPACKS`, `FACTORY`, and `USER` tabs, search, a category list, and the wavetable list in 26 px rows. The current item has the accent fill. One click on `Digi Wow` loaded it at once, and the minibrowser stayed open. A click outside the minibrowser closes it and does not reach the control under the pointer. |
| Wavetable content row | Double-click, arrow keys, Enter, or drag | A double-click loads the row, as one click does, and the minibrowser stays open. Down loads the next row and moves the highlight. Enter closes the minibrowser and keeps the loaded wavetable. A drag does not reorder the list: a 52 px drag up loaded the row under the release point. The pointer stays an arrow over the rows. |
| Mod Matrix row | Look at a row | A row has no selection state. It holds a source selector, a transfer function curve and selector, a destination selector, an amount slider with its value, and `DELETE`. The source cell shows only on the first row of each source. |
| Mod Matrix row | Point at, click, or double-click a row | A row has no hover or selection state. A click or double-click on the gap between cells changes nothing. A click on a cell opens that cell: the destination name opens the destination menu, with a category list and a submenu for each category. A drag between rows was not tried, because a row has no drag handle and no selection to drag. |
| Preset browser row | Click, double-click, arrow keys, or Enter | One click on a row loads that preset at once, and the browser stays open. The loaded row has the accent fill. A double-click loads the row, as one click does. Up and Down load the previous or next row in the filtered list. Enter does not load a row. If the open preset has edits, each of these loads first shows the unsaved dialog. |
| Tabs | Click `ROUTING`, `EFFECTS`, or `SYNTH` | The chosen tab and its top panel appeared in the next observation. The selected source and the analyzer state stayed after a round trip. Frame timing is not recorded. |
| Curve node | Drag the middle node of the `GLIDE` curve up 20 px | The node moved and the curve bent at once. One undo step restored the curve. The pointer shape is not recorded. |
| Envelope node | Point at, then drag `AMP ENV` nodes | The pointer is an open hand over a node and an arrow over the rest of the graph. A 20 px drag right on the decay node changed `Decay` from `3 s` to `3.54 s`. A 20 px drag down on the sustain end node changed `Sustain` from 95% to 86%. The knobs below the graph showed the new values. |
| Routing cell or diagram | Click the `PARALLEL` filter configuration tile | The selected configuration changed at once, in one undo step. Drags on the routing page are not recorded. |
| Piano or Keytracking note strip | Click the Keytracking note strip | The strip and its curve did not change. Drags and the browser piano are not recorded. |
| Button | Click `GLOBAL`, then click it again | The first click opens the card over the editor. The second click closes it. |
| Button | Close `GLOBAL` with its close icon, Esc, or a click outside the card | Each action closes the card. Keyboard focus then goes to the first control of the page, not to `GLOBAL`. |
| Button | Click the top bar menu and `Preferences` | The menu opened at the right edge. `Preferences` replaced the menu contents and showed a Zoom field at `100%`. |
| Button | Click the top bar menu and `Audio & MIDI Settings` | The menu contents change to the `AUDIO & MIDI SETTINGS` page with a back arrow. A click on the menu icon closes the page. |
| Effect slot | Click a card | The card becomes the selected slot: the toggle under the card lights, and the inspector shows the effect of that slot. In Equator2 this selection adds `*` to the preset name and an undo step. An empty slot shows the `Empty` inspector header with no controls. |
| Effect slot | Click the type selector on a card or in the inspector | A `SELECT EFFECT TYPE` panel opens over the lanes with 17 tiles: `COMPRESSOR`, `NOISE GATE`, `BITCRUSHER`, `SIMPLE DIST`, `MODEL DIST`, `EQ`, `FILTER`, `CHORUS`, `FLANGER`, `PHASER`, `SIMPLE DELAY`, `MODEL DELAY`, `GRAIN DELAY`, `ROOM REVERB`, `BIG REVERB`, `UTILITY GAIN`, and a wide `EMPTY` tile. The current type has the accent fill. One click on a tile loads that type into the slot and closes the panel. |
| Filter type | Click the response well of `FILTER 1` | The pointer is a pointing hand. A `SELECT FILTER TYPE` panel opens with 15 tiles: `LP12`, `LP24`, `SV LP12`, `SV LP24`, `HP12`, `HP24`, `SV HP12`, `SV HP24`, `BP`, `SV BP12`, `SV BP24`, `NOTCH`, `COMB`, `SATURATION`, and `WAVEFOLDER`. One click on a tile sets the type and closes the panel. |
| Modulation source tab | Click an envelope or LFO tab, then click it again | The first click shows the tab and outlines it in the source color. The outlined tab is the active modulation source. A second click on the outlined tab removes the outline. A filled dot on a tab marks a source that has a connection. Only envelope and LFO tabs gave an active source. A click on a macro dot or on a `MOD PANELS` title left the sources inactive. |
| Knob outer ring | Point at the ring with an active source, then drag | Between 19 and 22.5 canvas px from the knob center, the pointer is an up-down arrow. A drag up adds a connection from the active source to the knob, or raises the amount of the existing connection, by 0.9 for each canvas px: a 20 px drag added `LFO 1` to Source 1 `Level` with amount 18. The ring shows the amount as an arc in the source color. The knob value stays the same. Without an active source, the ring acts as the knob. A drag from a tab or its dot onto a knob does not add a connection. |
| Modulation source tab | Right-click the `MULTI-MOD 1` tab, then the `AMP ENV` tab | A pop-up titled with the source name opens, such as `Multi-mod 1` or `Amp Envelope`. Each connection from the source has one row: a transfer function preview with `Edit`, a destination selector, an amount slider, and `DELETE`. `Edit` opens the transfer function graph of the row. The destination selector opens a group menu, such as `Filter 1` or `Output Routing`, and each group opens a submenu of its controls. An empty row with `No Destination` and `ADD NEW CONNECTION` follows the rows. |
| Knob | Use the modulation pop-up to add and delete a connection | The `SOURCE` selector opens a category menu: `Envelope`, `Glide`, `Keytracking`, `LFO`, `Lift`, `Macro`, `Math`, `Multi-mod`, `Press`, `Random`, `Slide`, and `Strike`. Each category opens a submenu of its instances, such as `LFO 1` to `LFO 5`. After a choice, `ADD NEW CONNECTION` becomes active. A click adds a row with amount 50, a linear transfer curve with `Edit`, an amount slider, and `DELETE`. A new empty source row with `REVEAL CONNECTION` stays below it, and the card grows upward by 36 px for each row. `DELETE` removes the row at once, and the card stays open. |
| Unsaved dialog | Load another preset while the open preset has edits | A dialog titled `CHANGES WILL BE UNSAVED` opens over a dim window. It says `Are you sure you want to proceed? All changes will be lost.` It has `CANCEL` and `OK`, a close icon, and an `IGNORE WARNINGS` toggle that is off. `CANCEL`, the close icon, and Esc keep the open preset and its edits. `OK` discards the edits and loads the chosen preset. Equator2 has no `Save` choice in this dialog. |
| Effect slot | Drag a loaded card onto another slot | The pointer is an open hand over a card. During the drag, the card lifts and follows the pointer, and the source slot shows the card dimmed. A drop on a loaded slot swaps the two effects: Phaser in slot 1 and Flanger in slot 2 traded places. A drop on an empty slot moves the effect and leaves its old slot empty, also between lanes: slot 4 moved to slot 8. The selected slot follows the moved effect. A short drag inside the same card does nothing. |

Hardware MPE behavior needs a separate test with a compatible controller. These desktop actions do not give hardware evidence.

### Equator2 source-selector analysis

The Equator2 2.5.1 binary connects the four Random rows and the Flip Flop row to the shared modulation source selector. Each Random row supplies its own instance. Flip Flop supplies its own source. A click requests that source, and a second click requests that the selection clear.

The Keytracking selector uses the selected curve instance. When Keytracking is active, a change of curve instance requests the new source instance. The selector uses the same select and clear path as the Random rows.

The [live check for #722](https://github.com/sabbour/solstice/issues/722) used the Synth view of Equator2 2.5.1 with `3 is the Analog Number`. Each press and release moved the pointer by one pixel. The first press and release highlighted the source. A drag on the Source 1 Pan ring then added the connection shown in `MOD MATRIX`.

| Source | Source 1 Pan drag | Matrix amount | Source 2 Pan drag after the second press and release |
|---|---|---|---|
| Random 1 | 51 px up | +45 | 51 px up |
| Flip Flop | 68 px up | +59 | 51 px down |
| Keytracking 2 | 68 px up | +59 | 27 px up |

For all three sources, the second press and release cleared the highlight. The Source 2 drag changed the base Pan value and added no connection. The amounts above describe those drags, not default amounts.

### SYNTH

The top panel has three columns. Sources `1` to `3` sit at the left. The center holds the selected source or the waveform and spectrum analyzer. Sources `4` to `6` sit at the right. `FILTER 1` and `FILTER 2` run below the three columns.

On first entry to `SYNTH`, Source 1 is expanded and the analyzer is off.

The analyzer uses the same center panel as the expanded source. It shows two graphs in order:

| Label | Type | Content |
| --- | --- | --- |
| `WAVEFORM` | Read-only graph | Shows the output signal over time. |
| `SPECTRUM` | Read-only graph | Shows signal level in dB and frequency in Hz or kHz. |

The analyzer reads the latest live output at the editor feedback rate. The waveform aligns a steady tone at a rising zero crossing. The spectrum uses a 20 Hz to 20 kHz log axis and a -72 dB to 0 dB level axis. When the output stops, each graph returns to the static analyzer model. A selected source keeps its static shape until an engine supplies source-specific feedback.

The source rows, filters, and lower workspace stay in place while the analyzer is open. A click on a source number badge or on the background of a source row selects that source and closes the analyzer. A 3 px accent line then marks the top of the center panel. A second click on the badge of the selected source clears the selection and shows the analyzer again. The top-bar waveform button restores the last selected source, or Source 1 if none was selected. A click inside a powered-off source row also turns that source on, as in Equator2. That power change is a preset edit with its own undo step.

#### Source rows

Each row has a header and a sound control row. The header is one line on each side, as in Equator2, and the row has no separate title. The right column mirrors the left. The content selector opens a small browser for the current source type.

| Row | Left column, in order | Right column, in order | Types and actions |
| --- | --- | --- | --- |
| Header | Power, source type, content name, `<`, `>`, number, `M`, `S` | `M`, `S`, number, power, source type, content name, `<`, `>` | Power, `M`, and `S` are toggles. The two selectors choose the source type and content. The arrow buttons step through content. Click the number badge or the row background to expand the source. |
| Sound controls for wavetable, sampler, and granular | `Coarse`, `Fine`, keyboard icon, `<>` icon, waveform or sample graph, `Pan`, `Level` | `Level`, `Pan`, graph, keyboard icon, `<>` icon, `Coarse`, `Fine` | The named sound controls are knobs. The stacked icons are toggles for pitch keytracking and Pitch Bend or Glide. The Pitch Bend or Glide toggle is on when the preset has the `Glidetracking:0` to `Source N:1` connection. It adds or removes that connection with weight 1.0. In a read-only preset, the toggle is disabled. The graph shows the source shape while idle. During a note, the Solstice engine shows a live trace of this source only. |
| Sound controls for noise | `Width`, `Density`, graph, `Pan`, `Level` | `Level`, `Pan`, graph, `Width`, `Density` | The named sound controls are knobs. The header content selector shows the noise type. The row has no content arrows or pitch controls. |

The type selector shows `WAVETABLE`, `SAMPLER`, `NOISE`, or `GRANULAR` in its closed state. The menu order is `Wavetable`, `Sampler`, `Noise`, `Granular`. The noise choices are `White`, `Pink`, and `Crackle`. `M` mutes a source before it reaches routing but leaves it available for cross-modulation. `S` solos a source. The expanded row has an accent on its number badge and its left edge.

Sampler and Granular sources keep their type and content visible. For these sources, the content selector lists the instruments of the sample sets on this computer and the instrument that the preset stores. An instrument whose sample set is not on this computer shows the unavailable state. You cannot choose it, and the `<` and `>` arrows go past it. When the preset stores that instrument, the row shows its name, and the help says that its sample set is not on this computer. When Solstice cannot change the instrument, for example in a read-only preset, the content selector is read-only. Its help still says when the sample set of the stored instrument is not on this computer. Solstice keeps the stored preset reference.

The type selector switches a source among Wavetable, Sampler, Noise, and Granular. The source row and center panel change to the new type at the same time. The source stays selected. The confirmation lists type-specific controls that reset and routes that no longer have a target. The preset planner can block a type change. The editor then shows the reason and keeps the stored type.

#### Source previews

Before you play a note, each source row and its expanded graph show the selected sound. This works in both the desktop editor and Solstice VST3. A wavetable shows its current cycle. Sampler and Granular show the sample shape. Noise shows a short signal from the selected generator. A source with power off keeps its dim preview.

When you change sounds, the graph clears the old shape. If Solstice cannot read the new sound, the graph stays empty. During playback, each active graph shows its own signal. After the note ends, the [source preview](../design/phase-980-source-previews.md) returns. The analyzer shows the mixed output.

#### Content browser

A click on the content name of a Wavetable, Sampler, or Granular source opens the content browser over the source area. Equator2 calls it the minibrowser. Its top is level with the top of the source row. For Sources 1 to 3, it opens to the right of the content arrows. For Sources 4 to 6, it opens to the left of the content name. Wavetable and sample sources use the same browser, so you learn it once. Before this browser, Solstice showed one flat list that had no categories and no search. That list also left out the wavetables that Equator2 keeps in its program file, and the VST3 editor showed only the content of the open preset. The browser lets you find one item among more than 500 wavetables and 570 sample sets, in the same place as Equator2.

The header has the `SOUNDPACKS`, `FACTORY`, and `USER` filters, a search field, a refresh button, and a close button. Each filter is a toggle. When no filter is on, the browser shows all items. When the browser opens, the filter of the current item is on, and the list scrolls to the current item. `SOUNDPACKS` shows the content of the installed Soundpacks and lists the Soundpack names, so you can show one pack. `FACTORY` shows the Equator2 Factory Library and the wavetables in the Equator2 program. `USER` shows the files that you added. The search field filters by name, category, and Soundpack name. The refresh button scans the Factory Library, the Soundpacks, and the user folders again, so a new install shows without a restart.

The left column lists the categories of the shown items. For wavetables, Solstice uses the Equator2 categories: `Single Cycle`, `Acoustic`, `Additive`, `Analog`, `Basics`, `Digital`, `Equator1`, `FM`, `Glitch`, and `Vocal`. `Single Cycle` is first and holds `Pulse`, `Sawtooth`, `Sine`, `Square`, and `Triangle`. `Equator1` holds `Digital 1` to `Digital 44`. These two categories have no files. Equator2 keeps them in its program, and the preset stores their IDs, for example `sine` and `digital_3`. The Factory Library folder of a wavetable gives its category. A Soundpack or user wavetable gives the category in its file. For sample sets, the categories are the Factory Library folders, for example `Analog Synth`, `Brass`, `Effect`, `Keys`, `Strings`, and `Woodwind`, and also `Equator1` and `Granular`. A Soundpack or user sample set is `Granular` when its file marks a Granular set, and `Uncategorized` in the other cases. A click on a category shows only that category. A second click shows all categories again. The right column lists the items in name order in 26 px rows. The current item has the accent fill.

One click on an item loads it at once, and the browser stays open for the next choice. A double-click does the same. Down and Up load the next or previous row. Enter closes the browser and keeps the loaded item. Escape, the close button, a click outside the browser, or a click on the content name closes it. A click outside does not reach the control under the pointer. The `<` and `>` arrows of the source row step through the same list without the browser. An item that is not available, for example a stored sample set with no local files, shows the disabled state and cannot load.

The drop target under the category list shows `DROP WAVETABLES HERE` or `DROP SAMPLES HERE`. Drop WAV, AIFF, or FLAC files on it to add them to your user content. Solstice converts each wavetable file into an `.equatorwavetable` file in `Documents\ROLI\Equator2\Samples\Wavetables`. A file of 2048 samples or less becomes one cycle. A longer file must hold whole cycles of 2048 samples, up to 256 cycles. Solstice converts each sample file into a sample set in `Documents\ROLI\Equator2\Samples\<name>`: an `.roliinstrument` file with one region over all keys and its root at C3, and an `.roliaudio` file with the audio. A new file never replaces an old file. After the conversion, the browser scans again, and the first new item loads into the source. A file that Solstice cannot convert shows a message with the reason.

The footer shows the file path of the current item, or the user folder on the `USER` filter. A built-in wavetable has no path. The folder button opens the file location in File Explorer. It makes the user folder if it is missing.

A choice writes the item ID and its name into the source slot of the preset, in the same form that Equator2 writes. A built-in wavetable stores its lowercase ID and its name, for example `id="pulse" name="Pulse"`. The engine plays the new item at once. When you save, Equator2 opens the preset with the same item, if the file is in the Factory Library, an installed Soundpack, or the user folder. If the preset refers to missing content, the row shows the stored name, and the browser lists it with the disabled state when it has no local file.

The desktop app and the VST3 editor scan the content folders on a worker thread when the editor first opens, after an install, and after a refresh or a file drop.

#### Expanded wavetable source

The center panel shows controls for one source at a time. The rows in the table start at the top of the wavetable panel:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Wavetable | Waveform, `WT Pos`, `MORPH`, `Detune`, `Unison`, `Symmetry`, `Spread` | The graph shows the wave. The knobs set position and voice shape. `MORPH` toggles interpolation between cycles. |
| `FM` | First modulator, `Amount 1`, second modulator, `Amount 2` | Each modulator is a selector that starts with `None`. Each amount is a knob. |
| `RING MOD` | Ring mod source, `Amount` | The selector shows a source name, such as `Source 1`. The amount knob sets depth. The ring mod signal has its own routing sends. |
| `FILTER` | Power, response graph with type selector, `Cut`, `Res`, `Drive`, `Key`, `TONE` power, `<-`, `->`, `HPF`, `LPF` | Power and `TONE` are toggles. The arrows choose tone position. The knobs shape the response. An off filter is dimmed. |

The type-specific panel keeps the source row in view. The content selector takes the place of a permanent wavetable slot list above the sources. The expanded state also has a layout for Noise, Sampler, and Granular sources:

| Source type | Controls in order | Types and actions |
| --- | --- | --- |
| `NOISE` | Noise graph, noise type, `Width`, `Density`, `FILTER` | The graph shows the source signal. A selector chooses the noise type. Two knobs set its width and density. The source filter uses the same controls as the wavetable source filter. |
| `SAMPLER` | Sample graph with the content name, `Start Offset`, `+12DB BOOST`, `FILTER` | The graph shows the selected local sample across the group, with the content name at its lower right and a line at Start Offset, as in Equator2. The content selector in the source row changes the instrument. The `Start Offset` knob changes the sample start. The `+12DB BOOST` switch sets Normalisation Gain to `+12dB` when it is on and to `0dB` when it is off. |
| `GRANULAR` | Sample graph with the grain window and the content name; left column `Sample Index`, `MODE` (`NOTE`, `INDEX`), `Direction`; middle column `Scan Rate`, `Position`, `Rnd. Pos.`, `Rate`, `SYNC`, `Size`, `Shape`, grain shape preview, `Tilt`; right column `Stereo Width`, `UPDATE PITCH`, `Rnd. Pitch`; `FILTER` | The layout follows the Equator2 Granular panel. The graph shows the selected local sample. A light band marks the grain window, from Position minus Rnd. Pos. to Position plus Rnd. Pos., where new grains start. The content selector in the source row changes the instrument. Each knob and switch changes its Granular setting and shows the Equator2 unit: Rate from `1.00 Hz` to `100.00 Hz`, or a beat division from `4 beats` to `1/32 beats` while `SYNC` is on; Size from `x0.10` to `x16.00`; Scan Rate from `-2.00` to `+2.00`; Direction from `100:0` (all grains in reverse) to `0:100` (all grains forward); Rnd. Pitch from `0.00 st` to `24.00 st` to each side of the note; and the other knobs in percent. `MODE` selects whether the played note or `Sample Index` picks the sample of a multisampled instrument. The grain shape preview draws the grain volume envelope from Shape and Tilt with the window that the synth plays, and takes no input. |

A Sampler or Granular source shows only the fields that the preset stores. A source of a type that Solstice does not know shows its type and content in the read-only state, a `READ-ONLY` badge, and the reason. Solstice keeps its stored settings. A powered-off source draws its expanded panel with the disabled colors. Its controls keep the stored values and still accept edits.

#### Shared filter strips

The two filter strips use the same controls. `FILTER 1` sits to the left of `FILTER 2`. The controls read left to right:

| Position | Label or icon | Type and action |
| --- | --- | --- |
| 1 | Power and `FILTER 1` or `FILTER 2` | Toggle the filter. An off filter is dimmed except for its power switch. Its controls still accept edits. |
| 2 | Response graph and type, for example `LP12` | Show the response and open the [filter type tile grid](FIELD_VALUES.md#filters-and-keytracking). |
| 3 | `Cut`, `Res`, `Drive`, `Key` | Knobs for cutoff, resonance, drive, and the amount of pitch tracking. |
| 4 | `TONE`, `PRE`, `POST` | Toggle the tone stage and select its position. |
| 5 | `HPF`, `LPF` | Knobs for the high-pass and low-pass cutoff in the tone stage. |

### ROUTING

The top panel puts Sources `1` to `3` on the left and Sources `4` to `6` on the right. The center shows filter topology above ring modulation. The last row shows filter sends and output gains. The [lower workspace](#lower-workspace) stays below this panel, as it does in Equator2.

The source rows reuse the [source header](#source-rows) without its expansion control. A source number identifies the row. The number shows the selected `SYNTH` source, but a click on it or on the row selects nothing. The header uses one line on both sides, so the rows have no title. The rows omit the sound graph and pitch controls. Noise still uses its noise type selector in place of content and arrows. A content choice in a `ROUTING` header changes the same source content as in `SYNTH`. The source sends are only on `ROUTING`.

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Source rows | Power, type, content, `<`, `>`, source number, `M`, `S` on the left. `M`, `S`, source number, power, type, content, `<`, `>` on the right. Each row has `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, `Dry`. | Use the header as in `SYNTH`. Drag the five send knobs to set the level into each path. |
| `FILTER CONFIGURATION` | `SERIAL`, `PARALLEL`, `SUMMED`, `MIXED` | Four diagrams that show how the two filters connect. Click a tile to select a configuration. |
| `RING MOD` | `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, `Dry` | Five knobs for the summed ring mod signal. |
| `FILTER 1` | `FX 1`, `FX 2`, `Dry` | Three knobs for the first filter output. |
| `OUTPUTS (VCAS)` | `FX 1`, `FX 2`, `Dry` | Three knobs for the levels of the summed signals before the effects or dry output. |
| `FILTER 2` | `FX 1`, `FX 2`, `Dry` | Three knobs for the second filter output. The section dims when the filter is off. |

A filter send draws its value arc in the bright ink, and an FX or dry send draws a grey arc, as the ROUTING mock shows. These colors come from the Solstice tokens. A send with a modulation connection has a dashed ring outside its dial. The sends of a source that is off and the outputs of a filter that is off use the disabled state and accept no edit. Their power switches stay live. In the `SERIAL` configuration, Filter 1 feeds Filter 2, so the `Filter 2` sends of the six sources and the ring mod use the disabled state and accept no edit. The Equator2 manual says: "All sends to Filter 2 are disabled." The other configurations keep these sends live. The `RING MOD` title has no power switch, because Equator2 shows no control for the stored `Ring Mod Enabled` field. Solstice keeps the stored bytes of that field. The `FILTER CONFIGURATION` tiles show and edit the stored choice, as in the [interaction record](#equator2-interaction-record). [#691](https://github.com/sabbour/solstice/issues/691) tracks the completed playback work. The [routing values](FIELD_VALUES.md#routing) give the gain scale for every send. `Input 1` and `Input 2` in the field IDs are the `FILTER 1` and `FILTER 2` outputs.

The send dials show static modulation rings without live markers. [#237](https://github.com/sabbour/solstice/issues/237) tracks live markers for the remaining destination knobs.

### EFFECTS

The top panel puts chain settings along the top, lane inputs on the left, slots in the center, and the selected slot on the right. The lower workspace stays available while you edit effects. The controls follow this order:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Chain header | `EFFECTS BYPASS`, `CONFIGURATION`, `Load...`, save icon | Toggle bypass for all effects. The routing choice is read-only. Load and save chain preset files. |
| Lane inputs | `FX 1`, `FX 2`, `DRY` | Three gain knobs. Use the [routing value format](FIELD_VALUES.md#routing). |
| Slots | `1` to `6` in the `FX 1` row, `7` to `12` in the `FX 2` and dry row | Select a slot to show its effect in the inspector. Each slot shows its effect name or `EMPTY` and a chevron. Its small power toggle enables or bypasses that slot. |
| Selected slot | Power, effect type, `Load...`, save icon, effect controls | The power toggle controls the selected slot. Choose a type to load its settings or `Empty` to remove the effect. Load and save presets for the selected effect. |
| `Bitcrusher` controls | `Drive`, `Reduce`, `Crush`, `Tone`, `Level`, `Dry / Wet` | Knobs for saturation, sample-rate reduction, bit depth, low-pass tone, output level, and blend. |

The chain file actions use the [owned-slot preset plan](PRESET_FORMAT.md#standalone-effect-chain-format). The reference Mixed load clears an explicit empty slot and preserves Effects Bypass and FX 1 gain. The editor preserves routing and refuses a different routing configuration. The behavior of feedback amount and target modulation routes remains unproven.

The Bitcrusher knobs form three staggered rows on the right. Other types show their own controls in the same slot panel. [Field values](FIELD_VALUES.md#effects) gives the effect type order. The [routing table](FIELD_VALUES.md#routing) gives the chain choices, including the two feedback modes.

The chain `Load...` selector and save icon work in the desktop and plug-in editors. [#708](https://github.com/sabbour/solstice/issues/708) tracks chain preset files. Load applies all twelve slots in one edit and keeps the current routing. It refuses a different routing choice. Save writes a new `.equatoreffectchain` file and does not replace an existing file. Cancellation, invalid input, or a changed preset leaves the target unchanged. A host restore that arrives while the chooser is open leaves the file uncreated. The [standalone chain format](PRESET_FORMAT.md#standalone-effect-chain-format) records the structure and lossless codec.

The selected effect has separate Load and Save controls in the desktop and plug-in editors. [#710](https://github.com/sabbour/solstice/issues/710) tracks effect preset files. Save writes a new `.equatoreffect` file and refuses an existing path. Load applies the settings to a slot of the same type and keeps its power state. In the [Equator2 capture](https://github.com/sabbour/solstice/issues/710#issuecomment-8217909828), the target Bitcrusher stayed off.

Cancellation, a different effect type, or an invalid file leaves the preset unchanged. A host restore cancels a pending Save and blocks new file actions until the editor shows the restored preset. See the [single-effect format](PRESET_FORMAT.md#single-effect-preset) and [codec design](../design/phase-710-effect-codec.md).

In both editors, `CONFIGURATION` offers Mixed, Parallel, Mixed with Feedback, and Parallel with Feedback, in that order. The selector changes `Effect Routing Type` to `0`, `1`, `2`, or `3`, respectively. The sound follows the selected route. Save and reopen keep the choice and all unrelated preset bytes. A read-only preset shows the stored choice and disables the selector.

To change the order of the effects, drag a loaded slot to another position in either lane. The drop highlight shows the destination. A drop on an empty slot moves the effect. A drop on a loaded slot swaps the two effects. The slot menu gives the same move from the keyboard. After the move, the selection and the keyboard focus follow the effect.

To change the type, click the effect name on a slot card or the type selector in the inspector. The card opens `SELECT EFFECT TYPE` to its right or, near the right edge, to its left. The inspector opens the same panel over the lanes. The panel stays inside the visible editor after you zoom or scroll.

The tile of the current type has the accent fill. Click a tile to load that type into the slot, or click `EMPTY` to remove the effect. From the keyboard, press Alt+Down on a focused card, or Return or Space on the inspector selector. Use the arrow keys to move between tiles and Return to choose one. Esc closes the panel and keeps the type.

When you change the type of the selected slot, the slot stays selected. The new type can remove settings that routes use. In that case, the inspector names the affected routes and offers **Apply** and **Cancel**.

The lane grid and the inspector keep their fixed positions on the [#66 canvas](https://github.com/sabbour/solstice/pull/102). A type choice replaces only the inspector controls. The surrounding panels do not move. The editor keeps the same arrangement at full scale and at the 75% floor. The type menu, the route pop-up, and the curve gestures use the same canvas coordinates as their controls.

### Lower workspace

One lower workspace stays under `SYNTH`, `ROUTING`, and `EFFECTS`. It keeps the same values, selected tabs, and modulation source as you move between those pages. This lets you adjust a send or an effect without losing your place in the modulation controls. The browser replaces this workspace with its own piano.

#### First row

`MACROS` is on the left, the modulation tabs are in the center, and Math and Random are on the right. The controls in each group are in this order:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| `MACROS` | Reset icon, `Macro 1`, `Macro 2`, `Macro 3`, `Macro X`, X/Y pad, `Macro Y`, fader/dial icon | Reset the macros with the icon. Drag a knob or the pad handle to play the sound. The last icon switches between fader and dial layouts. |
| Modulation tabs | `MOD PANELS`, `MOD MATRIX` | Switch the first row between the source panels and the [route inspector](#inspect-routes-in-mod-matrix). |
| `MOD PANELS` header | `MPE`, `STANDARD`, gear icon, expand icon | Switch the source set for the five expression curves. Open note settings with the gear. Open a larger view with the expand icon. |
| Expression curves | `STRIKE`, `GLIDE`, `SLIDE`, `PRESS`, `LIFT` | Each curve has a source dot, load icon, save icon, a selector with four squares, and a graph. Each gesture stores four curves. Click a square to show one of them. A square without a stored curve is disabled. In `Standard`, only Curve 1 is available, and it shows the empty state. Drag an inner point between its neighbours. The first and last points stay in place. Double-click the graph to add a point, and press Delete to remove the selected inner point. |
| `MOD MATRIX` | Search, `SOURCE`, `TRANSFER FUNCTION`, `DESTINATION`, `AMOUNT`, `DELETE` and the add row. | Expand a source to inspect its routes. Use `Edit` to open the [transfer card](#open-the-transfer-function-card). |
| Math and Random tabs | `MATH 1`, `MATH 2`, `MATH 3`, `MATH 4`, `RANDOM` | Click a tab to show its controls. The dot identifies a modulation source. |
| Math controls | Operation selector, `Source 1`, `Source 2`, `Scale Factor` | Choose the operation, such as `Add`. Turn the three knobs to set the two inputs and the output scale. |
| Random controls | `RANDOM 1`, `RANDOM 2`, `RANDOM 3`, `RANDOM 4`, `FLIP FLOP` | Each source has a source dot and a polarity selector. The choices are `Bipolar` and `Unipolar`. |

The expression curve load and save icons use `.equatorcurve` files in both editor profiles. Select a gesture and a curve square first. Load applies to that slot as one undo step. Save writes that slot, including an empty curve. A read-only preset disables Load. A play-only preset disables both actions. Cancel, invalid input, a changed selection or live document revision, or an existing save destination leave the preset and existing file unchanged. The [curve file format](PRESET_FORMAT.md#expression-curve-files) defines the supported shapes and the proven Strike-to-Glide import.

The fader layout replaces the five macro knobs with vertical faders. Each fader shows its value above the control. The X/Y pad stays in the same control group.

The `STANDARD` curves use neutral colors. The curve groups read `VELOCITY`, `PITCHBEND`, `MOD WHEEL`, `PRESSURE`, and `NOTE OFF`. They use the same control types and order as the MPE curves.

The gear opens `NOTE CONFIGURATION`. The panel has these controls:

| Label | Type |
| --- | --- |
| `MPE`, `STANDARD` | Mode tabs |
| `GLOBAL CHANNEL`, `NUMBER OF CHANNELS`, `PER NOTE PITCHBEND RANGE`, `GLOBAL PITCHBEND RANGE` | Selectors in the `MPE` tab |
| MIDI channel and pitch bend range | Selectors in the `STANDARD` tab |
| Close | Icon button |

Select `MPE` for a global channel of 1 or 16 and 1 to 15 adjacent member channels. Both channels 1 and 16 play notes in either zone, as in [Equator2](https://github.com/sabbour/solstice/issues/715#issuecomment-8254236980). A member bend affects that channel. A global bend affects the global channel and each member. For example, with global channel 1 and two members, channels 1, 2, 3 and 16 play. A bend on channel 1 affects channels 1, 2 and 3.

Select `STANDARD` for all channels or one channel from 1 to 16. Each accepted channel has its own bend. Each range is in semitones. Select 0 through 12, then 24, 36, 48, 60, 72, 84 or 96.

The desktop saves the settings with its MIDI layout. Each plug-in instance saves them with the DAW project. Changing presets leaves the settings in place. These controls do not edit preset bytes or mark a preset as changed. The card is read-only with Studio Player because it controls the Solstice engine.

The [Equator2 manual](https://roli.com/uk/manuals/equator2) describes the channel and pitch controls under Note Configuration. The [synth spec](SYNTH_ENGINE.md) explains how the Solstice engine applies the bend ranges.

[Equator2 2.5.1 comparisons](https://github.com/sabbour/solstice/issues/715#issuecomment-8252628771) found no numeric selector changes in saved presets apart from the new preset ID. Standard channel 1 and range 3 stayed in effect across preset switches. Reset returned to MPE channel 1, 15 members and ranges 48 and 12. The Standard baseline was All and 2. Switching modes also changed tags and four Slide curves in the reference copy. The rule for custom curves is unknown. Solstice changes MIDI input mode without rewriting those fields.

The expanded expression view covers the first and second rows of the lower workspace. It keeps the modulation tabs, mode tabs, gear, and curve controls. Larger graphs take the place of the small graphs. A collapse button takes the place of the expand button. The footer stays visible.

Select a supported modulation source with its dot or handle. Then drag the outer ring of a destination control to set the amount. The dot marks the active source. A second click on the active Random, Flip Flop, or Keytracking dot clears the source. A Random dot selects its numbered source. The Flip Flop dot selects the Flip Flop source. The Keytracking dot selects the shown curve instance. A curve change follows the active Keytracking source, and a missing curve disables the dot. Selection leaves preset bytes, the undo history, and the audio reload state unchanged. The [Equator2 gesture check](#equator2-source-selector-analysis) shows how selection affects a Pan drag.

[Field values](FIELD_VALUES.md#macros-math-and-random) defines Math choices and macro and Random values. The five macros respond to MIDI CC 107, 109, 111, 113, and 114 in order. The pad and `Macro X` and `Macro Y` show the same live positions.

#### Second row

The envelope group is on the left, and the LFO and Multi-mod group is on the right. Each group shows one selected instance:

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Envelope tabs | `AMP ENV`, `ENV 2`, `ENV 3`, `ENV 4`, `ENV 5`, expand icon | Select an envelope or open its larger view. The colored dot selects a modulation source. |
| Envelope controls | Mode selector, `SYNC`, `A`, `D`, `S`, `R`, `Level`, envelope graph | Choose `ADS-R`, `ADR`, `ADADR`, or `ADS-PR`. Toggle between time and beat divisions. Drag a knob or graph point to change the envelope. Drag a stage handle to change its slope. |
| LFO and Multi-mod tabs | `LFO 1`, `LFO 2`, `LFO 3`, `LFO 4`, `LFO 5`, `MULTI-MOD 1`, `MULTI-MOD 2`, expand icon | Select an instance or open its larger view. The colored dot selects a modulation source. |
| LFO controls | Wave selector, `SYNC`, `TRIGGER`, `POLARITY` with `UNI` and `BI`, `Fade`, `Freq`, `Level`, waveform graph | Click to open the wave menu. `SYNC` selects rate in time or beat divisions. `TRIGGER` restarts the LFO for each new note. `UNI` and `BI` select the output polarity. The three knobs set fade, rate, and level. |
| Multi-mod controls | Mode selector, `SYNC`, `TRIGGER`, `RELEASE`, `POLARITY` with `UNI` and `BI`, load and save icons, `Freq`, `Level`, node graph, `LOOP START`, `SUSTAIN`, `LOOP END` | The three switches set sync, trigger, and release. The polarity buttons set the output polarity. The knobs set frequency and level. The graph shows the stored shape and has handles for the three named positions. |

The normal and expanded Multi-mod graphs show the stored shape of the selected instance. The editor samples the Multi-mod curve evaluator of the native engine, so the line is the shape that playback reads. Each stored point stays in file order, so a repeated X shows as a vertical step. A nonzero coefficient bends the segment after its point. Before the first stored X and after the last stored X, the engine holds the nearest end value, so the line holds that value to the graph edge. If the engine rejects the shape, for example because of a decreasing X or a number that is not in fixed format, the graph shows no shape. It shows only the three handles on a flat center line. The engine then reports each connection from that Multi-mod as unsupported and plays none of them.

In the desktop editor and Solstice VST3, drag an existing shape node in either view to move it. The [Equator2 check](https://github.com/sabbour/solstice/issues/745) showed this gesture in both views. The node stays between its neighbors in file order. The three position handles still set Loop Start, Sustain, and Loop End. A move changes the selected point in one lane and preserves its bend. Native playback and the reopened preset use the new shape.

In the desktop and VST3 editors, `Save Multi-mod as` writes the selected Multi-mod lane to a new `.equatormultimod` file. `Load Multi-mod` applies the [ten settings and shape](PRESET_FORMAT.md#standalone-multi-mod-presets) to the selected editable lane in one edit. Sustain Position stays independent of node X. The other lane, connections and unrelated preset data stay intact. Cancel, an invalid file or a change of target leaves the preset unchanged.

The wave menu shows seven waveform buttons in [wave order](FIELD_VALUES.md#lfos-and-multi-mod), with the selected wave marked. The waveform graph shows two cycles of each built-in shape. The preview does not change the LFO rate. Equator2 shows two cycles for Sine and Triangle. Sine starts at zero and rises, and Triangle starts at its minimum. The other shapes use the same two-cycle preview. The envelope graph shows a square bend handle on the Attack, Decay and Release segments. The handle follows the Equator2 editor, as the Equator2 binary defines it. Equator2 puts its handle at the middle of the curve length, with the stage time and the stage change both scaled to 1. Thus a straight stage has its handle at the middle of its time, and a strongly bent stage has its handle near the bend. A press anywhere over a stage with a handle starts a drag of that stage, as in Equator2. The drag is relative: each plot height that the pointer moves up adds 2 to the slope, and each plot height down subtracts 2, limited to -1 through 1. Thus up raises the curve of each stage. A drag sends previews and one commit, Escape cancels, Up and Down change the slope by 0.05 (Shift gives 0.01), and Home or a double click on the handle sets zero. In Equator2, a double click on the handle also sets zero. A handle above the straight line is a positive slope on each stage. This is the direction of the measured sound and of the Equator2 curve, `expm1(10·s·t)/expm1(10·s)` for a fall and its mirror for a rise. A handle changes only the `Attack Slope`, `Decay Slope` or `Release Slope` field of its stage. A stage with zero time, a slope field that cannot be edited and the flat sustain segment show no handle. The start node is a fixed point at zero level. Equator2 shows its handle only while the pointer is over a stage that is not flat, and it turns the handle along the curve. Solstice always shows an upright handle, so the keyboard focus stays visible. A run of Equator2 confirmed the drag direction: a drag up over the release stage, or over the attack stage away from its line, raised the curve of that stage. A second run read the stored value back from the Equator2 app state. A drag down of 28 pixels over the release stage changed `Amp Envelope Release Slope` from -0.0641 to -0.4231. Both values are whole steps of 2/156, and the plot is 156 pixels high. Thus Equator2 stores a change of 2 for each plot height, the same as Solstice. [Field values](FIELD_VALUES.md#envelopes) defines envelope display units and mode values.

The envelope mode sets the knobs and the graph stages, as in Equator2. A run of Equator2 on the init MPE preset showed each mode in the `AMP ENV` panel. All four modes show `SYNC`, `A`, `D`, `S`, `R`, and `Level`. `S` stays in `ADR` and `ADADR`. In `ADR`, `Decay` still falls to the sustain level. In `ADADR`, Equator2 shows `S` but ignores it, and each `Decay` falls to zero. In `ADS-R`, the graph has a start node, the attack peak, the decay end, the sustain end, and the release end. In `ADR` and `ADADR`, the graph has no flat sustain stage and no sustain end node, so the release starts at the decay end. Each stage then gets a third of the graph width, and the `S` stage letter goes away. Equator2 draws the same graph for `ADR` and `ADADR`, because the loop exists only while the note plays. In `ADS-PR`, `A`, `D`, `S`, and `R` move up to the first row, and `PO` and `Width` show in a second row under `D` and `S`. `Level` keeps its place at the right. The graph adds a pluck accent after the sustain end. The accent rises from the sustain level toward full level by `PO` and falls back over `Width`. The release starts at the accent end. In Solstice, a drag of the accent peak changes `Width` on X and `PO` on Y. The accent end is a fixed node. The release bend handle is on the segment where the release starts in each mode. In each mode, `SYNC` sets `A` and `D` in beat divisions, and `R` and `Width` keep their times in seconds. The expanded view shows the same knobs for each mode: `A`, `D`, `S` over `R` and `Level`, or in `ADS-PR`, `A`, `D`, `S`, `R` over `Level`, `PO`, and `Width`.

`ENVELOPES 1-5` shows all five envelopes in the expanded view. Each shows its name and source dot, mode selector, `SYNC`, graph, and `A`, `D`, `S`, `R`, and `Level` knobs. The expanded LFO group has tabs for `LFOS 1-5`, `MULTI-MOD 1`, and `MULTI-MOD 2`. The first tab shows the controls for all five LFOs without their graphs. Each Multi-mod tab shows one larger node graph beside its controls. Both groups have a collapse button. The footer stays visible.

#### Footer

The left footer tells you which voice and slide modes are active. The right footer puts the Keytracking curve on the same note span as the piano. The footer always shows this full piano. The [Seaboard Block page](#seaboard-block-page) under the `SEABOARD` tab is the larger playing surface.

| Section | Controls in order | Types and actions |
| --- | --- | --- |
| Info panel | `VOICE MODE`, `PRESET SLIDE MODE` | Read-only mode values. When you point to a control, the panel shows its help instead. |
| `KEYTRACKING` | Source dot, four instance squares, mode selector, curve and piano | Select the curve instance. Square N shows the stored curve N, so a preset with curves 1 and 3 only shows curve 3 on square 3. A square without a stored curve is disabled. If the view selects a disabled square, the footer shows the nearest stored curve below it, or else the first stored curve. Click the source dot to select the shown curve as the active modulation source, for example `Keytracking 3` for curve 3. Click the active dot again to clear it. Edit the curve over the `C-2` to `C8` note span. Play the keys with the pointer or press Space on a focused key. The mode selector shows the stored mode of the shown curve: `Add`, `Scale`, `Limit MAX` or `Limit MIN`. Only plain decimal tokens equal to `0` to `3`, such as `2` or `2.0`, have a known mode, as in native playback. Another token, such as `7` or `2e0`, shows as `Mode` and its stored token, not as `Add`. A preset with no stored curve shows `None`. |

The [MPE piano](MPE_PIANO.md) defines note input and feedback. Its notes and gesture marks stay available in a read-only preset. A curve edit is separate from a piano gesture.

In the desktop editor and Solstice VST3, choose a mode to change how the shown curve affects native playback. The [mode edit](../design/phase-716-curve-mode.md) changes just that curve's `mode` value. Save and reopen the preset to recall the choice. The selector stays disabled for unknown modes, absent curves and read-only presets.

The curve and the piano share the note axis, but each has its own hit area. Thus a key press plays a note, and a gesture on the curve edits the curve. Double-click the curve to add a point. Drag a point to move it. Escape cancels a drag.

When the graph has keyboard focus, `Insert` adds a point and the arrow keys move the selected point. `Delete` removes the selected interior point. The graph shows the focus, the pitch, and the amount of the selected point.

### Seaboard Block page

The `SEABOARD` tab shows the Seaboard Block as a full instrument page. Only the top bar stays above it. The page has no lower workspace, preset banner, Info panel, text, label, card, or synth control. It holds one preset selector, one playing surface, and two octave chevrons, so the player looks only at the instrument and the touches on it. The [MPE piano](MPE_PIANO.md#play-the-seaboard-block) defines the gestures and the marks.

The window color fills the whole page area under the top bar, as on the other pages, so the page has no light background. One dark Seaboard Block sits at its center, as in the [Seaboard Block mock](../../.impeccable/mocks/seaboard-block.png). The body is twice as wide as it is high, has rounded corners, and casts one soft shadow on the page. The playing surface fills the body inside a thin bezel. It has 25 contoured keywaves with the centres of 25 equal hit cells, 10 raised sharp ridges in groups of two and three, and smooth glide ribbons along the top and the bottom. A light line runs down the centre of each sharp ridge. Each ridge drops on a curved shoulder, and its soft shadow bends into the groove of its lower keywave. [DESIGN.md](../../DESIGN.md#semantic-colors) gives the shading of the body and the glow of the gesture marks. The page draws this art from one SVG file with JUCE `Drawable` and uses no 3D engine.

The page has these controls in keyboard order:

| Control | Type | Place | Action |
| --- | --- | --- | --- |
| `Keys` | Segmented selector | Upper right of the page | Choose `Dark` or `Contrast`. |
| `Preset` | Selector | Above the body, over the seven centre keywaves | Load the chosen preset. The page stays open. |
| `Octave down` | Icon button | Left chevron, in the side bezel beside the upper ribbon | Move the range down one octave. The button is disabled while the range starts at `C-2`. |
| `Seaboard Block` | Piano | Body center | Play the keywaves and the ribbons. |
| `Octave up` | Icon button | Right chevron, in the side bezel beside the upper ribbon | Move the range up one octave. The button is disabled while the range ends at `C8`. |

The `View` switch and the `Tuning` button sit at the top left of the page, outside the body. [Performance layers](PERFORMANCE.md#high-fidelity-performance-view) owns the switch. [Maqam tuning](MAQAM_TUNING.md#find-tuning-from-the-playing-view) owns the button. In keyboard order, both come before `Keys` and the preset selector.

The [key appearance](MPE_PIANO.md#choose-the-seaboard-key-appearance) starts at `Dark`.
`Contrast` lights the curved natural crests and preserves the dark grooves, ridge highlights, and soft transitions into both ribbons.
The stage, body, ribbons, touch targets, and gesture response keep their geometry.

The preset selector lets the player change the sound without leaving the instrument. A player who tries presets on the Seaboard Block wants to play each one at once, and a trip to the preset browser would take the hands and the eyes away from the keywaves. The selector is a compact box with no label line, because the box shows the name of the open preset and the top bar already names the preset. It sits 32 px above the body and has the width of the seven keywaves under it, so it reads as part of the instrument and leaves the dark stage clear.

The list has the presets of `<` and `>` in the top bar, in the same order: the open playlist, or the presets that the browser search and filters show. A preset that Solstice cannot read is not in the list. The box selects the open preset. Each row shows the type icon of its preset browser row before the name, and the box shows the icon of the open preset, so the two pickers mark MPE and Standard presets in the same way. A row with no known type shows no icon. A new preset or a preset outside the list shows its name in the box and selects no row. Up and Down on the focused box load the previous or the next preset, as the arrows do. A choice ends the notes that the player holds on the screen and then loads the preset in the same way as a browser load. If the current preset has edits, the unsaved dialog opens first. While the library has no list, the box is disabled.

The chevrons are quiet marks on the body until the pointer is on them. A click, a tap, or Return and Space on a focused chevron moves the range by one octave, so each played note moves by 12 semitones. A move ends the notes that the player holds on the screen and leaves the notes from a MIDI instrument. Their tooltip gives the current range, for example `C2 - C4`. The page shows no range text, because the hardware has none. The screen reader reads the range from the surface.

When the page opens, the playing surface gets keyboard focus, so Space plays at once. Tab moves from the preset selector to `Octave down`, then to the surface and to `Octave up`. On the surface, Left and Right select adjacent notes. Up and Down select notes one octave apart within the visible range. Space holds the selected note until release. An arrow ends that note before it moves the selection. Escape releases the local notes. A focus ring around the selected keywave and a small dot under it show the keyboard position. They show when Tab moves the focus to the surface and after each surface key. A touch or a click hides them, and the surface keeps the focus, so Space still plays. The surface has no focus ring around its whole area, because a bright frame around the instrument would hide the touch marks and does not show which note Space plays.

The editor tabs, the preset name, and `INSTALL` leave the page. `<` and `>` load the previous or next preset while the page stays, so the player can audition presets without leaving the instrument. A page change ends the local notes once. A note from a MIDI instrument continues.

While the engine loads a preset or is unavailable, the light lines dim and the piano status shows at the center of the surface. A veil would draw a dark panel inside the body, so the page uses no veil. The surface refuses new notes in that state. The help of each control shows in its tooltip and its accessible description. The page has no help panel, so F1 does nothing on it.

The screen reader announces the range and the selected note. On the selected note, it can read each input, channel and gesture value. Each Strike bloom and each Lift ripple fades out on its own after the touch. With reduced motion, nothing animates: a fixed Strike mark and a temporary Lift mark replace the bloom and the ripple. The Press circle and the pitch and Slide indicators still show the current values. At each canvas scale, the keywaves, the ridges, the marks, and the note hit areas use the same cells.

### GLOBAL PRESET SETTINGS

`GLOBAL` opens a modal below the top bar. The underlying view stays in place. The title is `GLOBAL PRESET SETTINGS`, with a close `X` at the right. The rows read from left to right:

| Row | Controls in order | Types and actions |
| --- | --- | --- |
| 1 | `CLOCK` with `EXTERNAL` and `INTERNAL`, `TEMPO` with `<` and `>`, `TAP` | In `INTERNAL`, use the arrows, drag the tempo or tap a beat. The VST3 also offers `EXTERNAL` for DAW tempo. |
| 2 | `OCTAVE SWITCH` with `<` and `>`, `GLOBAL PRESET ADJUSTMENTS` with `Fine`, `Coarse`, `Level` | Step the octave for all sources. Use the three knobs to change cents, semitones, and preset output level. |
| 3 | `VOICE MODE`, `FX MOD`, `PRESET SLIDE MODE`, voice count | Select the voice behavior, which notes drive FX modulation, the slide behavior, and the Poly voice limit. |
| 4 | `PORTAMENTO DURATION` with `Time`, `TIME SYNC` | Use the knob to set the glide time. Toggle between seconds and beat divisions. Both controls dim in `Poly`. |

In `Poly`, the voice count shows a choice such as `16 Voices`. Press Down on `Poly` to select `Mono Retrigger`. The voice count disappears in mono mode and the portamento controls become available. [Global values](FIELD_VALUES.md#global) gives the preset value formats. Click `X`, press Escape, or click outside the card to close the modal and return focus to `GLOBAL`.

Preset format 2.0.11 has no clock or tempo field. The standalone clock is separate from the preset and starts at 120 BPM. The arrows step 1 BPM and the tempo range is 30 to 240 BPM, inclusive. The field shows the whole BPM and retains the fraction for playback and tap averaging.

The first tap records a timestamp. The second sets 60,000 divided by the interval in milliseconds. From the third tap, the latest interval BPM receives weight `1/n`; the previous tempo receives `(n−1)/n`. The tap count `n` stops at four. A pause of 5,000 ms resets the sequence, and a zero interval sends no tempo change. The [clock evidence](https://github.com/sabbour/solstice/issues/717#issuecomment-8175220662) records this behavior in Equator2 2.5.1 standalone.

The desktop Solstice engine uses this tempo for synced playback. The controls remain unavailable in the desktop Studio Player engine. In the [Solstice VST3](SOLSTICE_VST3.md#play-midi-and-mpe), `EXTERNAL` shows `DAW` in the tempo field and disables tempo edits and `TAP`. Select `INTERNAL` to resume the previous user tempo. The DAW project keeps the source and user tempo.

Both editors save the selected `Voice Count` from `2 Voices` to `16 Voices`. Mono keeps the stored count for the next switch to Poly. At the limit, a new note replaces the oldest note in release first. Age starts at note-on. If all keys are held, playback keeps the lowest and highest notes and replaces the oldest middle note. With two held notes, the higher note goes first.

`FX MOD` accepts edits. [#692](https://github.com/sabbour/solstice/issues/692) tracks its playback behavior.

The Global fields `FMEnabled`, `Pressure Mapping Coef`, `Strike Mapping Coef`, `Pitch Bend Mapping Coef`, `Modulation Legacy Mode`, and `Effect Routing Feedback` have no place in the Equator2 pages or in this card. The editor does not show them, and a save keeps their preset bytes. `Filter Routing Type` appears on the `ROUTING` page.

### Preset browser

Click the preset name to replace the top panel and lower workspace with the browser. The top bar stays visible. Four columns let you narrow the library, choose a preset, and see its details. The columns read from left to right:

| Column | Controls in order | Types and actions |
| --- | --- | --- |
| Library and Soundpacks | Library icon, `Search`, clear `X`, reload icon, pack tiles, `Want to explore more sounds?`, `VISIT THE SOUNDPACK STORE` | Open the My presets folder in File Explorer, type to narrow the tiles, clear the search, or reload the library. The library icon has the accessible name `Open My presets folder`, and it makes the folder first if the folder is missing. Click a tile to filter by pack. The last button opens the store. Pack tiles show a name and the cover art of the installed Soundpack. A factory collection tile shows an empty art well. |
| `FILTERS` | Active filter count and clear `X`, then `TYPE`, `ENGINE`, `LOCATION`, `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` | Click a chip to toggle its filter. Clear the active filters with `X`. |
| Preset list | `PRESETS`, `PLAYLISTS`, `EDIT PLAYLIST`, search field, clear `X`, sort icon, heart icon, dice icon, preset rows | Switch tabs, search, sort by date modified or name, show favorites, or select a random result. Drag a preset into the playlist editor to add it. |
| `PRESET INFO` | `LAST MODIFIED`, preset name, folder icon and path, `TAGS`, `MACROS`, `VOICE MODE`, `PRESET SLIDE MODE` | Read the date, name, tags, and modes. Click the folder icon to reveal the file. Play `Macro 1`, `Macro 2`, `Macro 3`, `Macro X`, and `Macro Y`. Each knob shows the stored name of its macro in the loaded preset, or its default label if the preset gives no name. |

`SAVE AS` uses the same type and tag labels. The [filter and tag contract](#filter-and-tag-chips) gives the order of the chips.

If `AUTO DETECT` is on, the notes you play select the `MPE` or `Standard` filter. Selected chips have a selected state. The preset row shows the type icon, the user icon for a user preset, the name, and the favorite heart in that order. The type icon of an `MPE` preset is blue piano keys with black keys. The type icon of a `Standard` preset is orange piano keys with no black keys. The two icons also differ in shape, so the type does not rely on color alone. The tooltip and the screen reader description of the row give the type as `MPE preset` or `Standard preset`.

One click on a preset row loads it into the hosted plugin and shows its values in the editor. If the current preset has edits, the [unsaved dialog](#unsaved-dialog) opens before the load. The heart adds or removes a favorite without a load.

The browser shows three Soundpack tiles per row. The details show dates in day, abbreviated month, and year order, for example `05 DEC 2026`. A `C-2` to `C8` piano spans the bottom. You can audition with the piano or an external MIDI controller.

The [preset library](PRESET_LIBRARY.md) defines which files Solstice can list, play, or edit. An unavailable engine or library source does not become playable because the browser shows its filter. The preset list has one highlight, and it always marks the loaded preset. There is no separate audition highlight. A click on a row loads it. With focus in the list, Up and Down load the previous or next row in the filtered list, as in Equator2. At the first or last row, the key does nothing. Enter on the loaded row does nothing. Escape closes the browser and returns to the last editor page with the loaded preset. It does not restore an earlier preset. Before any load, if the open preset has edits, the [unsaved dialog](#unsaved-dialog) opens first. `Cancel` keeps the open preset, its edits, and the highlight on its row. `Discard`, or `Save` after a successful write, loads the requested row and moves the highlight to it. The `<` and `>` buttons in the top bar follow the same rule.

### SAVE AS

The panel opens over the editor. The tags sit on the left so you can classify the preset before you write a copy. The name, description, and actions sit on the right:

| Side | Controls in order | Types and actions |
| --- | --- | --- |
| Left | `TYPE` with `MPE`, `Standard`, and `AUTO DETECT`, then `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` | Click to choose the type or toggle auto detect. Click to select or clear the tag chips. The groups use the browser tag order. `Uncategorized` is the initial instrument tag for a preset with no instrument tag. |
| Right | Name, description, cancel, save | Type in the two fields. The name starts with the current preset name. Cancel closes the panel and keeps the draft. Save writes the copy. A name that matches an existing preset changes the action from `Save As` to `Update`. |

Solstice shows the target in My presets. If the save succeeds, the editor returns with the saved name and no `*`. If the write fails, the current preset and its edits stay open. Save As never writes into the Factory Library. The [preset library](PRESET_LIBRARY.md#edit-and-save) defines the save folder, type default, and replacement rules.

### Unsaved dialog

If the current preset has edits, the dialog opens before a browser load, `<` or `>` navigation, `NEW`, or `Open`. The title is `Unsaved preset`. The message is `Save the current preset before this action?`. The close button sits at the top right. The action buttons read from left to right:

| Label or icon | Type | Action |
| --- | --- | --- |
| `X` | Close button at the top right | Does the same as `Cancel`. Escape also closes the dialog. |
| `Save` | Button | Writes the edits and continues the requested action after the save succeeds. |
| `Discard` | Button | Drops the edits and continues the requested action. |
| `Cancel` | Button | Stops the requested action and keeps the current preset and its edits. |

`Cancel` gets initial focus. If the save fails or the user cancels the save, Solstice keeps the current preset and its edits. File replacement uses a separate confirmation. Equator2 offers only `CANCEL` and `OK`, which discards the edits, and an `IGNORE WARNINGS` toggle. Solstice adds `Save` so that a load does not force the user to lose edits, and it has no option to turn the warning off.

### Right-click modulation pop-up

To assign Macro 1 to Filter 1 Cutoff, right-click Cutoff or press Shift+F10 on the knob. Select `Choose source`, then `Macro`, then `Macro 1`. Click `ADD NEW CONNECTION`. The row shows the source, the destination and the signed amount. Drag the amount to change the depth. The knob keeps a connection mark after you close the pop-up.

The header names the destination. Each connection has a row. The last row has a `Choose source` selector. The `ADD NEW CONNECTION` button stays disabled until you choose a source. A new connection starts at +50%. The rows read from left to right:

| Column or action | Type | Action |
| --- | --- | --- |
| Modulation source | Selector with category submenus | Choose the source for this connection. In the empty row, the choice only arms `ADD NEW CONNECTION`. |
| `TRANSFER FUNCTION` | Preview and `Edit` | Open the shared transfer function card for this route. |
| Destination | Read-only name | Show the target knob for all rows. |
| Amount | Knob or slider | Drag to set the modulation depth. |
| `DELETE` | Button | Remove the connection. |

Click `X` or press Escape to close the pop-up and return focus to the knob. Escape closes an open transfer card before the pop-up. After removal, focus moves to the next row or to the source selector of the empty row if no row follows. The pop-up, `MOD MATRIX`, and destination ring update from the same committed route list.

In the app, the pop-up reads the connections of the open preset. `preset::routeDestinationField` maps each proven route destination to the setting ID of its knob. It covers the sources, filters, effects, envelopes, LFOs, Math, Multi-mod, and the mixer and routing gains. A destination with no proven index shows no row. The pop-up shows the amount as the stored weight times 100, the same as the Equator2 MOD MATRIX AMOUNT. For Source Coarse, Fine, Pan, and Symmetry, Comb Mix, Comb Feedback, EQ Gain, and Utility Pan, it shows half of that value, because Equator2 does. An amount change writes the weight back with the same scale, so a half-scale destination stores a weight from -2 to 2. The pop-up, the MOD MATRIX, and the destination rings read the same document connections, so a change in one view shows in all three. In an editable preset, `ADD NEW CONNECTION` adds the route with amount 50 through the [structural route plan](../design/structural-editing.md). If the preset has that source and destination already, the app writes nothing and gives the focus to the amount of the route that exists. A new `SOURCE` choice replaces the route and keeps its amount. `DELETE` removes the route. A ring drag with an active source adds the route or changes its amount. A target that has no proven route destination keeps the source selectors and `ADD NEW CONNECTION` disabled, and their tooltip gives the reason. In a read-only preset, all of these controls and the amount sliders are disabled.

### Inspect routes in MOD MATRIX

`MOD MATRIX` replaces the Expression panels between Macros and Math. The desktop application and Solstice VST3 use this same view. The source menu lists macros first. The destination menu lists filters first. To connect Macro 1 to Filter 1 Cutoff, choose both names and click `ADD NEW CONNECTION`.

Each row shows the source name. The first row for each source has a disclosure button. Collapse a source to hide its routes without muting them. A focused control identifies its route. Blank space between controls has no action.

Search matches any part of a source or destination name and ignores case. A source match reveals its routes. A destination match reveals the matching lines under their sources. Search temporarily expands matching groups. Clear the query to restore the previous groups and scroll position. An empty result shows `No matching connections` and keeps the add controls available.

| Column | Action |
| --- | --- |
| `TRANSFER FUNCTION` | The preview shows the actual curve, including bends and steps. `Edit` opens the card for this connection. |
| `DESTINATION` | Choose a group and a control, such as `Filter 1` and `Cutoff`. A replacement affects one route and keeps its stored weight. |
| `AMOUNT` | Drag the bipolar slider or use the arrow keys. Its signed value, the destination ring and the pop-up use the same scale. Zero keeps the route. |
| `DELETE` | Remove this connection. Focus moves to the next visible route or the add row. An unsafe removal stays disabled with a reason. |

The fixed add row starts at `Choose source` and `Choose destination`. Choose a source and a destination in either order. `ADD NEW CONNECTION` stays disabled until the pair is valid. Activate it to add a straight curve at +50%. Clear the draft, reveal the resulting route and focus its amount. If a filter hides the result, clear the search and expand the group. A duplicate reveals the existing amount without changing it.

Switching to `MOD PANELS` restores the selected source tabs, active source, MPE or Standard mode and Expression lanes. Inspecting a group never arms a source for ring edits. Returning to `MOD MATRIX` restores the search, collapsed groups, draft, scroll position and focused route control. Changes from either view, pop-ups, rings, undo and redo update the [same connections](MODULATION_CONNECTIONS.md#show-one-route-in-every-view). A new preset clears the old route selection and draft.

### Open the transfer function card

`Edit` opens one card over the matrix rows. Its title reads `TRANSFER FUNCTION` followed by the destination name. Keep the source, destination and signed amount visible with the [two-dimensional graph](#edit-a-transfer-curve). Show the endpoint handles, interior points and segment handles. The source and destination pop-ups use the same card inside their own frame. Only the owning view changes.

`Reset curve` restores the straight identity line for this route in one undo step. A handle reset changes just one bend. `Copy curve` copies the ordered points and bends without the endpoints of the connection or its amount. Read-only routes allow inspection, copying and export. Disable changes that would discard unknown data. `Export curve` saves the selected route as a new `.equatorcurve` file and does not replace an existing file. A host restore while the chooser is open leaves the file uncreated. `Import curve` replaces only that route's points and bends in one undo step. It keeps the route source, destination and amount. Cancellation, a malformed file or a route that changes while the chooser is open leaves the preset unchanged. The [reference result](https://github.com/sabbour/solstice/issues/712) confirms that the target route keeps its source, destination and amount.

Collapse, close `X` or a second `Edit` returns to the same route and restores focus to `Edit`. Escape first dismisses a menu or cancels a drag. Otherwise it closes the card. Closing the card or switching views cancels an unfinished gesture. If you switch views with the card open, restore it on return for the same visible route. If the route disappeared, close the card and focus the next visible route or the add row.

Use Left and Right on the modulation tabs. Tab and Shift+Tab visit search, group buttons, visible route controls and the draft in reading order. Enter or Space activates a button. Left collapses a group and Right expands it. Keep focused controls in view. While the card is open, skip covered controls.

Opening the card focuses the graph. Tab through points and bend handles in curve order, then through the toolbar. On a bend handle, Up and Down change the bend and Home resets it. Announce each point's input and output and each handle's bend value.

Announce group names, counts and expanded state. Include both endpoint names in the accessible names of repeated controls, for example `LFO 1 to Filter 1 Cutoff, Edit`. Announce signed values, search result counts, disabled reasons and errors. While you type in search or edit a point, Delete cannot remove a connection.

#### Matrix acceptance

1. In both editors, interleave Amp Envelope, LFO 1 and LFO 2 routes. Search for `cutoff`, collapse a group after clearing search and switch views twice. The visible routes, focus and Expression lane return. No preset edit or sound change occurs.
2. Choose only one draft endpoint. Add stays disabled. Complete the pair and add it twice. One route appears. Change its amount from a pop-up and verify the matrix, ring and held sound. Undo from `MOD PANELS` and return to the route.
3. Open the second matching curve by keyboard. Check its title, source, destination and signed amount. Cancel a drag, reset the curve, undo and close. Focus returns to that route. Delete the route in another view and confirm that the card never opens on its neighbor.
4. In a read-only preset, inspect and copy the curve. Check the spoken control names, disabled reasons and group state. No operation changes the preset bytes.

### Source connections pop-up

Right-click an envelope, LFO, Multi-mod, or Math tab in the lower workspace, or press Shift+F10 on the tab, to open the connections of that source. The pop-up shows all routes from one source, so a user can see and change where an envelope or LFO goes without a search through the MOD MATRIX. The `RANDOM` tab has no pop-up, because its rows are not one route source. The right-click keeps the shown tab and the active source.

The card uses the same frame, title row, and close icon as the knob pop-up. The title is the source name, such as `Amp Envelope` or `Multi-mod 1`. The header names the `TRANSFER FUNCTION`, `DESTINATION`, and `AMOUNT` columns. Each route from the source in the open preset gets one row: a small preview of its transfer function, `Edit`, a destination selector, an amount slider, and `DELETE`. The destination selector shows the group and the control, such as `Filter 1 - Cutoff`. It opens a menu of groups, such as `Filter 1`, `FX Routing`, or `Output Routing`, and each group opens a submenu of its controls. The groups and controls come from the same proven destination list as the knob pop-up, so the pop-up offers only destinations that Solstice can write.

`Edit` opens the [transfer function card](#open-the-transfer-function-card) for that route. The empty row has a `No Destination` selector and `ADD NEW CONNECTION`. The button stays disabled until a destination is chosen. A click adds the route from the source at amount 50.

All edits use the same writers as the knob pop-up: a new destination replaces the route and keeps its weight, the new route starts with the default transfer function, `DELETE` removes it, and an amount change writes its weight. The pop-up reads the document after each edit, so a saved and opened preset shows the same rows. In a read-only preset, the selectors, amount sliders and edit actions stay disabled. `Edit` opens the graph for inspection.

### Connect an MPE gesture

The desktop application and Solstice VST3 reuse the same source connections modal in the core editor. Right-click Strike, Glide, Slide, Press or Lift to open its connections. With keyboard focus on the gesture, press Shift+F10 for the same action. The modal takes the gesture name and the selected Expression lane as its title, such as `Press 2` for the second square. It shows the connections of that lane source in preset order. Glide lanes use the `Glide 1` to `Glide 4` sources, so a Glide modal does not show `Glidetracking` routes. Opening it keeps the current lane and sound.

For example, the Press modal lets you raise Amp Envelope Level and lower Filter 1 Cutoff with the same finger. The two rows have separate amounts and curves. The note on another member channel keeps its own level and cutoff.

Each row has these controls from left to right:

| Column | Action |
| --- | --- |
| `TRANSFER FUNCTION` | The preview shows the curve. `Edit` opens the [curve graph](#edit-a-transfer-curve) for that row. A second activation closes the graph. |
| `DESTINATION` | The selector lists controls by group. A replacement keeps the weight and starts with the default curve. Unsupported destinations stay disabled and give the reason. A destination that the sound engine cannot play yet stays enabled. The preset keeps the new route, and the engine keeps the previous sound and names the route. |
| `AMOUNT` | The slider and signed value show the same percentage. Drag or use the arrow keys to adjust it. Zero keeps the row without a contribution. |
| `DELETE` | The button removes that connection. Focus moves to the next row or to the empty selector at the bottom. An unsafe removal stays disabled. |

The bottom row starts at `No Destination`. A choice prepares a new connection without an edit. `ADD NEW CONNECTION` stays disabled until the choice is valid. Activation adds a straight transfer curve at +50%, selects the new amount and clears the choice. A duplicate selects the existing amount without a change.

Click a button or selector to activate it. Enter or Space gives the same action. Arrow keys move through selector choices and Enter accepts a choice. Tab and Shift+Tab cycle within the modal. The row viewport scrolls with the wheel or scrollbar and brings the focused control into view. Five or more live rows remain accessible with the graph open.

Escape cancels a drag or dismisses an open menu first. It then closes the transfer card before the modal. With the rows visible, Escape, the close `X` or a click outside the modal restores focus to the gesture. Closing discards an uncommitted choice. Read-only presets keep the rows visible and disable edits.

After a commit, the modal, `MOD MATRIX` and destination ring show the same connection. The held sound changes at the next audio block after the engine accepts the edit. A failed edit names the affected connection and leaves the accepted sound active. [Preset editing](PRESET_EDITING.md#change-the-preset-structure) defines the write and undo rules.

### Edit a transfer curve

The route and Expression graphs share the same normalized transfer curve as the sound engine. The horizontal axis shows input and the vertical axis shows output. A populated curve has 2 to 16 points in order from left to right. The graph uses 0 to 1 on each axis and shows bipolar values in their own units.

Click a point to select it. Drag the point from where you pressed to move it without a jump. An inner point can move between its neighbors. Route endpoints move vertically. Expression endpoints stay fixed. The arrow keys move the selection and Shift gives finer steps.

Each point controls the bend of the segment to its right. Drag the segment handle vertically to bend the line without moving either point. The curvature ranges from −1 to 1. Zero gives a straight segment. A positive Expression bend raises the line. A negative Expression bend lowers it. On a rising route segment, positive curvature delays the rise and negative curvature advances it. Double-click the handle to reset just that segment to zero.

Double-click an empty position inside the graph to add one point there. Insert divides the selected segment at its horizontal midpoint. Delete or Backspace removes the selected inner point. A double-click on a point selects it without adding another point. The graph refuses a seventeenth point and protects both endpoints from deletion.

Points at the same input form a vertical step. At that input, the first point gives the output. The curve leaves the step from the last point at that input. Outside the point range, the nearest endpoint holds its value. Vertical segments and the last point have no bend handle.

During a drag, the graph and native sound follow the preview. Release commits one undo step. Escape restores the original curve without an edit. A save and reopen preserves the point order and bends. Read-only graphs show the same shape without edit actions. The route file actions in the [transfer card](#open-the-transfer-function-card) use `.equatorcurve`.

#### Gesture and curve acceptance

1. In both editors, right-click and Shift+F10 open the same five gesture dialogs. A five-row fixture scrolls to every `Edit` and `DELETE` control. Tab stays inside the modal. Close restores focus.
2. Press changes Amp Envelope Level and Filter 1 Cutoff on a held note after commit. The other member channel stays unchanged. The [route tests](../design/route-curve-compatibility.md#shared-editor-tests) compare both editors.
3. A rising line from `(0,0)` to `(1,1)` with curvature `0.5` gives `0.25` at input `0.5`. The graph, live marker and sound follow the bend. A handle reset restores `0.5` at that input.
4. A point drag, insertion and deletion each give one undo step. Escape cancels a drag. After a save and reopen, a vertical step gives the first output at the tie and starts the next segment at the last output.

### INSTALL

`INSTALL` remains a Solstice page. It shows a pack library, the selected pack's details and cover art, preset selection, and the install target. The library offers New, Duplicate, Delete, and Import. Search for presets, select the rows with checkboxes, and choose `MPE` or `Standard` for each preset.

In the editor window, the page has three columns: the library over `PRESETS`, `PACK DETAILS`, and `INSTALL`, so `Install Selected` shows with no scroll. A page narrower than 1440 px uses two rows of two tiles, and a page narrower than 960 px uses one column. When the page has more content below the visible area, a fade at the bottom edge shows that the page scrolls.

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
| INSTALL | `Open ROLI folder` | Button | Opens the ROLI folder in Public Documents in File Explorer. |
| INSTALL | `ROLI Setup` | Button | Opens the optional ROLI file and folder setup page. |

The page shows a package preview for the active pack and validation across the checked packs. Under **ROLI STUDIO PLAYER**, it shows the patch state of the Studio Player EXE and VST3 as read-only badges. Onboarding owns the patch. Under **ROLI FOLDER**, it shows the resolved [ROLI folder](SOUNDPACKS.md#open-the-roli-folder) in Public Documents. [Soundpack installation](SOUNDPACKS.md) defines how Solstice installs and restores packs.

**Crop** opens the **Crop Cover Art** modal over `INSTALL`. The image well shows the full source image and a 13:20 portrait crop frame, the shape of the factory covers. Drag inside the frame to move it. The part outside the frame is dim.

The two previews show the crop as the hosts draw it. The first preview is a Studio Player pack card of 84 × 114 px, and the second is an Equator2 sound pack tile of 92 × 131 px. Each host scales the crop to the card width and cuts the same height from the top and the bottom, so each preview cuts the crop in the same way. Each preview draws the host gradient, from 7% black at the top to 70% black at the bottom, and the white pack name over the lower part. The Studio Player card also shows `by` and the author under the name. Thus the user can see which part of the image the name covers before the pack is installed. [Soundpack format](SOUNDPACK_FORMAT.md#cover-art) gives the measured host geometry. The modal uses these controls in Tab order:

| Control | Type | Behavior |
| --- | --- | --- |
| Corner handles | Crop handles | Drag a corner to resize the frame. The opposite corner stays fixed, and the frame keeps the 13:20 shape. Arrow keys move the frame. `+` and `−` change the zoom. |
| `Zoom` | Slider | Changes the frame size from 100 % to 250 % and keeps the center of the frame. |
| `Reset Crop` | Button | Selects the largest centered 13:20 crop in the source image. |
| `Cancel` | Button | Closes the modal and keeps the draft crop. |
| `Apply Crop` | Button | Saves the crop to the draft and closes the modal. |
| `Close` | Icon button | Closes the modal and keeps the draft crop. |

The frame always stays inside the source image. Escape closes the modal and keeps the draft crop. When the modal closes, `Crop` gets the focus again.

## Cross-panel interactions

The table separates live observations from requirements. The last column states the result that Solstice must give. A requirement with no live observation is a Solstice rule, not evidence of Equator2 parity.

| ID | Trigger | Affected panel | Equator2 2.5.1 result | Solstice result |
| --- | --- | --- | --- | --- |
| CP01 | Select a source row | SYNTH center and source stack | A click on a number badge or on the row background selects that source. The badge lights, the center shows the source panels, and a 3 px accent line marks the top of the center. Sources 3, 4, and 6 showed their Granular, Sampler, and Noise panels. A second click on the same badge clears the selection and shows the analyzer. A click inside a powered-off row also turns that source on. | Show the selected source and its type controls in the center. Mark its row. |
| CP02 | Toggle the analyzer | SYNTH center | The waveform button shows the analyzer and clears the source selection. A second click keeps the analyzer. Selecting a source closes it. The surrounding panels stay in place. | Show the analyzer in the center frame and clear the source mark. A second click restores the last selected source, or Source 1 if none was selected. Selecting a source closes the analyzer. |
| CP03 | Select a filter or filter type | Shared filter and SYNTH center | Turning on `FILTER 1` showed its type well, `Cut`, `Res`, `Drive`, `Key`, and the tone controls. A click on the type well opened the filter type panel. `HP12` changed the response graph and kept the same knobs. `SATURATION` replaced the knobs with `Drive`, `Level`, and `Bias`. The expanded Source 1 and its local filter stayed in the center. | Update the selected filter response and type. Keep the expanded source in the center. |
| CP04 | Select an envelope tab | Envelope group | `ENV 2` showed its values in the `AMP ENV` rectangles: `Level` 100% and `Decay` 3.01 s. The other panels stayed in place. | Show the selected envelope values and graph. Keep the rest of the page in place. |
| CP05 | Select an LFO or Multi-mod tab | LFO and Multi-mod group | `LFO 2` showed its values in the `LFO 1` rectangles. `MULTI-MOD 1` replaced the LFO controls with its preset, mode, and graph layout in the same group. | Show the selected instance and its graph. Keep the rest of the page in place. |
| CP06 | Select a macro source dot or an expression source | Source indicators and destination knobs | A click on an envelope or LFO tab makes it the active source and outlines the tab. A second click clears it. Knob rings then accept a connection drag. A click on the `Macro 1` dot or a `MOD PANELS` title did not make an active source. Destination highlights do not appear until the pointer is on a ring. | Mark the active source and highlight its known destinations. Keep each destination value unchanged. |
| CP07 | Choose a wavetable from the source content browser | Source row and SYNTH center | One click or a double-click on a minibrowser row loaded that wavetable at once. Down loaded the next row. The row header showed the new name, and the minibrowser stayed open until Enter, a click outside it, or the content name. The center display showed the new wavetable. | Update its content name, preview, and expanded source panel. |
| CP08 | Expand or collapse expression, envelopes, or LFOs | First and second lower rows | Expanded envelopes replace the second lower row with five envelope panels. Expanded LFOs do the same with `LFOS 1-5`, `MULTI-MOD 1`, and `MULTI-MOD 2` tabs. Expanded expression replaces both lower rows with five curve panels. The first lower row stays for envelopes and LFOs. Collapse restored the tabs and the selected tab. The footer stayed in place. | The expanded view replaces the lower rows. Collapse restores their tabs and selections. The footer stays in place. |
| CP09 | Point to or focus a control | Footer help and mode readout | Pointing at Source 1 `Level` replaced the Info panel text with the help text of the control. Pointing away restored `VOICE MODE` and `PRESET SLIDE MODE`. Help for keyboard focus and timing are not recorded. | Show control help. Restore the voice and slide readout after the control loses pointer and focus. |
| CP10 | Assign modulation by drag | Destination knob ring and matrix | With `LFO 1` as the active source, a 20 px drag up on the outer ring of Source 1 `Level` added an `LFO 1` connection with amount 18. The ring showed an orange arc, and the Mod Matrix showed the new row. Without an active source, the same drag changed the knob value. A drag from a tab or its dot onto a knob does not add a connection. | A selected source and destination ring set the amount in the shared connection model. Direct source-to-knob drag parity needs evidence. |
| CP11 | Open a target context menu and edit a connection | Modulation pop-up, matrix, and ring | Right-click on Source 1 `Pan` opened `Source 1 - Pan`. Choosing `LFO` and then `LFO 1` and clicking `ADD NEW CONNECTION` added a row with amount 50. The ring showed an orange arc, and the Mod Matrix gained the row. `DELETE` in the pop-up removed a connection, and the matrix lost the row. | Show the target connections and update the matrix and ring from the same committed edits. |
| CP12 | Move a macro fader or the X/Y pad | Macro controls and destination feedback | A drag on the X/Y pad changed `Macro X` and `Macro Y` together, and the two dials showed the same values. A fader drag moves the value 0.86% for each canvas px. Destination feedback and the undo record for macro moves are not recorded, because live macro modulation shows only while notes play. | Keep the paired X/Y values in step and send live modulation without editing preset bytes. |
| CP13 | Edit Keytracking or play a note | Keytracking curve and piano | The capture showed one aligned note strip. A click on the strip did not change it. Playable piano and curve edits are not recorded. | Share the note axis. A curve edit changes the preset. A piano action sends a note. |
| CP14 | Switch between SYNTH and ROUTING | Source controls, center and lower workspace | ROUTING replaced the top panel with sends. The lower workspace stayed in place. After the return to SYNTH, Source 2 stayed selected, and the analyzer stayed closed. Send edits are not recorded. | Keep the same source values and the remembered SYNTH selection. |
| CP15 | Switch to EFFECTS and back | Top panel and lower workspace | The Effects lanes and inspector replaced the top panel. The normal lower workspace stayed visible. After the return to SYNTH, the source selection and the analyzer state stayed. | Keep shared tab, curve, modulator, and macro state. Restore the page selection and valid focus. |
| CP16 | Select an effect slot | Effect inspector | A click on a card selected that slot. The toggle under the card lit, and the inspector showed the type, its preset selector, and its controls. The lanes and the lower workspace stayed in place. Equator2 also added `*` to the preset name and an undo step for the selection. A drag that moves an effect keeps it selected. | Show that slot in the inspector. Keep the other slots and the lower workspace in place. |
| CP17 | Open or close GLOBAL | Overlay and underlying editor | The card covered the center of the editor with a dim scrim. A second `GLOBAL` click, the close icon, Esc, and a click outside the card each closed it. Keyboard focus then went to the first control of the page, not to `GLOBAL`. | Keep the underlying state. Restore focus to `GLOBAL` on close. |

### Editor state

`SYNTH` owns an optional selected source ID. With no selected source, the center shows the analyzer. `ROUTING` uses the same source IDs to show sends and retains the selected SYNTH source. `EFFECTS` has a selected slot ID. None of these selections writes a preset field. Equator2 marks the preset as edited when the user selects an effect slot. Solstice does not, because a selection changes no sound. A click that selects a powered-off source also turns it on, and that power change is a preset edit.

The lower workspace owns the selected envelope, LFO or Multi-mod, expression bank and curve, Math or Random tab, active modulation source, and expanded panel. The three editor pages share these selections. The browser owns its own selection and piano. Opening the browser keeps the editor selections and releases notes from the editor piano. The Seaboard Block page owns its octave range and releases its notes when another page replaces it.

The shell tracks the active page, the focused control by stable ID, and an overlay opener. A page switch retains valid focus in shared panels. If a control leaves the view, focus goes to the selected page tab. An overlay keeps focus until close and gives it back to its opener.

## Equator2 geometry

The Windows standalone app reported version 2.5.1 and Zoom 100%. The monitor runs at 144 DPI, so one logical px is 1.5 screen px. The window rectangle was `(69, 33, 2212, 1514)` and the client rectangle `(80, 78, 2190, 1458)` in screen px. The client is 1460 × 972 logical px. The Equator2 content component is 2192 screen px wide, so its layout spans 1461.3 × 972 logical px and its right 2 px fall outside the client. The canvas tables use this 1461 × 972 space. The capture showed a single top bar, all editor bands, and no page scrollbar at that size.

### Window size and zoom

Equator2 keeps the ratio of the outer window, title bar and frame included, at about 1.461. At 144 DPI the frame adds 22 × 56 screen px, so the client ratio changes with size: 1.524 at the minimum, 1.502 at the reference size, and 1.476 at 5978 px wide. When a resize changes both edges, Equator2 keeps the dimension that changed more and sets the other from the ratio. A request smaller than the minimum snaps to the minimum. The minimum window is 1515 × 1036 screen px, a client of 1493 × 980 screen px or 995 × 653 logical px. There is no maximum: a 6000 × 4106 px request, larger than the 2496 × 1664 px display, was accepted. The window has no maximize style, so the title bar Maximize button is disabled.

Equator2 does not letterbox and does not scroll the editor. Every panel rectangle scales with the client width and height. Controls and text use a separate scale. Below about 1230 × 810 logical px, they shrink in proportion to the client: at the minimum a 46 px knob draws at 37.3 px, about 81%, and the top bar is 24 px high. Between these two sizes, controls draw up to 7% larger than at the reference size. From about 1290 × 850 logical px up, controls and text keep their zoom size, and the panels grow around them. At 2654 × 1788 logical px the knobs stay 46 px, and the space between them grows. The panel order is the same at every size.

`Zoom` is in the menu under `Preferences`. It offers 100% to 200% in 10% steps. The help text names Ctrl+plus and Ctrl+minus as shortcuts. Zoom multiplies the size of controls and text, and the window keeps its size. At 120% a source knob is 56 px. At 200% it is 92 px, and on the reference client the controls overlap and the labels clip.

### Coordinates

The tables use `(x, y, width, height)`. The origin is the top left of the client area, below the Windows title bar. For accessibility bounds, subtract the client origin and divide each edge by 1.5. Then round the edges and subtract them to get each size.

Rows marked **Reference** record an Equator2 surface that Solstice replaces. The layout test does not check them. Rows marked **Image** use visible edges from the capture and the same normalization. Image estimates guide the mock comparison. The ±2 canvas px bound check applies to rows marked **Bounds**. Rows marked **Not recorded** need a measured rectangle before the slice adds a parity check. Rows marked **Derived** apply the measured offset of a matching surface to a surface that Equator2 did not show in the capture. The layout contract does not generate them. The owning test checks them with the derived rectangle.

Equator2 hides the controls of a powered-off module from UI Automation. The rectangles for those modules come from the capture.

### SYNTH and shell

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| All | Client canvas | `(0, 0, 1461, 972)` | Bounds |
| All | Top bar | `(0, 0, 1461, 30)` | Bounds |
| All | Reference tab group, preset group, monitor group | `(0, 0, 493, 30)`, `(493, 0, 474, 30)`, `(968, 0, 493, 30)` | Bounds |
| Factory read-only | Preset banner, banner `Save As` | `(0, 30, 1461, 30)`, `(1369, 34, 77, 22)` | Bounds from mock 46 at the horizontal mock scale |
| Play-only | Preset banner | `(0, 30, 1461, 30)` | Bounds from mock 08 at the horizontal mock scale |
| Analyzer | All six source rows and center | `(0, 30, 1461, 339)` | Bounds |
| Analyzer | Sources 1–3 stack | `(0, 30, 493, 339)` | Bounds |
| Analyzer | Source 1, Source 2, Source 3 | `(0, 30, 492, 112)`, `(0, 143, 492, 112)`, `(0, 256, 492, 112)` | Bounds |
| Analyzer | Sources 4–6 stack | `(968, 30, 493, 339)` | Bounds |
| Analyzer | Source 4, Source 5, Source 6 | `(968, 30, 492, 112)`, `(968, 143, 492, 112)`, `(968, 256, 492, 112)` | Bounds |
| Analyzer | Center | `(493, 30, 474, 338)` | Bounds |
| Analyzer | Analyzer tabs, `WAVEFORM` tab, `SPECTRUM ANALYZER` tab, graph well | `(493, 30, 474, 22)`, `(493, 30, 237, 22)`, `(730, 30, 237, 22)`, `(493, 56, 474, 282)` | Bounds |
| Source 1 expanded | Center | `(493, 30, 474, 338)` | Bounds |
| Any source expanded | Selection accent line | `(493, 30, 474, 3)` | Image |
| Wavetable expanded | Wavetable group and its display | `(493, 33, 473, 121)`, `(497, 37, 219, 113)` | Bounds |
| Wavetable expanded | FM group, Ring Mod group, local Filter | `(497, 158, 290, 105)`, `(795, 158, 167, 105)`, `(493, 268, 473, 100)` | Bounds |
| Granular expanded | Display, control area | `(493, 33, 474, 73)`, `(493, 107, 474, 160)` | Image |
| Granular expanded | Left, middle, and right control columns | `(493, 107, 115, 160)`, `(609, 107, 245, 160)`, `(855, 107, 112, 160)` | Image |
| Sampler expanded | Display, control strip | `(493, 33, 474, 139)`, `(493, 173, 474, 94)` | Image |
| Noise expanded | Display | `(493, 33, 474, 233)` | Image |
| Granular, Sampler, Noise expanded | Local Filter | `(493, 267, 474, 101)` | Image |
| Analyzer | Filter 1 | `(0, 369, 730, 114)` | Bounds |
| Analyzer | Filter 2, its header, and its body | `(731, 369, 730, 113)`, `(731, 369, 730, 20)`, `(731, 389, 730, 93)` | Bounds |
| Analyzer | Filter 2 response well and type label | `(737, 391, 142, 84)`, `(741, 453, 112, 22)` | Bounds |
| Analyzer | Filter 2 `Cut`, `Res`, `Drive`, `Key` with labels | `(900, 403, 46, 60)`, `(973, 403, 46, 60)`, `(1047, 403, 46, 60)`, `(1121, 403, 46, 60)` | Bounds |
| Analyzer | Filter 2 tone strip and its power | `(1187, 403, 266, 60)`, `(1191, 408, 20, 20)` | Bounds |
| Analyzer | Filter 1 response well, main knobs, tone strip | `(7, 391, 142, 84)`, knobs at x 169, 243, 316, and 390 with the Filter 2 size, `(456, 403, 266, 60)` | Image |
| Source 1 type selector open | `SELECT ENGINE TYPE` panel, tiles, close icon | `(123, 30, 363, 122)`, four `82 × 82` tiles at x 133, 220, 307, and 393, y 60, `(465, 30, 20, 20)` | Bounds |
| Source 1 content open | Minibrowser header, category list, wavetable list | `(396, 30, 450, 31)`, `(396, 61, 220, 462)`, `(617, 61, 229, 638)` | Bounds |
| Source 1 content open | Category and wavetable rows | 26 px rows from the list top at y 61: the first category row is `(396, 61, 220, 26)`. The wavetable list scrolls to show the loaded item, so its row origin moves with the scroll offset. In the capture its first row was `(617, 49, 221, 26)`, 12 px under the header, and the header clips it. A test sets the scroll to the top and checks the first wavetable row at `(617, 61, 221, 26)`. | Bounds for the pitch and the top row, Image for the scrolled offset |

### ROUTING

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| Routing | Top panel | `(0, 30, 1461, 452)` | Bounds |
| Routing | Left stack, right stack | `(0, 30, 493, 339)`, `(968, 30, 493, 339)` | Bounds |
| Routing | Source rows | Left `(0, 30, 492, 112)`, `(0, 143, 492, 112)`, `(0, 256, 492, 112)`; right `(968, 30, 492, 112)`, `(968, 143, 492, 112)`, `(968, 256, 492, 112)` | Bounds |
| Routing | Send group of Source 1 | `(4, 50, 484, 92)` | Bounds |
| Routing | Source 1 send cells `Filter 1`, `FX 1`, `FX 2`, `Dry` | `(29, 66, 46, 59)`, `(223, 66, 46, 59)`, `(319, 66, 46, 59)`, `(416, 66, 46, 59)` | Bounds |
| Routing | Source 1 `Filter 2` send cell | `(126, 66, 46, 59)` | Image |
| Routing | Center | `(493, 30, 474, 334)` | Bounds |
| Routing | Filter configuration area and tiles | `(493, 53, 473, 176)`; `(497, 57, 110, 168)`, `(616, 57, 110, 168)`, `(733, 57, 110, 168)`, `(852, 57, 111, 168)` | Bounds |
| Routing | Ring Mod sends and their five cells | `(493, 254, 474, 110)`; `(493, 254, 94, 110)`, `(588, 254, 95, 110)`, `(683, 254, 94, 110)`, `(777, 254, 95, 110)`, `(872, 254, 95, 110)` | Bounds |
| Routing | Bottom row | `(0, 369, 1461, 113)` | Bounds |
| Routing | Filter 1 output and its three cells | `(0, 369, 492, 114)`; `(12, 393, 87, 85)`, `(201, 393, 87, 85)`, `(392, 393, 88, 85)` | Bounds |
| Routing | `OUTPUTS (VCAS)` and its three cells | `(493, 369, 474, 113)`; `(501, 390, 147, 84)`, `(656, 390, 147, 84)`, `(811, 390, 148, 84)` | Bounds |
| Routing | Filter 2 output | `(968, 369, 493, 113)` | Bounds |

### EFFECTS

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| All slots empty | Top panel | `(0, 30, 1461, 452)` | Bounds |
| All slots empty | Chain and lanes | `(0, 30, 1139, 452)` | Bounds |
| All slots empty | Chain bypass, configuration selector, chain load, chain save | `(217, 59, 117, 22)`, `(439, 59, 160, 22)`, `(656, 59, 245, 22)`, `(905, 60, 20, 20)` | Bounds |
| All slots empty | Input rail and its three gain groups | `(12, 111, 86, 359)`; `(12, 119, 86, 117)`, `(12, 236, 86, 117)`, `(12, 353, 86, 117)` | Bounds |
| All slots empty | Input gain sliders | `(12, 156, 86, 46)`, `(12, 273, 86, 46)`, `(12, 390, 86, 46)` | Bounds |
| All slots empty | Slots 1–6 lane | `(185, 126, 926, 124)` | Bounds |
| All slots empty | Slots 7–12 lane | `(185, 282, 926, 124)` | Bounds |
| All slots empty | Slot cards in each lane | x 191, 344, 497, 651, 804, and 957; widths 147, 147, 148, 147, 147, and 148; y 126 or 282; height 124 | Bounds |
| All slots empty | Slot toggle in each card | `20 × 16` at y 234 or 390, x 253, 407, 561, 713, 867, and 1021 | Bounds |
| All slots empty | Inspector and inspector header | `(1140, 30, 321, 452)`, `(1140, 30, 321, 22)` | Bounds |
| All slots empty | Inspector power and type selector | `(1140, 30, 20, 22)`, `(1160, 30, 101, 22)` | Bounds |
| Loaded slot | Card header: power and type selector | Power `20 × 20` at `(x, y + 1)` and type selector `127 × 22` at `(x + 20, y)` for each card origin `(x, y)` | Bounds |
| Loaded slot | Inspector header: power, type selector, effect preset selector, preset save | `(1140, 30, 20, 22)`, `(1160, 30, 101, 22)`, `(1261, 30, 176, 22)`, `(1437, 31, 20, 20)` | Bounds |
| Loaded slot | Inspector body | `(1140, 52, 321, 430)`. The [effect inspector table](#effect-inspector-layouts) gives the control positions for each type. | Bounds |
| Effect type panel | Panel and tiles | About `(733, 149, 372, 507)`. Tiles `114 × 74` at x 743, 861, and 981 and y 178, 257, 336, 415, 494, and 573. `EMPTY` is `(861, 573, 233, 74)`. | Image for the panel, Bounds for the tiles |

### Effect inspector layouts

Each row gives the controls of one effect type in reading order. A position is the top-left corner of the control in canvas px. Knobs draw at 46 px. Their hit areas are 46 px high and as wide as the label cell, from 46 to 161 px. Toggles are `32 × 19`, and selectors are 22 px high. The inspector header is the same for every type. The values came from slot 6 of a loaded factory preset with each type chosen in turn.

| Effect | Graphic | Controls with their top-left corner |
| --- | --- | --- |
| Compressor | Gain reduction meter at the top | `In Gain` (1148, 220), `Attack` (1251, 220), `Out Gain` (1353, 220), `Release` (1251, 298), `Threshold` (1148, 312), `Ratio` (1353, 312), `Dry / Wet` (1251, 377) |
| Noise Gate | Level meter at the top | `Threshold` (1273, 165), `Attack` (1172, 202), `Hold` (1383, 202), `Release` (1233, 247), `Hysteresis` (1309, 247), `HPF` (1196, 324), `LPF` (1359, 324), `Dry / Wet` (1273, 375) |
| Bitcrusher | Stepped waveform at the top | `Drive` (1148, 217), `Reduce` (1353, 217), `Crush` (1251, 282), `Tone` (1148, 307), `Level` (1353, 307), `Dry / Wet` (1251, 371) |
| Simple Dist | Background shape | `Fuzz` (1253, 108), `Drive` (1159, 165), `Bite` (1348, 165), `Bass` (1253, 222), `Tone` (1159, 278), `Dry / Wet` (1348, 278), `Level` (1253, 335) |
| Model Dist | Background shape | Model selector `(1159, 76, 283, 22)`, `Input Gain` (1163, 148), `Drive` (1256, 148), `Output Gain` (1336, 148), `HPF` (1225, 266), `LPF` (1297, 266), `Dry / Wet` (1163, 386) |
| EQ | Response graph with five band nodes, about `(1148, 59, 304, 158)` | Band tabs `1`–`5` `59 × 22` at y 229 and x 1152, 1211, 1269, 1329, and 1389, `Frequency` (1156, 279), `Q` (1349, 279), `Gain` (1252, 370) |
| Filter | None | Type well selector `(1233, 76, 132, 87)`, `Cutoff` (1201, 185), `Resonance` (1337, 185), tone power (1181, 295) with `PRE`, `POST`, `HPF`, and `LPF`, `Dry / Wet` (1156, 392) |
| Chorus | Waveform at the top | `Depth` (1140, 241), `Speed` (1300, 241), `Stereo Width` (1140, 328), `Dry / Wet` (1300, 328) |
| Flanger | Stereo position graphic at the top | `Depth` (1252, 171), `Rate` (1148, 200), `Feedback` (1377, 200), `INVERT` toggle (1281, 253), `Position` (1152, 284), `Stereo Width` (1352, 284), `Phase` (1252, 312), `Dry / Wet` (1252, 395) |
| Phaser | Line linking the two columns | `SYNC` toggle (1281, 94), `Rate` (1175, 118), `Depth` (1375, 118), `STAGES` selector `(1273, 167, 48, 22)`, `INVERT` toggle (1281, 226), `Pitch` (1175, 236), `Resonance` (1367, 236), `Phase Offset` (1261, 299), `Dry / Wet` (1272, 395) |
| Simple Delay | `LEFT` and `RIGHT` columns | `SYNC` toggle (1284, 84), left `Delay` (1144, 133), right `Delay` (1329, 133), left `Feedback` (1217, 228), right `Feedback` (1329, 228), left `Wet` (1144, 322), right `Wet` (1329, 322), `LINK L & R` toggle (1284, 422) |
| Model Delay | None | Model selector `(1177, 60, 71, 22)`, `PING PONG` toggle (1389, 61), `Input Gain` (1140, 100), `Model Tone` (1248, 94), `Slew` (1357, 100), left `Delay` (1140, 181), `SYNC` toggle (1284, 188), `LINK L & R` toggle (1284, 216), right `Delay` (1357, 181), `Crossover` (1140, 262), `Width` (1248, 268), `Drive` (1357, 262), `Feedback` (1140, 348), `HPF` (1232, 348), `LPF` (1304, 348), `Dry / Wet` (1357, 348) |
| Grain Delay | Background rings | `Detune` (1144, 75), `Spread` (1248, 75), `Delay` (1353, 75), `Pitch` (1144, 158), `Rate` (1248, 158), `Tilt` (1353, 158), `Feedback` (1144, 241), `Width` (1248, 241), `Density` (1353, 241), `Dry` (1225, 323), `Wet` (1329, 323), `SYNC` toggle (1284, 417) |
| Room Reverb | Arch at the top | `Delay` (1148, 219), `Size` (1300, 219), `Damping` (1148, 316), `Dry / Wet` (1300, 316) |
| Big Reverb | Background shape | `Room Size` (1248, 70), `Pre Delay` (1144, 119), `Decay` (1352, 119), `Damping Gain` (1248, 158), `Early Gain` (1144, 215), `Late Gain` (1352, 215), `Damping Frequency` (1248, 247), `Density` (1144, 312), `Stereo Width` (1352, 312), `Dry / Wet` (1248, 403) |
| Utility Gain | Level meter at the top | `Gain` (1205, 190), `Width` (1349, 190), `Pan` (1277, 247), `Ø L` (1268, 317) and `Ø R` (1301, 317) toggles `30 × 14`, channel selector `(1268, 343, 64, 22)` with `Both` |

### Shared lower workspace

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| MPE with dials | Macros, header, body | `(4, 486, 350, 205)`, `(4, 486, 350, 28)`, `(4, 514, 350, 177)` | Bounds |
| MPE with dials | Macro 1–3 cells, Macro X and Y cells | `(8, 520, 110, 80)`, `(123, 520, 111, 80)`, `(239, 520, 110, 80)`; `(8, 604, 110, 81)`, `(239, 604, 110, 81)` | Bounds |
| MPE with dials | X/Y pad track | `(140, 606, 77, 77)` | Bounds |
| MPE with dials | Mod Panels tabs and body | `(581, 484, 298, 22)`, `(357, 508, 745, 183)` | Bounds |
| MPE with dials | Strike, Glide, Slide, Press, Lift panels | `(361, 534, 144, 153)`, `(509, 534, 144, 153)`, `(657, 534, 144, 153)`, `(805, 534, 144, 153)`, `(953, 534, 145, 153)` | Bounds |
| MPE with dials | Curve graphs | `140 × 131` at y 554, x 364, 512, 660, 808, and 956 (the last is 141 wide) | Bounds |
| Math 1 | Math and Random panel, tabs, body | `(1107, 486, 350, 205)`, `(1107, 486, 350, 22)`, `(1111, 512, 342, 175)` | Bounds |
| AMP ENV, LFO 1 | Envelope and LFO groups | `(4, 695, 724, 192)`, `(732, 695, 725, 192)` | Bounds |
| AMP ENV, LFO 1 | Envelope graph and LFO graph | `(332, 719, 394, 166)`, `(1059, 728, 384, 148)` | Bounds |
| Shared | Info and Keytracking panels | `(4, 891, 247, 77)`, `(255, 891, 1198, 77)` | Bounds |
| Shared | Keytracking note strip | `(369, 896, 1079, 67)` | Bounds |
| Shared | Browser audition piano | Panel `(5, 884, 1449, 82)`. 128 notes from C-2 to G8, about 11.3 px for each note. The C-2 label sits at x 15 and the C8 label at x 1383. | Bounds for the panel, Image for the notes |
| Faders | Macro 1–3 faders | `(16, 529, 24, 116)`, `(72, 529, 24, 116)`, `(129, 529, 24, 116)` | Bounds |
| Faders | X/Y pad and its label strip | `(171, 520, 135, 134)`, `(171, 660, 135, 25)` | Bounds |
| Standard | Expression panels and graphs | The MPE rectangles | Bounds |
| Random | Five rows and their `UNI`/`BI` toggles | `(1111, 512 + 35n, 342, 35)` and `(1387, 520 + 35n, 58, 19)` for n = 0 to 4 | Bounds |
| Mod Matrix | Matrix panel | Replaces Macros, Mod Panels, and Math: `(4, 486, 1453, 205)` | Image |
| Mod Matrix | Search field, column header row | `(1107, 486, 350, 22)`, y 510 to 527 | Image |
| Mod Matrix | Rows | 22 px high at y 541, 571, 601, and 631 | Bounds |
| Mod Matrix | Source, transfer function, destination, amount, `DELETE` columns | x 8–343, x 351–680, `(691, y, 331, 22)`, slider `(1037, y + 1, 280, 18)` with the value to its right, x 1370–1441 | Bounds for destination and amount, Image for the rest |
| Expanded expression | Panel over both lower rows | `(4, 508, 1449, 379)` | Bounds |
| Expanded expression | Five curve panels and graphs | `281 × 345` at y 536, x 9, 299, 588, 877, and 1165; graphs `281 × 263` at y 554 | Bounds |
| ENV 2 | Envelope controls and graph | The `AMP ENV` rectangles | Bounds |
| LFO 2 | LFO controls and graph | The `LFO 1` rectangles | Bounds |
| Multi-mod 1 | Preset load and save | `(736, 729, 331, 22)`, `(1071, 730, 20, 20)` | Bounds |
| Multi-mod 1 | `Rate` and `Level` knobs | `(1029, 769, 61, 32)`, `(1029, 831, 61, 32)` | Bounds |
| Multi-mod 1 | Mode, grid style, and grid size selectors, snap toggle | `(736, 850, 86, 22)`, `(837, 850, 65, 22)`, `(919, 850, 48, 22)`, `(981, 852, 32, 19)` | Bounds |
| Multi-mod 1 | Graph area | `(1095, 717, 362, 170)` | Bounds |
| Expanded envelopes | Row over the second lower row | `(4, 695, 1453, 192)` | Bounds |
| Expanded envelopes or LFOs | Five panels and graphs | `(5, 719, 286, 166)`, `(296, 719, 287, 166)`, `(587, 719, 286, 166)`, `(877, 719, 287, 166)`, `(1168, 719, 287, 166)`; graphs about `280 × 138` at y 744 | Bounds |
| Expanded LFOs | `LFOS 1-5`, `MULTI-MOD 1`, `MULTI-MOD 2` tabs, collapse icon | `(4, 695, 452, 22)`, `(456, 695, 490, 22)`, `(945, 695, 491, 22)`, `(1437, 695, 20, 20)` | Bounds |
| ENV 3–5, LFO 3–5, Multi-mod 2 | Instance controls and graph bounds | The `AMP ENV`, `LFO 1`, and Multi-mod 1 rectangles | Bounds |

### Browser and overlays

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| GLOBAL Poly | Visible card and title strip | `(493, 30, 474, 338)`, `(493, 30, 474, 20)` | Bounds |
| GLOBAL Poly | Close icon | `(947, 30, 20, 20)` | Bounds |
| GLOBAL Poly | Clock and tempo row | `(493, 51, 474, 66)` | Bounds |
| GLOBAL Poly | Tempo field and arrows, `TAP` | `(753, 84, 104, 20)`, `(759, 89, 10, 10)`, `(843, 89, 10, 10)`, `(907, 57, 54, 54)` | Bounds |
| GLOBAL Poly | Octave and preset adjustments row | `(493, 118, 474, 66)` | Bounds |
| GLOBAL Poly | Octave stepper and arrows; fine, coarse, gain knobs | `(515, 151, 81, 20)`, `(520, 156, 10, 10)`, `(581, 156, 10, 10)`; `(777, 128, 39, 32)`, `(844, 128, 39, 32)`, `(909, 128, 39, 32)` | Bounds |
| GLOBAL Poly | Mode row and portamento row | `(493, 185, 474, 116)`, `(493, 302, 474, 66)` | Bounds for modes, Image for portamento |
| GLOBAL Poly | Voice mode, effects mode, slide mode, voice count selectors | `(497, 222, 151, 22)`, `(657, 222, 165, 22)`, `(829, 222, 133, 22)`, `(497, 262, 151, 22)` | Bounds |
| GLOBAL mono | Portamento row and groups | `(493, 302, 473, 66)`; `(497, 306, 230, 58)`, `(732, 306, 231, 58)` | Bounds |
| GLOBAL mono | Portamento time knob and sync toggle; no voice count | `(664, 312, 32, 32)`, `(860, 325, 32, 19)` | Bounds |
| Note configuration | Card and close icon | `(739, 492, 340, 247)`, `(1031, 512, 20, 20)` | Bounds |
| Note configuration | `MPE` and `Standard` choices | `(771, 540, 138, 20)`, `(909, 540, 138, 20)` | Bounds |
| Note configuration | Global channel, note channels, per-note bend, global bend selectors | `(993, 568, 49, 22)`, `(993, 598, 49, 22)`, `(993, 628, 49, 22)`, `(993, 658, 49, 22)` | Bounds |
| Note configuration | Set default and reset buttons | `(812, 694, 86, 20)`, `(905, 694, 99, 20)` | Bounds |
| Modulation pop-up | Card, title row, close icon | `(329, 443, 800, 86)`, `(329, 443, 800, 28)`, `(1105, 447, 20, 20)` | Bounds |
| Modulation pop-up | Column header, connection row, source selector | `(329, 473, 800, 26)`, `(329, 499, 800, 30)`, `(333, 504, 229, 22)` | Bounds |
| About | Visible card | `(489, 316, 480, 340)` | Bounds |
| App menu | Menu body | `(1259, 24, 197, 328)` | Bounds |
| App menu | Menu items | `197 × 32` at y 28, 60, 92, 124, 156, 188, 220, 252, 284, and 316 | Bounds |
| Preferences | Menu body | `(1276, 24, 180, 372)` | Bounds |
| Preferences | Zoom selector and its open list | `(1379, 316, 65, 22)`; a list of 11 rows, each `65 × 22` | Bounds |
| Audio and MIDI Settings | Menu page, audio section, MIDI section | `(1035, 24, 420, 418)`, `(1035, 53, 420, 243)`, `(1035, 297, 420, 145)` | Bounds |
| Audio and MIDI Settings | Device type, output with `TEST`, sample rate, buffer size | `(1043, 104, 404, 22)`, `(1043, 155, 359, 22)` with `(1410, 155, 37, 22)`, `(1043, 207, 404, 22)`, `(1043, 259, 404, 22)` | Bounds |
| Audio and MIDI Settings | MIDI input list, ROLI auto connect toggle | `(1043, 326, 404, 81)`, `(1415, 415, 32, 19)` | Bounds |
| `NEW` menu | Menu with three rows | `125 × 66`, rows `125 × 22`, at the `NEW` button | Bounds for the size |
| Solstice app menu | Menu body with nine rows | `(1259, 30, 197, 296)`, rows `197 × 32` from y 34. The Solstice menu has no header row, so it starts under the top bar. The plug-in menu has no ROLI Setup or engine rows, so its body is `197 × 168`. The menu has no `Animation` row. The Windows `Show animations` setting controls the motion of the Seaboard gesture feedback. | Bounds |
| Preset browser | Header row: library icon, search, reload | `(11, 38, 43, 21)`, `(87, 38, 162, 22)`, `(282, 39, 25, 20)` | Bounds |
| Preset browser | Soundpack tiles and promotion panel | `(7, 69, 312, 712)`, `(39, 787, 240, 65)` | Bounds |
| Preset browser | Filters column | `(321, 69, 423, 809)` | Bounds |
| Preset browser | `TYPE`, `ENGINE`, `LOCATION`, `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` groups | `(321, 93, 240, 52)`, `(561, 93, 181, 52)`, `(321, 187, 422, 52)`, `(321, 280, 422, 76)`, `(321, 398, 422, 124)`, `(321, 563, 422, 100)`, `(321, 705, 422, 148)` | Bounds |
| Preset browser | `PRESETS`, `PLAYLISTS`, `EDIT PLAYLIST` tabs | `(753, 39, 57, 20)`, `(817, 39, 64, 20)`, `(889, 39, 84, 20)` | Bounds |
| Preset browser | List search, sort, favorites, random | `(781, 77, 191, 22)`, `(1005, 78, 25, 20)`, `(1038, 78, 25, 20)`, `(1071, 78, 25, 20)` | Bounds |
| Preset browser | Preset list | `(745, 108, 364, 770)` | Bounds |
| Preset browser | Preset info, macros, mode box | `(1109, 69, 351, 243)`, `(1109, 549, 351, 216)`, `(1109, 766, 351, 112)` | Bounds |
| Preset browser | Audition piano | `(3, 882, 1453, 86)` | Bounds |
| Playlists | Playlist list and rows | `(745, 108, 356, 736)`; rows `(755, 118 + 24n, 336, 20)` | Bounds |
| Save As | Tag column and its header | `(0, 68, 493, 810)`, `(0, 30, 492, 37)` | Bounds |
| Save As | `TYPE`, `SOURCE`, `INSTRUMENT`, `ARTICULATION`, `TIMBRE` groups | `(0, 109, 279, 52)`, `(0, 236, 492, 52)`, `(0, 363, 492, 100)`, `(0, 537, 492, 100)`, `(0, 712, 492, 124)` | Bounds |
| Save As | Name field, description, macros row | `(672, 231, 610, 22)`, `(647, 340, 660, 229)`, `(501, 627, 952, 113)` | Bounds |
| Save As | `Cancel` and save buttons | `(877, 799, 95, 20)`, `(981, 799, 95, 20)` | Bounds |
| Equator2 unsaved dialog | Card, body, title row, close icon, message | `(583, 396, 295, 180)`, `(603, 416, 255, 140)`, `(603, 416, 255, 30)`, `(837, 416, 20, 20)`, `(613, 458, 235, 33)` | Reference |
| Equator2 unsaved dialog | `CANCEL`, `OK`, `IGNORE WARNINGS` toggle | `(631, 503, 94, 20)`, `(735, 503, 94, 20)`, `(765, 533, 32, 19)` | Reference |
| Solstice unsaved dialog | Card and body | The Equator2 card and body: `(583, 396, 295, 180)`, `(603, 416, 255, 140)` | Bounds |
| Solstice unsaved dialog | Title row, close icon, message | `(603, 416, 255, 30)`, `(837, 416, 20, 20)`, `(613, 458, 235, 33)` | Bounds |
| Solstice unsaved dialog | `Save`, `Discard`, `Cancel` | `75 × 20` each at y 503: `(614, 503, 75, 20)`, `(693, 503, 75, 20)`, `(772, 503, 75, 20)` | Bounds |
| Filter type panel | Card, body, close icon | `(129, 371, 412, 470)`, `(149, 391, 372, 430)`, `(501, 391, 20, 20)` | Bounds |
| Filter type panel | Tiles | `114 × 74` at x 159, 277, and 397 and y 421, 500, 579, 658, and 737 | Bounds |
| Filter type panel | Filter 2 card | `(860, 371, 412, 470)`: the Filter 1 card at the same offset from the Filter 2 strip | Derived |
| Modulation pop-up with one connection | Card, connection row, amount slider, `DELETE`, new source row | `(329, 425, 800, 122)`, `(329, 481, 800, 36)`, `(816, 490, 175, 18)`, `(1043, 489, 72, 20)`, `(333, 522, 229, 22)` | Bounds |
| Plug-in shell | Right group of the top bar, menu icon | `(968, 0, 493, 30)`, `(1185, 3, 24, 24)` | Image |
| Plug-in shell, Engine Ready | Empty `INSTALL` slot, status badge | `(1308, 3, 57, 24)`, `(1373, 7, 80, 16)` | Derived |
| Plug-in shell, Engine Loading | Empty `INSTALL` slot, status badge | `(1299, 3, 57, 24)`, `(1364, 7, 89, 16)` | Derived |
| Plug-in shell, Engine Error | Empty `INSTALL` slot, status badge, `Retry` | `(1264, 3, 57, 24)`, `(1329, 7, 74, 16)`, `(1411, 3, 42, 24)` | Derived |
| Plug-in MIDI settings | Card, title row | `(490, 384, 480, 204)`, `(506, 400, 448, 16)` | Derived |
| Plug-in MIDI settings | `MPE` toggle, `Zone` selector, `Member channels` selector | `(506, 450, 36, 20)`, `(659, 448, 141, 24)`, `(812, 448, 142, 24)` | Derived |
| Plug-in MIDI settings | `Tuning mode` selector box | `(506, 500, 141, 24)` | Derived |
| Plug-in MIDI settings | Hairline, `Reset to Defaults`, `Done` | Hairline at y 536; `(506, 548, 103, 24)`, `(858, 548, 96, 24)` | Derived |
| Plug-in MIDI settings, Maqam | Card, `Tuning mode`, `Maqam profile`, and `Tonic` selector boxes | `(490, 358, 480, 256)`, `(506, 474, 141, 24)`, `(506, 526, 141, 24)`, `(659, 526, 141, 24)` | Derived. `50-cent approximation` sits beside `Tonic`. |
| Plug-in MIDI settings, Maqam | `Reset to Defaults` | `(506, 574, 103, 24)` | Derived |

### Seaboard Block page geometry

Equator2 has no Seaboard Block page, so these rows are Solstice targets. The body keeps the 2:1 shape of the hardware and fills most of the page area. The side bezels hold the chevrons outside the playing surface, so a chevron never takes a touch from a note. The preset selector box sits 32 px above the body and has the width of the seven centre keywaves, so its centre is the centre of the body. The ±2 px check applies to each row.

| State | Panel | Canvas bounds | Evidence |
| --- | --- | --- | --- |
| Seaboard | Stage | `(0, 30, 1461, 942)` | Bounds of the Solstice target |
| Seaboard | Preset selector | `(562, 121, 336, 24)` | Bounds of the Solstice target |
| Seaboard | Keys selector | `(1257, 42, 192, 44)` | Bounds of the Solstice target |
| Seaboard | Instrument body | `(98, 177, 1264, 632)` | Bounds of the Solstice target |
| Seaboard | Playing surface | `(130, 189, 1200, 588)` | Bounds of the Solstice target |
| Seaboard | Octave chevrons | `(102, 205, 24, 24)`, `(1334, 205, 24, 24)` | Bounds of the Solstice target |
| Seaboard, Quarter tones on | `+50¢` strip | `(98, 833, 1264, 56)` | Bounds of the Solstice target. It sits under the body, so the body and the surface keep their bounds. |

## Layout contract

The tables specify the controls that the layout test compares. Each row gives one control in its panel. The order of rows within a panel is the order of its controls. A slash in a region name separates a panel from a group inside that panel.

`All` applies to every state of the named surface. Each fixture names the applicable states, such as `Normal`, `Dials`, `Expression`, and `MPE` for a normal MPE view with macro dials. The test keeps the rows for those states in table order. A `+` in the page or state column supplies the row to each named page or state.

A numbered occurrence identifies a repeated panel. A range includes both endpoints. For example, `1–3` gives three panels, each with the listed controls. `Each` repeats a panel for the ordered items in the fixture. `—` means the panel occurs once. The test reads all controls in one occurrence before it moves to the next occurrence.

Text in backticks gives the visible label with exact case. For a control without a fixed visible label, the row gives the accessible name. Values that come from a preset or a fixture stay separate from the fixed label. A fixture supplies its actual names and values in its typed model. A disabled or read-only control keeps its type in the contract.

### Shell and shell overlays

The shell reads in table order at every scale. `Dirty` shows `SAVE` for a preset that supports Save. `Host error` shows `Select VST3`. `Plug-in shell` is the shell in the plug-in profile of [Solstice VST3](SOLSTICE_VST3.md#what-the-daw-owns). It has no `INSTALL`, and its empty slot keeps the other controls in place. Its badge names the engine, and `Host error` shows `Retry`. `MIDI settings` is the plug-in settings modal. [60-plugin-shell.png](../../.impeccable/mocks/60-plugin-shell.png) and [61-plugin-midi-settings.png](../../.impeccable/mocks/61-plugin-midi-settings.png) show both.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Shell + Plug-in shell | All | Wordmark | Left | — | `SOLSTICE` | Button |
| Shell + Plug-in shell | All | Editor tabs | Left | — | `SYNTH` | Icon tab |
| Shell + Plug-in shell | All | Editor tabs | Left | — | `ROUTING` | Icon tab |
| Shell + Plug-in shell | All | Editor tabs | Left | — | `EFFECTS` | Icon tab |
| Shell + Plug-in shell | All | Global | Left | — | `GLOBAL` | Button |
| Shell + Plug-in shell | All | Seaboard | Center | — | `SEABOARD` | Icon tab |
| Shell + Plug-in shell | All | Preset navigation | Center | — | Previous preset | Icon button |
| Shell + Plug-in shell | All | Preset navigation | Center | — | Next preset | Icon button |
| Shell + Plug-in shell | All | Preset navigation | Center | — | Preset name | Button |
| Shell + Plug-in shell | Dirty | File actions | Center | — | `SAVE` | Button |
| Shell + Plug-in shell | All | File actions | Center | — | `SAVE AS` | Button |
| Shell + Plug-in shell | All | File actions | Center | — | `NEW` | Button |
| Shell + Plug-in shell | All | History | Right | — | Undo | Icon button |
| Shell + Plug-in shell | All | History | Right | — | Redo | Icon button |
| Shell + Plug-in shell | All | Monitor | Right | — | Waveform analyzer | Icon toggle |
| Shell + Plug-in shell | All | Monitor | Right | — | `MASTER` | Knob |
| Shell + Plug-in shell | All | Monitor | Right | — | MIDI reset | Icon button |
| Shell + Plug-in shell | All | App menu | Right | — | Menu | Icon button |
| Shell | All | Install and host | Right | — | `INSTALL` | Button |
| Shell | Host loading | Install and host | Right | — | `VST3 Loading` | Status badge |
| Shell | Host ready | Install and host | Right | — | `VST3 Ready` | Status badge |
| Shell | Host error | Install and host | Right | — | `VST3 Error` | Status badge |
| Shell | Host error | Host recovery | Right | — | `Select VST3` | Button |
| Plug-in shell | Host loading | Engine | Right | — | `Engine Loading` | Status badge |
| Plug-in shell | Host ready | Engine | Right | — | `Engine Ready` | Status badge |
| Plug-in shell | Host error | Engine | Right | — | `Engine Error` | Status badge |
| Plug-in shell | Host error | Engine recovery | Right | — | `Retry` | Button |
| About | All | Banner | Center | — | Solstice banner | Image |
| About | All | Banner | Right | — | `Close` | Icon button |
| About | All | Version | Center | — | Version | Read-only text |
| About | All | Version | Center | — | Build | Read-only text |
| About | All | Credits | Center | — | Author | Read-only text |
| About | All | Credits | Center | — | Credits | Read-only text |
| About | All | Credits | Center | — | `Licenses` | Link |
| About | All | Source code | Center | — | Source code | Read-only text |
| About | All | Source code | Center | — | `github.com/sabbour/solstice` | Link |
| About | All | Feedback | Center | — | Feedback | Read-only text |
| About | All | Feedback | Center | — | `GitHub Issues` | Link |
| About | All | Trademarks | Center | — | Trademark note | Read-only text |
| App menu + Plug-in app menu | All | Commands | Right | — | `Open…` | Menu item |
| App menu | All | Commands | Right | — | `Audio and MIDI Settings…` | Menu item |
| Plug-in app menu | All | Commands | Right | — | `MIDI Settings…` | Menu item |
| App menu | All | Commands | Right | — | `ROLI Setup` | Menu item |
| App menu | All | Commands | Right | — | `Solstice Engine` | Menu item |
| App menu | All | Commands | Right | — | `VST3 Engine` | Menu item |
| App menu | All | Commands | Right | — | `Select VST3…` | Menu item |
| App menu + Plug-in app menu | Touch screen | Commands | Right | — | `Touch Settings` | Menu item |
| App menu + Plug-in app menu | All | Commands | Right | — | `Manual` | Menu item |
| App menu + Plug-in app menu | All | Commands | Right | — | `Support` | Menu item |
| App menu | Updates | Commands | Right | — | `Check for Updates` | Menu item |
| App menu | Update offer | Commands | Right | — | `View Release` | Menu item |
| App menu + Plug-in app menu | All | Commands | Right | — | `About Solstice` | Menu item |
| Audio and MIDI settings | All | Audio output | Center | — | Driver type | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Output device | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Sample rate | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | Buffer size | Selector |
| Audio and MIDI settings | All | Audio output | Center | — | `Play Test Tone` | Button |
| Audio and MIDI settings | All | Audio output | Center | — | Output level | Meter |
| Audio and MIDI settings | All | MIDI inputs | Center | — | `MPE` | Toggle |
| Audio and MIDI settings | All | MIDI inputs | Center | — | `Zone` | Selector |
| Audio and MIDI settings | All | MIDI inputs | Center | — | `Member channels` | Selector |
| Audio and MIDI settings | All | MIDI inputs | Center | — | Tuning mode | Selector |
| Audio and MIDI settings | Maqam | MIDI inputs | Center | — | Maqam profile | Selector |
| Audio and MIDI settings | Maqam | MIDI inputs | Center | — | Tonic | Selector |
| Audio and MIDI settings | All | MIDI inputs | Center | Each input | Enable MIDI input | Checkbox |
| Audio and MIDI settings | All | Actions | Center | — | `Reset to Defaults` | Button |
| Audio and MIDI settings | All | Actions | Center | — | `PRISM settings` | Button |
| Audio and MIDI settings | All | Actions | Center | — | `Done` | Button |
| MIDI settings | All | MPE | Center | — | `MPE` | Toggle |
| MIDI settings | All | MPE | Center | — | `Zone` | Selector |
| MIDI settings | All | MPE | Center | — | `Member channels` | Selector |
| MIDI settings | All | MPE | Center | — | Tuning mode | Selector |
| MIDI settings | Maqam | MPE | Center | — | Maqam profile | Selector |
| MIDI settings | Maqam | MPE | Center | — | Tonic | Selector |
| MIDI settings | All | Actions | Center | — | `Reset to Defaults` | Button |
| MIDI settings | All | Actions | Center | — | `Done` | Button |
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

The `Analyzer` state replaces the expanded source. The source filter appears in every expanded source state: wavetable, Noise, Sampler, Granular, and read-only. The Granular state has its own rows. Its filter rows are the same as those of the other states. The two shared filter strips remain below the top panel in every state.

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
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | Power | Toggle |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | Filter response | Read-only graph |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | Filter type | Selector |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `Cut` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `Res` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `Drive` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `Key` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `TONE` | Toggle |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | Previous tone position | Icon button |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | Next tone position | Icon button |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `HPF` | Knob |
| SYNTH | Expanded wavetable + Expanded Noise + Expanded Sampler + Expanded read-only source | Expanded source/Filter | Center | — | `LPF` | Knob |
| SYNTH | Expanded Sampler | Expanded source/Sample | Center | — | Sample waveform | Read-only graph |
| SYNTH | Expanded Sampler | Expanded source/Sample | Center | — | Content name | Read-only text |
| SYNTH | Expanded Sampler | Expanded source/Sample | Center | — | `Start Offset` | Knob |
| SYNTH | Expanded Sampler | Expanded source/Sample | Center | — | `+12dB boost` | Toggle |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | Sample waveform | Read-only graph |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | Content name | Read-only text |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Sample Index` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `NOTE` | Segment button |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `INDEX` | Segment button |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Direction` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Scan Rate` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Position` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Rnd. Pos.` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Rate` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `SYNC` | Toggle |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Size` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Shape` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | Grain shape | Read-only graph |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Tilt` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Stereo Width` | Knob |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `UPDATE PITCH` | Toggle |
| SYNTH | Expanded Granular | Expanded source/Granular | Center | — | `Rnd. Pitch` | Knob |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Source type | Read-only selector |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Content name | Read-only selector |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | `READ-ONLY` | Status badge |
| SYNTH | Expanded read-only source | Expanded source/Read-only | Center | — | Read-only reason | Read-only text |
| SYNTH | Analyzer | Analyzer | Center | — | Waveform | Read-only graph |
| SYNTH | Analyzer | Analyzer | Center | — | `WAVEFORM` | Tab |
| SYNTH | Analyzer | Analyzer | Center | — | `SPECTRUM ANALYZER` | Tab |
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
| Lower workspace | Normal | Macros | Left | — | Rename | Button |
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
| Lower workspace | Matrix | Modulation/Matrix | Center | — | Search connections | Search field |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each group | `SOURCE` | Disclosure button |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `TRANSFER FUNCTION` | Read-only graph |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `Edit` | Button |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `DESTINATION` | Selector |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `AMOUNT` | Bipolar slider |
| Lower workspace | Matrix | Modulation/Matrix | Center | Each connection | `DELETE` | Button |
| Lower workspace | Matrix | Modulation/Add connection | Center | — | `Choose source` | Selector |
| Lower workspace | Matrix | Modulation/Add connection | Center | — | `Choose destination` | Selector |
| Lower workspace | Matrix | Modulation/Add connection | Center | — | `ADD NEW CONNECTION` | Button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | Transfer function | Editable graph |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | `Reset curve` | Icon button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | `Copy curve` | Icon button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | `Export curve` | Icon button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | `Import curve` | Icon button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | Collapse | Icon button |
| Lower workspace | Matrix | Modulation/Transfer function | Center | Open route | Close | Icon button |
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
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | Load Multi-mod | Icon button |
| Lower workspace | Normal Multi-mod + Expanded Multi-mod | LFO and Multi-mod/Multi-mod | LFO side | — | Save Multi-mod as | Icon button |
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

### Seaboard Block page

The page reads in table order. It has no other control.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Seaboard Block | All | Appearance | Right | — | Keys | Segmented selector |
| Seaboard Block | All | Preset | Center | — | Preset | Selector |
| Seaboard Block | All | Instrument | Center | — | Octave down | Icon button |
| Seaboard Block | All | Instrument | Center | — | Seaboard Block | Piano |
| Seaboard Block | All | Instrument | Center | — | Octave up | Icon button |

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
| Modulation pop-up | All | Add connection | Center | — | Modulation source | Selector |
| Modulation pop-up | All | Add connection | Center | — | `ADD NEW CONNECTION` | Button |

### Preset browser and Save As

The left library and the filter groups come before the results. The preset details and the full-width audition piano come after the results. The `Presets`, `Playlists`, and `Edit playlist` states show different results panels. An unreadable row replaces the selectable preset row in the same position. In `Playlists`, each open playlist contains its own preset rows in playlist order.

| Page | State | Region | Side | Occurrence | Label | Type |
| --- | --- | --- | --- | --- | --- | --- |
| Preset browser | All | Library | Left | — | Open My presets folder | Icon button |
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
| Unsaved dialog | All | Title | Right | — | Close | Icon button |
| Unsaved dialog | All | Message | Center | — | `Save the current preset before this action?` | Read-only text |
| Unsaved dialog | All | Actions | Center | — | `Save` | Button |
| Unsaved dialog | All | Actions | Center | — | `Discard` | Button |
| Unsaved dialog | All | Actions | Center | — | `Cancel` | Button |

### Selector menus

An open selector uses a menu anchored to its control. A text list gets one item for each documented choice in [Field values](FIELD_VALUES.md). The list keeps the order in that spec. A list with more than 20 items, such as a long instrument list, stops at 20 rows and scrolls. When the keyboard focus moves to an item, the list scrolls to show that item. The filter grid and LFO waveform menu use buttons rather than menu items.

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
| INSTALL | All | Install target | Right | — | `Open ROLI folder` | Button |
| INSTALL | All | Install target | Right | — | `ROLI Setup` | Button |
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

A read-only selector keeps its selector shape and shows the known choice label. It has no step buttons, because the user cannot change the choice. The editor and Help use that label even when the user cannot change the choice. If the preset contains a value with no known choice, Solstice shows its stored value. If the field is absent, Solstice does not show a choice.

Solstice uses native JUCE controls for hit testing, focus, and accessibility. SVG is for fixed icons and static art, as [DESIGN.md](../../DESIGN.md#native-control-rule) specifies. Reusable controls receive typed view models and send typed actions. Services own files, plugin calls, and install jobs. This lets the editor and gallery run with fixture data.

## Acceptance

1. In a normal-width window, each page and modal shows the controls in the order in this spec. Its labels, choices, and values match the tables and [Field values](FIELD_VALUES.md).
2. Select a lower workspace tab and a modulation source on `SYNTH`. Switch to `ROUTING` and `EFFECTS`. The same tabs, source, and values stay selected.
3. Expand a wavetable source, adjust one of its sends on `ROUTING`, and return to `SYNTH`. The source remains selected, and both pages use the same source state.
4. Open a knob's modulation pop-up and adjust the amount of a connection. The matrix and destination ring show the change. With fixture state, choose a source, add a connection, and delete it, and check that the pop-up, matrix, and ring show each change. In the app, right-click an envelope or LFO tab, change the destination and one transfer function node of a route, then save and open the preset again. The source pop-up shows the same route.
5. Click a browser result once to load it. If the current preset has edits, the dialog offers `Save`, `Discard`, and `Cancel`. Check that `Cancel` and a failed save keep the current edits. Check that `Save` writes the edits before the load and that `Discard` loads without a write. Save a copy and check that its name has no `*`.
6. At full scale and at 75%, panels keep the same canvas bounds, and the editor canvas does not reflow or scroll. On a 1366 × 768 display at 125% Windows scale, the window fills the work area at 68%, and the canvas scrolls on the vertical axis. Menus and tooltips draw at the canvas scale next to their openers. Reach the same controls in the same order with visible focus. Closing a modal returns focus to its opener.
7. The component gallery and its tests cover normal, hover, focus, disabled, read-only, invalid, compact, and loading states.
8. Select an effect slot and change a setting of its effect. The inspector and the slot agree at both scales. With fixture state, choose an effect type and move the effect with the pointer and keyboard, and check that the selected effect and focus follow the move at both scales.
9. With fixture state, switch a source type and choose a wavetable, and check that the source row and center panel agree. With fixture state, add, move, and remove a Keytracking point with the pointer and keyboard. Playing the piano leaves the curve unchanged.
10. The acceptance for #66 uses fixtures for route add and delete, effect type changes and moves, source type and wavetable changes, and Keytracking point structure. [#108](../design/structural-editing.md) owns the acceptance for the live preset writes of these edits.
11. Click `SEABOARD` on `SYNTH`, `ROUTING`, `EFFECTS`, and the browser. The page shows only the instrument and its preset selector under the top bar. Change the octave and return to `SYNTH`. The footer shows the full Keytracking piano, and the curve, its selection and the preset edit marker stay unchanged.
12. On the `SEABOARD` page, hold a note and choose a preset in the preset selector. The held note ends, the preset loads, and the page stays open. The selector and the top bar show the new preset. The selector lists the presets of `<` and `>` in the same order.
13. In both products, use Tab, the arrows and Space at full scale and 75%. Each focused control stays visible. The screen reader gives the selected pitch and gesture values without a touch screen. The [MPE piano acceptance](MPE_PIANO.md#acceptance) applies at both scales.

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
| [#381](https://github.com/sabbour/solstice/issues/381) | [Seaboard Block view](../design/seaboard-block-view.md) | The multi-touch surface, channel ownership and live gesture marks |
| [#393](https://github.com/sabbour/solstice/issues/393) | [Seaboard Block page](../design/seaboard-block-page.md) | The `SEABOARD` tab and the full instrument page |

## Related documents

- [Solstice design system](../../DESIGN.md): Appearance and native control states.
- [Solstice mock gallery](../../.impeccable/mocks/README.md): Visual references for Solstice and its control library.
- [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure): The shell and component boundary.
