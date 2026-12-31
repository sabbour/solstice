<script setup>
import LessonPlayer from '../.vitepress/theme/LessonPlayer.vue'
</script>

# Match audio with PRISM

PRISM listens to part of a recording and makes a preset that you can play. That preset is the candidate. The sound you want to match is the reference. Your original audio file stays unchanged.

## Choose a note model

MuScriptor finds the notes in your recording. PRISM uses their pitch, start time and length to play each preset it tries. The note model is separate from the **Factory** and **From scratch** searches.

1. Open the app menu. Select **Audio and MIDI Settings…** > **PRISM settings**.
2. Under **Note model**, Solstice selects **Large** (5.47 GB) by default. For a smaller download and lower memory use, choose **Medium** (1.23 GB) or **Small** (412 MB).
3. Select **Review model license**. Sign in to Hugging Face and accept the terms for the selected model.
4. Select **Get a read token** to open [Access Tokens](https://huggingface.co/settings/tokens). Create a token with read access.
5. Paste it into **Hugging Face read token** in Solstice. Select **Save token**, then **Done**.

The first time you select a stem, PRISM downloads the selected model and its CPU runtime. The activity row shows each file, size, percentage and download speed. Note analysis starts after PRISM checks the files.

Solstice remembers your choice and stores the token in Windows Credential Manager. The **NOTE MODEL** row on the PRISM page and **PRISM settings** control the same choice. Each size keeps its own files and notes for offline use. To replace or remove the token, open **PRISM settings**.

### Check the notes before you match

Choose a short phrase with a clear first note and a pause at the end. Mark the phrase and select **Separate stems**. Select the stem with your instrument to start note detection. Select **Play stem**. Follow the pitches under **NOTES**. Listen for a missing first note or a held note that splits into several notes.

If the stem contains another instrument, select a clearer stem first. Check for extra notes as well as missing ones. A larger model can find more of a lead and still miss a bass line.

Save the candidate you want to keep before you change **NOTE MODEL**. A change stops the current single-stem job and clears the notes and matches for both clips. It keeps the marked ranges and stems.

Choose **Small**, **Medium** or **Large**. PRISM finds the notes in the selected stem again without another separation. For the other clip, select its stem again. During import, separation or a two-clip match, wait for the job to finish before you change size.

## Match a lead and shorten its release

[Find related listening exercises in the tutorial library](/guide/tutorial-library#prism-and-the-listening-lab).

<LessonPlayer clip="release" before="First match" after="Short lead" />

Switch between the two patches as the notes play. Listen for the gap after each note.

Use a recording of your own lead with a gap between notes. Listen for that gap in the match. A long release and a strong echo can both fill it.

### Compare both searches

1. In **PRISM**, select **Open file**. Choose your WAV file.
2. Drag across up to four seconds of clear lead notes without vocals. Leave space after the last note.
3. Select **Play clip**. Listen for the last note to stop. Select **Separate stems**.
4. Try **Other** first. Select **Play stem**. If the lead sounds clearer in another stem, choose that stem.
5. Compare **NOTES** with the pitches you hear. If notes are missing, mark a clearer clip and separate it again.
6. Under **MATCH MODE**, choose **Compare both**. Select **Start matching**.
7. Under **VIEW RESULT**, select **Factory**. Compare **Play Reference** with **Play 1**. Repeat with **From scratch**.
8. Follow **Best** in **SCORE HISTORY**. Select **Show heatmap**. If a delay row appears, follow it across the columns.
9. At the time limit, select **Stop and keep**. Choose **From scratch** for this exercise. Select **Load Candidate**.

**Factory** edits a copy of an installed preset. **From scratch** builds a new patch. Each heatmap column shows the best trial in one batch. Listen for the end of the sound as well as the attack.

### Separate the note from the echo

1. Play two short notes with a gap. Turn on **EFFECTS BYPASS**. Play them again.
2. If the dry note still fills the gap, open **AMP ENV**. Turn **SYNC** off. Shorten **R** to about **124 ms**.
3. Try **A** at **5.5 ms**, **D** at **1.16 s** and **S** at **36%**. The note starts sharply and settles at a lower volume.
4. Play the notes again. Listen for silence between them before you restore the effects.
5. Turn off **EFFECTS BYPASS**. In [EFFECTS](/guide/effects), listen to **Chorus**, then **Simple Delay**, then **Room Reverb**. Add missing effects in empty slots.
6. In **Simple Delay**, try **Left Wet** at **0.078** and **Right Wet** at **0.092**.
7. Set Room Reverb **Dry / Wet** to **0.075** (7.5%). Compare the phrase with bypass on and off.
8. Leave bypass off. Select **Save As**. Name the draft `Short Lead`.

If the gap disappears with effects on, lower the delay wet levels or the reverb mix. The dry note already stops on time.

## Open a source

Open **PRISM** and select **Open file**, or drop a WAV file on the panel. Start with a short recording of one clear synth sound. To return to earlier audio, select it under **RECENT SOURCES**.

Under **YOUTUBE**, search for a recording or paste a video link. Choose a recording of up to 10 minutes that you have permission to use. Select **Import** on its row to load the audio in one click. The first search or import downloads and checks the required tools automatically.

## Listen and mark clips

Select **Play** below the waveform, or press P, to hear the whole source. **Pause** keeps your place. Click the waveform to move the playhead, or click and drag the time strip at the top of the waveform to scrub.

While the source plays, press Space at the start of the sound and press Space again at its end. Solstice marks that clip and plays it once. Press Escape after the first Space to start again. You can also drag across the waveform to mark a clip. A clip can be up to four seconds long.

**Play clip** plays the selected clip again. After separation, **Play stem** plays the selected stem of that clip.

## Separate stems and choose the reference

Under **SEPARATOR**, start with **HTDemucs** (136 MB). If **Other** mixes the bass and keys together, try **DeFormer**. Its first download is about 330 MB. It uses about 18 GB of memory on the CPU. The [DeFormer license](https://huggingface.co/facebook/DeFormer) covers noncommercial use. Each clip keeps its own separator.

1. Mark a clip with clear notes and a short tail after the last note.
2. Select **Separate stems**.
3. Select the stem that holds the synth. Use **Play stem** to listen to it.
4. If you hear the wrong instrument, select another stem.
5. Read the pitches under **NOTES**.

A stem is one part of the mix. When you select a stem, MuScriptor finds its notes. **NOTES** shows the model name and note count. For the first six notes, it lists pitch, frequency, start time and end time. If you cancel analysis, select the stem again. If the count is zero, choose another stem or mark a clearer phrase.

The activity row shows the stage and elapsed time during separation, note analysis, and matching. A moving segment means that the model has no progress count. When DeFormer reports progress, the bar fills from the left. If you leave PRISM, the **JOBS** tray shows the same progress.

If you mark the clip again or change its separator, select **Separate stems** again. Select **Cancel** in the activity row or the **JOBS** tray to stop the job.

## Start a match

When both searches are available, **MATCH MODE** starts at **Compare both**. The installer includes both search models. The time limit covers the search, not separation or note detection.

- **Factory** starts with installed factory presets and edits copies.
- **From scratch** starts with a new sound made from the audio.
- **Compare both** runs both searches with the same reference notes and one time limit. Each mode keeps its own results.

For a lead, **From scratch** starts Source 1 in tune with the detected notes. It tries short and sustained shapes for an unsynced amp envelope. With Unison on, it can also try a small pitch spread. With a wavetable and noise, it tries a cleaner mix. With **Effects Bypass** on, it keeps the effects and adjusts the active source controls instead.

Set **TIME LIMIT** in seconds. Then select **Start matching**. If that button is not available, wait for notes to appear under **NOTES**. If no notes appear, select a clearer stem or clip.

### Which preset did Factory choose?

Factory compares the original sounds and edited copies before it chooses one for further changes. **Factory start** identifies the original preset behind that choice. The first sound you hear during the comparison can come from a different preset.

In **Compare both**, select **Factory** under **VIEW RESULT** to see the name. The name stays the same while PRISM adjusts the copy. To compare your result with the original later, look up that name in [the preset browser](/guide/find-and-save-presets#load-a-preset).

## Read the two graphs

Each time PRISM plays the detected notes through a trial preset, it makes a short recording called a render. The two graphs answer different questions about those trials.

<figure class="sol-frame">
  <a href="../images/prism-search.png">
    <img src="/images/prism-search.png" width="1461" height="972" loading="lazy" alt="PRISM searches from scratch with two notes from the Keys stem. Score History and Search Map show the same search.">
  </a>
  <figcaption>Play 1, Play 2, and Play 3 let you compare three trials with the reference while the search continues.</figcaption>
</figure>

**SCORE HISTORY** shows whether the sound gets closer to the reference. Read from left to right as the render count rises. The thin line follows **Current**. The cyan steps track **Best**. In the example, the latest trial scored 75. The best still scores 81. Select **Play 1** to hear the leader.

### Read the search map

PRISM can change many controls together in each trial. **Factory** uses eligible controls from the selected preset and its effects. **From scratch** uses the controls that the model selects. Pinned controls keep their values.

Each dot represents a trial preset. Select a dot to hear that trial and inspect its settings. Cyan means less error and orange means more. Faded dots show the previous batch. The star marks the best result so far. A trial near the top of the map can score lower than one near the bottom.

With the keyboard focus on **SEARCH MAP**, press Left or Right to select a trial. Press Enter to hear it. Press Up or Down to inspect one control at a time. Press Home to return to the best point.

Each batch of trials is a generation. PRISM scales each control to its own range before it compares the trials. Principal component analysis (PCA) finds two combinations of controls that vary most in the first generation. Those two axes stay fixed during the search.

The percentage tells you how much of the variation between the current trials you can see on the map. In the example, the two axes show 68.2% of the variation across seven controls. Two nearby dots can sound different. Compare them by ear before you choose a sound.

The line follows the center of the search from one generation to the next. The oval shows where PRISM concentrates its trials. A long, narrow oval means that PRISM explores more along one direction than the other. Use **Score History** to judge progress.

If the dots move but **Best** stays flat, listen to the leading result. Small improvements can share the same whole number. For more trials, select **+60 s** during the search. If the notes sound wrong, compare **Play stem** with **NOTES** first. More trials use the same notes.

### Find the controls that changed

Select **Show heatmap**. Read one row from left to right to follow one control through the generations. Each column represents the best trial in that batch. A later column can have a lower score than an earlier one.

<figure class="sol-frame">
  <a href="../images/prism-heatmap.png">
    <img src="/images/prism-heatmap.png" width="1461" height="972" loading="lazy" alt="Factory start: Glass Horizon. The heatmap shows eight generations of envelope, filter, and source settings beside the selected trial values.">
  </a>
  <figcaption>Factory started with Glass Horizon. Under Changes, the filter cutoff rose from 105 Hz to 1.5 kHz.</figcaption>
</figure>

**Selected** shows the settings of the trial you chose on the map. A value of 0 means the bottom of the control range. A value of 1 means the top. For example, 0.5 means halfway across the range, not half a second.

For example, follow **Attack** and **Cutoff** across the same columns. A shorter attack brings the note in sooner. A higher low-pass cutoff lets more of the bright start through. Compare these changes in the [listening lab](/guide/sound-design#give-the-attack-and-the-sustain-different-colors).

## What a score means

PRISM adjusts the timing and level of the render for comparison. It compares the energy at different frequencies and the rise and fall of the volume. Noise that masks the lead pitch lowers the score. For distinct attacks, both searches compare repeated notes at each pitch and try shorter decay and release separately. If the reference contains sound, a silent trial cannot replace a playable result.

PRISM calls the combined difference the *loss*. It divides 100 by one plus the loss and rounds down. A loss of 0.25 gives 80. A loss of 0.11 gives 90. A score of 100 means that the comparison found zero difference in the features it measures. Different presets can produce the same sound on a short phrase.

Use the score to rank trials on the same passage. To check the notes, compare **NOTES** with the stem by ear. For two clips, PRISM averages their losses before it calculates the score. Listen to both passages. A close match on one can hide a poor match on the other.

## Compare the match

1. Select **Play Reference** to hear the selected stem.
2. Select **Play 1**, **Play 2**, or **Play 3** to hear a ranked result.
3. If you chose **Compare both**, use **VIEW RESULT** to switch between **Factory** and **From scratch**.
4. Listen to that mode's ranked results.

Each mode keeps up to three distinct previews in score order. You can hear them during the search and after it pauses. **Stop audio** ends playback and leaves the search running. Listen for the start of each note, its brightness, and how long it lasts after release. If you hear no preview, try the [test tone](/guide/get-started#if-you-hear-nothing).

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
