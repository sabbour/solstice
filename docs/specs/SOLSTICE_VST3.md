# Solstice VST3

Solstice VST3 brings Solstice to a DAW as a Windows x64 instrument. It opens the same editor as the standalone Solstice application. The user can find, edit, hear, and save an Equator2 preset without leaving the DAW. It plays the same Equator2 preset bytes and local Soundpack assets through the original Solstice synth engine. It gives the user one sound path without a ROLI Studio Player VST3 patch.

## Background

The desktop application hosts the patched ROLI Studio Player VST3 today. That path remains the compatibility reference for Equator2 preset state and rendered sound. The [Solstice synth engine](SYNTH_ENGINE.md) owns the original source, routing, modulation, MPE, filter, and effect processor that the application and plug-in share.

The standalone editor is the product. It has the `SYNTH`, `ROUTING`, and `EFFECTS` pages and the lower workspace. It also has `GLOBAL PRESET SETTINGS`, the preset browser, the live waveform, the modulation pop-ups, context help, and the file commands. [Editor interface](EDITOR_UI.md), [Preset editing](PRESET_EDITING.md), [Preset library](PRESET_LIBRARY.md), [Tooltips and context help](HELP.md), and [MPE piano](MPE_PIANO.md) define that editor. A user who moves between the application and the DAW expects the same controls in the same places. With a reduced plug-in panel, the user must go back to the application for each edit. A second panel also drifts from the first after each fix. Thus the plug-in shows the full editor from the same UI code ([#262](https://github.com/sabbour/solstice/issues/262)).

A DAW owns audio devices, MIDI devices, transport, plug-in scanning, project saving, and plug-in automation. The plug-in respects those rules. The desktop installation workflows, onboarding, ROLI Studio Player patching, and Soundpack installation, prepare the computer and not a project. They stay in the application. The plug-in cannot depend on file dialogs owned by the application, ROLI state blobs, or the ROLI implementation.

## Behavior

### Open the instrument

The user installs the `Solstice.vst3` bundle and scans it in a VST3 host. The release installer offers this bundle in an elevated all-users install and writes it to `%CommonProgramFiles%\VST3\Solstice.vst3`. The portable ZIP keeps the complete bundle for a manual copy to that folder. The host identifies Solstice as an instrument with MIDI input and stereo output. It has no audio input and no MIDI output.

The plug-in starts with an original Noise preset that needs no external asset. A newly opened instrument can play before the user opens an Equator2 preset. The plug-in window opens the editor directly on `SYNTH`, without onboarding. The plug-in does not need ROLI Studio Player, because its sound comes from the Solstice engine.

### Edit in the plug-in window

The plug-in window shows the editor canvas of [Editor interface](EDITOR_UI.md#editor-canvas) with the same top bar, pages, lower workspace, overlays, gestures, focus order, and help. Every page and panel uses the same component, the same labels, and the same canvas rectangles as the application. The user can do these actions in the plug-in window:

| Area | What the user does |
| --- | --- |
| `SYNTH`, `ROUTING`, `EFFECTS` | Edit every control on each page, including source types, wavetables, effect types, effect moves, and routing gains. |
| Lower workspace | Edit macros, envelopes, LFOs, Multi-mod, Math, Random, `MOD PANELS`, `MOD MATRIX`, MPE Expression curves, and Keytracking. Play notes on the piano. |
| `GLOBAL` | Edit the preset settings in `GLOBAL PRESET SETTINGS`. |
| Preset browser | Search, filter, load, step with Up and Down, mark favorites, and edit playlists. |
| Live feedback | See the waveform and spectrum analyzer, the modulation spans, the moving modulation markers, and the piano gestures. |
| Modulation pop-ups | Add, change, and remove routes from a destination knob or a source tab. |
| Help | Read tooltips and the Info panel. Press F1 to pin a topic. |
| File commands | Use **New**, **Open**, **Save**, **Save As**, undo, and redo. |

A preset edit in the plug-in window changes the exact preset bytes and then the sound of that instance. The plug-in uses the same edit plans as the application. Thus a value edit changes only its declared span, and a structural edit changes only its declared blocks. An edit that the application blocks is blocked in the plug-in with the same reason.

The editor scales the canvas to the plug-in window and keeps the canvas ratio. The user can resize the window down to the 68% scale floor of the application. The window opens at the size that the project saved. A new instance opens at the fit scale that the application uses for the same display.

### What the DAW owns

The plug-in shows only the controls that act on the instance. The DAW owns the devices and the project, so the plug-in shell changes these items from the application shell:

| Application item | Plug-in item | Reason |
| --- | --- | --- |
| `INSTALL` | Not shown | Soundpack installation prepares the computer. The application owns it. |
| `VST3 Loading`, `VST3 Ready`, `VST3 Error` | `Engine Loading`, `Engine Ready`, `Engine Error` | The badge shows the Solstice engine of the instance. No ROLI VST3 is loaded. |
| `Select VST3` | `Retry` | Retry compiles the requested preset again, for example after the user installs a Soundpack. |
| `Solstice Engine`, `VST3 Engine`, `Select VST3…` menu items | Not shown | The instance plays only its own Solstice engine and never hosts a ROLI VST3. |
| `Audio and MIDI Settings…` | `MIDI Settings…` | The DAW selects the audio driver, device, sample rate, buffer size, and MIDI inputs. |
| `MASTER` | `MASTER` | The knob sets the `Master` automation parameter of the instance. |
| MIDI reset | MIDI reset | The button releases the held notes and clears the effect tails of the instance. |

`MIDI Settings…` opens a modal with `MPE`, `Zone`, `Member channels`, `Tuning mode`, `Reset to Defaults`, and `Done`. It sets the MPE layout of the instance, as [Play MIDI and MPE](#play-midi-and-mpe) describes. `Tuning mode` selects Standard, [Quarter-tone keys](QUARTER_TONE.md), or [Maqam](MAQAM_TUNING.md) for the instance. In Maqam, `Maqam profile` and `Tonic` show under it. It has no device selector, test tone, meter, or input checkbox, because the DAW routes MIDI to the instance. [60-plugin-shell.png](../../.impeccable/mocks/60-plugin-shell.png) shows the plug-in top bar in its three engine states, and [61-plugin-midi-settings.png](../../.impeccable/mocks/61-plugin-midi-settings.png) shows `MIDI Settings…`.

The plug-in shows no onboarding, ROLI Studio Player patch state, or Soundpack workspace. It still reads the installed Soundpacks. The wavetable browser lists their wavetables, and the sample browser lists their instruments. The engine resolves their assets by ID. The plug-in reads the My presets folder that the application uses. If the user chose another preset folder in onboarding, the plug-in uses that folder. Otherwise, the plug-in uses `ROLI\Equator2\Presets` in the Documents folder of the user. The plug-in never changes the settings of the application.

The preset browser in the plug-in lists the same factory presets and My presets as the application. A preset load sends the preset to the Solstice engine of the instance. If the engine cannot compile the preset, the previous sound keeps playing and the editor shows the reason. An older format and a missing asset are examples.

### Open, save, and keep edits

**New**, **Open**, **Save**, and **Save As** follow [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) and [Preset library](PRESET_LIBRARY.md#edit-and-save) with no plug-in exception. **Save** writes the open file and keeps the UUID. **Save As** writes a copy with a new UUID into My presets. An unchanged open and save gives byte-identical output. The unsaved dialog opens before a browser load, `<` or `>` navigation, **New**, and **Open**.

The plug-in window can close while the instance stays in the project. The open preset, its unsaved edits, its undo history, the page, and the selections stay with the instance. When the user opens the window again, the editor shows the same state. The window close never asks the user to save, because the close loses no data.

The DAW project stores the open preset of each instance, including unsaved edits. The user can save the project, close the DAW, and open the project again. Each instance then shows the same preset, the same `*` marker, and the same file target. **Save** then writes the same file. If another application changed that file, **Save** does not write and tells the user to use **Save As**. If the file is gone, **Save** writes it again at the same path with the same UUID, as in the application. **Save** also makes the folder of that path if the folder is missing. If Windows refuses the write, the edits stay, and the editor shows the reason and tells the user to use **Save As**. The undo history starts empty after the project opens again. The editor shows the restored preset also when the DAW restores the project before the user opens the plug-in window.

The DAW can remove an instance or close a project without a question from the plug-in. The project and the DAW undo history keep the last state of the instance. A preset file changes only when the user chooses **Save** or **Save As**. If the DAW removes the instance while a file chooser is open, the chooser result writes no file. Each saved project state holds the preset bytes and the **Save** target of one moment. This is also true when the DAW saves during a load or a save.

### Load a preset

The user loads a `.equatorpreset` from the preset browser or with **Open**. The plug-in stores the exact bytes in its state, compiles a candidate engine on a worker thread, and keeps the current accepted sound active. It swaps the candidate at an audio-block boundary after all active sources and routes are ready.

A blocked candidate leaves the requested preset bytes in the state so the DAW can save them. The state also keeps the exact accepted preset as a fallback. The previous accepted sound keeps playing. The editor shows the requested preset and the playing preset. It names the missing asset or unsupported rule and offers **Retry** after the user installs the content.

The plug-in uses the same base and Soundpack catalogs as the desktop application. It resolves a Wavetable or instrument by exact preset ID. Solstice never adds a resolved asset path to DAW state, and it never falls back from a missing ID to an asset with a similar name.

### Play MIDI and MPE

In GLOBAL, `EXTERNAL` follows the DAW and `INTERNAL` uses the [user tempo](EDITOR_UI.md#global-preset-settings). New instances start in `EXTERNAL`. Each instance tracks the last finite, positive DAW tempo in both modes, even when transport stops. Before the first valid tempo, the external clock runs at 120 BPM. If the DAW omits the tempo or sends an invalid value, this clock keeps its last valid rate. A DAW grid start still needs a running transport, a current valid DAW tempo and a beat position.

State version 8 adds the Standard channel, three bend ranges and the previous MPE zone for Standard input. Earlier projects keep their mode and member count. They use All, a Standard range of 2 semitones, a member range of 48 and a global range of 12.

State version 7 saves the clock source and fractional user tempo outside the preset. Earlier projects use `EXTERNAL` and a user tempo of 120 BPM. The project does not store the DAW tempo. The [Equator2 2.5.2 glide measurements](https://github.com/sabbour/solstice/pull/961) establish the playback rates and restore behavior.

The DAW sends note-on, note-off, pitch bend, CC74, channel pressure, and reset events. The processor splits variable-size blocks into chunks of at most 512 frames. It rebases each event offset inside its chunk. A note-off retains its velocity for the Lift expression curve. A note from the editor piano starts at the next audio block, with the DAW MIDI of that block. When the user releases a piano key, its note-off reaches the next audio block with its release velocity for Lift. A fast burst of notes can leave no space for a release velocity. Then the note still stops at the next audio block, with a release velocity of 0.

The plug-in follows the MPE layout stored in its state. `MIDI Settings…` offers Lower, Upper, and Standard modes plus the member-channel count. Solstice starts from the desktop lower-zone defaults. Lower and Upper modes accept notes on channels 1 and 16 and on all selected member channels. Lower mode uses channel 1 as the master channel. Upper mode uses channel 16 as the master channel. Standard mode accepts all 16 channels as independent note channels or one selected channel. [Note configuration](EDITOR_UI.md#first-row) sets the Standard channel and the bend ranges in the same instance state. A second note on another member channel keeps its own gesture values and voice state.

An All Notes Off message releases the active notes on one channel. An All Sound Off message stops the active notes on one channel. A master-channel pitch bend, All Notes Off, or All Sound Off message applies to the master and every member channel in its MPE zone.

### Automate performance controls

The plug-in exposes stable normalized parameters for Macro 1, Macro 2, Macro 3, X, Y, and Master. Each value uses the range 0 to 1. A new instance starts Macro 1, Macro 2, Macro 3, X, and Y at 0. Master starts at 1. The host names and automates these controls. A preset load maps the exact `Macro 1` to `Macro 5` fields to the first five parameters. X uses `Macro 4`, and Y uses `Macro 5`. Master stays separate from preset bytes. A parameter change reaches the next audio-block boundary without a preset recompile and without a file edit.

The macro dials, the macro faders, the X/Y pad, and `MASTER` in the editor move the same parameters. A drag in the editor is one automation gesture, so the DAW can record it. DAW automation moves the same editor controls. These live values do not edit the preset and do not add the `*` marker, as in the application.

The DAW state stores each performance value. A parameter change and preset load use independent revisions, so a delayed load cannot replace a newer automation value.

### Save and restore a project

The [performance layers](PERFORMANCE.md#rules) add Smart Chords, all three Arpeggiator layers and four Audio Effects pad settings to project state. Older projects open with all three modules off. A restore starts with no held keys, pending steps or pad contacts.

State version 9 saves the [pattern routes](PERFORMANCE.md#modulate-a-pattern) with their source lanes, signed amounts and bypass settings. Versions 1 through 8 open with empty routes. The project saves the base settings, not the last values from the clock.

State version 10 adds one byte after the pattern routes. Bits 0 through 4 store the [Smart Chord gestures](PERFORMANCE.md#play-a-melody-inside-a-chord) in Press, Glide, Slide, Strike and Lift order. The remaining bits are zero. Earlier projects open with all five switches off.

State version 3 stores the complete native performance settings. Versions 1 and 2 restore their defaults. State version 4 adds the `Quarter tones` switch after the performance settings, and versions 1 to 3 restore it off. State version 6 adds [`Arp start`](PERFORMANCE.md#start-the-pattern-on-the-daw-grid) to the end of the performance settings, and versions 1 to 5 restore `Key press`. A project keeps each pad Hold switch and its coordinates, but not a transient contact.

The versioned plug-in state stores the exact requested and accepted preset bytes, the six performance values, the MPE layout, and the tuning mode, Maqam profile, and tonic. It also stores the open document, the editor scale, and the state format version. The open document is the file path of the preset, its source, and the SHA-256 of its last saved bytes. The requested bytes are the preset that the editor shows, with its unsaved edits. The state does not store decoded assets, voice state, undo history, or the accepted processor.

Solstice adds no resolved asset path to state. The preset file path is the **Save** target only, and asset resolution never reads it. Imported opaque bytes can contain a path, and the plug-in preserves those bytes.

A valid restore tries the requested preset and then the saved accepted fallback. A new instance does this before the first audio block. A running instance does this as a candidate. A blocked request keeps its bytes for a later retry. A well-framed state with an unknown version stays byte-for-byte on the next save until the user loads a replacement. The editor reports the version error and requires an explicit replacement load. A state from the first plug-in version opens its requested preset as a draft without the `*` marker.

A corrupt state leaves the last accepted sound active and gives an editor error. An initial restore that cannot compile the request or fallback reports the reason and produces silence because no accepted processor exists.

## Rules

- The plug-in cannot load an external ROLI synth implementation. Its processor uses original Solstice C++.
- The plug-in cannot embed or redistribute ROLI presets, Wavetables, samples, or instruments. It reads the installed user assets in place. Solstice never adds a resolved asset path to plug-in state. Paths already present in imported opaque bytes stay unchanged.
- The plug-in window uses the same pages, panels, components, and editor actions as the application. A plug-in copy of a page or panel is not allowed, because a copy drifts from the application after each fix.
- A preset write from the plug-in uses the same edit plans, **Save** rules, and **Save As** rules as the application. The plug-in never rewrites a preset as standard XML and never writes into the Factory Library outside **Save** on an open format 2.0.11 factory preset.
- Solstice-owned audio processing cannot parse preset text, scan folders, decode files, allocate memory, take a Solstice lock, or build a JUCE graph. The host and JUCE can apply their own callback lock before they call the processor.
- A failed compile cannot stop the accepted sound or change the preset bytes requested by the DAW.
- The plug-in cannot depend on `app`, onboarding, setup patching, the Soundpack workspace, or the Soundpack transaction worker.
- The preset module stays pure C++ over bytes. It does not gain VST3, JUCE, or Windows path types.
- The project stores source that builds the complete processor, editor, and plug-in.

## Acceptance

1. A Windows x64 VST3 host scans the bundle and opens Solstice as a stereo instrument with MIDI input and no audio input.
2. A new instance makes audible Noise without a ROLI VST3 or ROLI factory asset.
3. The plug-in loads one complete Wavetable, Sampler, Noise, and Granular preset from exact local asset IDs.
4. The plug-in preserves exact preset bytes through get-state and set-state, including unknown blocks.
5. The six performance parameters appear with stable IDs and retain their values through project save, close, and reopen.
6. A fixed MIDI sequence renders the same samples through the desktop Solstice engine and the plug-in at the same sample rate and block size.
7. Two independent instances keep separate notes, voices, assets, performance values, random state, open presets, and undo history.
8. Variable-size blocks keep MIDI sample offsets and MPE member-channel values.
9. A missing asset or unsupported sound rule leaves the previous accepted sound active and gives one visible reason.
10. A corrupt state leaves the last accepted state active.
11. The packaged plug-in bundle contains no ROLI binary, preset, Wavetable, sample, or instrument payload.
12. The complete bundle builds from source and records the same license and source-offer terms as the desktop release.
13. The release ZIP and installer contain the same complete bundle. The installer puts it in the 64-bit Common Files VST3 folder during an all-users install.
14. A first-block render after a valid project restore uses the restored preset and keeps the first MIDI event at its recorded offset.
15. A host rebuild with the same source reopens an existing project as the same Solstice instrument.
16. A host stop and restart clears held voices and tails without requiring a note-off.
17. A live restore tries the saved accepted fallback when the requested preset is blocked.
18. The plug-in window shows `SYNTH`, `ROUTING`, `EFFECTS`, the lower workspace, `GLOBAL PRESET SETTINGS`, and the preset browser. It also shows both modulation pop-ups, **SAVE AS**, the unsaved dialog, and the help views. Each one passes the [layout contract](EDITOR_UI.md#layout-contract) with the plug-in shell changes from [What the DAW owns](#what-the-daw-owns).
19. Gallery snapshots of each editor page and overlay in the plug-in shell match the application snapshots in every region outside the top bar. The plug-in top bar and `MIDI Settings…` have their own snapshots at canvas size and at 75%.
20. Load a factory preset and a My presets preset from the plug-in browser. The editor shows the loaded values, the macro names, the disabled states, the modulation spans, and the live waveform of each preset.
21. Change a control on each editor page, move an effect, add and remove a route, and edit one MPE Expression curve. Each change reaches the sound of the instance, and undo restores the exact previous bytes.
22. Use **New**, **Open**, **Save**, and **Save As** in the plug-in. **Save** writes the open file. **Save As** writes a copy in My presets. An unchanged open and save is byte-identical. **Save** of an open file that is gone writes the file again with the same UUID.
23. Edit a preset without a save. Save the DAW project, close the DAW, and open the project. The instance shows the same requested bytes, `*` marker, and **Save** target. It keeps the performance values, MPE layout, and window size, and it plays the accepted preset.
24. Close and open the plug-in window during an edit and with a file chooser open. The preset, its edits, the undo history, and the page stay. No callback reaches a destroyed view. Remove the instance with a file chooser open, then choose a file. No file is written, and the DAW keeps running.
25. Drag a macro dial in the editor while the DAW records automation. The DAW records one gesture. Automation playback moves the same dial.
26. The keyboard, pointer, modal, focus, and F1 help behavior in the plug-in window agree with the application.
27. The application and two instances in separate DAW processes add different favorites at the same time. All the favorites stay after a restart of the DAW and the application.
28. The build of the plug-in links no `app`, `host`, `setup`, or `soundpacks` library.
29. Save the DAW project many times while the editor loads, edits, and saves presets. Each saved state holds preset bytes and a **Save** target from the same document.
30. Open a saved project and then open the plug-in window for the first time. The editor shows the restored preset, `*` marker, and **Save** target.
30. Play editor piano notes at a normal rate with different release speeds. Each note releases once with its own release velocity. Then play many notes in a fast burst and release each key. Every released note stops, and only a release that the burst overflowed uses a release velocity of 0.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Solstice VST3](../design/solstice-vst3.md) | The Solstice processor, VST3 wrapper, state format, and packaged instrument |
| Full plug-in editor | [#262](https://github.com/sabbour/solstice/issues/262) | [Solstice VST3](../design/solstice-vst3.md#share-one-editor) | The shared editor module, the plug-in shell, document state, and the editor in the plug-in window |

## Related documents

- [Solstice synth engine](SYNTH_ENGINE.md): Original DSP behavior and compatibility acceptance.
- [Editor interface](EDITOR_UI.md): The pages, the shell, the layout contract, and the gestures that the plug-in window shows.
- [Preset editing](PRESET_EDITING.md): Exact edits, **New**, **Save**, and **Save As**.
- [Preset library](PRESET_LIBRARY.md): The browser sources, the save folder, favorites, and playlists.
- [Tooltips and context help](HELP.md): The help in the plug-in window.
- [MPE piano](MPE_PIANO.md): The piano in the lower workspace.
- [VST3 auditioning](VST3_HOST.md): ROLI Studio Player compatibility hosting.
- [Preset format](PRESET_FORMAT.md): Exact preset bytes and state rules.
- [Architecture](../ARCHITECTURE.md): Module direction, threading, and processor ownership.
