# Native preset compatibility on 2026-12-18

The [local audit](../../../CONTRIBUTING.md#local-preset-compatibility) scanned all 2,434 installed paths from the closeout worktree based on `f252a1cf`. It upgraded older formats in memory, checked no-edit bytes, resolved active assets, and rendered 96,000 stereo frames.

| Location or format under `%PUBLIC%\Documents\ROLI` | Files | Pass | Fail | Unsupported |
|---|---:|---:|---:|---:|
| `Equator2\Factory Library\Presets` | 1,835 | 1,476 | 359 | 0 |
| `Soundpacks` | 587 | 277 | 310 | 0 |
| **Factory and Soundpacks** | **2,422** | **1,753** | **669** | **0** |
| `Equator2\Factory Library\Preset Templates` | 12 | 12 | 0 | 0 |
| **All files** | **2,434** | **1,765** | **669** | **0** |

The audit now attempts all 675 Equator 1 paths through the #380 translation path. It passes 8 paths and reports 667 first errors. The 1,759 Equator2 2.0.x paths contain 1,757 passes and 2 failures.

The audit used a second render with all performance controls at 0.5 only when the base render stayed silent. This second render proves macro-only playback without changing the preset or the installed files.

## Wavetable closeout

The three new measured compatibility cycles resolve the exact IDs `digital_3`, `digital_23`, and `digital_29`. Equator 1 codes `23` and `29` select the same cycles. No failure now names any of these IDs.

Ten of the 12 paths that first stopped on these missing wavetables now pass. The MPE and Standard **Alien Harmonia** paths reach a deeper, separate missing sample asset: `772f4792-2df7-4d59-a963-95543a199608` in Source 4.

The 12 original paths belong to #271 source parity. All three wavetable IDs keep their stored preset bytes. The resolver returns measured compatibility cycles in memory, so exact no-op saves remain unchanged.

## Remaining Equator2 failures

| Cause | Paths | Example |
|---|---:|---|
| Missing sample asset | 2 | `772f4792-2df7-4d59-a963-95543a199608` in Alien Harmonia MPE and Standard |

The two failures need the missing local sample asset or a separate asset-resolution fix. They are not wavetable-resolution failures.

## Reported route regressions

The audit passes the reported Trombone Ensemble Brass and Triple Suns Note On Randomise routes. It also passes the Trigger Happy route bend and the Flanger acceptance preset.

Installed regression tests cover the 132-route Approching Event Horizon preset, Vintage Oscillator Stacks, Ice Cave Pad, Complex Ambience, Myrasmic Slide, Grandiose Granulation Pad, Plan B From Outer Space, Fields of Shimmering Light, Wave Sequenced Mallets, Petrify Me, and Harmonics of Peace.
