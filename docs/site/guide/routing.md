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
