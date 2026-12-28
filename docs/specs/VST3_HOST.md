# VST3 auditioning

You can hear an Equator2 preset through the patched `ROLI Studio Player.vst3` while you edit it in Solstice. This engine remains the compatibility path for Equator2 behavior and state proof.

## Background

[ROLI Setup](ONBOARDING.md#open-roli-setup) prepares Studio Player for optional VST3 playback. You can open it from `INSTALL` or the app menu. The plugin takes VST3 state, so Solstice converts the `.equatorpreset` document before it sends the preset. The [VST3 state contract](PRESET_FORMAT.md#vst3-state-contract) defines that conversion and explains how the plugin reports the loaded preset.

## Behavior

### Start the host

At [standalone launch](ONBOARDING.md#start-solstice), `SYNTH` starts the [Solstice engine](SYNTH_ENGINE.md#select-an-engine) without Studio Player or Equator2. The top bar shows `Solstice Loading` while the engine compiles the `init MPE` preset, and then `Solstice Ready`. If the engine cannot compile a preset, the top bar shows `Solstice Error`, the reason, and a `Select VST3` button. A [missing asset](SYNTH_ENGINE.md#play-a-source) leaves the editor open and the last accepted processor active.

The VST3 path starts only after you choose it. Use `VST3 Engine` or `Select VST3…` in the app menu, or `Select VST3` in the top bar after an error. Solstice opens the patched plugin with JUCE `VST3PluginFormat`. The top bar shows `VST3 Loading` while the plugin loads the preset. Once the preset is ready, Solstice connects the audio output and the MIDI inputs. The top bar then shows `VST3 Ready`.

Solstice uses the default audio output and turns on each MIDI input until you change them in `Audio and MIDI Settings`. All inputs and the piano strip use one MPE layout. Its default is the Studio Player default: MPE on, the lower zone, and 15 member channels. Solstice sends the MPE Configuration Message of the layout when live audio opens and when the layout changes. It also sets the MPE parameters of the plugin after each load, so the plugin keeps the same layout as Solstice. It stores the driver, the device, the sample rate, the buffer size, and the inputs that you turn off, and it uses them at the next start. If the stored device does not open, Solstice uses the default output. `Reset to Defaults` clears the stored choices, opens the default output, and turns each input on again.

If the plugin fails to load, the top bar shows `VST3 Error` and a `Select VST3` button. The button opens a native file dialog for a `.vst3` bundle. Solstice checks the selected plugin against the patched VST3 hash because the unpatched plugin cannot load Equator2 presets.

### Change the engine

You can change the engine at any time in the desktop app menu. The menu shows `Solstice Engine` and `VST3 Engine`, and a check mark shows the active engine. This lets you compare the Solstice sound with the Equator2 sound of the same preset without a restart, and it lets you go back to Solstice when the VST3 cannot play a preset.

A change keeps the open preset, its edits, and its undo history, because the engines read the same document. Before the change starts, Solstice releases the notes of the piano strip and sends All Notes Off and All Sound Off on each MIDI channel. As in a preset load, the previous engine keeps its output until the new engine is ready, and new notes wait for the new engine. Thus no note stays on after the swap.

`VST3 Engine` uses the VST3 that is already loaded. If no VST3 is loaded, Solstice loads the bundle that you selected before, or the bundle that onboarding installed. If Solstice knows no bundle, the menu item opens the same file dialog as `Select VST3`. `Select VST3…` always opens the file dialog, so you can choose a different binary. A bundle that fails the hash check or the load shows `VST3 Error`, and the previous engine keeps playing. `Solstice Engine` cancels a VST3 load that has not finished, so a late VST3 cannot replace the Solstice sound. A change to the engine that already plays does nothing.

The Solstice VST3 plug-in has no engine items in its menu. It plays only its own Solstice engine, and it never hosts a ROLI VST3. See [Solstice VST3](SOLSTICE_VST3.md#what-the-daw-owns).

### Play and hear changes

You can play notes from a MIDI input or the [Keytracking piano strip](MPE_PIANO.md). The host uses live VST3 parameters for Macros 1–3, X, and Y. The plugin has five synth macros and no parameter with the name X or Y, so X uses `Synth Macro 4` and Y uses `Synth Macro 5`. For all other synth controls, Solstice sends the updated `.equatorpreset` state on control release.

`MASTER` in the top bar sets the live output level of the active audio engine. Solstice stores a changed level in its settings, not in the preset. It applies that level to the VST3 candidate before the engine switch and after each plugin load. With no stored level, native startup uses unity. A VST3 that starts without the native engine shows its own `Volume` value when no level is stored. `MASTER` shows the text that the plugin gives for the `Volume` value, for example `-6.0 dB`. If the engine gives no text, `MASTER` shows a percent. The MIDI reset button releases the notes of the piano strip and sends All Notes Off and All Sound Off on each MIDI channel. Neither control changes the preset or adds the `*` marker.

The plugin applies a state change after a delay. On startup, it can also replace the requested preset with its own startup preset. Solstice reads the state back to make sure that the requested preset is ready to play.

## Rules

The hosted VST3 is the compatibility synth engine. A live preset change loads a candidate plugin instance. The current instance keeps processing until the candidate reaches the required state. Solstice then swaps the processor at an audio-block boundary.

When a preset replacement starts, Solstice releases every held note and blocks new local and external MIDI. The top bar and audition controls show the loading state. Solstice accepts new notes only after the candidate becomes active. This rule prevents a note from sounding through the previous preset during the load.

A rejected full-state update leaves the last accepted sound active. The UI identifies the rejected edit and does not close the audio output. [Solstice synth engine](SYNTH_ENGINE.md) owns the independent sound path and the engine selector.

Offline real-host proof can reuse one plugin instance to measure same-instance state behavior. Live preview uses candidate-and-swap because an unaccepted state must not replace the active processor.

## Acceptance

The host must meet these results for a generated preset and for repeated reloads:

1. A preset created from `init MPE.equatorpreset` with changes to Wavetable, Filter, Envelope, Modulation, and FX loads and plays in `ROLI Studio Player.vst3`.
2. Each of two deterministic presets loads into the same plugin instance. State readback identifies the requested preset after each load. For fixed MIDI at a fixed sample rate and block size, the offline renders produce distinct, expected output.
3. An unsupported host returns an explicit error.
4. A rejected full-state update keeps the last accepted preset audible. The edit shows the host error without a full audio-device close. New notes stay blocked until another candidate is ready.
5. The app menu changes from the Solstice engine to a loaded VST3 and back without a file dialog, a new hash check, or a change to the open preset. `Solstice Engine` during a VST3 load cancels that load.
6. With both filters enabled, all four filter topologies and all five Ring Mod send values survive a reload. State readback matches the preset. A change from Serial to Mixed, and each Ring Mod send change, changes a fixed-MIDI render.

## Delivery

Phase 0 proves the state contract and Phase 3 uses it for live preview. Phase 4 connects the editor controls to the host.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0: Exact-Format and Host Feasibility | [#2](https://github.com/sabbour/solstice/issues/2) | [Exact preset core](../design/phase-0-preset-core.md) | State probe and real-host proof |
| 3: VST3 Host | [#5](https://github.com/sabbour/solstice/issues/5) | [VST3 host and audible preview](../design/phase-3-vst3-host.md) | Plugin selection, state reload, live audio and MIDI, and parameter discovery |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | Not written | Live macro changes and state reload on control release |

### Phase 0 host feasibility

The VST3 probe shares the adapter with production code. Before Phase 1, the probe proved the exact preset-to-state conversion, reload in one instance, macro IDs, and state readback. It also proved that fixed MIDI produces deterministic output.

### Phase 3 VST3 host

Phase 3 discovers the VST3 parameter IDs for Macros 1–3, X, Y, and level. Its proof uses the two fixtures and fixed MIDI in [Acceptance](#acceptance). Phase 4 connects the UI callbacks and the Keytracking piano.

## Related documents

[VST3 host architecture](../ARCHITECTURE.md#vst3-host) owns the module boundary. [Preset editing](PRESET_EDITING.md#acceptance) covers the Equator2 and Studio Player EXE acceptance results for saved presets.
