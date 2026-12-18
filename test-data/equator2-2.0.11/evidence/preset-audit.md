# Native preset compatibility on 2026-12-17

The [local audit](../../../CONTRIBUTING.md#local-preset-compatibility) scanned all 2,434 installed paths from the worktree based on `cfc57620`. It upgraded older formats in memory, checked no-edit bytes, resolved active assets, and rendered 96,000 stereo frames.

| Location under `%PUBLIC%\Documents\ROLI` | Files | Pass | Fail | Unsupported |
|---|---:|---:|---:|---:|
| `Equator2\Factory Library\Presets` | 1,835 | 1,463 | 12 | 360 |
| `Soundpacks` | 587 | 272 | 0 | 315 |
| **Factory and Soundpacks** | **2,422** | **1,735** | **12** | **675** |
| `Equator2\Factory Library\Preset Templates` | 12 | 12 | 0 | 0 |
| **All files** | **2,434** | **1,747** | **12** | **675** |

The audit counts each installed path once. All 675 unsupported files use 1.x formats. The 1,759 supported 2.0.x paths contain 1,747 passes and 12 failures.

The audit used a second render with all performance controls at 0.5 only when the base render stayed silent. This second render proves macro-only playback without changing the preset or the installed files.

## Change from the first convergence audit

The first convergence audit reported 1,410 passes, 349 failures, and 675 unsupported paths. The 346 #274 and #286 first failures went to zero. These first failures covered 42 route-limit cases, 221 modulation-setting cases, 77 live-route cases, and 6 silent source-level cases.

The current audit also reached and cleared deeper modulation blockers. These blockers covered inherited modulator cycles, Pulse Width, source filters, Chorus, Compressor, Big Reverb damping, and macro-only output. The final count improved by 337 paths.

## Remaining blocker

| Cause | Paths | Examples |
|---|---:|---|
| Missing named wavetable asset | 12 | `digital_3`, `digital_23`, and `digital_29` in Alien Harmonia, Astral Reed, Astral Orchestra w Bells, Deep Horn Pad, Deep Pad Chopra, and Glassy Pad Orchestra |

The 12 remaining paths all belong to #271 source parity. They are six MPE and Standard pairs in format 2.0.9. No modulation route, effect route, setting, render, or byte-preservation failure remains.

## Reported route regressions

The audit passes the reported Trombone Ensemble Brass and Triple Suns Note On Randomise routes. It also passes the Trigger Happy route bend and the Flanger acceptance preset.

Installed regression tests cover the 132-route Approching Event Horizon preset, Vintage Oscillator Stacks, Ice Cave Pad, Complex Ambience, Myrasmic Slide, Grandiose Granulation Pad, Plan B From Outer Space, Fields of Shimmering Light, Wave Sequenced Mallets, Petrify Me, and Harmonics of Peace.
