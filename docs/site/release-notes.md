# Release notes

Read the [CHANGELOG](https://github.com/sabbour/solstice/blob/main/CHANGELOG.md) on GitHub for commit-level details.

## Public Dev build

The [signed Windows x64 installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe) contains the 0.1.0 development preview. The [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) lists the source commit and includes a portable ZIP, checksums, and source.

PRISM imports a WAV file or a permitted YouTube recording. Mark up to two clips in the same source. PRISM separates the stems, selects a stem, and finds its notes. Each clip keeps its own match. **Save As** writes the improved sound as a new preset.

The preview also includes Rast and Bayati tuning, five additional Smart Chord shapes, live modulation markers, and stored macro names in **PERFORM** and the preset browser. **INSTALL** can open the ROLI folder. The native engine plays more Equator 1 oscillator shapes and FM configurations. Read the [0.1.0 preview overview](/release-0.1.0) for the core features.

### Recent additions

- **PRISM:** Match two clips together without replacing either clip's own result. PRISM compares spectrum and loudness over time to find one sound for both clips.
- **PRISM playback:** [Compare up to three sounds with the reference](/guide/prism#compare-the-match) while the search runs or after it pauses. Loop the candidate or play individual notes.
- **PRISM search:** Select a dot on the [search map](/guide/prism#read-the-search-map) to hear a trial. Expand the heatmap to follow each control across generations. **Factory start** names the original preset behind the edited copy.
- **PRISM jobs:** If Solstice closes during clip separation, the job tray shows **Interrupted** when Solstice reopens. Completed stems stay available.
- **Edit a PRISM candidate:** **Load Candidate** opens the match as a draft. Save the draft as a new file or discard it to return to the previous preset and its edits.
- **Arp start:** Start on the key press, or wait for the next step on the DAW grid in the VST3 when Sync is on and transport is running.
- **LFO rate:** Edit the rate in beat divisions with **SYNC** on or in Hz with **SYNC** off.
- **Sound:** Wavetable and Sampler sources keep their envelope tails after a fast key release. Noise with an Amp Envelope output route no longer gets a second gain change from note velocity.
- **Equator 1:** The native engine plays 667 of the 675 installed Equator 1 presets. It plays the Equator 1 digital waveform codes from the installed plug-in, the Ring Mod, and Keytracking in all four modes, including stored amounts outside 0 to 1. Expression curves stored in scientific notation also play. The audit left the original files unchanged.
- **Listening report:** The source tools render four short sounds in Equator2 and Solstice for listening. The audio stays local, and the results stay separate from the sound comparison counts.

## Core features

### Setup

- The setup page checks ROLI Studio Player 1.4.1 and configures the EXE and the VST3 to load presets and soundpacks from Solstice as one action.
- The setup page prepares the preset and Soundpack folders.

### Editor

- `SYNTH` shows six source rows around one center panel and the `WAVEFORM` and `SPECTRUM` analyzer.
- Wavetable Unison goes from 1 to 10 voices.
- `ROUTING` shows the send knobs of each source and the stored filter configuration.
- `EFFECTS` shows the input rail, 12 effect slots, and the inspector of the selected slot.
- `GLOBAL PRESET SETTINGS` sets tuning, level, voice mode, and portamento.
- The lower workspace holds the macros, modulation, envelopes, LFOs, and the keytracking piano.
- The modulation pop-up shows each connection to a knob and sets its amount.
- Each control shows its help in the Info panel, a tooltip, and the screen reader description.

### Sound

- The Solstice engine plays each preset. A control edit changes the sound of held notes while you drag.
- A preset change holds new notes until the new sound is ready, and then swaps the sound in one step.
- `Solstice Error` names the reason when the engine cannot play a preset. `Select VST3` plays the preset through the patched ROLI Studio Player VST3.
- The piano sends MPE notes on separate MIDI channels and shows the gestures of each note.
- `Audio and MIDI Settings` selects the audio device, the MIDI inputs, and the MPE layout.

### Presets

- The preset browser has filters, favorites, playlists, and an audition piano.
- `SAVE AS` writes presets into My presets.
- Factory presets are editable. `SAVE` replaces the factory file, and `SAVE AS` keeps the original.
- Presets in formats 2.0.6 to 2.0.10 open as format 2.0.11, and `SAVE` writes format 2.0.11.
- Presets before format 2.0.6 play with read-only controls.
- Each row in the browser shows an `MPE` or `Standard` type icon.

### Soundpacks

- `INSTALL` keeps each pack as a saved draft with its own presets and cover art.
- A new pack starts with one of 12 original default covers.
- `Import` reads an installed pack, and `Duplicate` copies a pack with new IDs.
- `Install Selected` keeps a backup of each replaced pack and recovers an interrupted install.
