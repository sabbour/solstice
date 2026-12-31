# Edit sounds

A key press tells Solstice to play a note. The source makes the audio. Routing sends it to a filter, an effect lane, or the dry path. The paths meet at the output. **MASTER** sets the final level.

| Part | What it does | What you can hear |
| --- | --- | --- |
| [Source](/guide/sources) | Makes the audio from a waveform, a sample, or noise. | A change in pitch or the basic tone. |
| [Filter](/guide/filters) | Reduces part of the sound. | A low-pass filter removes high frequencies and makes the sound darker. |
| [Routing](/guide/routing) | Splits audio between paths and sets each path's level. | More filtered sound, more dry sound, or silence if every path is closed. |
| [Effects](/guide/effects) | Changes audio on an effect lane. | Echoes, a room-like tail, or changes in color and level. |

An envelope changes a value over the life of a note. The **AMP ENV** helps open the output when you press a key and close it after release. That is why the source can stay on without a continuous sound.

## Make one note darker

1. Select **NEW**.
2. Select **Blank preset**, which shows `init MPE`.
3. Select **Create**.
4. Select **SYNTH**.
5. Select the **Sine** content name in Source 1.
6. Choose **Sawtooth** from **Single Cycle** in the content browser.
7. Close the content browser.
8. Turn on **FILTER 1**.
9. Select **LP24**, a low-pass filter.
10. Set **Cut** near 450 Hz.
11. Play a note.
12. Raise **Cut**.
13. Play the same note.

Sawtooth contains high frequencies that the filter can remove. A higher **Cut** lets more of them through. If the tone stays the same, open **ROUTING** and check that Source 1 feeds **Filter 1**.

Use [SAVE AS](/guide/find-and-save-presets#save-a-preset) to keep the result. Next, [make the cutoff move while a note plays](/guide/modulation#connect-macro-1-to-filter-cutoff).

## Find your way around

Use the top bar to switch between **SYNTH**, **ROUTING**, and **EFFECTS**. Select **GLOBAL** to see settings that apply to the whole preset.

<figure class="sol-frame">
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with top bar, six source rows, center panel, filters, and lower workspace">
  <span class="sol-pin sol-badge" style="--x: 15%; --y: 2%;">1</span>
  <span class="sol-pin sol-badge" style="--x: 2%; --y: 10%;">2</span>
  <span class="sol-pin sol-badge" style="--x: 34%; --y: 10%;">3</span>
  <span class="sol-pin sol-badge" style="--x: 2%; --y: 37%;">4</span>
  <span class="sol-pin sol-badge" style="--x: 2%; --y: 50%;">5</span>
</figure>

<ol class="sol-legend">
  <li><span class="sol-badge">1</span><div><strong>Top bar:</strong> switches pages, opens the preset browser, saves presets, undoes edits, and shows the engine status.</div></li>
  <li><span class="sol-badge">2</span><div><strong>Sources 1 to 6:</strong> shows the six sound sources, three on each side of the center panel.</div></li>
  <li><span class="sol-badge">3</span><div><strong>Center panel:</strong> displays the controls of the selected source or the <code>WAVEFORM</code> and <code>SPECTRUM</code> analyzer.</div></li>
  <li><span class="sol-badge">4</span><div><strong>Filters:</strong> configures <code>FILTER 1</code> and <code>FILTER 2</code> with cutoff, resonance, drive, key tracking, and tone.</div></li>
  <li><span class="sol-badge">5</span><div><strong>Lower workspace:</strong> holds macros, modulation panels, envelopes, LFOs, math modules, and the keytracking piano.</div></li>
</ol>

## SYNTH

`SYNTH` shows six source rows around one center panel. Sources 1 to 3 sit on the left, and Sources 4 to 6 sit on the right. Click a source number to show that source in the center.

- A Wavetable source shows the Wavetable, `FM`, `RING MOD`, and filter groups. Unison goes from 1 to 10 voices. ROLI Studio Player plays a maximum of 5 unison voices.
- A Noise source shows the noise type, `Width`, and `Density`.
- A Sampler or Granular source shows its sample set and the common source controls. The Solstice engine plays the samples from your ROLI installation.

Before you play, each source row shows a preview. During playback, watch each active source separately. Click the selected source number again to show **WAVEFORM** and **SPECTRUM** for the mix. Read [Sources](/guide/sources) and [Filters](/guide/filters) for the controls.

## ROUTING

<figure class="sol-frame">
  <img src="/images/routing.png" alt="The ROUTING page with send knobs for each source and the filter configuration diagrams">
</figure>

Each source row has `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry` send knobs. Choose the filter configuration in the center. In `SERIAL`, direct sends to `Filter 2` are dim. A dashed ring marks a modulation connection. [Follow the live marker](/guide/routing#follow-a-send-through-release) to see how the send changes.

## EFFECTS

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The EFFECTS page with the input rail, effect slots, and the inspector">
</figure>

`EFFECTS` shows the `FX 1`, `FX 2`, and `DRY` inputs and two lanes of six effect slots. Select a slot to show its controls. Use `CONFIGURATION` to choose [how the two lanes connect](/guide/effects#series-parallel-and-feedback-paths).

## GLOBAL

<div class="sol-compare">
  <figure class="sol-frame">
    <span class="sol-state">Poly</span>
    <img src="/images/global-poly.png" alt="The GLOBAL PRESET SETTINGS panel in Poly voice mode">
    <figcaption>Poly voice mode sets voice count and hides mono portamento options.</figcaption>
  </figure>
  <figure class="sol-frame">
    <span class="sol-state">Mono</span>
    <img src="/images/global-mono.png" alt="The GLOBAL PRESET SETTINGS panel in a mono voice mode with portamento controls">
    <figcaption>Mono voice mode shows legato and glide controls for portamento.</figcaption>
  </figure>
</div>

The `GLOBAL PRESET SETTINGS` panel sets clock, tempo, octave shift, tuning, level, voice mode, and portamento. Press Escape to close the panel. Read [Global settings](/guide/global-settings) for voice modes, portamento, and slide options.

## Lower workspace

<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace with macros, modulation panels, envelopes, LFOs, and the keytracking piano">
</figure>

The lower workspace stays visible across `SYNTH`, `ROUTING`, and `EFFECTS`. It holds the five macros, the MPE and Standard modulation curves, the `MOD MATRIX`, `MATH` and `RANDOM`, five envelopes, five LFOs, two multi-mods, and the keytracking piano. Read [Modulation and expression](/guide/modulation) for modulation sources and the five MPE gestures.

## Modulation pop-up

<figure class="sol-frame">
  <img src="/images/modulation-popup.png" alt="The modulation pop-up for Source 1 Pan showing LFO 1 and an amount slider">
</figure>

Right-click any modulatable knob to open its modulation pop-up. The pop-up lists each source connected to the knob, sets the modulation amount, and lets you add or delete connections.

## Control help

<figure class="sol-frame">
  <img src="/images/help-f1.png" alt="A control tooltip and the Info panel with the help of Filter 2 Cut">
</figure>

Point at a control to read its tooltip and Info panel help. Press F1 to read the help of the focused control with the keyboard.

## Knob gestures

- Drag a knob to change its value. Hold Ctrl for fine steps.
- One wheel notch moves 3.5% of the range.
- Alt+click resets the knob to its default value.
- Use Undo and Redo in the top bar to step through your edits.
