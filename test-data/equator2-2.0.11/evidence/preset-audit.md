# Native preset compatibility on 2026-12-18

The [local audit](../../../CONTRIBUTING.md#local-preset-compatibility) scanned all 2,434 installed paths from the #286 worktree based on `9513329e`. It upgraded older formats in memory, checked no-edit bytes, resolved active assets, and rendered 96,000 stereo frames.

| Location or format under `%PUBLIC%\Documents\ROLI` | Files | Pass | Fail | Unsupported |
|---|---:|---:|---:|---:|
| `Equator2\Factory Library\Presets` | 1,835 | 1,478 | 357 | 0 |
| `Soundpacks` | 587 | 277 | 310 | 0 |
| **Factory and Soundpacks** | **2,422** | **1,755** | **667** | **0** |
| `Equator2\Factory Library\Preset Templates` | 12 | 12 | 0 | 0 |
| **All files** | **2,434** | **1,767** | **667** | **0** |

The audit now attempts all 675 Equator 1 paths through the #380 translation path. It passes 8 paths and reports 667 first errors. All 1,759 Equator2 2.0.x paths pass. All 2,434 paths preserve their unedited bytes and digest.

The audit used a second render with all performance controls at 0.5 only when the base render stayed silent. This second render proves macro-only playback without changing the preset or the installed files.

## Wavetable closeout

The three new measured compatibility cycles resolve the exact IDs `digital_3`, `digital_23`, and `digital_29`. Equator 1 codes `23` and `29` select the same cycles. No failure now names any of these IDs.

All 12 paths that first stopped on these missing wavetables now pass. The MPE and Standard **Alien Harmonia** paths first reached a separate asset-resolution failure in Source 4. The #286 fix resolves that asset.

The 12 original paths belong to #271 source parity. All three wavetable IDs keep their stored preset bytes. The resolver returns measured compatibility cycles in memory, so exact no-op saves remain unchanged.

## Alien Harmonia asset resolution

Both installed presets select `Synth Pad 1`, UUID `772f4792-2df7-4d59-a963-95543a199608`, in Source 4. The source is enabled and unmuted. Its base level is zero, but `Amp Envelope:0` routes to `Source 4:0` with weight `0.4777777194976807`. The source sends `0.9666666388511658` to FX 2. The asset is active, not an unused slot.

The factory copy under `Equator2\Factory Library\Samples\equator1\Synth Pad 1` has the exact UUID but an older instrument format without `Region` records. The resolver used that first copy and stopped. It did not try the three copies with the same UUID under `Soundpacks\Chillwave Drifting\Equator\Samples`, `Soundpacks\Structure\Equator\Samples`, and `Soundpacks\Vintage Electronic\Equator\Samples`. Each has seven `Region` records and readable samples.

The resolver now tries copies of the exact UUID in catalog order. It uses the first copy with a complete region map and readable samples. It never selects a different UUID or substitutes a different sound. Both installed Alien Harmonia paths pass with exact unedited bytes and 96,000 finite stereo frames.

| Alien Harmonia preset | RMS | Left peak | Right peak |
|---|---:|---:|---:|
| MPE | 0.009374994169917 | 0.037797585129738 | 0.0269322283566 |
| Standard | 0.010644208106098 | 0.042914733290672 | 0.030578393489122 |

## Reported route regressions

The audit passes the reported Trombone Ensemble Brass and Triple Suns Note On Randomise routes. It also passes the Trigger Happy route bend and the Flanger acceptance preset.

Installed regression tests cover the 132-route Approching Event Horizon preset, Vintage Oscillator Stacks, Ice Cave Pad, Complex Ambience, Myrasmic Slide, Grandiose Granulation Pad, Plan B From Outer Space, Fields of Shimmering Light, Wave Sequenced Mallets, Petrify Me, and Harmonics of Peace.
