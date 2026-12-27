# Native preset compatibility

## Full audit on 2026-12-26

The native audit of the #380 closing pull request scanned all 2,434 installed paths on top of `080cbf39`. All 2,434 paths pass, and all keep their unedited bytes and digest. Against the audit of 2026-12-24, 8 paths change from fail to pass, and no path changes from pass to fail. All 675 Equator 1 paths pass: 360 in the Factory Library and 315 in Soundpacks.

| Equator 1 version | Files | Pass | Fail |
|---|---:|---:|---:|
| `1.9.0` | 206 | 206 | 0 |
| `1.9.1` | 2 | 2 | 0 |
| `1.9.3` | 136 | 136 | 0 |
| `1.9.4` | 106 | 106 | 0 |
| `1.9.6` | 68 | 68 | 0 |
| `1.9.7` | 48 | 48 | 0 |
| `1.10.2` | 2 | 2 | 0 |
| `1.11.0` | 11 | 11 | 0 |
| `1.12.1` | 96 | 96 | 0 |
| **All** | **675** | **675** | **0** |

The 8 paths that changed are these:

| Preset | Copies | Change |
|---|---:|---|
| Hammond Jazz 1 | 1 | Solstice finds the instrument by its file name, as Studio Player does, because no installed file has its UUID. |
| Elf Chimes, Happy Bass, Happy EP, Happy Vox | 1 each | Solstice reads the Soundpack `.sfz` instrument and its FLAC samples. |
| Angelic Choir | 1 | A plain note now plays in Solstice and in Studio Player. |
| Crickets FX | 2 | A plain note is silent in both engines. With Press and Slide at 64, it plays in both engines. |

A plain note plays in 2,432 paths. The two Crickets FX paths play with Press and Slide. The smallest peak of all 2,434 renders is 0.00068, above one 16-bit step.

## Equator 1 audit on 2026-12-19

The current-main native audit scanned all 2,434 installed paths at `10579cb0972133fe58366ea0d1a6723fa9b6aefe`. The 675-path Equator 1 manifest has SHA-256 `dabc292f3031e9f6733c3bdb4fff8e9e83e2dfd685955a9e34f169fa5a82cc1c`.

The Equator 1 subset passes 217 paths and fails 458 paths. The 1,759 Equator2 paths still pass. The full audit passes 1,976 paths and fails 458 paths.

| Equator 1 version | Files | Pass | Fail | Unsupported |
|---|---:|---:|---:|---:|
| `1.9.0` | 206 | 56 | 150 | 0 |
| `1.9.1` | 2 | 0 | 2 | 0 |
| `1.9.3` | 136 | 48 | 88 | 0 |
| `1.9.4` | 106 | 54 | 52 | 0 |
| `1.9.6` | 68 | 16 | 52 | 0 |
| `1.9.7` | 48 | 12 | 36 | 0 |
| `1.10.2` | 2 | 0 | 2 | 0 |
| `1.11.0` | 11 | 4 | 7 | 0 |
| `1.12.1` | 96 | 27 | 69 | 0 |
| **All** | **675** | **217** | **458** | **0** |

The first-error report ranks the remaining paths as follows:

| First error | Paths |
|---|---:|
| Live Macro route to `FM Depth A:0` | 107 |
| Live Macro route to `FM Depth B:0` | 79 |
| Keytracking-to-filter modulation | 49 |
| Missing named wavetable | 46 |
| Keytracking-to-oscillator-level modulation | 33 |
| Invalid expression-curve coordinate | 24 |

The next isolated candidate is **8-Bit Octaves**, format `1.9.3`, route 79, `Macro:2` to `FM Depth A:0`. This path is the first instance in the largest first-error group.

The 2026-12-18 evidence records eight Equator 1 passes as an aggregate count. Its per-path report is not in the repository or this local audit tree. The eight identities cannot be recovered from the retained evidence.

## Baseline on 2026-12-18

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
