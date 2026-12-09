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

A unipolar source moves from zero in one direction. A bipolar source moves on both sides of zero. A negative amount reverses the effect of the source on the destination.

Route amounts are **Editable** in `MOD MATRIX` and the pop-up. Route sources, destinations, and curves are **Read-only**. Solstice 0.1.0 does not add or delete routes.

## Pick a source that moves the way you want

- **Shape one note:** Use `AMP ENV` or an existing `ENV 2`–`5` route. `Attack` sets rise time. `Decay` sets the time to reach `Sustain`. `Release` sets the fade after note-off. The supported time, level, slope, mode, and sync controls are **Editable**.
- **Repeat a movement:** Use an existing `LFO 1`–`5` route. `Sine` gives a smooth pulse. `Square` jumps between two values. `Random SH` holds a new value each cycle. The supported shape, `Freq`, `SYNC`, trigger, polarity, fade, and level controls are **Editable**.
- **Combine movements:** Use an existing `MATH` route. `Add` sums two signals. `Multiply` scales one with the other. Supported mode, inputs, `Scale Factor`, and `Lag Amount` are **Editable**. `Quantise Resolution` is **Read-only**.
- **Vary each note:** `RANDOM` chooses a fresh value per note. `FLIP FLOP` alternates between two values. Random polarity is **Editable**, and `FLIP FLOP` polarity is **Read-only**.
- **Play a stored shape:** `MULTI-MOD` uses a curve as an envelope or rhythm. Supported playback settings, `Sustain`, and `Loop End` are **Editable**. `Loop Start` and curve nodes are **Read-only**.
- **Move several controls by hand:** Move `Macro 1` to `Macro 3` or drag the X/Y pad for `Macro X` and `Macro Y`. Macros are **Live** and leave the preset file unchanged.

## Add modulation to a base value

The route curve maps the source value to a response value. The amount scales that response. A flat part of the curve gives the same response across several input values. A steep part gives a large change for a small movement.

At a destination, the route contributions add to the base value. In normalized units, a linear unipolar source from 0 to 1 with an amount of +0.2 adds 0 to 0.2. A bipolar source from −1 to +1 at the same amount adds −0.2 to +0.2. A negative amount flips the sign of each contribution. A bipolar signal still moves on both sides of zero.

If two routes add +0.2 and −0.1 at the same instant, their net contribution is +0.1. At a control limit, more modulation in the same direction stops changing the result. A route amount is separate from the units on the knob. For a cutoff knob, a route amount of `25%` does not add a fixed number of hertz.

## Envelope stages and curves

An envelope moves through stages after note-on and note-off. In `ADS-R`, `Attack` rises to the peak. `Decay` moves from the peak to the `Sustain` level. `Sustain` holds a level, not a duration. Note-off starts `Release` from the current level, even if the envelope is still in attack or decay. `Level` scales the envelope output.

The slope controls bend each timed stage. At zero slope, a stage moves in a straight line. Negative `Attack` or `Decay` slope places the curve below that line. Positive slope places it above the line. With the same attack time, a positive slope gives more level early in the note.

The envelope mode changes the sequence. `ADR` goes straight from decay to release. `ADADR` repeats attack and decay while the note stays on. In `ADS-PR`, note-off adds a pluck accent between sustain and release. Pluck Off Level sets the accent level. Pluck Off Width sets its duration.

Envelope sync relates stage timing to tempo instead of seconds.

## LFO speed, phase, and sample and hold

An LFO repeats a control waveform. With `SYNC` off, `Freq` sets cycles per second. With `SYNC` on, the cycle follows a beat division, so the speed changes with tempo. Phase is the position within the cycle. With the trigger on, each note restarts the LFO cycle. With the trigger off, a new note reads the phase of the running cycle.

`Sine` and `Triangle` move up and down continuously. A sine changes direction smoothly. A triangle uses straight ramps. A rising or falling sawtooth ramps in one direction and returns abruptly. `Square` switches between two levels.

`Random SH` uses sample and hold. It selects a random value at a cycle boundary and holds it until the next boundary. `Random` moves between random values instead of holding fixed steps. Polarity sets whether the movement uses one side or both sides of zero. Fade brings in the modulation over time. `Level` scales its output.

## Math signals and Multi-Mod playback

`MATH` combines or transforms control signals before they reach a destination. `Add` sums two signals. `Multiply` takes their product. A unipolar pressure signal that multiplies a bipolar LFO changes its depth without moving its center. The input amounts set the contribution of each source. `Scale Factor` sets a numeric multiplier.

`Quantise` maps a continuous signal to discrete levels. `Quantise Resolution` sets the number of levels. `Max Threshold` uses the second input as an upper limit for the first. `Min Threshold` uses it as a lower limit.

`Lag` smooths sudden changes. `Lag Amount` sets how slowly the output follows the input. `Rate Of Change` responds to movement instead of position. A steady input gives no rate of change.

`MULTI-MOD` reads the height of a stored curve at a position along its timeline. `One-Shot` plays the curve once and holds its final value. `Sustain` holds at the `Sustain` point while the note stays on and continues at note-off. `Loop` returns from `Loop End` to `Loop Start` and repeats that section. `Manual` lets a control select the position. `Node Step Seq` advances from node to node and holds each value between steps.

`Freq` sets playback speed, and `SYNC` ties it to the beat. `TRIGGER` makes each new note restart playback. `Sustain` mode always restarts at note-on. In `Loop` mode, `RELEASE` lets playback leave the loop and play the remaining nodes at note-off. With `RELEASE` off, playback keeps cycling through the loop.

`Sustain`, `Loop Start`, and `Loop End` mark positions along the curve, not output levels. `Level` scales the output, and polarity sets its range around zero.

## Per-note values and shared controls

MPE assigns each active note its own member channel. Strike and Lift carry velocity on note-on and note-off. Glide sends pitch bend on that channel. Slide sends CC 74. Press sends channel pressure. Because these messages carry a channel, two notes in a chord can have different bend, Slide, and Press values at the same time.

A per-note modulation destination receives the expression of its own voice. For example, a route from Slide to cutoff opens the filter of the note that sent the message. Shared effects process the voices together. [Global settings](/guide/global-settings) shows which notes supply the modulation for those effects.

An expression curve changes the relation between a gesture and its modulation value. A shallow curve near the start gives finer control over small movements. `KEYTRACKING` maps note pitch to a value, so it changes when you play a different key.

## Play each gesture on its own

MPE sends gestures per note. In a chord, a held note can stay dark while Slide opens the filter on another note.

- **Strike:** Play harder or softer to change note-on velocity.
- **Glide:** Move left or right on a held key to bend its pitch.
- **Slide:** Move up or down on a held key to send CC 74.
- **Press:** Change finger pressure on a held note.
- **Lift:** Release the key at different speeds to change note-off velocity.

On the [Keytracking piano](/guide/play-and-audition), a mouse click sends a fixed Strike. Press increases as you hold the mouse button. Pointer speed at release sets Lift. Press Space to play a focused key.

Standard presets use Velocity, Pitch Bend, Mod Wheel, Pressure, and Note Off instead of per-note MPE input. Expression curves and `KEYTRACKING` curves are **Read-only**. `KEYTRACKING` uses note pitch, not finger position.
