# Routing

Routing determines where audio splits and where it comes back together. A source can feed several branches at once. The send into each branch sets how much of the source that branch receives.

<figure class="sol-frame">
  <img src="/images/routing.png" alt="The ROUTING page with source sends, filter configuration, and output VCAs">
</figure>

## Source, filter, and effect sends

Each of the six source rows and the `RING MOD` row can send audio to the two filters, the two effect lanes, and `Dry`. The two filter rows send their outputs to `FX 1`, `FX 2`, and `Dry`. `Dry` bypasses the effect lanes. A filter send to `Dry` still carries the filter sound.

The source header controls the same layer as the header on [Sources](/guide/sources). Power controls the source itself, while `M` removes its direct signal from the sends. A dashed ring around a send marks an existing modulation route to its gain.

## Set the gain before each branch

A send multiplies its input by a gain and passes the result to one destination. Lowering one send leaves the other sends unchanged. `0 dB` gives unity gain, which means the signal keeps its amplitude. `−6 dB` gives approximately half the amplitude. At minimum, the send passes no signal.

When several sends feed the same input, that input adds the signals sample by sample. Two identical signals at unity gain add to twice the amplitude, about `+6 dB`. Two equal signals with opposite polarity cancel. A filter changes phase as well as level, so a filtered branch can reinforce some frequencies and cancel others against a direct branch.

Gain staging sets the level at each point in the path. A send into a shaper or compressor changes how hard that processor works. A gain after that processor changes the result without changing its input. As a result, turning down the final output leaves distortion that already occurred earlier in the path.

## Track the filter junctions

`FILTER CONFIGURATION` shows where the filter branches join. In `SERIAL`, the output of Filter 1 feeds Filter 2 instead of a direct send from the source. For linear filters, the gains of the two responses multiply at each frequency, so their changes in decibels add. Two 12 dB/octave low-pass responses in series give a 24 dB/octave slope far into their common stopband.

In `PARALLEL`, the filters get separate inputs and keep separate outputs. A layer sent to both filters reaches both branches at the same time. In `SUMMED`, the filters also run side by side, but they join before the output sends. The same combined signal then feeds the selected destinations.

In `MIXED`, Filter 1 splits its output. One branch goes to its own output sends. The other branch passes through Filter 2. This gives a once-filtered signal and a twice-filtered signal without a second copy of the source.

## Control the output with VCAs

A VCA (voltage-controlled amplifier) multiplies audio by a level that can change over time. The `FX 1`, `FX 2`, and `Dry` VCAs each control the sum of sends to that branch. In `init MPE`, `AMP ENV` adds gain during a note and removes that contribution during release. A raised VCA base value leaves gain in the path after the envelope returns to zero.

Send gains set the blend between paths. VCA gains control the output of those paths as the note plays. Audio that already entered a delay or reverb can continue as an effect tail after the voice stops feeding it.

## Control access in 0.1.0

Supported sends and VCA levels are **Editable**. `FILTER CONFIGURATION` and the final `Dry` gain are **Read-only**. The final gain is separate from the `Dry` VCA. In `SERIAL`, direct sends into Filter 2 are **Disabled**. An inactive source or filter also dims its sends.

## Examples

### Example: Hear what the filter adds

1. Select `NEW` and create `init MPE`. Wait for `Solstice Ready`.
2. On `SYNTH`, turn on `FILTER 1`. Select `LP24`. Set `Cut` near `450 Hz`.
3. Open `ROUTING`. Leave `OUTPUTS (VCAS)` at the stored values.
4. Play a note through the stored Source 1 `Filter 1` send. Listen to the dark tone.
5. Set the Source 1 `Filter 1` send to minimum. Set the Source 1 `FX 1` send near `0 dB`.
6. Play the same note. Listen for the upper harmonics that the filter removed.
7. Raise the Source 1 `Filter 1` send partway. Lower the Source 1 `FX 1` send to balance the paths.
8. Save the blend with `SAVE AS`.

### Example: Find why a note keeps sounding

1. Play a short note in `init MPE`. Listen after you release the key.
2. If the note holds a steady level, return the raised VCA base value to its stored minimum.
3. If the note fades too slowly, shorten `Release` in `AMP ENV`.
4. If repeats continue in a preset with effects, compare the sound with `EFFECTS BYPASS`.

A steady tone points to gain that stays open. Echoes that disappear with bypass come from an effect tail.
