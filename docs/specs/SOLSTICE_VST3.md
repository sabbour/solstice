# Solstice VST3

Solstice VST3 brings the original Solstice synth engine to a DAW as a Windows x64 instrument. It plays the same Equator2 preset bytes and local Soundpack assets as the Solstice desktop application. It gives the user one sound path without a ROLI Studio Player VST3 patch.

## Background

The desktop application hosts the patched ROLI Studio Player VST3 today. That path remains the compatibility reference for Equator2 preset state and rendered sound. The [Solstice synth engine](SYNTH_ENGINE.md) owns the original source, routing, modulation, MPE, filter, and effect processor that the application and plug-in share.

A DAW owns audio devices, transport, project saving, and plug-in automation. The Solstice VST3 needs a JUCE audio-processor boundary that respects those rules. It cannot depend on desktop setup, file dialogs owned by the application, ROLI state blobs, or the ROLI implementation.

## Behavior

### Open the instrument

The user installs the `Solstice.vst3` bundle and scans it in a VST3 host. The host identifies Solstice as an instrument with MIDI input and stereo output. It has no audio input and no MIDI output.

The plug-in starts with an original Noise preset that needs no external asset. Its editor shows the current preset name, the engine state, and a message for a missing local asset. A newly opened instrument can play before the user opens an Equator2 preset.

### Load a preset

The user opens a valid format 2.0.11 `.equatorpreset` in the plug-in editor. The plug-in stores the exact bytes in its state, compiles a candidate engine on a worker thread, and keeps the current accepted sound active. It swaps the candidate at an audio-block boundary after all active sources and routes are ready.

A blocked candidate leaves the requested preset bytes in the state so the DAW can save them. The state also keeps the exact accepted preset as a fallback. The previous accepted sound keeps playing. The editor shows the requested preset and the playing preset. It names the missing asset or unsupported rule and offers another load or retry after the user installs the content.

The plug-in uses the same base and Soundpack catalogs as the desktop application. It resolves a Wavetable or instrument by exact preset ID. Solstice never adds a resolved asset path to DAW state, and it never falls back from a missing ID to an asset with a similar name.

### Play MIDI and MPE

The DAW sends note-on, note-off, pitch bend, CC74, channel pressure, and reset events. The processor splits variable-size blocks into chunks of at most 512 frames. It rebases each event offset inside its chunk. A note-off retains its velocity for the Lift expression curve.

The plug-in follows the MPE layout stored in its state. The editor offers Lower, Upper, and Standard modes plus the member-channel count. Solstice starts from the desktop lower-zone defaults. Lower and Upper modes accept notes only on their member channels. Lower mode uses channel 1 as the master channel. Upper mode uses channel 16 as the master channel. Standard mode accepts all 16 channels as independent note channels. A second note on another member channel keeps its own gesture values and voice state.

An All Notes Off message releases the active notes on one channel. An All Sound Off message stops the active notes on one channel. A master-channel pitch bend, All Notes Off, or All Sound Off message applies to every member channel in its MPE zone.

### Automate performance controls

The plug-in exposes stable normalized parameters for Macro 1, Macro 2, Macro 3, X, Y, and Master. Each value uses the range 0 to 1. A new instance starts Macro 1, Macro 2, Macro 3, X, and Y at 0. Master starts at 1. The host names and automates these controls. A preset load maps the exact `Macro 1` to `Macro 5` fields to the first five parameters. X uses `Macro 4`, and Y uses `Macro 5`. Master stays separate from preset bytes. A parameter change reaches the next audio-block boundary without a preset recompile and without a file edit.

The DAW state stores each performance value. A parameter change and preset load use independent revisions, so a delayed load cannot replace a newer automation value.

### Save and restore a project

The versioned plug-in state stores the exact requested and accepted preset bytes, the six performance values, the MPE layout, and the state format version. It does not store decoded assets, voice state, or the accepted processor. Solstice adds no resolved asset path to state. Imported opaque bytes can contain a path, and the plug-in preserves those bytes.

A valid restore tries the requested preset, then the saved accepted fallback, before the first audio block on a new instance or as a candidate in a running instance. A blocked request keeps its bytes for a later retry. A well-framed state with an unknown version stays byte-for-byte on the next save until the user loads a replacement. The editor reports the version error and requires an explicit replacement load.

A corrupt state leaves the last accepted sound active and gives an editor error. An initial restore that cannot compile the request or fallback reports the reason and produces silence because no accepted processor exists.

## Rules

- The plug-in cannot load an external ROLI synth implementation. Its processor uses original Solstice C++.
- The plug-in cannot embed or redistribute ROLI presets, Wavetables, samples, or instruments. It reads the installed user assets in place. Solstice never adds a resolved asset path to plug-in state. Paths already present in imported opaque bytes stay unchanged.
- Solstice-owned audio processing cannot parse preset text, scan folders, decode files, allocate memory, take a Solstice lock, or build a JUCE graph. The host and JUCE can apply their own callback lock before they call the processor.
- A failed compile cannot stop the accepted sound or change the preset bytes requested by the DAW.
- The plug-in cannot depend on `app`, desktop services, setup patching, or the Soundpack transaction worker.
- The preset module stays pure C++ over bytes. It does not gain VST3, JUCE, or Windows path types.
- The project stores source that builds the complete processor and plug-in.

## Acceptance

1. A Windows x64 VST3 host scans the bundle and opens Solstice as a stereo instrument with MIDI input and no audio input.
2. A new instance makes audible Noise without a ROLI VST3 or ROLI factory asset.
3. The plug-in loads one complete Wavetable, Sampler, Noise, and Granular preset from exact local asset IDs.
4. The plug-in preserves exact preset bytes through get-state and set-state, including unknown blocks.
5. The six performance parameters appear with stable IDs and retain their values through project save, close, and reopen.
6. A fixed MIDI sequence renders the same samples through the desktop Solstice engine and the plug-in at the same sample rate and block size.
7. Two independent instances keep separate notes, voices, assets, performance values, and random state.
8. Variable-size blocks keep MIDI sample offsets and MPE member-channel values.
9. A missing asset or unsupported sound rule leaves the previous accepted sound active and gives one visible reason.
10. A corrupt state leaves the last accepted state active.
11. The packaged plug-in bundle contains no ROLI binary, preset, Wavetable, sample, or instrument payload.
12. The complete bundle builds from source and records the same license and source-offer terms as the desktop release.
13. A first-block render after a valid project restore uses the restored preset and keeps the first MIDI event at its recorded offset.
14. A host rebuild with the same source reopens an existing project as the same Solstice instrument.
15. A host stop and restart clears held voices and tails without requiring a note-off.
16. A live restore tries the saved accepted fallback when the requested preset is blocked.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Solstice VST3](../design/solstice-vst3.md) | The Solstice processor, VST3 wrapper, state format, and packaged instrument |

## Related documents

- [Solstice synth engine](SYNTH_ENGINE.md): Original DSP behavior and compatibility acceptance.
- [VST3 auditioning](VST3_HOST.md): ROLI Studio Player compatibility hosting.
- [Preset format](PRESET_FORMAT.md): Exact preset bytes and state rules.
- [Architecture](../ARCHITECTURE.md): Module direction, threading, and processor ownership.
