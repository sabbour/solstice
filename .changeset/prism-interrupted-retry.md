---
"solstice": minor
---

Retry a PRISM clip separation that stopped when Solstice closed. **Retry** on the **Interrupted** row in the JOBS tray separates the same clip again without a new mark. Solstice first checks that the source audio, the clip, and the separation model did not change, and the tray gives the reason if one changed. If the clip already has its six stems, Solstice uses them without the model. Only one Solstice process can retry the same separation. Retry keeps the open source, clip, stem, and preset as they are.
