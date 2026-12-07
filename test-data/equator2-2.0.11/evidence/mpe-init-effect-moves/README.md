# Effect moves, swaps, and routes

This batch shows what Equator2 writes when the user drags an effect to an empty slot and to an occupied slot in the other lane. It also shows a route add and a route remove. The moved effects have changed settings, different power states, and routes that point to them.

## What the exports show

The chain sets up two routed effects first:

| Pair | Change |
| --- | --- |
| `m01` | Bitcrusher in slot 1 |
| `m02` | Bitcrusher Drive to `0.5` |
| `m03` | Chorus in slot 2 |
| `m04` | Chorus Depth to `0.7` |
| `m05` | Chorus power off |
| `m06` | Phaser in slot 7 |
| `m07` | Route add: `LFO 1` to the slot 1 Drive |
| `m08` | Route add: `LFO 2` to the slot 2 Depth |
| `m09` | Chorus power off again |
| `m10` | Move: slot 1 to the empty slot 3 |
| `m11` | Chorus on and Phaser off |
| `m12` | Swap: slot 2 and slot 7 |
| `m13` | Route remove: `LFO 1` to the slot 3 Drive |

### Routes

A route to an effect setting uses the slot and a setting index as its destination, for example `dest="Effect 1:0"` for Bitcrusher Drive and `dest="Effect 2:13"` for Chorus Depth. It does not use the `PARAM` ID.

A new route from the modulation pop-up has `weight="1.0"` and two curve nodes, `(0, 0)` and `(1, 1)`, each with `coef="0.0"`. The pop-up shows this amount as `100`. Equator2 does not add the new connection at the end of `MODMATRIX`. In `m07` and `m08`, the new connection goes after the `Source N` destinations and before the `Output Mixer Gain` destinations. After the move in `m10`, the connection to slot 3 goes after the connection to slot 2. In each export, the connections are in destination order: `Amp Envelope`, `Source 1` to `Source 6`, the effect slots in slot order, and `Output Mixer Gain`. The batch does not show where other destinations go.

`DELETE` in the pop-up (`m13`) removes the whole `CONNECTION` block. The other connections keep their bytes and their order.

In `m08`, the right-click on a knob of the powered-off Chorus also turned Chorus on. `m09` turns it off again.

### Move to an empty slot

In `m10`, the drop on the empty slot 3 moves the effect:

- `Effect 1 Type` and `Effect 1 Enabled` become `0.0`. `Effect 3 Type` becomes `1.0` and `Effect 3 Enabled` becomes `1.0`.
- The slot 1 tag goes back to `categoryId="0" modified="0"`. The slot 3 tag gets `categoryId="1" modified="1"`.
- The `Effect 1 Bitcrusher` records go away. The same settings, with the same values, come back as `Effect 3 Bitcrusher` records at the end of the root.
- The route changes its destination from `Effect 1:0` to `Effect 3:0` and keeps its weight and curve. It moves after the route to `Effect 2:13`.

### Drop on an occupied slot

A press on the body of a powered-off card turns the effect on and does not start a drag. Thus `m11` turns Chorus on before the drag and turns Phaser off. Then the moving effect is on and the destination effect is off.

In `m12`, the drop of slot 2 (Chorus) on slot 7 (Phaser) swaps the two effects.

- The type numbers, the power states, and the slot tags trade places. Slot 2 has Phaser and is off. Slot 7 has Chorus and is on.
- Equator2 removes the settings of both slots. It adds them again at the end of the root, slot 2 first and then slot 7, with the new slot numbers and the same values.
- The route to the Chorus Depth changes from `Effect 2:13` to `Effect 7:13`.

## How the batch was made

The chain starts from `../mpe-init-effect-types/x01-select-slot3.equatorpreset`, which has the same state as `init MPE`. The operator used Equator2 2.5.1 through UI Automation and pointer input. A move is a pointer drag from the card body to the destination card. The value changes in `m02` and `m04` used the UI Automation range value of the knob.

`structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
