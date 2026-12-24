# Match audio with PRISM

PRISM uses audio to suggest changes to the open preset. Save the suggested sound as a new preset in **My presets**. The open preset and the original audio file stay unchanged.

## Open a source

Open **PRISM** and select **Open file**, or drop a WAV file on the panel. To return to an earlier source, select it under **RECENT SOURCES**.

For YouTube, download the three files listed in the **YOUTUBE** section. The links point to the required versions of yt-dlp, Deno, and FFmpeg. Put the files in one folder and select **Choose tool folder**. Solstice checks each file before it installs the tools.

Search for a recording. Select a result, select **I have permission to use this audio**, and select **Import**.

## Listen and mark clips

Select **Play** below the waveform, or press P, to hear the whole source. **Pause** keeps your place. Click the waveform to move the playhead, or click and drag the time strip at the top of the waveform to scrub.

While the source plays, press Space at the start of the sound and press Space again at its end. Solstice marks that clip and plays it once. Press Escape after the first Space to start again. You can also drag across the waveform to mark a clip. A clip can be up to four seconds long.

**Play clip** plays the selected clip again. After separation, **Play stem** plays the selected stem of that clip.

## Separate and match a clip

1. Mark one or two clips and listen to them. Nothing separates yet.
2. Select **Separate**. Solstice separates each clip that has no stems yet, one after another.
3. Solstice selects a stem based on the pitches in the clip. Select another stem to use it without a new separation.
4. Review the pitches under **NOTES** and the suggested change under **MATCH**.
5. If the match improves, select **Save As** to write a new preset.

If you mark a separated clip again or choose the other separator for it, **Separate** shows again and separates only that clip.

The first separation downloads the HTDemucs model. The first note analysis downloads the Basic Pitch model. After those downloads, separation and note analysis run on your computer. Select **Cancel** in the activity row to stop a job.

If a stem contains no notes, select a different stem or mark another clip. If the clip has enough release tail, Solstice compares a Filter 1 Cutoff and Amp Envelope Release match with a source Level match.

## Compare the match

- **Play Reference** and **Play Candidate** switch sounds at the same playback position. **Loop** repeats the clip, and **Stop** ends playback.
- **Root**, **+3rd**, **+5th**, and **+Oct** play one note on the candidate. The last three play 4, 7, and 12 semitones above Root.

Select **Add clip** for a second passage from the same source. Leave a gap between the clips. Each clip keeps its own stems, notes, and match.

When both clips have notes and at least 0.1 s after the last note, select **Match both clips**. PRISM searches for one candidate and shows it when the combined score improves and neither clip scores worse. **Play Reference** and **Play Candidate** use the clip that was selected when the match started. **Save As** writes the pair candidate as a new preset. Select a clip to return to its own result.

When you close the PRISM panel, the **JOBS** tray shows the active job and the last result. Select **Cancel** in the tray to stop the active job.

If Solstice closes during clip separation, **JOBS** shows **Interrupted** when you reopen Solstice. Completed stems stay available. Mark the clip again and select **Separate** to start a new separation, or close the **Interrupted** row to dismiss it.

## Edit the candidate

Select **Open Candidate** in a single-clip **MATCH** to edit the suggested sound. Solstice opens it as a draft and keeps the previous preset and its unsaved edits.

Select **Save As** to save the edited draft under a new name. Solstice then restores the previous preset. If the save fails, the draft stays open.

Select **Discard** to return to the previous preset without saving the draft. If you edited the draft, Solstice asks before it discards your changes.
