# Release notes

Read the [CHANGELOG](https://github.com/sabbour/solstice/blob/main/CHANGELOG.md) on GitHub for commit-level details.

## Public Dev build

The [Windows x64 installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe) contains the 0.1.0 development preview. The [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) lists the source commit. GitHub generates the [Dev source code ZIP](https://github.com/sabbour/solstice/archive/refs/tags/dev.zip) from the Dev tag. The ZIP does not include JUCE. Automated builds are **unsigned**. [Verify the download](/guide/get-started#install-solstice) before installation.

Read the [0.1.0 preview overview](/release-0.1.0) for the core features.

### Play and perform

- [Create Dreamy](/guide/find-and-save-presets#start-from-a-template) in the desktop app or Solstice VST3. Install **Rhodes - Sustain** and **VP330 - Strings** to play the template.
- [Change one chord at a time](/guide/perform#play-a-melody-inside-a-dreamy-chord) with **Press**, **Glide**, **Slide**, **Strike** and **Lift**. Each switch works independently. The DAW project restores all five. Stop clears delayed attacks and held melody notes.
- Select **5+12** to add a scale fifth and the same fifth an octave higher. Choose [Chord Repeat](/guide/perform#pulse-a-chord-at-128-bpm) on one layer to play the whole chord on each hit. Gesture changes enter on the next hit.
- Select an Arpeggiator layer and turn on **Routes**. Use MATH, LFO, Multi-mod or Press to change Rate, Gate, Hits and Offset. Compare **Base** with **Now** on each step. Try [six short hits and a long seventh](/guide/perform#play-six-short-hits-and-a-long-seventh).
- [Note Configuration](/guide/play-and-audition#set-midi-channels-and-pitch-bend) keeps MIDI channels and bend ranges across preset changes. Both MPE zones accept notes on channels 1 and 16.
- In [GLOBAL](/guide/global-settings), save a limit of 2 to 16 Poly voices. Both mono modes ease into a glide and reach the target pitch. Mono Retrigger fades the old note for 1 ms before the next attack.
- In Solstice VST3, [follow the DAW or set an internal tempo](/guide/global-settings#choose-a-clock). Each project saves the choice and internal tempo. If the DAW stops sending tempo, synced playback keeps the last valid rate.

### Edit a sound

- The Dusk palette separates signal, envelope and LFO traces. **SEABOARD** shows light lines on the sharp keys and dims them when the keys are inactive.
- [Preview each source](/guide/sources#source-playback-pitch-and-level) before you play. During a note, each graph shows its own signal. On [ROUTING](/guide/routing#follow-a-send-through-release), live markers follow sends and lower workspace controls through release.
- Set [effects routing](/guide/effects#series-parallel-and-feedback-paths) to **Mixed** or **Parallel**, with or without feedback. Both editors save the choice.
- [Move Multi-mod nodes](/guide/modulation#edit-and-reuse-a-multi-mod-shape) in either graph size. Transfer one lane and its ten settings with a `.equatormultimod` file. Synced playback follows the selected beat division.
- Choose [Add, Scale, Limit MAX or Limit MIN](/guide/modulation#change-the-keytracking-mode) for the selected Keytracking curve. Curves cover the full MIDI range. Scaling and limits apply to envelope modulation on each note.

### Match recordings with PRISM

- Open a WAV file or select **Import** on a YouTube result. Mark up to two clips. After separation, [select a stem](/guide/prism#separate-stems-and-choose-the-reference) to find its notes. **NOTES** shows the model and note count.
- [MuScriptor Large](/guide/prism#choose-a-note-model) is the default (5.47 GB). Select **Medium** (1.23 GB) or **Small** (412 MB) for a smaller download. Accept the model terms and save a Hugging Face read token for the first download. Each size works offline after setup.
- Save your matches before you change **NOTE MODEL**. PRISM clears both clips’ notes and matches, keeps the stems and analyzes the selected stem again.
- Downloads show the file, size, percentage and speed. PRISM and **JOBS** show the stage and elapsed time. A moving bar marks activity until the model reports progress.
- [Compare both](/guide/prism#start-a-match) starts by default when both searches are available. Both searches favor a clear lead pitch and compare attacks, decay and release. Silent trials no longer replace playable results for audible clips.
- **From scratch** keeps detected notes in tune and compares cleaner mixes, short leads, sustained notes and Unison spread. It uses the predicted Noise level and `scratch-morph` Position. Envelope 2 Decay can drive the full Filter 1 sweep. Bypassed effects stay out of refinement. Pinned values stay fixed.
- Saved Factory matches from older presets such as Multi Orchestra play again after you reopen them. PRISM handles long clip folders on Windows and loads MuScriptor directly on Windows ARM64.

### Sound fixes

- Built-in Pulse corrects phase and DC offset. Square reinforces Sawtooth in **Together Synth**. Sine keeps its attack and bass level after a reload. Unison corrects pitch and stereo placement as Detune and Spread change.
- Sampler selects the transposed sample and holds middle C with Pitch Keytracking off. Granular Note mode uses the full-velocity layer on soft strikes. Random starts use the remaining sample range. Pitch changes keep reverse starts in place.
- Ring Mod follows both source levels before pan. Noise still modulates the release after a fast Lift.
- High Wavefolder Drive preserves the lead pitch. SV LP12 keeps the treble at high cutoff. Model Delay keeps its return filters during modulation.
- Equator 1 rounds oscillator and sampler Coarse to semitones before playback. Transposed samplers select the correct region. Pulse phase, oscillator and sampler levels, Keytracking limits and loud ladder filter inputs follow the stored sound more closely.
- Equator 1 Comb filters keep the dry signal and correct echo time. Changes to delay time produce less high-frequency noise. Room Reverb tails return in the FX chain. With Simple Delay Link off, the left and right echoes keep separate times.

### Learn by ear

The [tutorial library](/guide/tutorial-library) brings together captioned videos, six synth patches and listening exercises. Switch between two sounds during the same phrase in the [sound design](/guide/tutorials), [Perform](/guide/perform) and [PRISM](/guide/prism) lessons.

### Earlier additions {#recent-additions}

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
