# Global settings

Select `GLOBAL` in the top bar to open `GLOBAL PRESET SETTINGS`. These controls apply to the whole preset rather than a single source or filter. Press Escape to close the panel.

<div class="sol-compare">
  <figure class="sol-frame">
    <span class="sol-state">Poly</span>
    <img src="/images/global-poly.png" alt="The GLOBAL PRESET SETTINGS panel in Poly voice mode">
    <figcaption>Poly mode sets polyphony and disables mono portamento controls.</figcaption>
  </figure>
  <figure class="sol-frame">
    <span class="sol-state">Mono</span>
    <img src="/images/global-mono.png" alt="The GLOBAL PRESET SETTINGS panel in Mono voice mode with portamento controls">
    <figcaption>Mono mode activates portamento duration and time sync controls.</figcaption>
  </figure>
</div>

## Master tuning and level

- **`OCTAVE SWITCH`** (**Editable**): Shifts the pitch of the entire preset up or down in octave steps.
- **`Coarse`** (**Editable**): Shifts the entire preset in semitone steps.
- **`Fine`** (**Editable**): Tunes the entire preset in cents.
- **`Level`** (**Editable**): Sets the overall output level of the preset.

## `VOICE MODE`

`VOICE MODE` determines how notes overlap and trigger envelopes.

- **`Poly`** (**Editable**): Plays multiple notes together in chords. The poly voice count is separate from oscillator `Unison`.
- **`Mono Retrigger`** (**Editable**): Plays one note at a time and restarts all envelopes on every new key press.
- **`Mono Legato`** (**Editable**): Plays one note at a time and keeps envelopes moving smoothly across overlapping notes without restarting them.
- **Voice count** (**Read-only**): Displays the stored polyphonic voice limit.

## `PORTAMENTO DURATION` and `TIME SYNC`

Portamento slides pitch smoothly from one overlapping note to the next in `Mono Retrigger` or `Mono Legato`. This automatic pitch slide is separate from the MPE `Glide` gesture.

- **`PORTAMENTO DURATION`** (**Editable** in mono modes, **Disabled** in `Poly`): Sets how long the pitch slide takes.
- **`TIME SYNC`** (**Editable** in mono modes, **Disabled** in `Poly`): Switches portamento between free time and rhythmic beat divisions.

## `PRESET SLIDE MODE`, `FX MOD`, and `CLOCK`

| Control | What it changes | 0.1.0 access |
| --- | --- | --- |
| **`PRESET SLIDE MODE`** | `Absolute` starts modulation from your finger's landing position. `Relative` starts from a center midpoint and responds to vertical movement from there. | **Editable** |
| **`FX MOD`** | Selects which active notes drive shared effect modulation: most recent, lowest, highest, or average. | **Read-only** |
| **`CLOCK`, `TEMPO`, `TAP`** | Sets the internal timing reference for synced modulation and effects. | **Disabled** |

Do not try to set a tempo with `CLOCK`, `TEMPO`, or `TAP` in 0.1.0.

## Listen: compare mono modes and portamento

1. Start from `NEW` and confirm `VST3 Ready` in the top bar.
2. Open `GLOBAL` and switch `VOICE MODE` to `Mono Retrigger`. Play two overlapping notes and hear the envelope restart on the second note.
3. Switch `VOICE MODE` to `Mono Legato` and play the same two overlapping notes. Notice that the second note continues the envelope without a new attack.
4. Raise `PORTAMENTO DURATION` and overlap two notes wide apart to hear the pitch slide between them.
