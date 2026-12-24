---
"solstice": patch
---

The Amp Envelope Pluck now falls back to the note-off level in its second half. Before, it fell at once to the note-off level at its peak and rose again. A Pluck with an Amp Envelope output route, and the Release and Pluck of Envelope 2 to 5, now start about two 109-frame ticks after note-off and last whole ticks, as in Equator2.
