# Source 1 scalars

This batch shows Source 1, a Wavetable source. `Source 1 Enabled` stores `1.0` when on and `0.0` when off.

`Source 1 Level` stores `0.0` to `1.0`. `Source 1 Coarse`, `Source 1 Fine`, and `Source 1 Pan` store `-1.0` to `1.0` with `0.0` at the center. The Coarse interior values `0.1875` and `-0.6458333134651184` are multiples of 1/48.

The Source 1 type change to Noise is not in this batch. The type selector menu is not reachable through automation. See the user checklist.

## How the batch was made

The operator used Equator2 2.0.11 on Windows through UI automation. Each export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The operator loaded the start preset before each change, changed one control, and used Save As. The export files were then moved out of the user preset folder.

`confirmed.json` gives one record for each fact. Each record gives the field ID, the observed values, the UI action, the export paths with SHA-256, and the changed spans. A span gives the byte offsets of a token in the start preset and in the export. `bytesOutsideSpansMatch` is true when all other bytes are the same.

Every Save As writes a new root `uuid`. That span is in each record.

Equator2 shows no value text for a knob. The UI action records the accessibility slider value, which is equal to the raw token. The value text with a unit is not in these records.