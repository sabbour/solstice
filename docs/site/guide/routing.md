# Routing

The `ROUTING` page controls how audio moves from the six sources and `RING MOD` through the shared filters and into the effect lanes.

<figure class="sol-frame">
  <img src="/images/routing.png" alt="The Solstice ROUTING page showing source sends, filter configuration, and output VCAs">
</figure>

## Signal flow

```
Sources 1–6 & RING MOD ──▶ Filter 1 / Filter 2 / Direct ──▶ OUTPUTS (VCAS) ──▶ FX 1 / FX 2 / Dry
```

A send is a level control on one branch. A single source can feed several branches at the same time. Sending a signal to `Dry` bypasses both effect lanes. If a filter output feeds `Dry`, that dry path still carries the filter sound.

## Filter configurations

The center of the `ROUTING` page displays the stored filter configuration. This configuration is **Read-only** in 0.1.0.

| Configuration | How the filters connect | What to listen for |
| --- | --- | --- |
| **`SERIAL`** | `Filter 1` feeds directly into `Filter 2`. Direct sends to `Filter 2` are dimmed and **Disabled**. | A low-pass into a high-pass carves a focused band. |
| **`PARALLEL`** | Both filters run independently and keep separate outputs. | Route bass to `Filter 1` and noise to `Filter 2` to split layers. Split is not a menu choice. |
| **`SUMMED`** | Both filters run in parallel, and their outputs combine before the sends. | Blend two distinct filter shapes into one shared path. |
| **`MIXED`** | `Filter 1` keeps its own output and also feeds `Filter 2`. | Keep the direct `Filter 1` tone while adding a second filtered layer. |

## Source, `RING MOD`, and filter sends

Every source row and the `RING MOD` row provide five send knobs: `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry`. `FILTER 1` and `FILTER 2` each have their own `FX 1`, `FX 2`, and `Dry` sends.

- **Supported sends** (**Editable**): Adjust how much signal enters each branch. A dashed ring marks a send with a modulation connection.
- **`Filter 2` send in `SERIAL`** (**Disabled**): Appears dimmed because `Filter 1` feeds `Filter 2` in that configuration.

## `OUTPUTS (VCAS)`

`OUTPUTS (VCAS)` sets the combined output levels for `FX 1`, `FX 2`, and `Dry` before audio enters the effect lanes and final output.

In the `init MPE` preset, `AMP ENV` modulates these output VCA levels so notes start and stop cleanly with each key press. Raising an output VCA knob directly can leave a continuous tone sounding after you release the key.

- **VCA send levels** (**Editable**): Adjust the combined branch levels.
- **Final `Dry` gain** (**Read-only**): Shows the stored dry output trim.

## Listen: route a source by send

1. Start from `NEW` and confirm `VST3 Ready` in the top bar.
2. Open `ROUTING` and locate Source 1. Do not raise the `OUTPUTS (VCAS)` knobs directly.
3. Turn down the `Filter 1` send on Source 1 and raise its `Dry` send.
4. Play a note to hear the unfiltered sound, then raise the `Filter 1` send again to hear the filter return.
