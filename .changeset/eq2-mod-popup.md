---
"solstice": minor
---

Right-click a modulation target knob, or press Shift+F10 on it, to open the modulation pop-up on the Equator2 layout.
The pop-up shows each connection to the knob with its source, destination, amount, and `DELETE`, and an empty row to add a connection.
The pop-up shows each connection to a source, filter, effect, envelope, LFO, Math, Multi-mod, or mixer knob. It uses the Equator2 amount scale: Coarse, Fine, Pan, Symmetry, Comb Mix, Comb Feedback, EQ Gain, and Utility Pan show half the stored weight.
An amount change writes the connection weight to the preset with the same scale.
The source selectors, `ADD NEW CONNECTION`, and `DELETE` are disabled until #108 adds route add, change, and delete. Their tooltip gives the reason.
Click X or press Escape to close the pop-up. The focus goes back to the knob.
