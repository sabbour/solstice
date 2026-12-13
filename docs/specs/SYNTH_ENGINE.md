# Solstice synth engine

Solstice can play and edit a complete Equator2 preset with its own synth engine. The engine gives Solstice a sound path that the application controls from the preset parser through the audio output.

## Background

The patched ROLI Studio Player VST3 plays Equator2 presets in the current application. It remains the compatibility reference. Its source state, readback behavior, and limits come from the [VST3 state contract](PRESET_FORMAT.md#vst3-state-contract).

The independent engine follows the documented preset model. It reads Wavetable and sample assets from the local computer. It does not ship ROLI binaries, factory presets, samples, wavetables, or other extracted assets.

Binary analysis gives format and parameter facts for the ROLI software. Controlled Equator2 exports and fixed-MIDI audio comparisons prove the product behavior. The engine implementation stays original C++ in the Solstice repository.

## Behavior

### Select an engine

The backend can select `Solstice` or `ROLI Studio Player VST3`. It starts a candidate for that engine. The active engine keeps playing until the candidate is ready. Solstice then swaps processors at an audio-block boundary and replays held notes and MPE expression into the new state generation.

Both engines accept the same `.equatorpreset` document and the same MPE layout. The VST3 path keeps its plugin selection, hash check, and state readback. The Solstice path keeps no plugin state and needs no ROLI VST3 patch for its own DSP.

### Load a preset

The Solstice engine compiles the immutable preset document before audio starts. The worker-thread compiler uses `LocalAssetResolver` for the six source types, each source asset, the route graph, filters, modulation curves, MPE configuration, and effect chain.

The compiler reports a blocked preset when it cannot resolve a required asset or a required sound rule. The active audio engine keeps the last sound until a new compiled preset is ready. The application then swaps the completed runtime state at a safe audio boundary.

Unknown bytes remain part of the saved preset, but they do not enter the runtime graph. A missing optional rule cannot change the saved bytes. The UI marks the affected control or asset as read-only and names the blocked rule.

### Play a source

Each preset has six source slots. A source type can be Wavetable, Sampler, Noise, or Granular. Every type accepts the common source controls and the routes that the route index evidence supports.

Mute removes a source from the direct mix. If an enabled, unmuted source is soloed, the direct mix includes only soloed sources. If Pitch Keytracking is off, Wavetable uses middle C and sample sources use the region root. The played note still selects the region.

The Wavetable source reads the selected local wavetable ID. It applies position, pulse width, symmetry, unison, detune, stereo spread, and FM amounts. The Sampler source reads its referenced local sample set and applies start offset and level. The Noise source produces the selected White, Pink, or Crackle shape and applies width and density. The Granular source reads the selected local sample set and applies rate, position, grain size, tilt, shape, random depth, width, pitch, sampler index, scan rate, and direction.

The engine resolves each asset on an active signal path before it prepares voices. An inactive source can keep an unresolved reference because it produces no signal. A missing active Wavetable or sample never falls back to a different asset. The UI shows `Asset unavailable`, and the previous compiled sound stays active.

### Route and modulate sound

The engine applies the same source sends, filter sends, FX sends, Dry sends, and feedback values as the preset routing graph. The amp envelope and the five LFO sources, Multi-mod, Math, Random, macros, MPE Expression, and Keytracking can drive the proven destinations in the route matrix. A stored route with an inactive destination stays in the preset and produces no runtime write.

In the Parallel configuration, each shared filter processes the stereo mix of its source sends. Its output sends feed FX 1, FX 2, and Dry. Direct source sends bypass both filters. When a filter is off, audio passes through it unchanged. The compiler blocks Serial, Summed, and Mixed routing until the engine implements those paths. This rule prevents a supported preset from playing with a different filter graph.

The shared filters accept all 15 types in the [filter table](FIELD_VALUES.md#filters-and-keytracking). Cutoff and Tone use the frequency ranges in that table. Tone applies its high-pass and low-pass filters before or after the main filter, as set by PRE or POST. Comb uses a delay of 0.5 to 50 ms in the Solstice engine.

A modulation connection has an amount and an ordered transfer curve. The current source value moves through that curve. The amount moves the destination around its base value by the proven range for that destination. A destination knob shows its base value, the active movement span, and the current modulated value.

If a modulation route blocks compilation, the desktop engine and Solstice VST3 name its position in `MODMATRIX` and both stored endpoint IDs. The message distinguishes an unsupported route, a duplicate route, an unsupported curve or amount, and the route limit. Solstice retains the preset bytes and the accepted processor.

The preset parser exposes each Keytracking mode and point list. It also exposes both Multi-mod point lists and both `MULTI_MOD` references. Open and save preserve these blocks byte for byte. The runtime compiler copies each proven modulation curve into fixed storage. It uses linear interpolation and applies the stored route amount. A nonzero coefficient stops compilation. The compiler also stops when a curve has fewer than two points, more than 16 points, or an unordered X axis. An unproven route destination stops compilation.

The first modulation runtime slice uses one shared Amp Envelope across the six source slots. The compiler reads its level, Attack, Decay, Sustain, and Release values. It accepts `Amp Envelope:0` routes to `Output Mixer Gain:0`, `Output Mixer Gain:1`, and `Output Mixer Gain:2`. The compiler keeps each route curve, amount, and destination. The processor evaluates the curve on the shared per-sample envelope. It adds the result to that output bus's base gain, then clamps the gain to 0 to 1. One route can use a positive or negative amount. Duplicate destinations and other source or destination IDs stop compilation. The slice accepts the `ADS-R` repeat type, an unsynced envelope, and linear envelope slopes. Other repeat, sync, slope, or curve rules stop compilation. Audio processing uses fixed voice state. It does not parse preset data or allocate memory.

The five MPE curve families use the native `STRIKE`, `GLIDE`, `SLIDE`, `PRESS`, and `LIFT` blocks. Each family stores four ordered curves in fixed runtime storage. An empty stored curve gives the identity transfer. The engine applies the observed Slide absolute or relative coordinate mode before the modulation calculation.

The processor accepts channel-aware Note-on, Note-off, Pitch Bend, CC 74, Channel Pressure, and Reset events with sample offsets. Each voice keeps Strike, Glide, Slide, Press, and Lift values. Note-on and Note-off keep the note velocity. Glide, Slide, and Press messages update only voices on the message channel.

The MPE runtime slice wires `Glidetracking:0` to `Source N:1` and `Strike 1:0` to `Amp Envelope:4`. Glide bends the pitch of each source by the proven 48-semitone MPE range. Strike changes the level of the shared Amp Envelope output route. The compiler rejects every other MPE source and destination.

### Process voices and effects

The engine honors the preset voice mode, polyphony, portamento, and pitch rules. One voice owns its source phase, envelope state, MPE values, and local modulation values. The engine processes each block in this order:

1. MIDI and MPE values
2. Global and per-voice modulation
3. Six sources
4. Source routing and filters
5. Effect routing and the 12 effect slots
6. Master level

The effect chain accepts the effect types that the preset schema defines. It uses the stored slot order, power state, settings, and routes. An unsupported effect returns a compile error instead of a silent omission.

Slots 1 to 6 process FX 1, and slots 7 to 12 process FX 2. Empty slots and powered-off slots pass audio unchanged. The output VCAs apply to FX 1, FX 2, and Dry before the lanes. Dry bypasses the effect rack.

The runtime effect rack processes Bitcrusher, Simple Distortion, five-band EQ, Filter, and Utility Gain. Bitcrusher uses Drive, Reduce, Crush, Tone, Level, and Dry / Wet. Simple Distortion uses Drive, Bass, Tone, Fuzz, Bite, Level, and Dry / Wet. The EQ uses the documented frequency, Q, and gain mappings for its five bands. Filter applies the shared filter responses and its Dry / Wet value. Each active slot uses stored settings and the native defaults for records that the preset omits.

Utility Gain uses the stored gain mapping to change the lane level. A Utility Gain slot with a non-default Pan, Width, Phase Shift, or Output Config value returns a compile error. Those controls need exact render proof. Every other active effect type returns a compile error.

Mixed adds the processed FX 1 signal to the FX 2 input before slots 7 to 12. Parallel keeps the lane inputs separate. The two feedback configurations return a compile error because the feedback timing has no exact native test yet.

### Show source playback

The selected source display shows a static shape for the current asset while no note plays. During playback, the display moves a playhead or phase trace at a bounded UI rate. The display uses audio feedback snapshots. It does not read the preset or the audio buffer on the message-thread paint path.

The Solstice audio callback writes fixed-size, allocation-free snapshots with the selected voice's source phase and destination values. The UI timer copies the latest snapshot and updates only the selected source display and modulation marker. The VST3 path shows the static route span and no live destination marker because that plugin does not expose the internal value. A powered-off source stays dim and shows no moving trace.

## Rules

The audio callback must not parse a preset, open a file, allocate memory, or read a VST3 state blob. The compiler and asset loader run before processing. The native adapter splits each host block into 512-frame chunks and keeps every MIDI event at its original sample offset.

The application preserves the last compiled sound until the next compile completes. A failed compile, rejected VST3 state, missing asset, or engine switch must not tear down the active audio output.

The independent engine must not read an external ROLI implementation library. It uses original Solstice DSP and the documented local asset formats.

The repository must not contain ROLI binaries, factory presets, samples, wavetables, or other extracted assets. Render proof files contain scalar metrics and generated reference plots, not proprietary audio.

## Acceptance

1. The user can select `Solstice` or `ROLI Studio Player VST3` in the audio settings. The top bar names the active engine.
2. The Solstice engine plays one complete MPE Wavetable preset, one Sampler preset, one Noise preset, and one Granular preset with local assets.
3. One preset that uses all six source slots, routing, filters, modulation, MPE, and effects produces stable output without allocation on the audio callback.
4. Each proven scalar field and structural edit gives the expected state and a measured audio response in the relevant preset context.
5. The differential campaign compares Equator2 and Solstice with fixed presets, assets, MIDI, and audio. It covers every implemented source, filter, route, effect, modulation source, MPE route, and global control. Each case writes scalar evidence and the first failed stage or metric. A failed or blocked case does not stop the batch.
6. The comparison records repeat-run noise. Spectral, envelope, timing, and modulation metrics use a tolerance larger than their measured noise. Phase differences use those features instead of sample difference.
7. A missing asset or unsupported effect leaves the previous sound active and gives one visible error.
8. The independent engine renders the same preset with the same MIDI twice and returns the same samples on the same sample rate and block size.
9. The Solstice engine does not require ROLI Studio Player to be installed.
10. The VST3 engine keeps all current state readback and real-host acceptance behavior.

### Modulation rejection evidence

The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) records `LFO 1:0` to `Source 1:1` as an Equator2 route to coarse pitch. The native compiler does not implement that route. On main at `9998d9c`, the desktop reports `The Solstice preset cannot compile for route 2.` without either endpoint.

The desktop regression adds the route after a supported Glide route in a generated Noise preset. It expects `Modulation route 2 (LFO 1:0 to Source 1:1) is unsupported.` The plug-in regression adds the same LFO route to its Noise preset. It expects the route 1 message and confirms that the plug-in retains the requested and accepted bytes. The rendered output shows that a held note continues to play.

Run the diagnostic tests after the x64 Release build:

```powershell
ctest --preset x64-release -R '^solstice_tests_(synth|host|plugin)$'
```

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Full synthesis and feedback](../design/full-synthesis.md) | Complete source editing, Expression curves, source feedback, and the independent Solstice engine. |
| Sampler and Granular | [#232](https://github.com/sabbour/solstice/issues/232) | [Full synthesis and feedback](../design/full-synthesis.md) | Asset discovery and all source transition and edit paths. |
| MPE curves | [#231](https://github.com/sabbour/solstice/issues/231) | [Full synthesis and feedback](../design/full-synthesis.md) | Editable MPE Expression curves and VST3 proof. |
| Real-host render contexts | [#219](https://github.com/sabbour/solstice/issues/219) | [Full synthesis and feedback](../design/full-synthesis.md) | Stable render contexts for every editable control. |

## Related documents

- [Preset editing](PRESET_EDITING.md): File ownership, lossless edits, and undo behavior.
- [Preset format](PRESET_FORMAT.md): Format grammar, field proof, state conversion, and asset references.
- [VST3 auditioning](VST3_HOST.md): Compatibility engine and state readback.
- [Editor interface](EDITOR_UI.md): Source, modulation, graph, animation, and disabled-state behavior.
- [Architecture](../ARCHITECTURE.md): Module direction, threading, and ownership.
