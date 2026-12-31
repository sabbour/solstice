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

## Compare the match

1. Select **Play Reference** to hear the selected stem.
2. Select **Play 1**, **Play 2**, or **Play 3** to hear a ranked result.
3. If you chose **Compare both**, use **VIEW RESULT** to switch between **Factory** and **From scratch**.
4. Listen to that mode's ranked results.

PRISM shows up to three distinct previews for each mode. Each button shows a score out of 100. Listen for the start of each note, its brightness, and how long it lasts after release. If you hear no preview, try the [test tone](/guide/get-started#if-you-hear-nothing).

At the time limit, PRISM pauses the search. Select **Continue +60 s** to resume the same search for one more minute. Select **Stop and keep** to end the search and keep the best completed candidate.

The ranked buttons play previews. **Play Candidate** plays the candidate in **MATCH**. **Loop** repeats that clip. **Root**, **+3rd**, **+5th**, and **+Oct** play single notes on the candidate.

## Match two clips with one preset

Select **Add clip** for a second passage from the same source. Leave a gap between the clips. Each clip keeps its own stems, notes, and match.

If both clips have notes and at least 0.1 s after the last note, select **Match both clips**. This action looks for a candidate that fits both passages. **Compare both** selects which search modes run, not how many clips they use.

**Play Reference** and **Play Candidate** use the clip that was selected at the start. **Save As** writes the pair candidate as a new preset. Select a clip to return to its own result.

When you close PRISM, the **JOBS** tray shows the active job and the last result. If Solstice closes during separation, the tray shows **Interrupted** when you reopen it. Completed stems stay available. To separate again, mark the clip and select **Separate stems**.

## Edit the candidate

Select **Save As** in **MATCH** to keep the candidate in **My presets**. To change a single-clip candidate first, select **Load Candidate**. Solstice opens it as a draft and keeps the previous preset and its unsaved edits.

Select **Save As** to save the edited draft under a new name. Solstice then restores the previous preset. If the save fails, the draft stays open.

Select **Discard** to return to the previous preset without saving the draft. If you edited the draft, Solstice asks before it discards your changes.
