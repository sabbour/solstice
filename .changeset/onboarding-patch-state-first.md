---
"solstice": patch
---

Onboarding reads the patch state of ROLI Studio Player before it checks if a file is in use.
A patched pair now opens the editor while ROLI Studio Player runs or a DAW has the VST3 loaded.
Solstice reports a file in use only when Patch or Recover must write it, and names the app that has it open.
The patch button now says "Patch (administrator needed)".
