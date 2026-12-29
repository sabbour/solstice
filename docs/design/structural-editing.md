# Build design: Effects and structural preset editing

Issue: [#108](https://github.com/sabbour/solstice/issues/108). Spec: [Preset editing](../specs/PRESET_EDITING.md#change-the-preset-structure). Architecture: [Preset editing contract](../ARCHITECTURE.md#preset-editing). Visual contract: [Editor interface](../specs/EDITOR_UI.md).

## What this phase delivers

Today Solstice can change the values in a preset, but it cannot change what the preset contains. After this phase, you can put an effect in any of the 12 effect slots, change its settings, and move it to another slot. You can add and remove modulation routes, for example a route that makes LFO 1 move the filter cutoff. You can switch a source between Wavetable and Noise and choose its wavetable, which includes the wavetables from your installed Soundpacks. You can also add, move, and remove points on the Keytracking curves.

Each of these edits plays in the audition when you release the control. Each edit is one undo step, and undo gives back the exact bytes of the file before the edit. **Save** writes the same native format that Equator2 writes, so Equator2 and Studio Player open the result. Solstice keeps the data of Sampler and Granular sources as it is. Issue [#232](https://github.com/sabbour/solstice/issues/232) adds the switches to and from these types. Values that the plugin changes when it loads a preset stay read-only unless an Equator2 save-back proves them, as for Wavetable Unison ([#120](https://github.com/sabbour/solstice/issues/120)).

## Starting point

An Equator2 preset is a text file that looks like XML. Most sound settings are one-line `PARAM` records at the top level of the file, for example `<PARAM id="Filter 1 Cutoff" value="..."/>`.

Other parts of the sound are nested blocks. `MODMATRIX` holds the modulation routes, `WAVETABlE` holds the wavetable of each source, and `EFFECT_CHAIN` holds the 12 effect slots. Solstice does not know the meaning of some blocks. These blocks are opaque: Solstice copies them byte for byte and never changes them. [Preset format](../specs/PRESET_FORMAT.md) gives the full grammar.

Solstice changes a preset today by replacing single values in place. `src/preset/Preset.cpp` reads the top-level `PARAM` values and the routes in `MODMATRIX`. `planParamValue` and the `planModMatrix*` functions make an `EditPlan`. An edit plan is a list of byte ranges in the file, each with its new text.

A plan touches only those ranges, so every other byte of the file stays the same. This protects the data that Solstice does not understand. But a value replacement cannot add an effect or a route, because those edits add or remove whole records.

Solstice also learned the format from one preset, the empty `init MPE` export. That preset has no effects in its slots, so Solstice never saw how a preset stores an effect and its settings. The parser records where each top-level block starts and ends. It has no typed effect slots and no Keytracking points.

The [survey](../specs/PRESET_FORMAT.md#survey-results) of factory and Soundpack presets gives the missing facts. It also shows that `init MPE` is one case among several. Other presets omit some of its blocks and use other curve shapes.

The app already has most of what this phase needs. `app::PresetSession` owns the current document, the saved bytes, the edit permission, and the session revision, which identifies the current document. The reload path sends each committed document through `host/PresetStateAdapter` into the plugin. The VST3 probe, `solstice-vst3-probe`, reads back single values after a load. A proof of a structural edit uses the same load path, but it must also read back the records in their order.

## Learn how Equator2 writes each change

The survey shows how real presets store each structure. An effect keeps no settings inside its slot. Its settings are top-level `PARAM` records with IDs of the form `Effect N <name>`, where N is the slot number from 1 to 12. For example, a Bitcrusher in the first slot has the setting `Effect 1 Bitcrusher Drive`. The `Effect N Type` record tells which effect is active. Settings of an earlier effect can stay in an empty slot, so the presence of a record does not tell the type.

The survey found 13 effect types in format 2.0.11, from Bitcrusher with 6 settings to Big Reverb with 20. [Observed effect settings](../specs/FIELD_VALUES.md#observed-effect-settings) lists each type and its settings. Three types, Filter, Model Dist, and Noise Gate, occur only in older presets. This phase exports each of them with Equator2 2.5.1 in format 2.0.11. If Equator2 does not offer one of them, Solstice keeps its records and leaves it out of editing.

A survey shows finished presets. It does not show the change that one action makes. It cannot tell where Equator2 puts a new record, which records an edit removes, or which defaults a new effect gets. For these facts, this phase uses fixtures. A fixture is a test file that the repository keeps as evidence. A structural fixture is a pair of exports of one preset: one before and one after a single controlled action in the Equator2 UI.

The byte difference between the two files of a fixture shows what that action adds, removes, and moves. It also gives the native defaults of new records. The planners in this phase copy that order and those defaults, so Solstice writes what Equator2 writes. [Structural fixtures](../specs/PRESET_FORMAT.md#structural-fixtures) lists the actions that the fixtures cover.

The fixtures obey the [clean-room boundary](../specs/PRESET_EDITING.md#clean-room-boundary). An observer makes each fixture from a preset that a user created in Equator2. The repository keeps no vendor assets and no factory exports. When a live test needs a wavetable, it uses a reference to the base library or to an installed Soundpack on the local computer.

## Plan changes against the original bytes

An effect or a route edit must add, remove, or move whole records. A common way to do this is to read the file into a tree, change the tree, and write a new file. That way loses the parts that Solstice does not understand: the layout, unknown attributes, and opaque blocks. Thus structural edits use the same edit plan as value edits, and they change only the bytes that they must change.

The lexer records the full byte range of each supported record and of each of its attributes. A byte range that one edit is permitted to change is an owned span. The records inside owned spans are the owned records of that edit. A structural planner adds, removes, or moves a record by replacing owned spans. To add a record, the plan replaces an empty span at the insertion point with the new text. To remove a record, the plan replaces its span with nothing.

Each planner takes an immutable document and a typed request. The request names its target in that revision of the document, for example the third connection in `MODMATRIX`. The plan lists each owned span and the bytes that it expects to find there. Apply rejects a plan for an older revision, a plan whose expected bytes do not match, and a plan with overlapping spans. These checks stop a plan from writing into a file that changed after the planner made the plan.

After the checks, Apply writes the replacements from the highest byte offset to the lowest. This order keeps the earlier offsets correct while the length of the file changes. Solstice then parses the result once before it publishes it. If a plan cannot keep the data outside its owned spans, the planner returns an error and the preset stays the same. Open and Save without edits still return the original bytes.

New records must look like the records that Equator2 writes. The planner puts a new record at the position that the fixture shows. It copies the indentation and the line ending of the neighboring lines. If the neighbor is an opaque record, the planner does not copy that record, because Solstice does not know what it contains. When a plan adds more than one record at the same position, it joins them into one replacement. Two separate empty spans at one offset overlap, and Apply rejects them.

Some requests change nothing. For example, the user can choose the type that a slot already has. For such a request, the planner returns an empty plan, and the preset, the history, and the unsaved marker stay the same.

The parser also keeps optional blocks as they are. Some presets omit blocks that `init MPE` has, for example `SAMPLER`. On import, Solstice does not add a missing block. A fixture and a host load can show that a block is optional. The schema then records that rule separately from the shape of the canonical New preset.

The subsections that follow describe each edit, the records that it owns, and the reason for each rule.

### Change the effect type

An effect occupies three parts of the file. The slot tag in `EFFECT_CHAIN` holds the slot metadata. The `Effect N Type` and `Effect N Enabled` records hold the type and the power state. The settings of the type are separate `PARAM` records. When the user chooses a new type for a slot, the plan updates the type, the power state, and the slot metadata together. The fixture shows how.

The plan puts the default settings of the new type at the positions that the fixture shows. It removes the records of the old type where the fixture shows that Equator2 removes them. The other top-level records stay as they are.

A route can point to a setting of the old type. After the change, that setting does not exist, so the route has no destination. Equator2 keeps the route bytes and its position. The plan keeps the route and returns a `missing-destination` warning that names it.

### Move or swap effects

The user can drag an effect to another slot in either lane. If the destination slot is empty, the effect moves there. If the destination holds an effect, the two effects swap places. The user chose this swap for Solstice. The Slice A fixtures record what Equator2 does for the same gesture. The plan writes the slot, `PARAM`, and route order that Equator2 writes after its own move or swap.

A move changes more than the slot tag. The setting IDs contain the slot number, so the settings of slot 1 use IDs that start with `Effect 1`. After a move to slot 3, the same settings must use `Effect 3`. Thus one plan maps both slots and moves the settings, the power state, and the slot metadata together.

Routes to the moved settings move with them and keep their amounts and curves. If the plan finds a reference to a slot that it cannot map, it rejects the move and keeps the data.

### Add or remove a route

A route connects a modulation source to a destination control. In the file, each route is a `CONNECTION` in `MODMATRIX` with a source, a destination, an amount (`weight`), and a curve. To add a route, the planner first makes sure that Solstice supports both the source and the destination. For an effect destination, the index must belong to the effect type in the slot. The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) gives 121 effect indexes and 90 indexes in the other destination families. A generated table limits the planner to the exact observed indexes and instances. The fixture gives the position of the new connection and its default amount and curve.

No surveyed preset repeats a source and destination pair. Thus a request to add a pair that already exists selects the existing route and adds no copy.

To remove a route, the planner finds the connection by its position in the current revision. It does not search the file for matching text. The user selected one connection, and its position in that revision names exactly that connection. The other connections stay byte-identical and in their order. If the connection has attributes or children that Solstice does not know, the planner keeps it and returns an error.

A new destination for a route uses the same writers as a new source: the app adds the new pair, removes the old connection, and writes the old weight on the new one. The new connection starts with the default curve of the fixture. A transfer function node move is a value edit, not a structural edit. The source connections pop-up writes the `y` value of the node through `planModMatrixNodeY`, and for an inner node also its `x` value through `planModMatrixNodeX`. The end nodes keep their stored `x`, because Equator2 fixes the curve range at the ends. The app joins the two replacements in byte order into one plan, so the release of one drag is one undo step and one audition reload. A node that the connection does not have, a stale revision, or a read-only preset returns an error and keeps the bytes.

The selected-route curve replacement uses the same ownership checks as reset. It accepts ordered synthetic points without a file parser. The plan keeps the route endpoints and weight, and it preserves equal stored tokens and absent zero coefficients. It changes only node values and adds or removes owned node lines when the point count changes. An unknown tag, attribute, or shared line that prevents a safe change rejects the plan. The standalone curve file parser is separate from this transaction.

### Switch the source type

Each of the six sources has a `Source N Type` record, which selects Wavetable, Sampler, Noise, or Granular. A switch between Wavetable and Noise replaces that one value. The new type can need settings that the preset does not have. If the fixture shows those settings, the plan adds them with their defaults.

Equator2 does not keep the inactive type settings. The plan removes all 13 Wavetable settings when the source changes to Noise. A change back removes the Noise settings and adds the Wavetable settings at their native defaults. The plan returns a `settings-reset` warning that lists each removed or newly defaulted setting. The editor shows that warning before it applies the change.

The plan leaves common fields, content references, and routes in place. A route to an old type setting gets the `missing-destination` warning. The `SAMPLER` block stays unchanged. Issue [#232](https://github.com/sabbour/solstice/issues/232) uses the same plan for Sampler and Granular with the defaults that its fixtures show.

### Choose a wavetable

`WAVETABlE` holds six slots, one for each source. Each slot has an `id` and an optional `name`. When the user chooses a wavetable from the base library or from an installed Soundpack, the app finds its ID and its name. The planner writes them into the slot of the selected source. It writes `name` or leaves it out as the fixture shows.

Solstice treats each ID as an opaque token. It copies the ID and does not read a meaning from it. The survey found no rule that makes an ID from a name. The plan keeps the other five slots. It rejects a value with a character that has no known escape form, because the format observations give no escape rule for that character.

### Edit a Keytracking point

A Keytracking curve changes a value across the range of notes. The four curves are the blocks `KEYTRACKING1` to `KEYTRACKING4`. Each block has a mode and an ordered list of `NODE` points. Each point has a pitch and an amount.

The planner edits the `NODE` records under one block. A move changes the pitch and the amount and keeps the point between its two neighbors. The mode and the other points stay the same.

In two surveyed curves, the pitch decreases from one point to the next. Solstice shows these curves, but it does not permit point edits on them until the meaning of that order is known.

### Generate the effect controls

The schema generator makes the effect controls, as it does for every other control. The generator does not add effect records to `init MPE`. It adds the effect fields from the facts of the loaded effect types. It keys each setting by the active type, the slot, and the native ID.

Some types share a setting. For example, Simple Delay and Model Delay both use `Delay Left Length`. A shared setting has one stored value, even when more than one type uses it. The canonical New preset stays unchanged. The host adapter converts the edited document to plugin state. It does not write the preset file.

## Prove that the hosts keep each structure

Solstice must not offer an edit that the real programs reject or change. Two programs matter here. Equator2 2.5.1 is the ROLI application in which the user can open the preset. The patched Studio Player VST3 is the plugin that plays the audition in Solstice. A host proof is a recorded test in which a host loads a file that Solstice wrote and gives back the expected state and sound. The [host-proof boundary](../specs/PRESET_FORMAT.md#host-proof-boundary) defines these tests.

### Equator2 save-back

For each structural fixture that Solstice writes, the test loads the file in Equator2 2.5.1 and saves it back. It compares the owned records, their order, and their values with the Solstice output. It also compares the hashes of all required opaque sections. A hash shows that Equator2 kept those bytes, and Solstice does not need to read them.

A difference shows that Solstice wrote something in a form that Equator2 does not keep. The test records the result for each fixture as part of the host proof.

### VST3 readback

This phase extends `solstice-vst3-probe`. In one plugin instance, the probe loads the baseline preset, then the planner result, then the baseline again. Each load gets a different root UUID. The three presets are almost the same, so without a new UUID a readback of the previous preset can look like the new one. After the first load, the probe waits for the startup settle period from Phase 4. This wait is necessary because a new plugin instance can replace its first state with its default program.

The probe processes window messages and silent audio blocks while it waits, as in Phase 4. The plugin releases the old player graph only on the next audio block. When the readback shows the new UUID, the probe compares the owned records in their order. It makes sure that the unchanged neighbors stay the same and that removed entries are absent.

### Sound

A readback shows that the plugin keeps the structure. A render shows that the structure changes the sound. Each test renders fixed MIDI at matched levels in a context where the change is audible:

- An effect test routes a source through the edited effect.
- A move test uses two effects whose order changes the output.
- A route test uses a nonzero depth and a modulator that moves.
- A wavetable test uses two different wavetables.
- A Keytracking test plays notes near the edited point.

The native default depth of a new route can be zero. In that case, the test proves the default by readback and tests the audible route in a second state. A Noise source can make a different waveform each time the plugin loads it. If it does, the Wavetable and Noise test uses a spectral measure that gives the same result for each load.

Two loads of the same preset can render slightly different audio. Phase 4 calls this difference the repeat-load noise of a context. The probe measures it for each context and compares the difference that the edit makes with it. Deterministic renders use the RMS threshold from Phase 4. For a spectral measure, the probe records the input and the pass limit before it accepts the result.

The return to the baseline must restore its structure and its sound within the measured repeat-load noise. The probe stores scalar results and fixture identifiers. It does not store rendered audio or dumps of plugin state.

## Prove each effect setting

Each effect setting needs the same proof as the other fields before the user can edit it. The [VST3 effect readback](../../test-data/equator2-2.0.11/evidence/vst3-effect-readback/README.md) gives the setting list, the defaults, the permitted ranges, and the steps that this proof checks. This phase reuses the [Phase 4 batch proof](phase-4-preset-wiring.md#prove-each-field-in-the-vst3). A preset load takes about 3 seconds, so the proof puts many fields into one load. Effects add one limit: a slot has one active type at a time. Thus a batch puts compatible types on separate slots and moves conflicting assignments to other batches.

The proof presets come from the type planner after the planner passes its own proof. Then the evidence covers the same bytes that the editor writes.

For each field, the probe reads back the minimum, the maximum, an interior step, and each choice that the field has. It writes a value out of range and makes sure that the plugin clamps it. If a batch readback differs, the probe tries that field again alone. Values in one batch can affect each other, so only the single load can fail the field.

The render check runs once for each setting template. A template is a field ID with the slot number replaced by `N`, so one render covers the same setting in all 12 slots. The other slots inherit the render result after their own value and clamp checks pass. One native ID can have different dependencies or a different sound in two types. In that case, the template also includes the effect type.

The proof compares the raw readback with the expected value within the existing numeric tolerance. It does not transform the readback. The plugin changes some values when it loads them, as it does with Wavetable Unison. Such a field fails this proof. It becomes editable only through the Equator2 save-back proof in [Field values](../specs/FIELD_VALUES.md#display-and-write-permission). The display transforms from Equator2 apply only to the controls.

Equator2 observations give the display text and the transforms. The writer uses the current facts and the VST3 report. `compile_schema.py` and `compile_controls.py` keep a field read-only if its proof failed or is missing. A type change or another structural action stays unavailable until its own transition proof passes. The audio callback does no parsing, planning, VST3 state builds, or catalog work, so the audio thread stays free of allocation.

## Commit one gesture and keep one history

For the user, one gesture is one change. Thus this phase makes each gesture one document, one undo step, and one reload. During a drag, only the view changes. The preset changes when the user releases the control. Before it applies a plan, the app checks the edit permission and the session revision.

An accepted commit publishes one document and the view state that the app makes from it. It then requests one audition reload. A canceled gesture, a rejected plan, or a gesture with no change publishes nothing. Host status uses the revision and generation checks from Phase 4. Thus a late result from an older reload cannot replace the current status.

Structural edits use the same undo history as the other edits, from [#66 Slice C](https://github.com/sabbour/solstice/pull/102). Each history entry keeps the immutable documents from before and after the edit. Undo and redo publish the exact stored document with a new session revision. Thus undo gives back the exact bytes and does not rebuild the file. The unsaved marker compares the current bytes with the saved bytes, so an undo back to the saved state clears it.

New and Open start a new history. Save updates the saved bytes. Save As starts a new history for the new preset identity, so undo cannot bring back the old UUID. Live macro moves and piano notes are not part of this history.

## Share the fixed editor canvas

[#66](https://github.com/sabbour/solstice/pull/102) builds the Equator2 layout in Solstice on a fixed canvas. It owns the `AppShell` transform that scales the canvas, the panel rectangles, and the shared editor state. Its UI slices build and test with sample view data. This phase connects the typed actions and the real document data to those panels. Thus #66 builds each panel once, and this phase adds the edits to it.

#66 tests route add and delete, effect type changes and moves, source type and wavetable changes, and Keytracking point edits with sample view data only. This phase owns the acceptance tests for the live preset writes of these edits.

On `EFFECTS`, `EffectChain` keeps the two lanes and the one generated inspector from #66 Slice F. The slot toggles and the inspector read the same model, so they always show the same effect.

Routes show in three views: the destination pop-up from #66 Slice I, the matrix from #66 Slice G, and the ring on each destination knob. All three views read one route list that the app makes from the document. #66 Slice I builds and tests add and delete with sample view data. It does not need #108 to build or to finish. #108 Slice F connects those actions to the shared route list after #108 Slices B and D supply the plans and the app actions.

#66 Slice D owns the source row and the wavetable browser. #66 Slice G owns the Keytracking graph and the piano. This phase adds the edit actions to those views. It adds no second editor state, history, or page. The first UI slice that changes a composition updates its mock. It compares the snapshots at full scale and at the 75% floor with that mock.

## Build order

Implementation starts after [#7](https://github.com/sabbour/solstice/issues/7) closes. Each slice has its own branch and worktree. The core work, which is the fixtures, the plans, and the proofs, does not wait for the #66 layout. Each UI slice starts when its app actions and the matching #66 panels exist. In the diagram, a letter after "#66" names a #66 slice. The other letters name the slices of this phase.

```text
#7 closes → A Fixtures → B Plans → C Host proof and schema
#7 closes → #66 A Contract → B Canvas → N Panel state → C/D/F/G/I/J UI seams
C + #66 C history → D App edits and history
D + #66 F/J → E EFFECTS
B + D + #66 G/I/J fixtures → F Routes
D + #66 D/G/J → G Sources and Keytracking
```

### Slice A: Fixtures

Branch `test/structural-fixtures`. Owner: format evidence agent. This slice captures the controlled before and after exports and the effect display facts. The other slices use these facts to plan and to prove each edit.

No 2.0.11 preset in the survey uses Filter, Model Dist, or Noise Gate. This slice exports each of these types in preset format 2.0.11 with Equator2 2.5.1. If Equator2 does not offer a type, the slice records its absence. Solstice then keeps the records of that type and leaves the type out of editing.

The move fixtures cover moves to empty slots and to occupied slots, in one lane and between lanes. Each fixture records the actual Equator2 gesture and its result. The moved effects have different settings and power states, and routes point to them. These pairs must show the resulting slot, `PARAM`, and route order before Slice B defines the move planner. The Solstice gesture for an occupied slot stays a swap.

Tests:

- Each fixture pair names its changed spans, its native defaults, and its affected routes.

### Slice B: Exact edit plans

Branch `preset/structural-plans`. Owner: preset core agent. This slice adds the typed records and the planners that the earlier sections describe.

Tests:

- Each edit makes the smallest byte difference.
- A file with mixed layout and unknown bytes keeps those bytes.
- An add or a removal works on the first and the last route.
- A drop on an occupied slot swaps the two effects.
- Apply rejects a stale plan.
- Each grammar variant that the slice supports passes one round trip with no edits.

### Slice C: Host proof and effect schema

Branch `host/structural-proof`. Owner: host proof agent. This slice records the Equator2 load and save-back result for each structural fixture that Solstice writes. It adds the VST3 readback and render scenarios. Then it generates the proven field descriptors and the control matrix.

Tests:

- The check rejects a save-back that reorders owned records or changes the hash of an opaque section.
- The VST3 tests cover lost values, a normalized field, a batch retry, and a stale report.

### Slice D: App actions and history

Branch `app/structural-edits`. Owner: app wiring agent. This slice connects the planners to `PresetSession`, the reload path, and the shared history. It finds wavetable IDs and names in the base library and in installed Soundpacks.

Tests:

- One gesture makes one commit and one reload.
- Undo and redo give back the exact bytes.
- The unsaved marker follows the saved bytes.
- An action that arrives late, after an undo, changes nothing.

### Slice E: Effects controls

Branch `ui/structural-effects`. Owner: Claude Opus 5.5. This slice connects the slot type, the generated inspector, and the move actions to #66 Slice F. It uses the [loaded effects mock](../../.impeccable/mocks/14-effects-loaded.png).

Tests:

- The Bitcrusher inspector shows its controls in order.
- A second type replaces the inspector controls.
- A drop works on an empty and on an occupied slot.
- A keyboard move gives the same result as a drag.
- Focus follows the effect at both scales.

### Slice F: Route controls

Branch `ui/structural-routes`. Owner: Claude Opus 5.5. This slice connects the matrix, the pop-up, and the destination rings to the same route actions. It compares both scales with the [pop-up](../../.impeccable/mocks/09-modulation-popup.png) and [matrix](../../.impeccable/mocks/11-mod-matrix.png) mocks.

Tests:

- The route actions work on an empty matrix.
- A duplicate add selects the existing route.
- A removal in one view updates the other two views.

### Slice G: Source and Keytracking controls

Branch `ui/structural-sources-keytracking`. Owner: Claude Opus 5.5. This slice connects the type choice, the content choice, and the point edits to the shared canvas views. It uses the [source](../../.impeccable/mocks/13-source-expanded.png) and [SYNTH](../../.impeccable/mocks/01-synth.png) mocks.

Tests:

- A wavetable from a Soundpack is a valid choice.
- Missing content shows its stored name or a missing-content message.
- A type change updates the source row and the center panel together.
- At both scales, the keys and the points have separate hit areas.
- Keyboard actions add, move, and remove points.
- Escape cancels a drag.

## Not in this phase

- External audio assets stay outside V1. Issue [#232](https://github.com/sabbour/solstice/issues/232) owns the Sampler and Granular switches.
- Import and export of effect presets and chain presets are separate from the edit of a full `.equatorpreset`.
- Filter topology changes and point inserts in other modulation curves are not part of this phase.
