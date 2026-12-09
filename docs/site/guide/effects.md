# Effects

Give a lead space without losing its attack. A short phrase with a gap after it tells you more about a delay or reverb than a held note.

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The Solstice EFFECTS page with input rail, two lanes of six slots, and the inspector">
</figure>

## Keep the attack, then hear the tail

Start from a preset that already has an active delay or reverb. A blank `init MPE` preset has no loaded effect to adjust.

1. Open the preset. If it is read-only, make an editable copy with `SAVE AS`.
2. On `EFFECTS`, select the delay or reverb slot to see its name and lane.
3. Play four short notes. Leave one beat of silence after the last note.
4. Turn on `EFFECTS BYPASS`. Play the same phrase at the same pace.
5. Turn off `EFFECTS BYPASS`. Turn off the delay or reverb slot. Play the phrase again.
6. Turn the slot back on if its tail leaves enough room for the next phrase.
7. Save your version with `SAVE AS`.

The bypass comparison shows what both effect lanes add. The slot comparison shows what one effect adds in its current position. If the tail masks the next phrase, leave that slot off or start from a preset with a shorter tail.

On a preset with an independent effect lane, balance the tail against the attack on [Routing](/guide/routing). Start by lowering the send into that lane by about `6 dB`. Keep a dry path for the attack. Do not raise the VCA base values to balance the two paths.

## Follow the effect order

`FX 1` uses slots 1 to 6. `FX 2` uses slots 7 to 12. Each lane processes active slots from left to right.

Distortion before reverb sends a rough note into a clean space. Distortion after reverb also roughens the tail. Compare those sounds in presets that already use those orders.

The input rail shows the stored lane configuration. `Mixed` sends `FX 1` into `FX 2`. `Parallel` keeps the lanes separate. Feedback configurations send the output of `FX 1` back into that lane.

A `Dry` send bypasses the lanes. A slot's `Dry / Wet` setting blends its input with its processed output. The blend continues to the next active slot.

## Choose a preset by the sound you want

- **Grain or grit:** `Bitcrusher` adds digital steps. `Simple Dist` and `Model Dist` add distortion.
- **Less mud or bite:** `EQ` changes selected bands. `Filter` shapes the whole signal in the effect lane.
- **Width or movement:** `Chorus` thickens the sound. `Flanger` adds a hollow sweep. `Phaser` gives a smoother swirl.
- **Rhythmic repeats:** `Simple Delay` adds echoes. `Model Delay` includes tape and other delay models. `Grain Delay` scatters the repeats.
- **Depth:** `Room Reverb` adds room reflections. `Big Reverb` adds a longer space.
- **Level control:** `Compressor` reduces peaks. `Noise Gate` cuts quiet audio. `Utility Gain` sets level, pan, and width.
- **No processing:** An `Empty` slot passes audio through.

## Know what you can change in 0.1.0

- **Editable:** Loaded slot power and `EFFECTS BYPASS`. Select any slot to inspect it.
- **Read-only:** Lane configuration, slot types, and inspector settings such as delay `Time`, reverb `Size`, and `Dry / Wet`.
- **Disabled:** Slot moves and effect chain load or save.
