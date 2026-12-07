# Routes to settings that go away

This batch shows what Equator2 does with a route when the setting that the route points to goes away. A change of the effect type, a change to Empty, and a switch of the source type each remove the settings of the old type. The routes to those settings stay in the file.

## What the exports show

`r01` is the start of the chain. It has Chorus in slot 1 and slot 2. A route from `LFO 1` goes to the Depth of each Chorus: `dest="Effect 1:13"` and `dest="Effect 2:13"`.

`r02` changes slot 1 from Chorus to Bitcrusher. Equator2 removes the four `Effect 1 Chorus` settings and adds the six `Effect 1 Bitcrusher` settings at the end of the root. The route to `Effect 1:13` keeps its bytes and its position. Equator2 does not remove the route and does not move it to a Bitcrusher setting. Bitcrusher has no setting with index 13, so the route points to nothing.

`r03` changes slot 2 from Chorus to Empty. Equator2 sets `Effect 2 Type` and `Effect 2 Enabled` to `0.0`, sets the slot tag to `categoryId="0"`, and removes the four `Effect 2 Chorus` settings. The route to `Effect 2:13` keeps its bytes and its position.

`r04` adds a route from `LFO 1` to WT Pos on Source 1. The destination is `Source 1:4`. The pop-up title calls this setting `Wavetable Offset`. The `PARAM` record is `Source 1 Wavetable Position`. Equator2 puts the new connection after the route to `Source 1:1` and before the route to `Source 2:1`. Thus the connections stay in destination order.

`r05` switches Source 1 from Wavetable to Noise. Equator2 removes the 13 Wavetable settings of Source 1 and adds the three Noise settings, as in `../mpe-init-sources/s01-source1-wavetable-to-noise.equatorpreset`. The route to `Source 1:4` keeps its bytes and its position. Noise has no Wavetable Position, so this route also points to nothing.

In the three type change pairs, the `MODMATRIX` block has the same bytes before and after the change. Equator2 keeps a route to a setting that went away. It does not remove it, and it does not map it to a setting of the new type.

## How the batch was made

The chain starts from `init MPE`. On EFFECTS, the operator set slot 1 and slot 2 to CHORUS. For each slot, the operator right-clicked Depth in the inspector, chose LFO > LFO 1 in the modulation pop-up, and clicked ADD NEW CONNECTION. Then the operator saved `r01` with Save As. Each later export is one gesture and one Save As.

The operator used Equator2 2.5.1 through UI Automation and pointer input. `structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
