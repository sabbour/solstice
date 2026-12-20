# PRISM

PRISM helps you recreate a synth sound from a song as a new Equator2 preset. Mark the sound on a waveform beside the editor. As Solstice finds better candidates, the editor shows the new values and PRISM explains what changed. You can compare the sound, adjust the preset, and save it to **My presets**.

## Background

To recreate a synth by ear, [isolate the part](https://hqrips.miraheze.org/wiki/Recreating_synths) and listen for the oscillator waveform, filter type, and cutoff. Then listen for the envelope, modulation, unison and detune, and effects. A [spectrum analyzer and A/B playback](https://unison.audio/how-to-recreate-your-favorite-sounds/) show and play the differences as you change the controls.

PRISM plays the detected notes through the [hosted plugin](VST3_HOST.md) and compares the result with the reference. A dark source and a bright source through a low-pass filter can sound alike. PRISM reports what it measures in the audio and which controls it chose for the new preset.

## Behavior

### Open the panel and choose audio

The **PRISM** entry in the top bar opens and closes the panel. The entry shows a badge with the number of running PRISM jobs. The panel is 390 logical pixels wide on the right. On the fixed editor canvas, the canvas grows by the panel width, so the editor page keeps its layout at a smaller window scale. Below the narrow breakpoint, the panel becomes a bottom sheet. The editor stays on the current page and uses its existing controls.

The top of the panel accepts an audio file drop or a YouTube search. Only the search text goes to YouTube when you search. Search results show the title, channel, and duration. If YouTube requires sign-in, **Sign in to YouTube** opens the cookie file import. The source library shows a short list of recent sources.

YouTube search and import use three official tools: yt-dlp, Deno, and FFmpeg. Solstice does not download them for you. Before the first search, the **YOUTUBE** section lists the exact file names, versions, and licenses, and each name links to its official release file. Download the three files to one folder and select **Choose tool folder**. Your choice of the folder lets Solstice install the tools. Solstice checks the hash of each file, copies the tools to the Solstice data folder, and then shows the search. If a file is missing or changed, the panel shows the reason, and the tools that worked before stay active. Solstice checks the installed tools again before each search and import.

Type a search and select **Search** or press Return. The search runs in the background with **Cancel**, and you can edit the preset while it runs. A cancelled search shows no results. Select a result, select **I have permission to use this audio**, and then select **Import**. The permission applies only to the selected result, so a different selection clears it. Solstice downloads the audio without cookies or a sign-in, converts it to WAV, and imports it like a local file. The panel then shows its waveform, and the source shows first in **RECENT SOURCES**. A recording longer than 10 minutes does not import.

Drop a WAV file on the panel or select **Open file** to import a local source. The import runs in the background, and the panel shows the file name with **Cancel**. When the import finishes, the panel shows the source waveform, its duration, sample rate, and channels. If the file is not a valid WAV file or the copy fails, the panel shows the reason, and you can drop or open another file. The source then shows in **RECENT SOURCES**. After a restart, the list shows the cached sources again. Select a row to open the cached copy without a new import, also after the original file moves or goes away.

Select a recent source to match another instrument. PRISM uses its local copy of the audio. For clips with cached stems, PRISM uses those stems without a new download or separation. The panel shows **Cached stems**.

### Mark clips and start a match

The panel shows the source waveform and its playhead. Scrub the waveform and mark one or more clips of the same synth. Each clip covers one note or a phrase up to four seconds long. Short clips that include a note start and fade give the search more envelope data.

When you finish marking a clip, Solstice starts work in the background. Separation processes the marked clips and their edge context. Solstice picks the stem with the most energy at the pitches in the clips. The panel shows that choice as a chip. Select a different stem with one click to use the saved stems without running separation again.

The panel shows detected notes and their frequencies in Hz. Matching starts as soon as PRISM has notes for the selection. If a clip has no detected notes, change the clip or stem. The **Separate**, **Notes**, and **Match** stages appear below the waveform with a progress bar and **Cancel**.

You can edit the preset or change editor pages while Solstice works. Live preview stays available between candidate auditions. Closing the panel leaves the job active.

### Play and refine the candidate

Solstice starts from the current format 2.0.11 preset or `init MPE` if no preset is open. PRISM works with active built-in Wavetable and Noise sources. If an active source uses Sampler or Granular, choose a different preset. Solstice changes an unsaved copy and preserves read-only values and unknown bytes.

The search first tries several starting combinations. Then it improves the best combinations by changing their controls together. After each round, the real **SYNTH**, **ROUTING**, and **EFFECTS** controls show the best completed candidate. The preset name shows `*` while PRISM changes the preset. When you edit a control during the match, a pin icon shows that PRISM keeps your value. Its help reads “You set this. PRISM keeps it.”

The first bounded match compares active **Filter 1 Cutoff** with one active source **Level**. It skips an inactive field and shares one fixed render budget across the remaining trials. It keeps the one changed field with the best strict score improvement. If Filter 1 is on and the clip continues for at least 100 ms after the last note, the match also searches **Cut** and the amp envelope **R** together, because the tail after the note gives evidence for the release. The candidate then keeps both changes. The active source **Level** still searches alone and replaces that candidate if it scores strictly better. The match, panel, A/B, and **Save As** use the same candidate document and its exact values.

The prototype score compares up to four proportional positions with 512, 1024, and 2048-frame spectral magnitudes from Hann-windowed renders. The positions include the start and end. It also compares bounded 512-frame RMS envelope changes across the full render. The spectral error ignores polarity and constant phase reversal, so those differences do not dominate a same-timbre score. The envelope still measures level and loudness shape. A fixed score version uses this objective for every trial.

The bottom of the panel shows the overall match score from 0 to 100. A higher score means a closer match to the full reference audio. Once the match reaches 90, PRISM favors fewer and smaller changes as long as the score stays in that range.

While you play a candidate in A/B or audition, Solstice pauses live preview so it does not play over the candidate. The panel explains the pause. Live preview resumes when candidate playback stops.

In A/B, **Reference** and **Solstice** switch sounds at the same playback position and level. **Loop** repeats the active clip. **Root** plays the candidate at the first detected note in that clip. **+3rd**, **+5th**, and **+Oct** play 4, 7, and 12 semitones above it.

The **Changes** list shows one line for each control that PRISM changed. Each line shows the Equator2 label, `old → new` values, a short reason, and `clear` or `estimate`. The `clear` and `estimate` labels describe the strength of the audio evidence. Each changed control has a small PRISM marker. Its tooltip and the [Help strip](HELP.md) give the same reason as the list. For example: “Cut 1.0 kHz → 3.2 kHz: highs fall away above 2–3 kHz in the reference.”

Select a change to open the page, scroll to the real control, and give it focus. If Solstice has no editable field for part of the sound, an amber line names that part. The line says that the starting value stays. An **insufficient evidence** line explains why the clips do not support an estimate. For example, the clips can end before the reverb tail.

**Stop** keeps the best candidate that respects your edits. If the search has not scored one, Solstice keeps the current copy and your edits.

**Save As** stops updates to the candidate before it writes a new preset to **My presets** through the [preset library](PRESET_LIBRARY.md#edit-and-save). If the save fails, the candidate and your edits stay unsaved. The match no longer updates them.

**Discard** stops the match. If the candidate is still open, Solstice asks before it discards pinned edits. When you discard the candidate, Solstice restores the preset that was open before the match. If you already opened another preset, **Discard** leaves that preset untouched.

### Keep working during a job

Source imports and downloads, tool and model downloads, separation, note analysis, and matching run in the background. PRISM shows the current stage, progress, and estimated time left if known. The shell job tray keeps running and finished jobs available after you close PRISM. **Cancel** stops work at the next safe point. **Retry** runs the job again from its recorded inputs.

Solstice saves the six stems when each clip finishes. Note chips appear as their analysis completes. The score and Changes list update after each match round. If you open another preset, Solstice uses the normal unsaved-changes prompt. The match updates the editor until you leave the candidate. If you cancel the prompt, the candidate stays open.

If you close Solstice during a job, the job stops. On launch, the tray shows **Interrupted**. The source keeps completed stems, analysis, and match results. When you start the job again, Solstice reuses completed parts that still match the inputs.

## Rules

Solstice stores downloaded audio, local working copies, stems, and cached results in the Solstice data folder. Import, separation, note detection, and matching keep audio on your computer. The saved preset contains settings, not reference audio.

When you remove a source, Solstice disables **Retry** and cancels its jobs. After those jobs stop, Solstice removes the job records and cached source data. The original local file and saved presets stay intact.

Automatic and manual edits work on a copy. **Save As** follows the [preset editing rules](PRESET_EDITING.md#save-or-make-a-copy) and gives the result a new UUID. This copy needs a path that differs from the starting preset and the preset that was open before PRISM. A PRISM copy never goes into the Factory Library.

## Acceptance

PRISM must meet these results:

1. Import a local WAV file. Download a permitted YouTube recording. Reopen both from the source library after restart. The downloaded audio and stems for processed clips exist in the Solstice data folder.
2. Mark two nonadjacent clips of the same synth. Separation starts without another action and processes just those clips and their context. The automatic stem chip selects the stem with the strongest target pitches. Change the stem with one click. Solstice reuses the stems and updates the notes and match.
3. Analyze a clip with a single known note and a clip with two overlapping notes. The note chips show the single pitch and its frequency, and both pitches for the overlapping notes. Matching starts automatically.
4. Edit and audition a preset during source import, downloads, separation, note analysis, and matching. Play a candidate during matching. Live preview pauses and resumes when candidate playback stops. Cancel each job from the tray. The job stops, the tray keeps its outcome, and the preset edits remain. Close Solstice during a new separation job after one of two clips finishes. On launch, the job stays stopped. When you start separation again, Solstice reuses the first clip and separates the second.
5. Render two clean clips from a known Wavetable preset with an active low-pass filter. Start from a copy with different `Cut` and `R` settings. Score at least 90 and change no more than two controls. `Cut` is within 10% of the reference in Hz. `R` is within 50 ms of the reference release time. Save the result without manual edits.
6. Open PRISM beside **SYNTH** and run a match. The top bar badge counts the running jobs. The score and Changes list update with the real controls. The preset name shows `*`. Select a changed control on another editor page. The page opens and the control gains focus. The marker, tooltip, and Help strip identify the change. Below the narrow breakpoint, PRISM becomes a bottom sheet.
7. During a match, edit a control. The next candidate keeps the pinned value. Stop the match. Solstice keeps the best completed candidate that respects the pin. A/B switches at the same loop position. **+5th** plays seven semitones above **Root**.
8. Reopen a saved match from **My presets** for editing. The result has a new UUID. Force a save error during another match. The candidate stays unsaved and no longer receives updates. The starting preset and Factory Library files keep their original bytes.
9. Pin a control and select **Discard**. Decline the prompt and keep the edit. Select **Discard** again and accept. Solstice restores the preset from before the match. Start another match and open a different preset through the unsaved-changes prompt. Discard the old match. The newer preset stays open.
10. Observe network traffic during import, separation, and matching. No request contains audio or stems. Once the local models are ready, disconnect the network. Separation, note detection, matching, and playback still work on a local file. Remove the source during a job. **Retry** becomes unavailable. The job records and cached source data disappear after the job stops. The saved preset and original local file stay intact.

## Delivery

PRISM uses editable fields and host state readback from [Phase 4](https://github.com/sabbour/solstice/issues/6). The [preset library](https://github.com/sabbour/solstice/issues/57) supplies starting presets and **Save As**.

| Feature | Issue | Release | Design | What it adds |
| --- | --- | --- | --- | --- |
| PRISM | [#68](https://github.com/sabbour/solstice/issues/68) | 0.2.0 | [PRISM design](../design/prism.md) | One editor panel for audio clips, automatic matching, and preset changes. |

The current build has the source import and the first part of [Mark clips and start a match](#mark-clips-and-start-a-match) for up to two clips. Drag across the source waveform to mark one clip of up to four seconds. With the keyboard, the arrow keys move the clip, Shift and the arrow keys change its end, and Return marks it. Solstice then separates that clip on the CPU in the background. The first separation downloads the 136 MB HTDemucs model to the Solstice data folder. The activity row shows the clip with **Cancel**, and a failure shows its reason in the error banner. When the separation finishes, **STEMS** shows the six stems that Solstice saved for the clip. The activity row then shows **Choosing the stem** with **Cancel**. Solstice finds the stable pitches of the clip in the source mix and selects the stem with the most energy at those pitches, also when another stem is louder. The caption below the chips says "PRISM chose Piano. It has the most energy at the clip pitches." If the clip has no stable pitch, Solstice selects **Other**, and the caption says "PRISM chose Other as an estimate. The clip has no stable pitch." The chosen stem then goes on to note analysis and the match, as if you selected it. One click on another chip selects that stem from the saved stems without a new separation, and your choice replaces the automatic one. If you cancel the choice, no stem is selected and you select one. If the choice cannot run, for example because the note model did not download, the error banner gives the reason, and you select the stem. Each clip gets its own choice from its own audio. A new clip replaces the selected clip and its stem list. A mark of the same range again uses the saved stems and chooses again.

After you mark the first clip, **Add clip** adds a second clip of the same source. The chips **Clip 1** and **Clip 2** below the waveform select a clip, and the waveform shows both clips. A drag or the keyboard marks the selected clip. The two clips must not overlap or touch. If they do, the error banner asks you to leave a gap, and nothing starts. Each clip keeps its own stems, notes, match, candidate, and **Save As** name. Select a clip to show its results again without new work. Solstice separates, analyzes, and matches only the selected clip, and each match uses only the audio and notes of that clip. It never joins the two clips. While a job runs, you cannot select the other clip. **Cancel** stops the job of the selected clip, and the other clip keeps its results. A clip switch stops playback. If you edit the editor preset, the match of each clip becomes old, and the panel asks you to match again when you select it. Save As checks the clip, so a candidate from the other clip is never saved.

When you select a stem, or Solstice chooses one, Solstice finds its notes with the Basic Pitch model on the CPU in the background. The first analysis downloads the 230 kB model to the Solstice data folder. The activity row shows the stem with **Cancel**. When the analysis finishes, **NOTES** shows the number of notes and one line for each of the first six notes. Each line gives the pitch, the frequency in Hz, and the start and end time in the source, for example “A4, 440.0 Hz, 0:12.05 to 0:12.62”. If the stem has no notes, an amber message asks you to mark another clip or select another stem. If you cancel the analysis, the panel tells you to select the stem again. A different stem, a new clip, or a different source removes the old notes at once, so the panel never shows notes from other audio.

When the selected stem has notes, Solstice starts a short match at once. The activity row shows **Matching Filter 1 Cutoff** with **Cancel**. Solstice plays the notes through its own synth engine offline, at the clip length and without the live audio output. It plays the current editor preset first and then tries up to eight other **Filter 1 Cutoff** values. **MATCH** then shows the score of the editor preset and the best score, for example "Score 48 → 96", and the change, for example "Filter 1 Cutoff 105 Hz → 1.5 kHz". If Filter 1 is on and the clip continues for at least 100 ms after the last note, Solstice also finds **Amp Envelope Release**. It tries up to eight **Cut** values, then up to eight **R** values, and then up to eight **Cut** values again if **R** changed. It also tries up to four source **Level** values from the editor preset and keeps the better of the two candidates. **MATCH** then shows one line for each changed control, for example "Filter 1 Cutoff 105 Hz → 1.1 kHz" and "Amp Envelope Release 8 ms → 0.39 s". If the clip ends sooner after the last note, it has no release evidence, so **R** keeps its value. If no value scores better, the panel says that **Filter 1 Cutoff** stays at its value. If Filter 1 is off, as in `init MPE`, its cutoff has no effect on the sound. Solstice then plays nothing and asks you to choose a preset with Filter 1 on. The editor preset, the stem, and the source keep their bytes, so the result is only a candidate. If you edit the preset during the match or while the panel shows its result, the panel drops the result and asks you to select the stem again. If you cancel the match, select the stem again to run it again with the same notes. When **MATCH** shows a better value, **Save As** beside the score opens the **SAVE AS** panel with the open preset name and " PRISM" after it. The save writes the candidate as a new preset with a new UUID to **My presets**. The editor preset and its unsaved edits stay open and unchanged. A name that exists, also the name of the open preset, shows an error, so the candidate never replaces a preset. Solstice checks that the editor preset and the selected stem are still those of the match when you select **Save As** and again when you save. If one changed, Solstice does not save and asks you to match again. **Cancel** writes nothing, and the candidate stays in **MATCH**. After the save, the caption names the new preset. When **MATCH** shows a better value, **Play Reference** and **Play Candidate** play the selected stem and the candidate at the same level. Nothing plays until you select one. Solstice renders the candidate once more with the detected notes when the match ends, so playback uses only local audio. The audio goes to the live audio output in place of live preview. The editor preset stays as it is, and held notes stay with the live engine. Playback uses the output level, so a muted output plays nothing, and a level change applies at once. The caption says that live sound is paused, and live sound comes back when playback stops. A switch from one to the other keeps the playback position. **Loop** beside **Stop** is off at first, so playback stops at the end of the clip. With **Loop** on, the sound plays from the start of the clip again after its end until you select **Stop**. A change of **Loop** during playback keeps the sound and its position, and **Loop** stays as you set it for later results and clips. **Stop** ends playback. Playback also stops when you select **Save As**, close the panel, select another stem or clip, open another source, or edit the editor preset. If the audio output is off, the caption says so and nothing plays. If the device changes its sample rate during playback, playback stops. A combined match and one stem choice over both clips, more controls, the note audition actions, a way to open the candidate in the editor, and the job tray come in later steps.

## Related documents

- [PRISM mocks](../../.impeccable/mocks/README.md#prism-empty): Source selection, clip marking, progress, results, and alternate states.
- [Editor interface](EDITOR_UI.md): Equator2 control labels and the analyzer.
- [Field values](FIELD_VALUES.md): Evidence, ranges, and display units for preset fields.
- [Tooltips and context help](HELP.md): How Solstice explains controls and unavailable actions.
- [VST3 auditioning](VST3_HOST.md): Offline rendering and confirmation of plugin state.
- [Preset editing](PRESET_EDITING.md): Edit boundaries and the **Save As** rules.
- [Preset library](PRESET_LIBRARY.md): Starting presets and the **My presets** folder.
