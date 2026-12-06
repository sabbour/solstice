# Filter 1 enable

This batch shows the Filter 1 power button. In `init MPE`, `Filter 1 Enabled` is `0.0`. After one click, the export stores `1.0`. This export is also the start preset for the `mpe-filter-1-on` batch.

## How the batch was made

The operator used Equator2 2.0.11 on Windows through UI automation. Each export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The operator loaded the start preset before each change, changed one control, and used Save As. The export files were then moved out of the user preset folder.

`confirmed.json` gives one record for each fact. Each record gives the field ID, the observed values, the UI action, the export paths with SHA-256, and the changed spans. A span gives the byte offsets of a token in the start preset and in the export. `bytesOutsideSpansMatch` is true when all other bytes are the same.

Every Save As writes a new root `uuid`. That span is in each record.

Equator2 shows no value text for a knob. The UI action records the accessibility slider value, which is equal to the raw token. The value text with a unit is not in these records.