# Solstice product specifications

Solstice is a Windows desktop application with MIT code and JUCE 8 binaries under the AGPLv3. You can edit Equator2 presets and hear the changes through the Solstice synth engine. The patched `ROLI Studio Player.vst3` stays available as the compatibility reference. Solstice also installs Soundpacks and patches the ROLI Studio Player 1.4.1 binaries.

## Features

[Standalone launch and ROLI Setup](ONBOARDING.md) describes how Solstice opens `SYNTH` without ROLI software. It covers the preset folder, optional Studio Player patching, and recovery before editor entry.

[Solstice updates](UPDATES.md) describes how the standalone app finds Stable and Dev releases and lets you choose when to install an update.

[Editor interface](EDITOR_UI.md) describes the workspaces and the native controls that you use to shape a preset. It shows where to find each group of controls as you move between views.

The [MPE gesture connections](EDITOR_UI.md#connect-an-mpe-gesture) and [transfer curves](EDITOR_UI.md#edit-a-transfer-curve) belong to the core editor. The desktop application and Solstice VST3 use the [same dialog and route edits](../design/route-curve-compatibility.md#shared-editor-follow-up).

[Tooltips and context help](HELP.md) explain what each control changes, why some actions are unavailable, and what you can do on the current page.

[VST3 auditioning](VST3_HOST.md) describes how Solstice loads the patched plugin, plays a preset, and updates the sound as you edit.

[Solstice synth engine](SYNTH_ENGINE.md) describes the independent source, routing, modulation, MPE, and effect path. It also owns measured comparison with Equator2. [Testing and proof](../TESTING.md) explains how the tests and the audio comparisons prove that behavior.

[Equator 1 translation](EQUATOR1_TRANSLATION.md) describes how the Solstice engine plays older sounds in memory and preserves the original files.

[Performance layers](PERFORMANCE.md) describes Smart Chords, the Multi-Layer Arpeggiator, macros and Audio Effects in the shared desktop and VST3 editor.

[Note and Multi-mod sources](MODULATION_SOURCES.md) defines Keytracking, Note On Randomise, Multi-mod and Note On Flip Flop playback.

[Modulation connections](MODULATION_CONNECTIONS.md) defines endpoint roles, live routes, curve behavior and the installed connection count.

[Solstice VST3](SOLSTICE_VST3.md) describes the DAW instrument that runs the original Solstice processor and shows the full standalone editor. It owns plug-in state, stable performance controls, MIDI, local asset resolution, the plug-in shell, and project restore.

[MPE piano](MPE_PIANO.md) describes how you play the five ROLI gestures on the Keytracking piano and on the Seaboard Block page. It also describes how both surfaces show the gestures from your MIDI instrument.

[Quarter-tone mode](QUARTER_TONE.md) describes how to play the notes between piano keys in standalone Solstice and Solstice VST3.

[Maqam tuning](MAQAM_TUNING.md) defines tuning profiles for existing keys, the tonic, and their behavior with MIDI and Performance layers.

[Preset editing](PRESET_EDITING.md) describes how you create, open, edit, and save Equator2 presets. It owns the editing boundary that keeps the rest of each file intact.

[Preset library](PRESET_LIBRARY.md) describes how you find and play the Equator2 factory presets and your own presets. It owns the save folder and the **Save As** rules for older presets.

[PRISM](PRISM.md) describes how you mark a synth sound in a song and match it with a new Equator2 preset. The PRISM panel compares the sounds and explains the changes. You can refine the match in the editor before you save it to **My presets**.

[Headless PRISM](PRISM.md#run-without-the-desktop-ui) runs the shipped separation and matching flow without a window.

[PRISM match quality](PRISM_MATCH_QUALITY.md) proposes one ranked result across both modes and defines how to compare saved presets on new notes.

[Soundpack installation](SOUNDPACKS.md) describes how you build and install packs from a persistent library. It owns validation, collision handling, and recovery for each pack.

[Product website and user guide](WEBSITE.md) defines the public landing page and 0.1.0 end-user guide at `https://sabbour.me/solstice/`. It owns site navigation, search, capture rules, and release-link gating.

## File formats and field inventory

[Preset format](PRESET_FORMAT.md) owns preset format 2.0.11 and the [VST3 state contract](PRESET_FORMAT.md#vst3-state-contract).

[Soundpack format](SOUNDPACK_FORMAT.md) owns the manifest grammar and the layout that ROLI Studio Player uses to discover a pack.

[Control matrix](CONTROL_MATRIX.md) lists the observed fields in the preset format 2.0.11 schema and groups them by control section.

[Field values](FIELD_VALUES.md) explains what the preset format 2.0.11 parameters store and how Equator2 shows them.

## Delivery

The phase issues track delivery. Each feature specification contains its acceptance results.

| Phase | Issue | Design | What it delivers |
| --- | --- | --- | --- |
| 0: Exact-Format and Host Feasibility | [#2](https://github.com/sabbour/solstice/issues/2) | [Exact preset core](../design/phase-0-preset-core.md) | [Preset format evidence](PRESET_EDITING.md#delivery) and [VST3 probe](VST3_HOST.md#phase-0-host-feasibility) |
| 1: First-Launch Onboarding | [#3](https://github.com/sabbour/solstice/issues/3) | [Onboarding and native patching](../design/phase-1-onboarding.md) | [Startup checks and patching](ONBOARDING.md#delivery) |
| Standalone launch | [#384](https://github.com/sabbour/solstice/issues/384) | [Standalone launch](../design/standalone-launch.md) | [Native startup and optional ROLI Setup](ONBOARDING.md#start-solstice) |
| 2: Unwired Editor UI | [#4](https://github.com/sabbour/solstice/issues/4) | [Reusable JUCE controls and editor pages](../design/phase-2-editor-ui.md) | [Editor views, fixture controls, and component gallery](EDITOR_UI.md#delivery) |
| 3: VST3 Host | [#5](https://github.com/sabbour/solstice/issues/5) | [VST3 host and audible preview](../design/phase-3-vst3-host.md) | [Plugin loading, state reload, audio output, and MIDI input](VST3_HOST.md#phase-3-vst3-host) |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | Not written | [Preset control wiring](PRESET_EDITING.md#delivery) and [MPE piano](MPE_PIANO.md#delivery) |
| 5: Soundpack Creation and Installation | [#7](https://github.com/sabbour/solstice/issues/7) | [Multi-Soundpack workspace](../design/phase-5-soundpacks.md) | [Multi-pack workspace and safe installation](SOUNDPACKS.md#delivery) |
| Preset library | [#57](https://github.com/sabbour/solstice/issues/57) | Not written | [Equator2 factory and My presets library, play-only older versions](PRESET_LIBRARY.md#delivery) |
| Older preset editing | [#194](https://github.com/sabbour/solstice/issues/194) | [Older preset editing](../design/older-preset-editing.md) | [Save an editable copy of an older preset](PRESET_LIBRARY.md#edit-and-save) |
| Equator 1 playback | [#380](https://github.com/sabbour/solstice/issues/380) | [Equator 1 translation](../design/equator1-translation.md) | [Play Equator 1 presets without conversion on disk](EQUATOR1_TRANSLATION.md) |
| Context help | [#63](https://github.com/sabbour/solstice/issues/63) | [Help and tooltips](../design/help-and-tooltips.md) | [Tooltips and context help for controls and pages](HELP.md#delivery) |
| PRISM (0.2.0) | [#68](https://github.com/sabbour/solstice/issues/68) | [PRISM](../design/prism.md) | [Create and save an Equator2 preset from a song reference](PRISM.md#delivery) |
| Effects and structural editing (0.2.0) | [#108](https://github.com/sabbour/solstice/issues/108) | [Effects and structural preset editing](../design/structural-editing.md) | [Change the preset structure](PRESET_EDITING.md#change-the-preset-structure) |
| Effect chain presets | [#708](https://github.com/sabbour/solstice/issues/708) | [Standalone chain codec](../design/phase-708-chain-codec.md) | [Standalone chain format](PRESET_FORMAT.md#standalone-effect-chain-format) |
| Single-effect presets | [#710](https://github.com/sabbour/solstice/issues/710) | [Single-effect codec](../design/phase-710-effect-codec.md) | [Standalone effect format](PRESET_FORMAT.md#single-effect-preset) |
| Runtime diagnostics | [#193](https://github.com/sabbour/solstice/issues/193) | [Runtime logging and crash dump capture](../design/logging.md) | Local logs for preset and VST3 activity, plus Windows minidumps |
| CI and acceptance | [#8](https://github.com/sabbour/solstice/issues/8) | [CI, architecture docs, and host acceptance](../design/phase-6-ci-release.md) | Build and test automation, host acceptance, contributor documentation, application versioning, and release checks |
| Standalone updates | [#448](https://github.com/sabbour/solstice/issues/448) | [GitHub update design](../design/phase-448-updates.md) | [Stable and Dev checks with browser handoff](UPDATES.md#delivery) |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Full synthesis and feedback](../design/full-synthesis.md) | Complete source editing, MPE Expression curves, sound feedback, and an independent engine. |
| Native performance | [#237](https://github.com/sabbour/solstice/issues/237) | [Performance layers](../design/performance-layers.md) | [Smart Chords, the Arpeggiator, live macro routes and stereo effects](PERFORMANCE.md) in both native players. |
| Native effect compatibility | [#287](https://github.com/sabbour/solstice/issues/287), [#288](https://github.com/sabbour/solstice/issues/288), [#289](https://github.com/sabbour/solstice/issues/289) | [Three native effects](../design/phase-286-effects.md) | [Phaser, Model Distortion, and Flanger](SYNTH_ENGINE.md#native-phaser-model-distortion-and-flanger) in both effect lanes. |
| Noise Gate | [#320](https://github.com/sabbour/solstice/issues/320) | [Noise Gate](../design/phase-320-noise-gate.md) | [Native Noise Gate](SYNTH_ENGINE.md#native-noise-gate) in both effect lanes. |
| Note and Multi-mod sources | [#286](https://github.com/sabbour/solstice/issues/286) | [Designs for #290 to #293](MODULATION_SOURCES.md#delivery) | Live modulation from active routes in older and current presets. |
| Solstice VST3 | [#237](https://github.com/sabbour/solstice/issues/237) | [Solstice VST3](../design/solstice-vst3.md) | A DAW instrument that uses the same original processor and local assets. |
| Full plug-in editor | [#262](https://github.com/sabbour/solstice/issues/262) | [Solstice VST3](../design/solstice-vst3.md#share-one-editor) | The standalone editor, preset browser, and file commands in the Solstice VST3. |
| Quarter-tone mode (0.3.0) | Pending | [Quarter-tone mode](../design/quarter-tone.md) | Play quarter tones without changing MIDI note numbers or MPE Glide. |
| Maqam tuning | Proposed | [Maqam tuning](../design/maqam-tuning.md) | Tune existing keys without changing their MIDI note numbers or MPE gestures. |

## Where decisions live

The owner of a decision depends on what the decision controls:

| Decision | Owner |
| --- | --- |
| Native C++ patch helper and manual PowerShell fallback | [Patch implementation boundary](../ARCHITECTURE.md#patch-implementation-boundary) |
| Exact preset format 2.0.11, lossless import, and canonical generation | [Preset format](PRESET_FORMAT.md) |
| Solstice engine as the default desktop engine | [Solstice synth engine](SYNTH_ENGINE.md) |
| Shared native note scheduling, macro routes and effect processing | [Native performance](../ARCHITECTURE.md#native-performance) |
| ROLI Studio Player VST3 as the compatibility engine | [VST3 auditioning](VST3_HOST.md) |
| Solstice VST3 state, processor, and plug-in shell boundary | [Solstice VST3](SOLSTICE_VST3.md) |
| One shared editor module for the application and the plug-in | [Dependency rules](../ARCHITECTURE.md#dependency-rules) |
| Native JUCE controls and SVG for icons and static art | [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure) |
| Persistent multi-Soundpack workspace with install status per pack | [Soundpack installation](SOUNDPACKS.md) |
| Changesets as the application version source | [Versioning](../VERSIONING.md) |
| Test layers, audio proof rules, and issue close rules | [Testing and proof](../TESTING.md) |

If a decision changes, update the document that owns it. To keep the decision in one place, link to the document from the feature issue.
