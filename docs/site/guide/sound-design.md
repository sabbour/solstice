# Sound design listening lab

Hold one note. Does it start bright and turn dark, pulse while you hold it, or leave a sound after release? Each part of the note gives you a place to start an edit.

## Set up one clear note

Use the Solstice engine. Select **NEW** > **Blank preset** (`init MPE`) > **Create**. On **SYNTH**, leave Source 1 on with **Sine** selected. Turn off Sources 2 through 6. Click **1** to open Source 1. Set **Unison** to **1**, **Detune** to **0%** and **Spread** to **0%**. Leave **Coarse** and **Fine** at zero.

Keep the initial routing. Source 1 feeds Filter 1, which feeds **FX 1**. The amp envelope opens that path as you play. Leave the filters off and the effect slots empty. If the note is silent, [trace the path to the output](/guide/routing#trace-a-silent-sound).

Play the A below middle C for four seconds. Release it and wait for silence. Use the same key and touch for each comparison. Change one control, play again, then return the control to its first position. Use [SAVE AS](/guide/find-and-save-presets#save-a-preset) to keep this starting sound as `Lab sine`.

## Hear the shape of one cycle

Click the **Sine** name. In [Single Cycle](/guide/sources#choose-a-wavetable-or-sample-set), choose **Sawtooth**. Close the browser. Click the selected source number again to see **SPECTRUM**.

Compare **Sawtooth** with **Sine**. Both play the same A. The sine has one main peak at 220 Hz. The sawtooth adds peaks at 440 Hz, 660 Hz and higher multiples of 220 Hz. Those extra frequencies give the note its buzz.

Try **WT Pos** at each end of its range on **Sawtooth**. The buzz stays the same. A single cycle gives the oscillator one shape to repeat. For a change in tone, choose a [wavetable with different frames](/guide/sources#wavetable-scanning-and-cycle-shape). Compare the two ends again.

## Hear phase as a pulse

Return to `Lab sine`. Raise **Detune** to **15%**. The note stays steady because a single oscillator has no second pitch to beat against. Leave **Detune** there. Change **Unison** from **1** to **5** and hold the A again.

Listen for a rise and fall in level. Each copy moves through its cycle at a slightly different speed. Phase tells you where each copy is in that cycle. When their peaks line up, they add. When a peak meets a trough, the two partly cancel. This change in alignment repeats throughout the note.

Lower **Detune** toward zero. The pulses slow as the pitches get closer. At zero the copies keep the same phase relationship. Raise **Detune** back to **15%**.

On headphones, compare **Spread** at **0%** and **80%**. At zero the copies meet in the center. At **80%** they occupy different positions between your ears. If the sound stays in the center, check for a mono output. For faster pulses, change [Detune rather than Spread](/guide/sources#unison-phase-and-beating).
