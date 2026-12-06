# Product

<!-- impeccable:product-schema 1 -->

## Platform

windows

## Stack

JUCE 8 / C++ (Windows desktop application)

## Users

Sound designers and ROLI Studio Player 1.4.1 users on Windows who want to build, edit, and install custom Equator2 presets and Soundpacks without needing a separate workflow to package manifests.

## Product Purpose

Solstice is a Windows desktop Equator2 preset editor and Soundpack installer. It starts new presets from a generic blank Equator2 export, exposes native synth controls, auditions edits through the hosted `ROLI Studio Player.vst3` engine on control release, packages valid Soundpacks into Public Documents, and integrates the hash-guarded ROLI Studio Player 1.4.1 patch as a separate explicit action.

## Positioning

Combines Equator2's synthesis workflow (sources, filters, routing, effects, 5D MPE curves, envelopes, LFOs, and global settings) with hosted `ROLI Studio Player.vst3` auditioning, Soundpack packaging, backup-safe replacement, and 1.4.1 EXE/VST3 unlocking in one desktop tool.

## Operating Context

- Users create or edit `.equatorpreset` files in Solstice and audition sound through the hosted `ROLI Studio Player.vst3` plugin (updating Macros live and reloading full preset state on control release).
- Soundpacks are staged and installed into `%PUBLIC%\Documents\ROLI\Soundpacks\<Pack Name>\` with a `<Pack Name>.manifest` and relative preset paths.
- ROLI Studio Player 1.4.1 (`.exe` and `.vst3`) is patched by Solstice's native C++ setup helper only on explicit user confirmation. `Patch-RoliStudioPlayer.ps1` stays as a manual fallback and reference implementation.

## Capabilities and Constraints

- **V1 Sources:** Built-in Wavetable and Noise sources only; Sampler, Granular, and external audio assets are deferred.
- **Starting State:** New presets start from a bundled generic blank Equator2 preset export and preserve unknown native document structure.
- **Collision Handling:** Ask before replacing an existing installed Soundpack; back up the prior pack and restore on failure.
- **Audition:** Host patched `ROLI Studio Player.vst3` via JUCE `VST3PluginFormat`, reloading preset state on control release; no standalone DSP engine.
- **License:** MIT for Solstice code; binary releases link JUCE under the AGPLv3 and provide the complete corresponding source. No copied GRAB code, art, or proprietary ROLI assets.

## Brand Commitments

- **Visual Reference:** GRAB's near-black FabFilter-inspired studio bento layout (recessed graph display, flat tone-stepped tiles, four-tier ink ladder, and five 5D dimension hues: Strike `#f0302f`, Glide `#ff9a1f`, Slide `#a8dc3c`, Press `#27cbdd`, Lift `#7b6dff`).
- **Functional Reference:** Solstice replicates Equator2's layout and behavior with high fidelity. It uses its own look from [DESIGN.md](DESIGN.md).

## Evidence on Hand

- `Patch-RoliStudioPlayer.ps1` and `README.md` in the repository root.
- Live screenshots of Equator2 (`Synth`, `Routing`, `Effects`, `Global Preset Settings`) captured via Computer Use.
- Local `.equatorpreset` and installed Soundpack `.manifest` examples on disk.

## Product Principles

- **Operate first:** Scanability, clear parameter values/units, and keyboard focus outrank decorative chrome.
- **Preserve native truth:** Never drop unknown preset XML/nodes or bypass hash/backup safeguards.
- **Explicit boundaries:** Keep Soundpack installation and Studio Player binary patching as separate, user-confirmed actions.
