# Effect type changes

This batch shows what Equator2 writes when a slot gets an effect type, when a loaded slot gets another type, and when a loaded slot goes back to Empty. It covers all 16 types that Equator2 2.5.1 offers in `SELECT EFFECT TYPE`. Filter, Model Dist, and Noise Gate are in the list, so each of them has a 2.0.11 export.

## What the exports show

Each type has a number. Equator2 writes this number to `Effect N Type` and to the `categoryId` attribute of the slot tag in `EFFECT_CHAIN`. Empty is 0.

| Type | Number | Settings | Pair |
| --- | ---: | ---: | --- |
| Bitcrusher | 1 | 6 | `a01` |
| Simple Dist | 2 | 7 | `a04` |
| EQ | 3 | 15 | `a06` |
| Chorus | 4 | 4 | `a08` |
| Simple Delay | 5 | 8 | `a11` |
| Model Delay | 6 | 16 | `a12` |
| Grain Delay | 7 | 12 | `b01` |
| Room Reverb | 8 | 4 | `b02` |
| Big Reverb | 9 | 10 | `b03` |
| Filter | 10 | 14 | `a07` |
| Compressor | 11 | 7 | `a02` |
| Model Dist | 12 | 7 | `a05` |
| Flanger | 13 | 8 | `a09` |
| Phaser | 14 | 9 | `a10` |
| Noise Gate | 15 | 8 | `a03` |
| Utility Gain | 16 | 6 | `b04` |

When a slot gets a type, Equator2 makes these changes:

- It writes the type number to `Effect N Type`.
- It writes `1.0` to `Effect N Enabled`.
- It adds `modified="1"` to the `EFFECT_CHAIN` start tag and writes `categoryId` and `modified="1"` on the slot tag.
- It adds the settings of the type as new `PARAM` records with their native defaults. The new records go after the last record of the root, before `</EQUATOR_PRESET>`. They do not go next to the other `Effect N` records.

The setting IDs use the slot number, for example `Effect 7 Filter Cutoff`. Simple Delay, Model Delay, and Grain Delay share `Delay BPM Sync Enabled`. Simple Delay and Model Delay also share `Delay Left Length`, `Delay Right Length`, and `LR Delay Link Enabled`. Filter writes `Tone Post Mode Enabled`, which the 2.0.9 survey did not show.

A change from one type to another (`a13`, Bitcrusher to Grain Delay) writes the new type number and removes all six `Effect 1 Bitcrusher` records. It adds the settings of the new type at the end of the root. `Effect N Enabled` stays as it was. A change to Empty (`a14`) writes `0.0` to `Effect N Type` and `Effect N Enabled` and removes all settings of the old type. The slot tag gets `categoryId="0"` and keeps `modified="1"`. A new type in that slot (`a15`) adds its defaults again.

A click on the selection toggle under a card (`x01`) changes only the root `uuid`. Equator2 does not store the selected slot. A click on the body of an empty card (`b00`) opens `SELECT EFFECT TYPE`, as the type selector does.

## How the batch was made

The operator used Equator2 2.5.1 on Windows through UI Automation and pointer input. The exports start from the user preset `init MPE`. Its bytes match `../../init-mpe.equatorpreset`. `00-start` is a Save As of `init MPE` with no change. It differs from `init MPE` only in the root `uuid`.

The `a` pairs form one chain: each export starts from the export before it. The `b` pairs form a second chain from `00-start`. After each change, the operator used Save As with a new name and then moved the exports out of the My presets folder.

`structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts of each pair from the bytes. The [batch index](../README.md#structural-fixtures) explains these facts.
