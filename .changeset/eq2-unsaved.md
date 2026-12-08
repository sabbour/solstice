---
"solstice": minor
---

The unsaved dialog uses the Equator2 layout. It asks "Save the current preset before this action?" and shows `Save`, `Discard`, and `Cancel`.
It opens before `NEW` and `Open` when the open preset has edits. The focus starts on `Cancel`.
`Save` writes the preset and then continues. If the write fails, the preset stays open with its edits.
`Discard` continues one time without a write. Click X, click `Cancel`, or press Escape to keep the preset open.
