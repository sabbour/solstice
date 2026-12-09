# Release notes

All Solstice releases appear on this page. Read the full [CHANGELOG](https://github.com/sabbour/solstice/blob/main/CHANGELOG.md) on GitHub for commit-level details.

## 0.1.0

Solstice 0.1.0 is the first release. It edits MPE presets, plays them through the ROLI Studio Player VST3 engine, and installs Soundpacks.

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

- Solstice hosts the ROLI Studio Player VST3 and reloads the sound when you release a control.
- The piano sends MPE notes on separate MIDI channels and shows the gestures of each note.
- `Audio and MIDI Settings` selects the audio device, the MIDI inputs, and the MPE layout.

### Presets

- The preset browser has filters, favorites, playlists, and an audition piano.
- `SAVE AS` writes presets into My presets.
- Factory and older presets play with read-only controls.

### Soundpacks

- `INSTALL` keeps each pack as a saved draft with its own presets and cover art.
- A new pack starts with one of 12 original default covers.
- `Import` reads an installed pack, and `Duplicate` copies a pack with new IDs.
- `Install Selected` keeps a backup of each replaced pack and recovers an interrupted install.
