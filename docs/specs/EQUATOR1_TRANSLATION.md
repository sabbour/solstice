# Play Equator 1 presets in Solstice

You can play a supported Equator 1 preset with the Solstice engine. Solstice translates the sound in memory and leaves the original file intact. You can still select ROLI Studio Player to hear its version of the sound.

## Background

The [installed preset survey](PRESET_FORMAT.md#survey-results) includes 675 Equator 1 files among 2,434 presets. The Equator2 Factory Library contains 360 of them. Soundpacks contain the other 315. Two files with the same name or UUID still count as separate paths.

Equator 1 assigns three oscillators, two samplers and a noise generator to fixed positions. Equator2 lets you select the type of each of six sources. The two formats also store modulation and effects differently. A change to the version number cannot convert the sound.

The [older preset upgrade](PRESET_FORMAT.md#native-import-compatibility) gives the editor a writable Equator2 document. Equator 1 translation gives the engine a sound to play. The original Equator 1 document stays open throughout playback.

## Behavior

### Open a sound

With **Solstice** selected, you can choose a factory preset from the [preset library](PRESET_LIBRARY.md). You can also use **Open** to select a `.equatorpreset` file from an installed Soundpack or another folder. The usual prompt protects unsaved edits to the previous preset.

Solstice reads the version from the file. The supported formats are `1.9.0`, `1.9.1`, `1.9.3`, `1.9.4`, `1.9.6`, `1.9.7`, `1.10.2`, `1.11.0` and `1.12.1`. The folder name does not determine the format.

The editor shows the original preset name, version and play-only status. The SYNTH page shows each source with its fixed Equator 1 type: Source 1 to 3 are Wavetable, Source 4 and 5 are Sampler, and Source 6 is Noise. A source power shows the stored Equator 1 switch, for example `OSC 1Enabled`. A missing switch shows off, as the engine plays it. Preset controls and modulation edits stay disabled. **Save** and **Save As** are unavailable. The piano, MIDI input and live performance controls remain available. Playing a note or moving a live macro leaves the preset clean.

### Play the translated sound

The top bar shows `Solstice Loading` while the engine prepares the sound. Solstice keeps each source in its original position, even when another source is off. This keeps the filters, mixer sends and modulation connections on the intended sources.

The Equator 1 Noise Width destination translates to `Source 6:13`. `Source 6:12` remains Ring Mod Amount and leaves Noise Width unchanged.

Solstice uses the installed samples and waveforms that the sound requires. Some Equator 1 oscillator waveforms exist only inside the installed Equator2 or ROLI Studio Player plug-in, so Solstice reads those waveforms from it. Some Soundpacks keep an instrument as an `.sfz` file with FLAC samples, and Solstice plays it as Studio Player does. When no installed instrument has the UUID that an Equator 1 preset names, Solstice plays the installed instrument with the same file name, as Studio Player does. A disabled sampler can retain a reference to a missing instrument. A sampler with zero initial level can still need its instrument because a gesture can raise the level.

Legacy MPE Expression curves accept finite scientific notation in `X`, `Y`, and `Coefficient`. Solstice preserves the original tokens and applies the same curve range, order, and coefficient limits.

When the sound is ready, Solstice changes processors at an audio block boundary and shows `Solstice Ready`. Native playback uses the [Solstice engine](SYNTH_ENGINE.md) without a Studio Player session.

### What plays

The local audit of 2026-12-26 opened all 675 installed Equator 1 presets. All 675 compile and play, and all keep their original bytes. 673 of them play a plain note at velocity 100. Crickets FX (2 copies) is silent for a plain note in Solstice and in Studio Player, because its routes raise the levels from Press and Slide. With Press and Slide at half range, it plays in both engines.

The native engine plays these Equator 1 features with the rules that Studio Player uses:

- All six sources in their fixed positions, with their levels, pans, tuning and sends.
- The oscillator waveform codes, including codes 6, 15 to 22 and 40 to 48. Code `n` among these 18 codes plays `digital_(n-4)` from the installed Equator2 or ROLI Studio Player plug-in. Solstice ships no copy of these cycles.
- The installed sampler instruments, including Soundpack `.sfz` instruments, the Noise source and the source filters. Equator2 turns on the Sampler +12 dB boost (`Sampler Normalisation Gain`) for an Equator 1 Sampler, and Solstice does the same.
- The FM configurations and both FM depths.
- The Ring Mod. Studio Player plays Source 2 times Source 1, and the Ring Mod sends set where the result goes.
- Keytracking in all four modes. Mode `0` adds, mode `1` scales, mode `2` sets a ceiling and mode `3` sets a floor on the other modulation. Amounts below 0 or above 1 change the curve slope, and the result stays between 0 and 1. An empty curve follows the key position.
- MPE Expression curves, including numbers in scientific notation.
- Envelope times in the Equator 1 range. For the same value, an Attack, Decay or Release takes 5/32 of the Equator2 time, about `5 × v²` seconds. Solstice multiplies the stored value and the weights of routes to these times by `√(5/32)`. A synced Attack or Decay keeps its Equator2 beat division. Release uses the Equator 1 range in both Sync states.
- The effects, the macros and the modulation connections that the [native compiler](SYNTH_ENGINE.md) supports.

On an oscillator, a Keytracking ceiling limits a positive Amp Envelope route to Level. The ceiling does not raise the level when the envelope is below it.

The Sampler applies the stored Octave Shift, Transpose, and source Coarse settings to the note before it selects a sample region.

If an enabled Sampler has a positive Amp Envelope route and a Keytracking Scale or ceiling route to Level, Solstice follows Equator2. It sets the playback Level to zero and multiplies each Level route weight by the stored Sampler Level. This applies the stored Level before Keytracking combines the routes. Solstice keeps the original preset bytes.

The native sound can still differ from Studio Player. For example, some Sampler presets play more quietly, and Happy Bass plays about 9 dB louder. [#271](https://github.com/sabbour/solstice/issues/271) tracks the level comparison.

### Recover from a load error

If Solstice cannot read the file, the current document stays open. If a readable preset cannot play, the top bar shows `Solstice Error`. The message identifies the unsupported version, sound setting or connection. For a connection, the message includes its position and both original endpoints. For a missing asset, `Asset unavailable` identifies the source and the missing reference.

The last accepted processor stays active. Solstice never substitutes another waveform, drops a required connection or plays a partial sound. After you restore a missing asset, open the file again. You can also choose another preset.

For Studio Player playback, use **Select VST3** in the desktop application. Solstice sends the original preset through the [host](VST3_HOST.md). The engine changes after Studio Player accepts the preset. Solstice never switches engines on its own.

## Rules

The original bytes, path, UUID and saved digest belong to the open document. Translation preserves unknown blocks, number spellings, spacing, line endings and the order of records. A request for the unedited bytes returns the exact input. Playback, failure, engine selection and close write no preset or converted copy.

The [edit and save rules](PRESET_LIBRARY.md#edit-and-save) still apply to Equator2 files. Native playback of an Equator 1 file gives no permission to edit it. This protects fields that have no equivalent in the editor.

## Acceptance

The following results apply to the [installed audit](../TESTING.md#audit-the-installed-presets) and the reference comparisons:

1. The audit accounts for all 675 Equator 1 paths by version. Each path reaches translation or reports its first specific error. No previous Equator2 pass becomes a failure.
2. With the required assets installed, all 675 presets compile and play. Each render produces 96,000 finite stereo frames with positive peak and RMS. A blocked or silent render counts against this target.
3. For each version, a factory or Soundpack file opens as play-only. Notes, gestures and live macros work without an unsaved marker. Edit commands, **Save** and **Save As** cannot change the file.
4. After playback, a failed load, a switch to Studio Player and close, the source bytes and SHA-256 still match. No new preset exists.
5. A missing active instrument blocks the new sound. The same reference on an inactive path does not block it. For an unknown waveform or unsupported active connection, Solstice identifies the original setting and keeps the accepted processor.
6. A new selection supersedes a pending load. A late result cannot change the sound or status of the new selection.
7. The [reference cases](../design/equator1-translation.md#compare-the-sound) cover every version and each source family. The report separates playback from agreement with Studio Player. A positive render alone establishes playback.
8. **Select VST3** loads the original document after a native error. A failed host load retains the previous sound. A supported Equator2 preset still opens for editing.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Equator 1 playback | [#380](https://github.com/sabbour/solstice/issues/380) | [Equator 1 translation](../design/equator1-translation.md) | Read-only native playback and comparison with Studio Player |

## Related documents

- [Installed compatibility](https://github.com/sabbour/solstice/issues/286) tracks the full library audit.
- [Preset format](PRESET_FORMAT.md) defines byte preservation and the Equator2 upgrade.
- [Testing and proof](../TESTING.md) defines the render, comparison and evidence rules.
