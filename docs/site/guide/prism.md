# Match audio with PRISM

PRISM listens to part of a recording and makes a preset that you can play. That preset is the candidate. The sound you want to match is the reference. Your original audio file stays unchanged.

## Open a source

Open **PRISM** and select **Open file**, or drop a WAV file on the panel. Start with a short recording of one clear synth sound. To return to earlier audio, select it under **RECENT SOURCES**.

For YouTube, download the three files listed in the **YOUTUBE** section. The links point to the required versions of yt-dlp, Deno, and FFmpeg. Put the files in one folder and select **Choose tool folder**. Solstice checks each file before it installs the tools.

Search for a recording. Select a result, select **I have permission to use this audio**, and select **Import**.

## Listen and mark clips

Select **Play** below the waveform, or press P, to hear the whole source. **Pause** keeps your place. Click the waveform to move the playhead, or click and drag the time strip at the top of the waveform to scrub.

While the source plays, press Space at the start of the sound and press Space again at its end. Solstice marks that clip and plays it once. Press Escape after the first Space to start again. You can also drag across the waveform to mark a clip. A clip can be up to four seconds long.

**Play clip** plays the selected clip again. After separation, **Play stem** plays the selected stem of that clip.

## Separate stems and choose the reference

1. Mark a clip with clear notes and a short tail after the last note.
2. Select **Separate stems**.
3. Select **Play stem** to hear the suggested stem.
4. If you hear the wrong instrument, select another stem.
5. Listen to that stem.
6. Read the pitches under **NOTES**.

A stem is one part of the mix. Solstice suggests a stem from the pitches in the clip. Selecting a different stem updates the notes without starting a match. If the stem has no detected notes, choose another stem or mark a clip with a clearer pitch.

If you mark the clip again or change its separator, select **Separate stems** again. Select **Cancel** in the activity row to stop separation or note analysis.

## Start a match

Under **MATCH MODE**, choose how PRISM searches:

- **Factory** starts with installed factory presets and edits copies.
- **From scratch** starts with a new sound made from the audio.
- **Compare both** runs both searches with the same reference notes and one time limit. Each mode keeps its own results.

Set **TIME LIMIT** in seconds. Then select **Start matching**. If that button is not available, wait for notes to appear under **NOTES**. If no notes appear, select a clearer stem or clip.

## Read the two graphs

Each time PRISM plays the detected notes through a trial preset, it makes a short recording called a render. The two graphs answer different questions about those trials.

<figure class="sol-frame">
  <img src="/images/prism-search.png" alt="Score History shows Current at 75 and Best at 81 after 42 renders. CMA-ES Search plots Cutoff against Resonance.">
</figure>

**SCORE HISTORY** shows whether the sound gets closer to the reference. Read from left to right as the render count rises. The thin line follows **Current**. The cyan steps track **Best**. In the example, the latest trial scored 75. The best still scores 81. Select **Play 1** to hear the leader.

**CMA-ES SEARCH** shows the first two controls in the search list. PRISM can change many controls together in each trial. **Factory** uses eligible controls from the selected preset and its effects. **From scratch** uses the controls that the model selects. Pinned controls keep their values.

Each axis runs from the minimum to the maximum for that control. In this example, points farther right have higher **Cutoff**. Points higher up have more **Resonance**. The height of a point tells you the resonance setting, not the score.

Each batch of trials is a generation. The hollow circles show the previous generation. The cyan dots show the latest completed generation. The orange square marks the best settings so far in this search.

The oval shows how far the latest trials spread across those two controls. Two dots can overlap even when the sounds differ. For example, the filter settings can stay the same while the attack changes. Use **Score History** to judge progress.

If the dots move but **Best** stays flat, listen to the leading result. Small improvements can share the same whole number. For more trials, select **+60 s** during the search. If the notes sound wrong, compare **Play stem** with **NOTES** first. More trials use the same notes.

## What a score means

PRISM adjusts the timing and level of the render for comparison. It compares the energy at different frequencies, the balance across groups of frequencies, and the rise and fall of the volume. A missing attack and a noisy sustained note can lower the score for different reasons.

PRISM calls the combined difference the *loss*. It divides 100 by one plus the loss and rounds down. A loss of 0.25 gives 80. A loss of 0.11 gives 90. A score of 100 means that the comparison found zero difference in the features it measures. Different presets can produce the same sound on a short phrase.

Use the score to rank trials on the same passage. To check the notes, compare **NOTES** with the stem by ear. For two clips, PRISM averages their losses before it calculates the score. Listen to both passages. A close match on one can hide a poor match on the other.

## Compare the match

1. Select **Play Reference** to hear the selected stem.
2. Select **Play 1**, **Play 2**, or **Play 3** to hear a ranked result.
3. If you chose **Compare both**, use **VIEW RESULT** to switch between **Factory** and **From scratch**.
4. Listen to that mode's ranked results.

PRISM shows up to three distinct previews for each mode. Each button shows a score out of 100. Listen for the start of each note, its brightness, and how long it lasts after release. If you hear no preview, try the [test tone](/guide/get-started#if-you-hear-nothing).

At the time limit, PRISM pauses the search. Select **Continue +60 s** to resume the same search for one more minute. Select **Stop and keep** to end the search and keep the best completed candidate.

The ranked buttons play previews. **Play Candidate** plays the candidate in **MATCH**. **Loop** repeats that clip. **Root**, **+3rd**, **+5th**, and **+Oct** play single notes on the candidate.

### Find the first difference by ear

Loop a short phrase. Compare the same part of the note on each pass. After **Load Candidate**, use the [listening lab](/guide/sound-design) to isolate one change at a time.

| What you hear | What to try | Why it matters |
| --- | --- | --- |
| The note fades in too slowly. | Shorten **Attack** on [AMP ENV](/guide/modulation#envelope-stages-and-curves). | The volume rises sooner. If the volume starts on time but the brightness arrives late, inspect the envelope on the filter instead. |
| The held note sounds dull. | Raise the [low-pass cutoff](/guide/filters#cutoff-slope-and-resonance) on the active path. | The filter can pass more upper harmonics. If the sound stays dull, listen to the source before the filter. |
| The sound fills the gaps between notes. | Bypass [delay and reverb](/guide/effects#time-phase-and-space). Play the phrase again. | If the tail disappears, adjust the effects. If the note itself lasts too long, shorten **Release** on **AMP ENV**. |
| One note matches but the octave sounds wrong. | Compare **Root** with **+Oct**. Check [Pitch Keytracking](/guide/sources#source-playback-pitch-and-level) on each audible layer. | A layer with tracking off keeps its base pitch while the others move. |

## Match two clips with one preset

Select **Add clip** for a second passage from the same source. Leave a gap between the clips. Each clip keeps its own stems, notes, and match.

If both clips have notes and at least 0.1 s after the last note, select **Match both clips**. This action looks for a candidate that fits both passages. **Compare both** selects which search modes run, not how many clips they use.

**Play Reference** and **Play Candidate** use the clip that was selected at the start. **Save As** writes the pair candidate as a new preset. Select a clip to return to its own result.

When you close PRISM, the **JOBS** tray shows the active job and the last result. If Solstice closes during separation, the tray shows **Interrupted** when you reopen it. Completed stems stay available. To separate again, mark the clip and select **Separate stems**.

## Edit the candidate

Select **Save As** in **MATCH** to keep the candidate in **My presets**. To change a single-clip candidate first, select **Load Candidate**. Solstice opens it as a draft and keeps the previous preset and its unsaved edits.

Select **Save As** to save the edited draft under a new name. Solstice then restores the previous preset. If the save fails, the draft stays open.

Select **Discard** to return to the previous preset without saving the draft. If you edited the draft, Solstice asks before it discards your changes.
