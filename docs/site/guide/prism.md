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

## Separate and match a clip

1. Mark a clip with clear notes and a short tail after the last note.
2. Choose **Factory** or **From scratch** under **MATCH MODE**.
3. Select **Start analysis**.
4. Play the chosen stem with **Play stem**.
5. If another stem contains the sound you want, select it.
6. Read the pitches under **NOTES**.
7. If a candidate is ready, compare it under **MATCH**.

A stem is one part of the mix. Solstice suggests a stem from the pitches in the clip. The current workflow starts matching as soon as the selected stem has notes. **Factory** starts from installed factory presets. **From scratch** starts from a new patch.

If you mark the clip again or change its separator, select **Start analysis** again. The activity row shows separation, note analysis, and matching. Select **Cancel** to stop the job.

If you hear no preview, try the [test tone](/guide/get-started#if-you-hear-nothing). If **NOTES** is empty, choose another stem or mark a clip with a clearer pitch. If time runs out, listen to the best candidate that finished or increase **TIME LIMIT**.

## Compare the match

- **Play Reference** and **Play Candidate** switch sounds at the same playback position. **Loop** repeats the clip, and **Stop** ends playback.
- **Root**, **+3rd**, **+5th**, and **+Oct** play one note on the candidate. The last three play 4, 7, and 12 semitones above Root.

Listen for the start of each note, its brightness, and how long it lasts after release. The score measures audio similarity. Use your ears to decide if the candidate is useful. Select **Save As** to keep it in **My presets**.

Select **Add clip** for a second passage from the same source. Leave a gap between the clips. Each clip keeps its own stems, notes, and match.

When both clips have notes and at least 0.1 s after the last note, select **Match both clips**. PRISM searches for one candidate and shows it when the combined score improves and neither clip scores worse. **Play Reference** and **Play Candidate** use the clip that was selected when the match started. **Save As** writes the pair candidate as a new preset. Select a clip to return to its own result.

When you close the PRISM panel, the **JOBS** tray shows the active job and the last result. Select **Cancel** in the tray to stop the active job.

If Solstice closes during separation, **JOBS** shows **Interrupted** when you reopen it. Completed stems stay available. To separate again, mark the clip and select **Start analysis**.

## Edit the candidate

Select **Open Candidate** in a single-clip **MATCH** to edit the suggested sound. Solstice opens it as a draft and keeps the previous preset and its unsaved edits.

Select **Save As** to save the edited draft under a new name. Solstice then restores the previous preset. If the save fails, the draft stays open.

Select **Discard** to return to the previous preset without saving the draft. If you edited the draft, Solstice asks before it discards your changes.
