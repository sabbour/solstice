# LFO 1 rate and shape

This batch shows LFO 1 with Sync off. `LFO 1 Frequency` stores `0.0` at the lower end stop and `1.0` at the upper end stop. The start value is `0.09999999403953552`.

`LFO 1 Wave Shape` stores an index. The exports give this map: Square `0.0`, Rising Sawtooth `1.0`, Falling Sawtooth `2.0`, Sine `3.0`, Triangle `4.0`, Random `5.0`, Random SH `6.0`. Sine is the start value.

## How the batch was made

The operator used Equator2 2.0.11 on Windows through UI automation. Each export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The operator loaded the start preset before each change, changed one control, and used Save As. The export files were then moved out of the user preset folder.

`confirmed.json` gives one record for each fact. Each record gives the field ID, the observed values, the UI action, the export paths with SHA-256, and the changed spans. A span gives the byte offsets of a token in the start preset and in the export. `bytesOutsideSpansMatch` is true when all other bytes are the same.

Every Save As writes a new root `uuid`. That span is in each record.

Equator2 shows no value text for a knob. The UI action records the accessibility slider value, which is equal to the raw token. The value text with a unit is not in these records.