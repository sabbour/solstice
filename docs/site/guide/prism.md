# Match audio with PRISM

PRISM uses audio to suggest changes to the open preset. Save the suggested sound as a new preset in **My presets**. The open preset and the original audio file stay unchanged.

## Open a source

Open **PRISM** and select **Open file**, or drop a WAV file on the panel. To return to an earlier source, select it under **RECENT SOURCES**.

For YouTube, download the three files listed in the **YOUTUBE** section. The links point to the required versions of yt-dlp, Deno, and FFmpeg. Put the files in one folder and select **Choose tool folder**. Solstice checks each file before it installs the tools.

Search for a recording. Select a result, select **I have permission to use this audio**, and select **Import**.

## Separate and match a clip

1. Drag across the waveform to mark a passage of up to four seconds.
2. When Solstice displays the six stems, select the stem that holds the synth.
3. Review the pitches under **NOTES** and the suggested change under **MATCH**.
4. If the match improves, select **Save As** to write a new preset.

The first separation downloads the HTDemucs model. The first note analysis downloads the Basic Pitch model. After those downloads, separation and note analysis run on your computer. Select **Cancel** in the activity row to stop a job.

The [public Dev build](/release-notes#public-dev-build) searches Filter 1 Cutoff and an active source Level. The result keeps one changed control. If a stem contains no notes, select a different stem or mark another clip.

## Try the controls on main

These controls are on `main`. They are not in the current Dev installer.

- **Add clip** creates a second clip slot. Mark a second passage from the same source and leave a gap between the two clips. Each clip keeps its own stems, notes, and match.
- Solstice selects a stem based on the pitches in the clip. Select another stem to use it without a new separation.
- When the clip has enough release tail, Solstice compares a match for Filter 1 Cutoff and Amp Envelope Release with a match for source Level.
- **Play Reference** and **Play Candidate** switch sounds at the same playback position. **Loop** repeats the clip, and **Stop** ends playback.
- **Root**, **+3rd**, **+5th**, and **+Oct** play one note on the candidate. The last three play 4, 7, and 12 semitones above Root.
