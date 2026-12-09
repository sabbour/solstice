# Modulation and expression

Modulation brings a preset to life by moving knobs automatically over time or in response to how you play.

<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace showing macros, modulation curves, MOD MATRIX, envelopes, LFOs, and the keytracking piano">
</figure>

## Source, amount, and destination

Every modulation connection has three parts: **source → amount → destination**. For example, `LFO 1` (source) moves `FILTER 1 Cut` (destination) by the depth you set (amount). The `Cut` knob itself sets the center starting value. A route curve changes how the source signal maps across that range.

- **Unipolar sources** move in one direction from zero.
- **Bipolar sources** move above and below zero.
- **Negative amounts** reverse how the source pushes the destination. A negative amount does not convert a unipolar source into a bipolar source.

## Macros 1–5

`Macro 1`, `Macro 2`, `Macro 3`, `Macro X`, and `Macro Y` can move multiple controls at once. Dragging inside the X/Y pad moves `Macro X` and `Macro Y` together. Their sound depends on how the preset maps them.

- **Macros 1–5** (**Live**): Move macros freely while playing. Moving a macro does not edit the preset file or trigger the unsaved marker.

## `MOD MATRIX` and modulation pop-up

The `MOD MATRIX` lists connections across the whole preset. Right-click or press Shift+F10 on any modulatable knob to open its modulation pop-up for that destination.

<figure class="sol-frame">
  <img src="/images/modulation-popup.png" alt="The modulation pop-up for Source 1 Pan showing LFO 1 and an amount slider">
</figure>

- **Existing route amounts** (**Editable**): Drag the amount slider in an editable preset to compare zero, positive, and negative depth.
- **Source, destination, and curve** (**Read-only**): View existing assignments in 0.1.0. Adding or deleting modulation connections is unavailable in 0.1.0.

## Modulation sources in the lower workspace

| Section | What it changes | 0.1.0 access |
| --- | --- | --- |
| **`AMP ENV`, `ENV 2`–`5`** | `Attack` rises, `Decay` falls to `Sustain`, `Sustain` holds while a key is pressed, and `Release` fades after note-off. Slopes bend each stage without changing its time, and `Level` scales the full envelope. `ADS-R` holds at sustain, `ADR` skips sustain, `ADADR` loops attack and decay, and `ADS-PR` adds a pluck stage with `Pluck Width` and `Pluck Off Level`. | Supported times, levels, slopes, mode, and sync are **Editable**. |
| **`LFO 1`–`5`** | `Sine` and `Triangle` sweep smoothly, `Square` jumps between two levels, and `Rising`/`Falling Saw` ramp and reset. `Random` wanders, while `Random SH` holds each stepped value until the next cycle. `Freq` sets speed, `SYNC` locks to note divisions, `TRIGGER` restarts per note, `Fade` delays full depth, and `Level` scales output. | Supported shape, rate, sync, trigger, polarity, fade, and level are **Editable**. |
| **`MATH 1`–`4`** | Combines or transforms two modulation signals: `Add` sums them, `Multiply` scales one by the other, `Quantise` creates steps, `Max`/`Min Threshold` sets limits, `Lag` smooths fast jumps, and `Rate Of Change` tracks movement speed. | Supported mode, inputs, `Scale Factor`, and `Lag Amount` are **Editable**. `Quantise Resolution` is **Read-only**. |
| **`RANDOM`** | `Random 1`–`4` pick one fresh random value on each new note. `FLIP FLOP` alternates between two values per note, unlike `Random SH` which steps at the LFO rate. | `Random` polarity is **Editable**. `FLIP FLOP` polarity is **Read-only**. |
| **`MULTI-MOD 1`–`2`** | Plays a stored curve as a one-shot envelope, a sustain-hold shape, or a looping rhythm, including `Manual` and `Node Step Seq` modes. `Sync`, `Trigger`, `Release`, `Frequency`, `Level`, and polarity control playback. | Supported scalar settings, `Sustain`, and `Loop End` are **Editable**. `Loop Start` is **Read-only**. The curve graph is not a free-form node editor. |

## Play the five MPE gestures

Each MPE note uses its own MIDI channel so your gestures shape individual notes inside a chord. The preset determines which sound parameters respond to each gesture.

| Gesture | What you do | Sound example |
| --- | --- | --- |
| **Strike** | Hit the key to send note-on velocity. | Harder strikes brighten the attack. |
| **Glide** | Slide left or right on the key to send per-note pitch bend. | Bend one note inside a held chord. |
| **Slide** | Move up or down on the key to send CC 74. | Sweep through a wavetable or open a filter. |
| **Press** | Vary finger pressure while holding the note. | Swell loudness or add vibrato. |
| **Lift** | Release the key to send note-off velocity. | Change the release brightness or tail. |

On the on-screen keytracking piano, mouse clicks send a fixed Strike velocity, Press increases while you hold the mouse button, and pointer speed on release sets Lift. Press Space to play a focused key. Presets in **Standard** mode use global Velocity, Pitch Bend, Mod Wheel, Pressure, and Note Off instead of per-note MPE channels.

Expression curves map each gesture input to modulation output. The `KEYTRACKING` curve instead maps **note pitch** to modulation, such as making high notes brighter. This curve is separate from the filter `Key` knob and the source pitch-keytracking toggle. Expression curves and `KEYTRACKING` are **Read-only** in 0.1.0, and the piano plays on read-only presets too.

## Listen: adjust modulation depth and play 5D gestures

1. Start from `NEW` and confirm `VST3 Ready` in the top bar.
2. Open the modulation pop-up on a connected destination with Right-click or Shift+F10, or move `Macro 1` **Live** on a preset with macro mappings.
3. Compare a zero modulation amount with small positive and negative amounts while playing the same note.
4. Click and drag across a key on the keytracking piano to test Strike, Glide, Slide, Press, and Lift on one note.
