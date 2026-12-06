# Filter 1 cutoff and type

This batch starts from `mpe-init-filter-1/02-filter-1-enabled-on.equatorpreset`. `01-repeat` is an unchanged Save As of that start preset.

`Filter 1 Cutoff` stores `0.0` at the lower end stop and `1.0` at the upper end stop. The start value is `0.591397849462366`. Two interior exports store `0.4277614653110504` and `0.7459432482719421`.

`Filter 1 Type` stores an index. The selector shows 15 tiles. The exports give this map: LP12 `0.0`, LP24 `1.0`, BP `2.0`, NOTCH `3.0`, HP12 `4.0`, HP24 `5.0`, COMB `6.0`, SV LP12 `7.0`, SV BP12 `8.0`, SV HP12 `9.0`, SV LP24 `10.0`, SV BP24 `11.0`, SV HP24 `12.0`, SATURATION `13.0`, WAVEFOLDER `14.0`. LP12 is the start value.

## How the batch was made

The operator used Equator2 2.0.11 on Windows through UI automation. Each export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The operator loaded the start preset before each change, changed one control, and used Save As. The export files were then moved out of the user preset folder.

`confirmed.json` gives one record for each fact. Each record gives the field ID, the observed values, the UI action, the export paths with SHA-256, and the changed spans. A span gives the byte offsets of a token in the start preset and in the export. `bytesOutsideSpansMatch` is true when all other bytes are the same.

Every Save As writes a new root `uuid`. That span is in each record.

Equator2 shows no value text for a knob. The UI action records the accessibility slider value, which is equal to the raw token. The value text with a unit is not in these records.