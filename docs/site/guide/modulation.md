# Modulation and expression

Open a filter as you move your finger up a key. Add vibrato as you press harder. A modulation route connects a gesture or a changing signal to a control.

<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace with macros, modulation curves, MOD MATRIX, envelopes, LFOs, and the keytracking piano">
</figure>

## Make an MPE lead open up under your fingers

Start with a lead preset that already maps `Slide` to `Filter 1 Cut` and `Press` to vibrato depth. For example, Press controls the `Level` of an LFO that already modulates pitch. The blank `init MPE` preset lacks these routes.

1. Open an MPE lead. Look for both assignments in `MOD MATRIX`. If either route is absent, audition another preset.
2. Make a copy with `SAVE AS`. Wait for `VST3 Ready`.
3. On `SYNTH`, make sure that `FILTER 1` is on and uses a low-pass type. Set its `Cut` near `700 Hz`.
4. In `MOD MATRIX`, set the amount of the existing `Slide` route to `Cut` near `+25%`.
5. If the vibrato uses an LFO, set its `Freq` near `5 Hz` with `SYNC` off.
6. Set the amount of the existing `Press` route to vibrato near `+15%`.
7. Hold a note on an MPE controller. Move your finger up the key to hear the filter open.
8. Return your finger to its starting position. Press harder without sliding. Listen for a small pitch wobble.
9. Save the lead with `SAVE AS`.

`Cut` sets the base value. A positive Slide amount raises it as the gesture increases. If the sound starts too bright, lower `Cut` first. If the sweep goes too far, reduce the route amount. If vibrato is already strong under light pressure, lower the base vibrato depth before you increase the Press amount.

## Compare one modulation route at a time

A route has a source, a destination, and an amount. The knob sets the base value. The amount sets how far the source moves that value. The stored curve shapes the response.

<figure class="sol-frame">
  <img src="/images/modulation-popup.png" alt="The Source 1 Pan modulation pop-up with an LFO 1 amount slider">
</figure>

1. In an editable preset, find an existing route in `MOD MATRIX`.
2. To see the routes for one knob, right-click it or press Shift+F10 with the knob focused.
3. Play the same note with the route amount at zero, a small positive value, and a small negative value.

A unipolar source moves from zero in one direction. A bipolar source moves on both sides of zero. A negative amount reverses the source's effect on the destination.

Route amounts are **Editable** in `MOD MATRIX` and the pop-up. Route sources, destinations, and curves are **Read-only**. Solstice 0.1.0 does not add or delete routes.

## Pick a source that moves the way you want

- **Shape one note:** Use `AMP ENV` or an existing `ENV 2`–`5` route. `Attack` sets rise time. `Decay` sets the time to reach `Sustain`. `Release` sets the fade after note-off. The supported time, level, slope, mode, and sync controls are **Editable**.
- **Repeat a movement:** Use an existing `LFO 1`–`5` route. `Sine` gives a smooth pulse. `Square` jumps between two values. `Random SH` holds a new value each cycle. The supported shape, `Freq`, `SYNC`, trigger, polarity, fade, and level controls are **Editable**.
- **Combine movements:** Use an existing `MATH` route. `Add` sums two signals. `Multiply` scales one with the other. Supported mode, inputs, `Scale Factor`, and `Lag Amount` are **Editable**. `Quantise Resolution` is **Read-only**.
- **Vary each note:** `RANDOM` chooses a fresh value per note. `FLIP FLOP` alternates between two values. Random polarity is **Editable**, and `FLIP FLOP` polarity is **Read-only**.
- **Play a stored shape:** `MULTI-MOD` uses a curve as an envelope or rhythm. Supported playback settings, `Sustain`, and `Loop End` are **Editable**. `Loop Start` and curve nodes are **Read-only**.
- **Move several controls by hand:** Move `Macro 1` to `Macro 3` or drag the X/Y pad for `Macro X` and `Macro Y`. Macros are **Live** and leave the preset file unchanged.

## Play each gesture on its own

MPE sends gestures per note. In a chord, a held note can stay dark while Slide opens the filter on another note.

- **Strike:** Play harder or softer to change note-on velocity.
- **Glide:** Move left or right on a held key to bend its pitch.
- **Slide:** Move up or down on a held key to send CC 74.
- **Press:** Change finger pressure on a held note.
- **Lift:** Release the key at different speeds to change note-off velocity.

On the [Keytracking piano](/guide/play-and-audition), a mouse click sends a fixed Strike. Press increases as you hold the mouse button. Pointer speed at release sets Lift. Press Space to play a focused key.

Standard presets use Velocity, Pitch Bend, Mod Wheel, Pressure, and Note Off instead of per-note MPE input. Expression curves and `KEYTRACKING` curves are **Read-only**. `KEYTRACKING` uses note pitch, not finger position.
