# Phase 4 design: Preset control wiring
Sampler, Granular, and external audio assets remain outside V1. Phase 4 preserves their data.
## Give each editable field evidence

A decimal token identifies a stored value but does not tell us what a player can enter. [`FIELD_VALUES.md`](../specs/FIELD_VALUES.md) records the range, default, choice labels, unit, and display formula of 424 of the 458 fields. It also lists the facts that are still open. The editor needs proof that the plugin accepts each value before it lets a user write that value.

The first plan used controlled Equator2 exports as that proof. Equator2 exports need Windows UI automation, which is slow and often fails, and only four batches finished. The hosted VST3 runs the same engine and can check each field automatically. Thus the gate is automatic VST3 proof for every field. Equator2 exports remain useful for display text with units, but they no longer gate editability.

### Field facts as data

The generator cannot read field facts from prose tables. `preset-schema/2.0.11.field-values.json` holds the facts of `FIELD_VALUES.md` as data: for each field ID, the type, range, default, step, choice labels, unit, display formula, and dependencies. A test checks that the JSON and the tables in `FIELD_VALUES.md` agree, so the two files cannot drift.

### Prove each field in the VST3

`solstice-vst3-probe --prove-fields` proves the fields in one plugin instance. A preset load is the slow step. For each state, the plugin rebuilds its full player graph on the message thread, and the readback shows the new preset after about 2.5 to 3.5 seconds. A proof that loads each field and each value alone needs more than a thousand loads. The proof therefore puts many fields into one load.

The value checks come first. One preset sets every ranged field to its minimum, the next preset sets every maximum, and the next sets one interior value on the step grid. Choice fields use one preset for each choice index: preset k sets choice k of each choice field, or its last choice when the field has fewer choices. The last preset writes one step past the maximum of every field, and the readback must hold the maximum. The probe compares each readback value with the expected value and allows for the 32-bit floats that the plugin stores. Values in one batch can affect each other. Thus, when a batch readback differs, the probe loads that field alone, and only that load can fail the field. The value checks need 21 batch loads and one load for each recheck.

Each proof preset gets a new root UUID. All proof presets come from `init MPE`, and without a new UUID a readback of the previous preset can look like the new one. The probe waits until the readback shows the new UUID. The first load uses the settle rule of the app reload, because a new plugin instance can replace the first state with its default program. The plugin sometimes ignores a state that arrives while it finishes earlier work. The probe sends that state again after 8 seconds, so the 60-second app reload timeout does not stall the proof.

The render check runs once for each field template. The template replaces each number in a field ID with `N`, so `Source 1 Coarse` and `Source 6 Coarse` share the `Source N Coarse` template. The 452 fields with a range or choices have 144 templates. `preset-schema/2.0.11.field-contexts.json` gives each template its direct field, which is the lowest instance, and one or more context variants. A variant holds scalar writes, changes to modulation connections, and an optional MIDI sequence. Source fields use Source 1, which `init MPE` routes to the output. Filter fields turn on their filter and select the matching type, for example Comb for the comb fields. FM and ring fields turn on a second source as the modulator and remove it from the output mix. Envelope, LFO, Math, Multi-mod, Macro, Randomise, and Flip Flop fields move connection 2 of `init MPE` from the unused Source 2 pitch input to the Source 1 pitch input and set the modulator as its source. Voice and portamento fields play two notes.

For each variant, the probe loads the context twice and renders the same MIDI after each load. The difference between these two renders is the noise of the context. Then the probe loads the context with the direct field at its minimum and at its maximum and renders each preset. The field passes when the RMS of the difference is above 1e-5 and above four times the noise. A stochastic sample control can instead pass scalar close, audible, and control-direction gates. The close gate keeps both repeat levels active and within a factor of four. The audible gate checks the control metric. The direction gate accepts the expected high or low endpoint response, or either response for a nonmonotonic control. This path does not require sample identity. If a variant fails, the probe tries the next variant. A template that no variant makes audible fails the render check, and the report gives the reason. Sampler and Granular contexts use local runtime assets, and the probe waits for their asynchronous load.

Modulation Legacy Mode is the one documented non-audible field. It passes state readback and clamp checks. An active Filter 1 modulation route gives the same audible result for Off and On, so the report accepts the field as a documented exclusion and keeps it read-only.

The other instances of a template do not get their own render. An instance inherits the render result of the direct field when its own value and clamp checks pass. Each field record names the template, tells whether the render was direct or inherited, and names the direct field.

Audio processing changes how the plugin releases a player graph. Before the first render, a new state replaces the old graph at once, and the probe uses about 0.85 GB. After the first render, the plugin keeps the old graph until the next audio block. A load without audio blocks then holds two graphs, and in an earlier run some loads waited 35 to 57 seconds for the swap. During the render phase, the probe therefore processes one silent block after each 100 ms of waiting. Each load then takes about 3 seconds, and the working set drops back to about 1 GB after the swap. The peak during a load is about 1.7 GB, because both graphs exist until the swap. Memory does not grow from load to load. A new plugin instance for each load does not help, because the destruction of an instance takes 5 to 27 seconds. The probe runs all value checks before the first render, so that phase stays at the lower memory level. The probe also waits 500 ms after each render-phase load, because the plugin can finish part of a load after the readback matches.

The proof writes `test-data/equator2-2.0.11/evidence/host-vst3.json`. The file has a summary, a list of templates with the render difference or the failure reason, and one record for each field. A field record holds each written and read value, whether the value came from a batch, the clamp result, and the render result. A run with `--fields` replaces only the matching records. The generator treats a missing or failed check as a read-only field. A `realhost` CTest target proves 12 fields with the same code.

### Pass proven facts to the generator

`compile_schema.py` reads the field facts and the proof report. A field becomes `editable` when it has a range or choices in the facts and passes the readback, clamp, and render checks in the report. The minimum, maximum, and choices in the report must be those of the current facts, so a change to the facts needs a new proof. An inherited render result counts only while the report shows a pass for the direct field of the template, because a later `--fields` run can fail that field and leave the other records unchanged. Its schema entry gets the type, range, default, step, choices, unit, display transform, dependencies, and `hostEvidence.studioPlayerVst3 = true`. A field that fails a check stays `read-only` and shows the raw token. The generator also writes the `CONTROL_MATRIX.md` tables from the same input.

`Filter Routing Type` is an enum, so its proof checks each choice instead of a continuous range. Choices 0 and 3 are its minimum and maximum. Choices 1 and 2 are interior values. The focused `solstice-vst3-probe --prove-fields --fields 'Filter Routing Type'` run read back all four choices. It wrote 4.0 and read back 3.0, which proves the past-maximum clamp. Its render context enables both filters. The render difference was 0.0259 RMS, above the 1e-5 floor and four times the repeat-load noise of 1.21e-10. This direct proof is in `test-data/equator2-2.0.11/evidence/host-vst3.json` and drives the generated schema and control matrix.

Equator2 export batches under `test-data/equator2-2.0.11/evidence/` stay in the repository. The generator takes display text with units from them where a batch records it, and it checks that their values match the facts. The Studio Player EXE load of the acceptance preset stays a manual check in Slice G.

`compile_controls.py` generates descriptors from the schema and fails for an editable descriptor without VST3 proof. The view and the edit path use these descriptors for display and validation.

# Phase 4 design: Preset control wiring

Issue: #6. Specs: [Preset editing](../specs/PRESET_EDITING.md), [MPE piano](../specs/MPE_PIANO.md), and [VST3 auditioning](../specs/VST3_HOST.md). Architecture: [Preset editing and host contracts](../ARCHITECTURE.md#shared-contracts). Visual contract: [Mock gallery](../../.impeccable/mocks/README.md#synth).

## What this phase delivers

You can open a format 2.0.11 preset or start with `init MPE`, change its sound, and save it as an Equator2 preset. A committed edit changes the preset bytes and reloads the sound in the same plugin instance. The macro knobs and X/Y pad change the sound as you move them. The Keytracking piano plays and shows the five MPE gestures, including gestures from an external MIDI instrument.

Solstice keeps the input file intact until you save. Its editor shows the actual preset values even if the plugin cannot load. The [preset library](../specs/PRESET_LIBRARY.md) (#57) will use the same document session to find, audition, and save presets.

## Starting point

`src/preset/Preset.h` provides `parse`, `planParamValue`, `planRootUuid`, `planModMatrix*`, and `apply`. A document holds its original bytes and the spans for known values. `emitCanonical` and `newPresetUuid` give the app a native starting preset. The scalar planners validate decimal syntax. They do not give a field a range or a meaning.

The preset format 2.0.11 schema lists 458 `observed-decimal` fields. Every field is `read-only`, and none has a range, enum, unit, or display transform. `tools/schema/compile_controls.py` reads that schema and the matrix and generates `ControlCatalog.cpp`. The catalog carries editability, but its current control kinds and ranges come from name rules. Those rules gave Phase 2 controls something to show and cannot define what the writer accepts.

`Main.cpp` sends the page events to `EditorViewState`. That state holds fixture values and sets the unsaved marker on commit. `MacroPad` has knobs and an X/Y gesture. `PianoKeyboard` sends note presses and releases to `PianoKeytracking`, and `SynthPage` highlights the held keys. The keyboard uses one pointer at a time, and a drag across keys starts new notes.

`HostService` makes its own `init MPE` and starts `PresetReload` on a timer. `HostSession` keeps the plugin instance, and `LiveAudio` connects its JUCE player to the audio device and physical MIDI inputs. `findPerformanceParameters` can find the live macro parameters. The app has no path from a control to those parameters or from a changed document to the running host.

## Give each editable field evidence

A decimal token identifies a stored value but does not tell us what a player can enter. [`FIELD_VALUES.md`](../specs/FIELD_VALUES.md) records the observed range, default, enum labels, unit, and display formula of each field, and it lists the facts that are still open. A field becomes editable after a controlled Equator2 export confirms its facts. The implementation team works from that spec, the confirmation records, and the exports that support them.

### Confirm the field facts in Equator2

A confirmation agent runs Equator2 2.5.1 on this machine through Windows UI automation. If the automation cannot finish a step, the user completes it. The operator follows the [Controlled Mutation Protocol](../specs/PRESET_FORMAT.md#controlled-mutation-protocol): start from a baseline, change one control, and export the result. This makes the action responsible for each changed span clear.

The existing 13 user exports and 66 local format 2.0.11 Soundpack presets show which tokens and block layouts occur in saved presets. The Soundpack presets live under `%PUBLIC%\Documents\ROLI\Soundpacks\*\Equator2\Presets`. These exports give the operator examples of source types and slot layouts. The controlled exports establish the accepted values and what each control changes.

Each batch groups controls that share one starting preset and mode. The operator exports that baseline and one unchanged re-export. The second export identifies differences that occur without a control change. The operator reloads the baseline before each mutation and exports one file per changed setting. The batch shares the baseline across fields, but each changed export isolates one action. If the action needs a block change, the editor keeps that control read-only.

The export count depends on the control and its starting context:

| Control or context | Exports |
| --- | --- |
| Shared starting context | The baseline and one unchanged re-export. |
| Toggle or selector | One changed export per supported choice that differs from the baseline. The baseline supplies the starting choice. |
| Continuous control | Four measured settings to start: minimum, maximum, and two interior settings. Reuse the baseline export for one of these settings if its value matches. |
| Dependency | Compare the control in both contexts. Use the export from the controlling change as the next baseline, then add one unchanged re-export. |

If all four cutoff settings differ from the baseline, a cutoff and an enable switch with that same baseline take seven exports. The fresh `init MPE` export supplies defaults for fields present in it. The changed exports pair the UI labels, values, and units with native IDs and raw tokens. If those points do not distinguish a display transform, capture more interior settings. Compare the inverse transform with the UI at the displayed precision. For repeated controls, capture the native ID, dependencies, and span layout in each slot before sharing a mapping.

The first observation set covers one useful edit path per family. These targets name what to measure, not the native encodings:

| Family | Controlled changes for the first set |
| --- | --- |
| Sources 1–6 | Source enable and level on presets that already use Wavetable or Noise. Capture a Wavetable or Noise parameter exposed in that context. |
| Filters and routing | Cutoff and enable on both filters, and a source send to each path used by the test preset. |
| FX 1 and FX 2 | Input gain and a bypass or mix parameter on a preset with a built-in effect already in its chain. |
| Macros and modulation | Change the weight and a node value on an existing macro connection. Compare macro moves with exports to distinguish live values from saved fields. |
| Envelopes and LFOs | Amp Envelope Attack and one LFO rate and shape, in the mode that the test preset uses. |
| Keytracking and global | Capture a scalar keytracking amount, `Preset Level`, and one discrete global setting. |

### Pass confirmed facts to the generator

Keep confirmation records beside their user-created, asset-free fixtures under `test-data/equator2-2.0.11/`. Name each batch by preset type and starting context, for example `mpe-filter-1-enabled`. Name its exports `00-baseline.equatorpreset`, `01-repeat.equatorpreset`, and `NN-<field>-<setting>.equatorpreset`. For example, `02-filter-1-cutoff-min.equatorpreset` records the minimum setting. If a batch reuses a baseline from another batch, link to that file instead of making a copy. The record gives the exact native ID and UI setting, so the file name can stay short.

Each batch has a `confirmed.json` file with one record per confirmed fact. The record pairs a field ID and property with the observed value and the exports that support it. It also records the version, preset type, UI action, changed spans, fixture hashes, and host results. The UI action records the visible value and unit. If a fact needs several exports, the record links all of them and gives their raw before and after values. Installed presets and assets stay local.

The generator reads the baseline inventory and takes field facts from the confirmed records. A record supplies the native ID, type, default, range or enum, unit, display transform, or dependency that the exports establish. The generator rejects a record with a missing export reference. It writes the confirming export paths to the field's `evidence` array in `preset-schema/2.0.11.document.json`. It also generates the tables in `CONTROL_MATRIX.md` from the same input, including section membership.

`compile_controls.py` generates descriptors from the schema and validates the structured control groups. Repository checks detect matrix drift. The view and the edit path use these descriptors for display and validation. A field becomes editable after its required facts have export evidence and its writer passes the host round trip. Fields without confirmed evidence stay read-only and show the raw token.

## Keep one document in the app

`app/PresetSession` owns the current immutable `PresetDocument`, its optional path, its source, and the last saved bytes. The document supplies the bytes, version, and UUID. The session revision counts document replacements, not edits within the same document. It lets the app tell which document a live gesture started on.

`Main.cpp` owns that session. `EditorViewState` projects it into the page models and keeps presentation state separate from the preset. The app starts with one canonical `init MPE` document. The editor and `HostService` receive the same document, so restarting the host does not replace the current sound with a second `init MPE`.

The session takes paths from its caller instead of opening dialogs. In Phase 4, `Main.cpp` uses native file dialogs and starts them in the onboarding preset folder. Issue #57 can pass paths and source information from library selection or name entry. It can use the byte-based host adapter to audition older files without routing them through the editing parser.

The session derives editability from the resolved source path and format. A preset format 2.0.11 document inside the resolved Equator2 Factory Library root is read-only. The app blocks edit planning and Save for that document. Save As writes an editable copy outside the Factory Library and makes it current. Phase 4 rejects an Open request for another format and keeps the current document. Issue #57 adds play-only access for those formats.

These four actions change the session or write its bytes:

| Action | Document and file result |
| --- | --- |
| **New** | Emit `init MPE` with `emitCanonical` and one `newPresetUuid`. Parse it as a new, pathless draft. |
| **Open** | Read the file in binary mode and parse the original bytes. A valid format 2.0.11 preset becomes current with its original path and UUID. A parse error leaves the current preset in place. |
| **Save** | Write an editable preset to its current path. For a draft, ask for the first path and keep the UUID from **New**. |
| **Save As** | Choose a different path. Apply `planRootUuid` with one new UUID to a snapshot. Write that snapshot, then make the copy current with its new path and UUID. |

The session computes the unsaved flag from the current bytes and the saved bytes. A draft from **New** starts unsaved. The initial `init MPE` starts clean until its first edit, so opening a file at startup needs no discard prompt. A successful save makes its bytes the saved reference. Unsaved changes prompt for Save, Discard, or Cancel before **New**, **Open**, or quit. If a save fails or the user cancels, the app keeps the current document and stops the pending action.

The message thread reads, parses, plans, applies, and writes the current document. A preset of about 50 KB does not need a worker for these operations. The app also keeps dialogs and the view on that thread. The folder scan in #57 runs in a background job because it reads many files.

Before the writer publishes a file, it resolves the destination parent and the Factory Library root with `GetFinalPathNameByHandle`. It appends the file name to the resolved parent and compares path components with the resolved root without regard to case. If the destination is inside the root, the writer stops before publication. It uses the resolved destination for publication. This catches a junction into the Factory Library and lets the user save through a redirected Documents folder outside it.

Save stages bytes next to the destination and publishes them atomically with the helpers in `win/Win.h`. A new destination uses `publishNewFile`. If the dialog selects an existing file, ask before replacing it. Save to the current file uses `writeFileDurable`. A write error leaves the path, UUID, and unsaved flag unchanged.

## Turn a control action into one edit

The production view reads values from the current document, not from the Phase 2 fixtures. `SchemaControlGrid` and `ControlFactory` use the generated descriptor and existing value primitives. `ControlModel::readOnly` gives unsupported fields the [read-only value state](../../DESIGN.md#value-control-states). The advanced view shows the raw token as text, with no clamp to a fixture range. The view omits `out-of-scope` controls. If a field is absent or its dependencies do not hold, the editor does not offer an edit. A missing field never gets a fixture value or a write span. Use the disabled state for an unavailable action and the invalid state for a rejected entry.

A control emits its stable ID and a typed value or choice. A graph emits its field or node ID and position. During a drag, `Preview` updates the view and `Cancel` restores the committed value. For a document control, neither action touches the document or host. On pointer release, keyboard commit, or reset, the app sends the action and the snapshot for that gesture to the edit path.

The edit path checks the action and its revision before it creates a plan. The generated descriptor supplies the display-to-raw conversion. The app rejects a stale action, a read-only field, a missing dependency, or a value outside the allowed range or enum.

The editor commits scalar edits. `planParamValue` replaces a `PARAM` value. The existing `planModMatrix*` functions replace weight and node values on an existing connection. A gesture that changes two node coordinates puts both replacements in one `EditPlan`. If the committed value equals the current value, keep the original token so that a no-op cannot change decimal spelling. `apply` checks the expected bytes and overlap, and reparses the result.

If planning or apply fails, the view restores the committed value and shows the error. After a successful edit, the app publishes the document and refreshes the affected models and unsaved marker. It then submits the new snapshot and the commit's `EditPlan` to the audition path.

## Reload the current sound

`HostService` accepts the session snapshot on the message thread. When a plugin starts, it uses the existing startup settle period and the current session document. For an edit, New, Open, or a completed Save As in a running instance, it uses `PresetReload` with `settlePolls = 0`. Save without a UUID change does not reload. The service keeps live audio open during an edit reload. `HostSession::setState` suspends processing and waits for the active audio block before it sets the new state.

Phase 3 readback matches the UUID. An edit keeps that UUID, so the old state can pass that check. For a control commit, the adapter compares the UUID and the expected scalar values named in the commit's `EditPlan`. It reads those values from the `EQUATOR_PRESET` node in the host state. For a load without a control commit, it compares the UUID. The app never uses VST3 readback as its file bytes.

The service keeps one reload in flight and one pending snapshot with its readback values. A newer commit replaces the pending snapshot. Its bytes already include the earlier edits, so the plugin can skip those intermediate states. The timer finishes the active reload before it starts the pending one.

If the plugin changes, discard its pending work and load the current session snapshot into the new plugin. If a reload fails, show the host error and keep the edited document available to save. The host can reload that document when it starts again.

## Play the macros without changing preset bytes

Macro 1–3 use `Synth Macro 1` through `Synth Macro 3`. X and Y use `Synth Macro 4` and `Synth Macro 5`. The top-level preset level remains a document control. `Volume` is a different VST3 parameter and does not write it. `HostService` uses the slots from `findPerformanceParameters`, and `HostSession` sets normalized values through the JUCE parameter API on the message thread.

`MacroPad` sends live preview values to the app. If the final value differs from the last preview, the commit sends it through the same path. This also covers a keyboard commit with no preview. A cancel restores the value at the start of the gesture. The X and Y knobs and the pad show the same two values.

At the start of a gesture, the app captures the session revision and host generation. Each action carries those same tags, including its final commit or cancel. On New, Open, or plugin replacement, the app cancels active gestures. It drops a late action whose tags do not match, so releasing a drag cannot change the new sound.

On New or Open, read the values from the plugin after its state load. For a reload within the same audition, restore the live values after the plugin accepts the new state. A filter edit or Save As then leaves the performance gesture in place.

The five live values are performance state. Moving them never writes `MacroValues` or a `Macro N` token, changes the unsaved flag, or requests a full reload. The VST3 parameter IDs prove the live path, not which preset bytes set a saved macro value. Changing the weight of an existing macro connection is a document edit. If the host is unavailable, the editor disables the live controls and keeps document controls available.

## Play and show MPE on the piano

`PianoKeyboard` emits a `ui::PianoGestureAction` for each pointer or for the Space key. A gesture keeps the key selected at press time, so horizontal motion bends the note instead of playing the next key. The app maps the gesture to a host MIDI command and passes it to `HostService`.

`LiveAudio` assigns each local note a free member channel in the MPE lower zone (2–16). Channel 1 is the zone master. `LiveAudio` uses JUCE to make and timestamp the messages for the `AudioProcessorPlayer` MIDI collector.

The pointer has less information than an MPE instrument. These mappings give each dimension a separate input or a defined default:

| Gesture | On-screen input | MIDI on the member channel |
| --- | --- | --- |
| Strike | At press, use valid initial touch pressure as a velocity proxy. Without pressure input, use velocity 100. | Note-on velocity, 1–127 |
| Press | Use valid touch pressure. Without pressure input, increase pressure from zero to maximum over 250 ms of hold time. | Channel pressure, 0–127 |
| Glide | Use horizontal movement from the press point. One starting key width gives one semitone within the configured bend range. | Pitch bend, centered at 8192 |
| Slide | Use the vertical position along the starting key. The top gives the maximum and the bottom gives the minimum. Space uses the center. | CC 74, 0–127 |
| Lift | At release, map pointer speed over the last 80 ms from 0–4 key widths per second to 0–127. Space uses velocity 64. | Note-off velocity, 0–127 |

The pointer keeps its note outside the key bounds and clamps the expression values. Each start resets bend to center, pressure to zero, and CC 74 to 64 before it plays the note. For a release or lost capture, send note-off before returning the channel. On page exit, focus loss, or preset reload, release local notes and clear their gesture state. During a reload, new local notes wait for Ready. If all channels are in use, a new pointer plays no note.

The host slice tests the lower zone and bend range with the real plugin. It establishes the zone with MIDI configuration and keeps that setup outside the preset document. The host and piano use the same bend range for the pitch-bend calculation and the gesture display.

`LiveAudio` forwards external MIDI unchanged to the same JUCE collector. For the piano, it tracks notes and their expression on lower-zone member channels. Note-on starts the snapshot entry, and pressure, bend, and CC 74 update that note until note-off. The local allocator skips channels that hold external notes.

The local sender updates that same snapshot from the messages it sends. A short lock between the MIDI callbacks and the message thread protects channel ownership and snapshot copies. The audio thread never takes that lock. The JUCE player still owns audio and MIDI processing. No Solstice audio callback allocates memory, parses messages, or updates the UI.

On the message thread, the app reads the host snapshot on a UI timer and maps it to the per-note model for `PianoKeytracking`. The model carries the note and input identity so two member channels on the same pitch stay distinct. Both input paths use the same renderer. It shows Strike at note start, Press as a fill, Glide as a signed offset, and Slide as a vertical marker. It shows Lift for 200 ms after release. Use the five dimension hues from `Tokens.h`, with distinct marks so color is not the sole cue.

`PianoKeytracking::setModel` passes the curve's read-only state to the keyboard today. Separate curve editability from keyboard availability. The keyboard can then play a read-only preset because it does not edit the curve. A device close clears the channel state, and the app clears the display for that connection.

Update `01-synth.png` to show the gesture marks on two keys in the workspace. Update `06-structural-controls.png` to show the piano in isolation, including the Lift mark. The Routing and Effects/Global mocks guide control placement. Issue #48 owns where the shared bottom workspace appears.

## Build order

```text
A export batches ──> B schema and writers ──> H VST3 field proof ──> D editor controls ──┐
C document session ─────────────────────────────────────────────────────────────────────┤
E host audition and MIDI ───────────────────────────────────────────────────────────────┼──> G app wiring
F piano UI ─────────────────────────────────────────────────────────────────────────────┘
```

Slices A, C, E, and F started together. Slice H replaces the export gate of Slice B with VST3 proof for every field. Slice D reads the generated descriptors, so it shows more editable fields after H merges. Slices E and F use separate host and UI types, with no shared header. Slice G maps between those types and connects the session, controls, and host. Each slice has its own worktree, branch, and pull request.

### Slice A: Field evidence

Branch `schema/phase-4-evidence`. The confirmation agent captured four Equator2 export batches through Windows UI automation (#65). These batches now supply display text and a cross-check of the facts. They do not gate editability. More batches can follow when the user records value text in Equator2.

### Slice H: VST3 field proof

Branch `schema/vst3-field-proof`. Add `preset-schema/2.0.11.field-values.json` with its agreement test against `FIELD_VALUES.md`. Add the field proof mode to `tools/vst3-probe`, run it for every field with a range or choices, and commit `host-vst3.json`. Change `compile_schema.py` and `compile_controls.py` so that VST3 proof gates editability. Add the `realhost` sample test.

The tests check that the JSON and the tables agree, that a field without proof stays read-only, that a field with a failed check stays read-only, and that the sample fields pass the readback, clamp, and render checks on each `realhost` run.

### Slice B: Schema and exact writers

Branch `preset/phase-4-writers`. Generate the schema entries, matrix, and descriptors. Apply them through `planParamValue` and the existing `planModMatrix*` functions.

The preset tests compare golden fixtures byte for byte outside the declared spans. They also cover stale and overlapping plans. Deterministic valid edits cover endpoints and enum choices. Invalid values and unsupported writes leave the source unchanged. The writer output for each enabled family must produce the recorded values and behavior in all three hosts. Generation rejects an editable descriptor that lacks its writer or evidence.

### Slice C: Document session and files

Branch `app/phase-4-session`. Add the session and file actions on the message thread. Update [Runtime threading](../ARCHITECTURE.md#runtime-threading) to put current-document parsing on that thread and the #57 folder scan in a background job.

The app tests cover byte-identical Open and Save and a new UUID for New. Save a changed snapshot and reopen it from disk. The declared span changes, and the UUID and untouched bytes match the source. For a write error, the original file and unsaved draft stay intact.

The factory tests open a format 2.0.11 preset through a directory alias. Editing and Save stay blocked. Save As to a user folder writes a copy that differs in the UUID and becomes editable. A destination through a junction into the Factory Library fails, but redirected Documents outside that root accepts the save. An unsupported format fails to open and leaves the current document intact.

### Slice D: Editor controls and document actions

Branch `ui/phase-4-controls`. A Claude Opus 5.5 agent builds the value states, the macro presentation, and the shell actions for New, Open, Save, and Save As. Use the existing primitives, `AppShell`, and `Tokens.h`.

The UI tests compare an editable control, a raw read-only value, and an absent control. Pointer and keyboard tests cover preview, commit, reset, and cancel. The gallery and narrow layout show the unsaved marker and the distinct read-only, disabled, and invalid states.

### Slice E: Host audition and MIDI

Branch `host/phase-4-audition`. Extend the reload readback, live parameter calls, and `LiveAudio` MIDI path. This slice owns the host MIDI command and the host feedback snapshot. The host stays independent of editor controls.

The host tests reject a same-UUID readback with old values in the edit plan and accept the first matching readback with zero settle polls. MIDI tests cover two member channels, pressure and bend isolation, release and reuse, and a local note that skips an occupied external channel.

The `realhost` tests load A, B, and A with the same UUID, check the edited values, and compare fixed-MIDI output. A two-note render checks that a member-channel bend affects the intended note. A live parameter test moves all five macros without a full-state reload.

### Slice F: Piano gestures and display

Branch `ui/phase-4-mpe-piano`. A Claude Opus 5.5 agent updates `PianoKeyboard`, `PianoKeytracking`, and the Synth and structural mocks. This slice owns `ui::PianoGestureAction` and uses fixture feedback.

The UI tests cover two pointers, a drag across keys without a second strike, mouse and Space defaults, and release on focus loss. A read-only preset blocks curve edits and still emits piano gestures. A gallery fixture shows all five marks from both input paths, including Lift after release.

### Slice G: App wiring and acceptance

Branch `app/phase-4-wiring`. Connect the session, page actions, reload driver, and feedback timer in `Main.cpp` and `HostService`. Map UI gestures to host MIDI commands and host snapshots to the piano view. Add a Changeset.

The app tests send many previews and one commit, then count one edit and one reload. An unchanged commit sends no reload. While a reload is active, two more commits leave one pending reload with both edits. A failed reload keeps the document available to save. A live macro drag leaves the bytes and unsaved flag intact. For an Open during a drag, the late release must not change the new preset's live macro value.

The acceptance preset uses Wavetable, Filter, Envelope, Modulation, and FX edits. Reopen it in Solstice and compare its saved values and untouched bytes. Load it in Equator2 2.5.1, patched Studio Player EXE, and patched Studio Player VST3. If automation cannot finish the Equator2 load and save-back check, the user completes it.

Use the on-screen keyboard for the live piano check. Send synthetic lower-zone MPE messages through the `LiveAudio` input path and check that the piano shows all five gestures.

## Not in this phase

The follow-on work has two separate owners:

| Later work | What it adds |
| --- | --- |
| Preset library (#57) | Folder scanning, search, keyboard audition, play-only older versions, and name and type selection for saves into My presets. It uses the session, factory protection, the four file actions, and the unsaved flag from this phase. |
| Soundpack installation (#7) | Persistent pack workspaces and installation. The current Install fixture stays separate from the document session. |

Structural edits stay read-only until the [structural fixtures](../specs/PRESET_FORMAT.md#structural-fixtures) establish the spans and host behavior. These include source and routing topology, wavetable slot changes, modulation connection insertion and removal, effect insertion, removal and chain order, and keytracking point edits.

Sampler, Granular, and external audio assets remain outside V1. Phase 4 preserves their data.
