# Amp Envelope times and sustain

This batch shows the Amp Envelope A, D, S, and R knobs in ADS-R mode with Sync off. All four fields store `0.0` at the lower end stop and `1.0` at the upper end stop. `Amp Envelope Attack` starts at `0.0`, so the start preset supplies the lower end stop.

A change to Attack also writes a new `Amp Envelope Decay` token. The new token is near the old value, for example `0.3064283728599548` becomes `0.3064285814762115`. A writer for Attack must keep the Decay bytes or accept this change.

## How the batch was made

The operator used Equator2 2.0.11 on Windows through UI automation. Each export starts from the user preset `init MPE`. Its bytes match `test-data/equator2-2.0.11/init-mpe.equatorpreset`. The operator loaded the start preset before each change, changed one control, and used Save As. The export files were then moved out of the user preset folder.

`confirmed.json` gives one record for each fact. Each record gives the field ID, the observed values, the UI action, the export paths with SHA-256, and the changed spans. A span gives the byte offsets of a token in the start preset and in the export. `bytesOutsideSpansMatch` is true when all other bytes are the same.

Every Save As writes a new root `uuid`. That span is in each record.

Equator2 shows no value text for a knob. The UI action records the accessibility slider value, which is equal to the raw token. The value text with a unit is not in these records.