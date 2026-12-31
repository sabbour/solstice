# Phase 713 design: Effects configuration

Issue: [#713](https://github.com/sabbour/solstice/issues/713). Spec: [Effects](../specs/EDITOR_UI.md#effects). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

The desktop and plug-in editors let the player change how the two effects lanes connect. Both editors use the same selector and preset edit.

## Starting point

In Equator2 2.5.1, the menu for `3 is the Analog Number` matches the four labels in [Field values](../specs/FIELD_VALUES.md). The [host proof](../../test-data/equator2-2.0.11/evidence/host-vst3.json) records the four values and the clamp at 3. [#908](https://github.com/sabbour/solstice/pull/908) covers Studio Player state restore. The [native rack tests](../../tests/synth/EffectRackTests.cpp) measure the feedback return. Paired Equator2 exports and reopen checks remain open in #713.

## Use the existing field edit

`EffectsPage` already reads the generated labels and forwards `effects.configuration` as `Effect Routing Type`. The schema generator groups that field with structural changes. Unlike a slot type change, a routing edit replaces one value and keeps every slot intact.

Remove that field from the structural exclusion and regenerate the schema and control matrix together. The normal proof check still applies. The shared editor uses the generated descriptor and the preset lock to decide whether to accept an edit.

## Verification

Exercise all four choices through the selector and both editors. Compare the saved and reopened bytes with the original except for the routing value. Check that a locked preset rejects an edit.
