# Amp Envelope compatibility measurements

This batch measures the Amp Envelope values that the native synth previously rejected. ROLI Studio Player 1.4.1 rendered generated copies of `init MPE`.

## BPM sync

Attack and Decay select the same 29-entry division table. The host selects an entry with the nearest `raw × 28`. A zero entry takes one native frame at a positive sample rate.

At 120 BPM, a raw Attack value of `0.5` selects `2/3` beat. A value of `0.6` selects `4/3` beat. The `0.6` render at 120 BPM matches the `0.5` render at 60 BPM byte for byte. Release keeps its tail endpoint at 60 and 120 BPM. Pluck keeps its peak frame and width at both tempos and with Sync off.

## Pluck

Pluck Off Width `0.1` takes 20.099 ms without BPM sync. The peak occurs 488 to 536 frames after note-off at 48 kHz. The range includes the 184-frame RMS window.

The peak grows from the captured level toward 1. A raw Pluck Off Level `p` gives the peak `captured + (1 - captured) × p`. The second half of the stage returns to the captured level. Release starts after the return.

The measurement grid varied Sustain from `0.1` to `0.8` and Pluck Off Level from `0` to `1`. The peak window gives the expected level within its RMS quantization.

## Installed library

The common native audit scanned 2,434 installed presets and templates. It passed 820 files, and none stopped at an Amp Envelope rule or curve. Trombotuba and the MPE Reverse Raver pass. The 90s Rave Lead reaches a missing named wavetable. The Standard Reverse Raver reaches a duplicate parameter.

## Repeat

ADR starts Release after Decay without a new note. ADADR starts a new Attack from the Decay endpoint. ADS-PR starts Pluck only after note-off and then starts Release.

## Method

`solstice-vst3-probe` loaded each generated preset, rendered at 48 kHz in 512-frame blocks, and wrote 16-bit PCM. Each render used a fixed MIDI note and pre-roll. The local run files stay outside Git.
