<script setup>
import GuideVideo from '../.vitepress/theme/GuideVideo.vue'
</script>

# Modulation and expression

A modulation route changes a control while a note plays. The source makes the change. The destination is the control that changes. The amount sets the size and direction of the change.

Modulation carries control values, not sound. Use [Routing](/guide/routing) to send audio to a filter. Use **MOD MATRIX** to make its cutoff move.

[Watch the macro, Math and Multi-mod videos in the tutorial library](/guide/tutorial-library#modulation).

## Connect Macro 1 to filter cutoff

Start with the [filter exercise](/guide/edit-sounds#make-one-note-darker). Leave **FILTER 1** on and **Cut** near 450 Hz.

1. Select **MOD MATRIX** in the lower workspace.
2. In the fixed add row, select **Choose source**.
3. Open **Macro** and select **Macro 1**.
4. Select **Choose destination**. Open **Filter 1** and select **Cutoff**.
5. Select **ADD NEW CONNECTION**.
6. Select **MOD PANELS** to see the macro controls again.
7. Hold a note and move **Macro 1** from low to high.

The route starts at **+50%**. The note gets brighter as the filter opens. A dot marks **Cut** as connected. The live marker moves while the base value stays in place.

In **MOD MATRIX**, search for `Cutoff` to find the route again. Set **AMOUNT** to zero to hear the base value. A negative amount moves the cutoff down instead. **Edit** opens the transfer curve, which sets how the response changes across the turn. **Reset curve** returns to a straight response.

If the tone stays the same, check the filter power and Source 1 send. If **ADD NEW CONNECTION** is disabled, finish both choices and check that the preset is editable.

### Connect from the knob instead

1. Right-click **Cut** in **FILTER 1**. With keyboard focus on the knob, Shift+F10 opens the same pop-up.
2. Select **Choose source**.
3. Open **Macro** and select **Macro 1**.
4. Select **ADD NEW CONNECTION**.
5. Close the pop-up.

Both methods edit the same connection. If it already exists, Solstice focuses its amount instead of adding another row. A route at zero still has a connection dot.

### Name the macro

1. In **SYNTH**, select **MOD PANELS**.
2. Select **Rename** in the **MACROS** header.
3. Enter `Brightness` in the **Macro 1** name field.
4. Select **Done**.

The macro keeps its route and shows the new name in **SYNTH**, **Perform**, and the preset browser. Undo returns to the previous name. Use **SAVE** or **SAVE AS** to keep the new name in the preset.

## Open the filter with a gesture

Use the same filtered sound. Set **Macro 1** to its minimum to keep it out of this exercise.

1. Select **MOD PANELS**.
2. Select **MPE** and the first **PRESS** lane.
3. Right-click **PRESS** to open its connections.
4. Select **Filter 1** and **Cutoff** as the destination.
5. Select **ADD NEW CONNECTION**.
6. Close the connections window.
7. Press harder on a held note on an MPE controller.

The note brightens as Press rises. A second note on a different MPE channel keeps its own cutoff. With a mouse, hold a key on **SEABOARD** to hear Press rise during the hold.

The [piano gesture marks](/guide/play-and-audition#play-the-on-screen-piano) show the input. If a mark moves but the sound stays the same, look for the **Press 1** route in **MOD MATRIX**. Check its destination and amount.

To compare Press with Slide, set the Press route to zero. Repeat the connection steps on the first **SLIDE** lane. Hold a note and drag straight up on the key. The Slide mark rises and the filter changes. Move sideways instead to hear Glide change the pitch.

## Smooth a gesture with Math

<GuideVideo clip="math" title="Use Lag to smooth changes in pressure" />

**Math** changes control values. In this exercise, **Lag** makes a control follow Press more slowly. Use an MPE controller for a clear comparison.

1. Keep the filter exercise sound open.
2. Open **MOD MATRIX**.
3. Set the direct **Press 1** to **Filter 1 Cutoff** route to zero.
4. Add a route from **Press 1** to **Math 1** > **Source 1**.
5. Add a route from **Math 1** to **Filter 1** > **Cutoff**.
6. Return to **MOD PANELS** and select **MATH 1**.
7. Select **Lag**.
8. Turn **Source 1** to zero.
9. Set **Scale Factor** to its maximum.
10. Set **Lag Amount** low.
11. Hold a note and change pressure quickly.
12. Increase **Lag Amount**.
13. Try the same gesture.

With more lag, brightness follows pressure more slowly. The route into **Source 1** supplies the input, even with its base knob at zero. If nothing moves, check both routes. The first route supplies the gesture. The second route sends the result to the sound.

## Repeat a shape with Multi-mod

<GuideVideo clip="multi-mod" title="Turn a filter sweep into a pulse" />

**Multi-mod** reads a curve from left to right. The height of that curve becomes a control value. Start with an editable preset with a visible, non-flat **MULTI-MOD 1** shape and an active filter path.

1. Select **MOD MATRIX**.
2. Select **Multi-mod 1** as the source.
3. Select **Filter 1** > **Cutoff** as the destination.
4. Select **ADD NEW CONNECTION**.
5. Return to **MOD PANELS**.
6. Select **MULTI-MOD 1**.
7. Select **Loop**.
8. Turn **SYNC** off.
9. Turn **Level** up.
10. Set **Freq** low enough to hear a slow change.
11. Hold a note.

You hear the filter follow the curve. **LOOP START** and **LOOP END** mark the part that repeats. If the sound stays the same, check the graph, **Level**, **Freq**, and the route amount. If the graph has no shape, try a preset that already has one.

<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace with macros, modulation curves, MOD MATRIX, envelopes, LFOs, and the keytracking piano">
</figure>

## Edit and reuse a Multi-mod shape

1. Select **MULTI-MOD 1** in the previous exercise. Turn on **SYNC**. Choose a beat division with **Freq**.
2. In the normal or expanded graph, drag an existing node up to increase the value. Drag it right to reach that value later.
3. Play the phrase again. The node stays between its neighbors and keeps its bend.
4. Select **Save Multi-mod as**. Choose a new `.equatormultimod` file.
5. Select **MULTI-MOD 2** in an editable preset. Select **Load Multi-mod** and choose that file.

The file transfers the shape and ten settings to the selected lane in one edit. The other lane and existing connections stay intact. To hear the second lane, connect it to a destination. The **Loop Start**, **Sustain** and **Loop End** handles set playback positions separately from the shape nodes.

## Base values, polarity, and route amounts

The destination knob sets the base value. `MOD MATRIX` shows the source, destination, amount, and curve for each existing route. The destination pop-up shows the routes that affect one control.

<figure class="sol-frame">
  <img src="/images/modulation-popup.png" alt="The Source 1 Pan modulation pop-up with an LFO 1 amount slider">
</figure>

The route curve maps the source value to a response value. The amount scales that response. A flat part of the curve gives the same response across several input values. A steep part gives a large change for a small movement.

At a destination, the route contributions add to the base value. In normalized units, a linear unipolar source from 0 to 1 with an amount of +0.2 adds 0 to 0.2. A bipolar source from −1 to +1 at the same amount adds −0.2 to +0.2. A negative amount flips the sign of each contribution. A bipolar signal still moves on both sides of zero.

If two routes add +0.2 and −0.1 at the same instant, their net contribution is +0.1. At a control limit, more modulation in the same direction stops changing the result. A route amount is separate from the units on the knob. For a cutoff knob, a route amount of `25%` does not add a fixed number of hertz.

## Envelope stages and curves

An envelope moves through stages after note-on and note-off. `AMP ENV` shapes the note level. `ENV 2` through `ENV 5` supply separate contours for their destinations. A cutoff route, for example, lets brightness decay at a different rate from volume.

In `ADS-R`, `Attack` sets the time to rise to the peak. `Decay` sets the time to move from the peak to `Sustain`. `Sustain` sets a level, not a duration. Note-off starts `Release` from the current level, even if the envelope is still in attack or decay. `Release` sets the time for that last stage, and `Level` scales the full envelope.

The slope controls bend each timed stage. At zero slope, a stage moves in a straight line. Negative `Attack` or `Decay` slope places the curve below that line. Positive slope places it above the line. With the same attack time, a positive slope gives more level early in the note. To change a slope, drag up or down anywhere over the `Attack`, `Decay` or `Release` segment, as in Equator2. A drag up raises the curve. A drag of the full graph height changes the slope by 2. The square handle on each segment shows the middle of the curve. You can also select the handle with Tab and press Up or Down. Press Home or double-click the handle to make the stage straight again. A stage with zero time has no handle.

The envelope mode changes the sequence, the knobs, and the graph. All modes show the `A`, `D`, `S`, `R`, and `Level` knobs and `SYNC`.

- `ADS-R` holds `Sustain` until note-off. The graph shows the attack, the decay, a flat sustain stage, and the release.
- `ADR` goes straight from decay to release. `Decay` falls to the `Sustain` level, but the envelope does not hold it. The graph has no sustain stage, so the release starts at the decay end.
- `ADADR` repeats attack and decay while the note stays on. The graph shows one attack and decay cycle and the release, the same as `ADR`.
- `ADS-PR` adds a pluck accent between sustain and release at note-off. The `A`, `D`, `S`, and `R` knobs move up, and `PO` and `Width` appear under `D` and `S`. `PO` (Pluck Off Level) sets how far the accent rises from the sustain level toward full level. `Width` (Pluck Off Width) sets the time of the accent rise and fall. The graph shows the accent after the sustain stage. Drag its peak up or down to change `PO`, or left or right to change `Width`.

`SYNC` relates envelope stage timing to tempo instead of seconds. In each mode, `SYNC` changes `A` and `D` to beat divisions. `R` and `Width` keep their times in seconds.

## LFO speed, phase, and sample and hold

A low-frequency oscillator (LFO) repeats a control waveform. With `SYNC` off, `Freq` shows and edits the rate in Hz. With `SYNC` on, `Freq` selects a beat division from 1/128 to 2 beats. One arrow press moves to the next or previous division. Turning `SYNC` on or off keeps the stored `Freq` value.

Phase is the position within the cycle. With `TRIGGER` on, each note restarts the LFO cycle. With `TRIGGER` off, a new note reads the phase of the running cycle.

`Sine` and `Triangle` move up and down continuously. A sine changes direction smoothly. A triangle uses straight ramps. A rising or falling sawtooth ramps in one direction and returns abruptly. `Square` switches between two levels.

`Random SH` uses sample and hold. It selects a random value at a cycle boundary and holds it until the next boundary. `Random` moves between random values instead of holding fixed steps. `UNI` keeps the waveform on one side of zero. `BI` lets it move on both sides of zero. `Fade` brings in the modulation over time, and `Level` scales its output.

## Math signals and Multi-Mod playback

`MATH` combines or transforms control signals before they reach a destination. The input amounts set the contribution of each source. `Add` sums the two inputs, and `Multiply` takes their product. A unipolar pressure signal that multiplies a bipolar LFO changes its depth without moving its center. `Scale Factor` scales the result of the selected operation.

`Quantise` maps a continuous signal to discrete levels. `Quantise Resolution` sets the number of levels. `Max Threshold` uses the second input as an upper limit for the first. `Min Threshold` uses it as a lower limit.

`Lag` smooths sudden changes. `Lag Amount` sets how slowly the output follows the input. `Rate Of Change` responds to movement instead of position. A steady input gives no rate of change.

`MULTI-MOD` reads the height of a stored curve at a position along its timeline. `One-Shot` plays the curve once and holds its final value. `Sustain` holds at the `Sustain` point while the note stays on and continues at note-off. `Loop` returns from `Loop End` to `Loop Start` and repeats that section. `Manual` lets a control select the position. `Node Step Seq` advances from node to node and holds each value between steps.

`Freq` sets playback speed, and `SYNC` ties it to the beat. `TRIGGER` makes each new note restart playback. `Sustain` mode always restarts at note-on. In `Loop` mode, `RELEASE` lets playback leave the loop and play the remaining nodes at note-off. With `RELEASE` off, playback keeps cycling through the loop.

`Sustain`, `Loop Start`, and `Loop End` mark positions along the curve, not output levels. `Level` scales the output, and polarity sets its range around zero.

## Random values and macro gestures

<GuideVideo clip="modulation" title="Move a sound between speakers with a macro" />

`RANDOM` chooses a fresh control value at note-on and holds it for the note. `FLIP FLOP` alternates between two values on successive notes. Polarity sets whether those values use one side or both sides of zero.

Each macro sends one live value to all destinations with a route from that macro. `Macro 1` through `Macro 3` have individual controls. Moving the X/Y pad changes `Macro X` on the horizontal axis and `Macro Y` on the vertical axis. The reset icon resets the macro values, and the fader icon changes their layout.

## Per-note expression and shared controls

MIDI Polyphonic Expression (MPE) assigns an active note its own member channel. `STRIKE` carries the speed of the initial touch as note-on velocity. `LIFT` carries release speed as note-off velocity.

The other three dimensions change during a held note. `GLIDE` sends pitch bend as the finger moves left or right. `SLIDE` sends CC 74 as the finger moves up or down. `PRESS` sends channel pressure as the force of the touch changes. The member channels let two notes in the same chord carry different bend, Slide, and Press values.

A per-note modulation destination receives the expression of its own voice. For example, a route from Slide to cutoff opens the filter of the note that sent the message. Shared effects process the voices together. [Global settings](/guide/global-settings) shows which notes supply the modulation for those effects.

Each expression curve maps a raw gesture value on the horizontal axis to a modulation value on the vertical axis. A shallow response near the start lets more physical movement produce a small change. A steeper response makes the same physical movement produce a larger change. The expression curve sets the source response before the route curve and amount shape the response for a destination.

`STANDARD` shows curves for Velocity, Pitch Bend, Mod Wheel, Pressure, and Note Off. Those inputs use standard MIDI message behavior rather than assigning bend, Slide, and Press to individual notes. `KEYTRACKING` maps note pitch to a control value, separate from touch position or force.

In MPE, the global channel carries messages that apply to the whole zone. `NUMBER OF CHANNELS` describes the channel allotment for the zone. `PER NOTE PITCHBEND RANGE` sets the span of an individual bend in semitones. `GLOBAL PITCHBEND RANGE` sets the span for a bend that affects the whole zone.

## Change the Keytracking mode

Above the piano, select a numbered **KEYTRACKING** square with a stored curve. In an editable preset, choose a mode for that curve. Save the preset to keep the change.

The curve reads the note across the full MIDI range. Its mode controls how the curve combines with other modulation on each note. The base setting stays in place.

| Mode | Effect at the destination |
| --- | --- |
| **Add** | Adds the curve contribution to the other modulation. |
| **Scale** | Multiplies the total from the other routes. |
| **Limit MAX** | Sets an upper limit on the modulation. |
| **Limit MIN** | Sets a lower limit on the modulation. |

Scale applies before the limits. With no other route, a scale or limit supplies its own value. To compare modes, choose a preset where an envelope and Keytracking both control cutoff. Play low and high notes with **Add**, then try **Limit MAX**. Listen for a shorter sweep on keys where the curve limits the envelope.

## See modulation on a knob

While a note sounds through the native engine, the live marker shows the current value on every routed knob. The knob still shows the stored value. Filter Cutoff, Resonance, and Drive, source Level and Pan, Wavetable Position and Symmetry, and effect Mix show the value that the sound uses. Each other routed knob, for example Coarse, an envelope time, or an LFO Rate, shows the sum of its routes at the current source values. The marker follows the most recent note through its release and goes away when that note ends. The hosted VST3 path shows the stored value without a live marker.

## Control access

Route amounts are **Editable** in `MOD MATRIX` and the destination pop-up. Envelope time, level, slope, mode, and sync controls are **Editable**, as are the LFO controls. Math mode, input amounts, `Scale Factor`, and `Lag Amount` are **Editable**. Random polarity and supported Multi-mod playback controls, including `Sustain` and `Loop End`, are also **Editable**.

In an editable preset, you can add and delete supported routes. You can also change their destination, amount, and transfer curve. A read-only preset shows the routes without edit controls.

The points of the `STRIKE`, `GLIDE`, `SLIDE`, `PRESS`, and `LIFT` curves are editable in an editable preset. Drag an inner point to move it. Double-click the graph to add a point. Press Delete to remove the selected inner point. The first and last points stay in place. To keep the original factory file, select `SAVE AS`.

Macros and the [Keytracking piano](/guide/play-and-audition) are **Live**. They affect playback and leave the preset file unchanged. A piano click sends a fixed Strike, a mouse hold increases Press, and pointer speed at release sets Lift.

## Examples

### Example: Make an MPE lead open up under your fingers

Use a lead preset with existing `Slide` to `Filter 1 Cut` and `Press` to vibrato routes. A fresh `init MPE` preset lacks those routes.

1. Open an MPE lead. Look for both assignments in `MOD MATRIX`. If either route is absent, audition another preset.
2. Make a copy with `SAVE AS`. Wait for `Solstice Ready`.
3. On `SYNTH`, turn on `FILTER 1` and select a low-pass type. Set its `Cut` near `700 Hz`.
4. In `MOD MATRIX`, set the amount of the existing `Slide` route to `Cut` near `+25%`.
5. If `Press` controls the `Level` of a pitch LFO, turn `SYNC` off. Set its `Freq` near `5 Hz`.
6. Set the amount of the existing `Press` route to vibrato near `+15%`.
7. Hold a note on an MPE controller. Move your finger up the key. Listen for the filter to open.
8. Return your finger to its starting position. Press harder without moving it up the key. Listen for vibrato.
9. If the note starts too bright, lower `Cut`. If the sweep goes too far, reduce the Slide amount.
10. If light pressure gives too much vibrato, lower the base vibrato depth.
11. Save the lead with `SAVE AS`.

### Example: Compare one modulation route at a time

1. In an editable preset, find an existing route in `MOD MATRIX`.
2. To see the same route at its destination, right-click the destination knob or press Shift+F10 while it has focus.
3. Set the route amount to zero. Play a note.
4. Set a small positive amount. Play the same note.
5. Set the same amount with a negative sign. Play the note again.

At zero, the route contributes nothing. The positive and negative settings move the destination in opposite directions for the same source value.
