# Routing

Keep a bass clean while another layer feeds a filter or delay. On `ROUTING`, each send controls how much audio goes to one branch.

<figure class="sol-frame">
  <img src="/images/routing.png" alt="The ROUTING page with source sends, filter configuration, and output VCAs">
</figure>

## Hear what the filter adds

Compare two paths at the same loudness. One goes through `FILTER 1` before `FX 1`. The other goes straight to `FX 1`.

1. Select `NEW` and create `init MPE`. Wait for `VST3 Ready`.
2. On `SYNTH`, turn on `FILTER 1`. Select `LP24`. Set `Cut` near `450 Hz`.
3. Open `ROUTING`. Leave `OUTPUTS (VCAS)` at the stored values.
4. Play a note through the stored Source 1 `Filter 1` send. Listen to the dark tone.
5. Set the Source 1 `Filter 1` send to minimum. Set the Source 1 `FX 1` send near `0 dB`.
6. Play the same note. Listen for the upper harmonics that the filter removed.
7. Raise the Source 1 `Filter 1` send partway. Lower the Source 1 `FX 1` send to balance the paths.
8. Save the blend with `SAVE AS`.

The direct path keeps the original attack, and the filtered path adds a darker layer. If a filter sweep sounds weak, lower the source sends that bypass the filter first.

## Follow the branches

Each source and `RING MOD` has sends to `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry`. The filters have their own output sends to `FX 1`, `FX 2`, and `Dry`. `Dry` bypasses effects. A filter send to `Dry` still carries the filter sound.

Supported sends are **Editable**. A dashed ring marks an existing modulation route. The filter configuration is **Read-only**. Start from a preset with the path you need:

- `SERIAL` sends Filter 1 into Filter 2. The direct sends into Filter 2 are **Disabled**.
- `PARALLEL` keeps the filters separate. Use it to darken a tonal layer without dulling a Noise layer.
- `SUMMED` combines the two filter outputs before the sends. Use it to blend two filter colors.
- `MIXED` keeps a separate Filter 1 output and also feeds Filter 2. Use it to blend one pass with two passes.

## Stop a note that keeps sounding

In `init MPE`, `AMP ENV` controls the `OUTPUTS (VCAS)` levels. A raised VCA base value can leave a steady tone after note-off. If the note never fades, return the VCA base value to its stored minimum.

If the note fades but takes too long, shorten `AMP ENV` `Release`. If echoes continue after the note fades, compare the sound with `EFFECTS BYPASS`. An effect tail is separate from the amp release.

The supported VCA levels are **Editable**. The final `Dry` gain is **Read-only**. Use the upstream sends to balance layers without changing the VCA base values.

## Set the gain before each branch

A send multiplies its input by a gain and passes the result to one destination. Lowering one send leaves the other sends unchanged. `0 dB` gives unity gain, which means the signal keeps its amplitude. `−6 dB` gives approximately half the amplitude. At minimum, the send passes no signal.

When several sends feed the same input, that input adds the signals sample by sample. Two identical signals at unity gain add to twice the amplitude, about `+6 dB`. Two equal signals with opposite polarity cancel. A filter changes phase as well as level, so a filtered branch can reinforce some frequencies and cancel others against a direct branch.

Gain staging sets the level at each point in the path. A send into a shaper or compressor changes how hard that processor works. A gain after that processor changes the result without changing its input. If a blend overloads a shared input, reduce the sends into that input.

## Track the filter junctions

In `SERIAL`, the output of Filter 1 becomes the input of Filter 2. Each frequency passes through both responses in sequence. Their gains multiply, so their changes in decibels add. Two 12 dB/octave low-pass responses in series give a 24 dB/octave slope far into their common stopband.

In `PARALLEL`, the filters get separate inputs and keep separate outputs. A layer sent to both filters reaches both branches at the same time. In `SUMMED`, the filters also run side by side, but they join before the output sends. The same combined signal then feeds the selected destinations.

In `MIXED`, Filter 1 splits its output. One branch goes to its own output sends. The other branch passes through Filter 2. This gives a once-filtered signal and a twice-filtered signal without a second copy of the source.

## Control the output with VCAs

A VCA (voltage-controlled amplifier) multiplies audio by a level that can change over time. In a digital synth, a modulation signal controls that gain. The `AMP ENV` route opens a VCA during a note and closes it after release. The VCA base value is the starting gain before modulation adds its contribution.

Send gains set the blend between paths. VCA gains control the output of those paths as the note plays. Audio that already entered a delay or reverb can continue as an effect tail after the voice stops feeding it.
