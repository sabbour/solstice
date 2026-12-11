---
"solstice": patch
---

A loaded preset now shows its own values in each editor control. No waveform preview or macro name from the layout sample stays after a load. The macro knobs show the macro names that the preset stores. A factory preset in format 2.0.11 is editable. `Save` replaces the factory file, and `Save As` keeps the original and saves a copy in My presets.

The editor pages are closer to Equator2. On `SYNTH`, each source header is one line, and the source view shows the live output as a waveform or a spectrum. On `SYNTH` and `ROUTING`, a powered-off source row is dimmed except for its power switch, and the `SERIAL` configuration dims the `Filter 2` sends. `EFFECTS` shows numbered slots, `EMPTY` slots, and the slot arrows.

Right-click an envelope, LFO, Multi-mod, or Math tab, or press Shift+F10 on it, to show all routes from that source. You can change the destination, the amount, and the transfer function nodes of each route, add a route, and delete a route. With an active source, a drag on the outer ring of a knob now adds a route to that knob or changes its amount.
