# Keytracking point edits

This batch shows an added point and a moved point on a Keytracking curve.

## What the exports show

The KEYTRACKING panel shows `KEYTRACKING1`. In `init MPE`, this curve has two points, `(0, 0)` and `(1, 1)`, and mode `0`.

`k01` adds one `NODE` between the two end points. Equator2 writes `pitch="0.460317462682724" amount="0.4745762646198273"`. The new record goes between the two end records, in pitch order. Nothing else changes except the root `uuid`.

`k02` drags the new point. Equator2 replaces the `pitch` and `amount` tokens of the same record with `0.4976657330989838` and `0.7288135886192322`. The record keeps its position.

A double-click on the curve adds a point only when the panel is active. The operator first clicked the KEYTRACKING title to make it active. That click changes no bytes.

## How the batch was made

The chain starts from `../mpe-init-sources/s02-source1-noise-to-wavetable.equatorpreset`. The operator used Equator2 2.5.1 through pointer input. `structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
