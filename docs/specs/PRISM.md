# PRISM

PRISM builds a new Equator2 preset from a sound in a song. Mark a short passage where you can hear one synth. Compare the result with the recording, play it on other notes, and edit it before you save it to **My presets**.

## Background

To recreate a synth by ear, [isolate the part](https://hqrips.miraheze.org/wiki/Recreating_synths) and listen for the oscillator waveform, filter type, and cutoff. Then listen for the envelope, modulation, unison and detune, and effects. A [spectrum analyzer and A/B playback](https://unison.audio/how-to-recreate-your-favorite-sounds/) show and play the differences as you change the controls.

A bright oscillator through a filter can sound like a darker oscillator. The recording tells you how the sound changes, but several settings can produce those changes. PRISM plays the detected notes through the Solstice engine and compares the sounds. The goal is a playable instrument that also sounds right on notes outside the clip.

## Behavior

### Open PRISM and choose audio

The **PRISM** entry in the top bar opens PRISM as a full page, like **SYNTH**, **SEABOARD**, and **INSTALL**. The entry shows a badge with the number of running PRISM jobs. The PRISM page uses the full editor canvas, so the editor pages keep their full width when you go back to them. At the normal width, the page has two areas. The source column at the left holds the audio drop target, YouTube, and **RECENT SOURCES**. The work area beside it shows the waveform and the clip chips above two columns: the stems and notes, and the match. Below the narrow breakpoint, the page shows one column in the order of the work. To leave PRISM, select an editor tab, **INSTALL**, or the preset name. **PRESETS** keeps PRISM as the page to go back to, so PRISM shows again when **PRESETS** closes. When a page replaces PRISM, the keyboard focus goes to the **PRISM** entry.

The source column accepts an audio file drop, a YouTube search, or a pasted YouTube link. Only the search text goes to YouTube and YouTube Music when you search. The result thumbnails then load from the YouTube image server, i.ytimg.com. Some videos need a YouTube sign-in. The sign-in line below the **YOUTUBE** title shows the saved sign-in and **Sign in to YouTube** or **Sign out**. The source library shows a short list of recent sources.

The **YOUTUBE** search field shows as soon as PRISM opens. Search and import use three official tools: yt-dlp, Deno, and FFmpeg. Until they are installed, the caption below the field tells you that the first search downloads them. The first search or import downloads the pinned release files from GitHub into the Solstice data folder. The download shows as **Downloading the YouTube tools** in the activity row and in the **JOBS** tray, with **Cancel**. Solstice checks the hash of each downloaded file and of each extracted tool before it makes the tools active. When the tools are ready, Solstice runs the search or import that started the download. **Cancel** or a failed download drops that request, and the page shows the reason for a failure. Later searches and imports use the installed tools without a new download. yt-dlp unpacks its Python files into a temp folder each time it starts. Solstice gives each start a private temp folder beside the tools and removes it when the process stops, because Windows App Control can block a DLL in the user temp folder. Solstice checks the installed tools again before each search and import. Local WAV import does not need the tools.

Type a search and select **Search** or press Return. Solstice searches YouTube and YouTube Music in the background with **Cancel**, and you can edit the preset while it runs. A cancelled search shows no results. Up to six results show, one for each video. Each row shows a thumbnail, the title, the channel, the duration, a **YouTube** or **YouTube Music** badge, and **Import**. YouTube Music search gives only the title of a song. If YouTube search finds the same video, the row uses its channel and duration. Otherwise the row shows **Unknown channel** and no duration. Artist and album results do not show. The rows show at once, and each thumbnail shows when it loads. A thumbnail that does not load leaves an empty frame, and the row still works. A video that both searches find shows the **YouTube Music** badge. A pasted link to one youtube.com, youtu.be, or music.youtube.com video shows one row at once, without a search. A link to a playlist, a channel, or another site shows a message and does not go to YouTube as search words.

Import needs your permission for that exact recording. Select a row, select **I have permission to use this audio**, and then select **Import** on that row. **Import** on a row without permission selects the row and asks for permission. The permission applies only to the selected row, so a different selection clears it. Solstice downloads the audio, converts it to WAV, and imports it like a local file. The page then shows its waveform, and the source shows first in **RECENT SOURCES**. A recording longer than 10 minutes does not import.

Without a saved sign-in, the download sends no cookies. YouTube can then ask for a sign-in, for example as a check that you are not a bot. The page then shows the reason, and **Sign in to YouTube** on the sign-in line gets the primary style. Select it to open the **Sign in to YouTube** page. The page shows the Google sign-in page of YouTube in a browser view, the same sign-in as in Mizan. Sign in there with your Google account. When the page finds an active YouTube sign-in, it saves it and closes, and the refused import runs again. **Cancel** closes the page and saves nothing. Solstice keeps the sign-in encrypted for your Windows user account. Each import gives the download a separate copy of the cookies and deletes it when the download stops. When PRISM opens with a saved sign-in, it loads YouTube once in a hidden view to keep the sign-in current. **Sign out** deletes the saved sign-in and the cookies of the sign-in browser view. If YouTube does not accept the saved sign-in, the page says so, and **Sign in to YouTube** replaces **Sign out** until you sign in again. Search never sends cookies.

Drop a WAV file on the page or select **Open file** to import a local source. The import runs in the background, and the page shows the file name with **Cancel**. When the import finishes, the page shows the source waveform, its duration, sample rate, and channels. If the file is not a valid WAV file or the copy fails, the page shows the reason, and you can drop or open another file. The source then shows in **RECENT SOURCES**. After a restart, the list shows the cached sources again. Select a row to open the cached copy without a new import, also after the original file moves or goes away.

Select a recent source to match another instrument. PRISM uses its local copy of the audio. For clips with cached stems, PRISM uses those stems without a new download or separation. The page shows **Cached stems**.

### Mark clips and start a match

The page shows the source waveform and its playhead. Mark one or two separate clips of the same synth, each up to four seconds long. Include the start and fade of a note. A second pitch helps PRISM tell the oscillator and filter apart.

When you finish marking a clip, Solstice starts work in the background. Separation processes the marked clips and their edge context. Solstice picks the stem with the largest part of the energy at the pitches in the clips. Each pitch has an equal say, so a loud low pitch, such as a kick that sounds like a low note, cannot outweigh the other pitches of the synth. The page shows that choice as a chip. Select a different stem with one click to use the saved stems without running separation again.

The page shows detected notes and their frequencies in Hz. Matching starts as soon as PRISM has notes for the selection. If a clip has no detected notes, change the clip or stem. The **Separate**, **Notes**, and **Match** stages appear below the waveform with a progress bar and **Cancel**.

You can edit the preset or change editor pages while Solstice works. Live preview stays available between candidate auditions. Leaving the PRISM page leaves the job active.

### Choose the separator

PRISM can separate a clip with one of two models. **HTDemucs** is the default. It is fast and downloads on first use. **DeFormer** is an optional model from Meta. In our tests on a synth song, its stems keep the synth bass out of the keys, and HTDemucs puts both in **Other**. On the CPU, DeFormer takes about one minute for each second of audio and uses about 18 GB of memory. An HTDemucs clip takes a few seconds. Thus you choose the model for each clip, when the better stem is worth the wait.

The **SEPARATOR** row below the clip chips shows **HTDemucs** and **DeFormer**. The selected model applies to the selected clip. When you mark a clip, Solstice separates it with the model in this row. When you select the other model for a marked clip, Solstice separates that clip again with that model. It keeps the stems of each model, so a change back to a model that already separated the clip uses its saved stems at once. Each clip keeps its own model, so clip 1 can use HTDemucs and clip 2 can use DeFormer. The JOBS tray and the activity row name the model of each separation.

DeFormer finds 12 instruments, and **STEMS** shows all 12: **Drums**, **Bass**, **Vocals**, **Piano**, **Acoustic guitar**, **Electric guitar**, **Wind**, **Pitched percussion**, **Keys**, **Sitar**, **Effects**, and **Strings**. HTDemucs shows its six stems. The stem choice, notes, and match work in the same way with each stem. If the clip has no stable pitch, PRISM starts with **Other** for HTDemucs and **Keys** for DeFormer.

A DeFormer separation shows its progress. The activity row and the **JOBS** tray show a progress bar and the stage: **Downloading DeFormer**, **Installing DeFormer**, and then **Separating with DeFormer** with the share of the model that is done.

DeFormer and its weights use the [CC BY-NC 4.0 license](https://huggingface.co/facebook/DeFormer), which permits noncommercial use. Solstice is a noncommercial project, so it downloads DeFormer on first use, like HTDemucs. The first DeFormer separation downloads about 330 MB to the Solstice data folder: a private Python runtime from python.org, PyTorch for the CPU, the DeFormer source files from GitHub, and the DeFormer-S weights from Hugging Face. The installer does not include them. Solstice checks the size and hash of each file before it uses it. The download shows as **Downloading DeFormer** in the activity row and the **JOBS** tray, with **Cancel**. Later DeFormer separations use the local files without a network connection. Before a DeFormer separation, Solstice checks for free memory. If the computer has too little, the page says so and suggests HTDemucs.

### Play and refine the candidate

Every match starts from the blank document that **New** creates. You can leave any preset open, even a sampler with unsaved edits. PRISM never uses a factory, user, or open preset as a starting sound. It never searches a library for the nearest preset.

For example, a pluck can start bright and lose its high harmonics before its volume falls. PRISM tries different waves and a filter that closes as the note decays. It compares the attack, tone, movement, width, and fade of each result with the clip. A strong echo gives it a reason to try delay. If the clip ends at note-off, PRISM still matches the note and marks the release as uncertain.

PRISM builds the sound with built-in waves, noise, unison, filters, envelopes, modulation, and effects. A dense mix of instruments or a voice through a vocoder can leave too little evidence for one synth. If PRISM cannot follow one consistent sound, it asks you to select a clearer clip or another stem. A chord from one synth can still give a match.

**Match both clips** finds one preset for both passages. Each clip counts equally. PRISM plays the clips separately and shows each score beside the combined result. A candidate must sound at least as close as the blank sound on each clip. If no change improves the combined result, PRISM keeps the blank sound and explains the result.

The match column shows the best complete result so far. The score runs from 0 to 100. A higher score means a closer sound across the full clips after a level and start-time adjustment. The score measures sound, not the chance that PRISM found the original controls. The score, changes, playback, and saved settings belong to the same result.

**Open Candidate** opens the result as an unsaved preset. Until then, the match leaves the editor alone. The editor keeps the earlier document, its file state, and your unsaved edits for your return. While the match continues, the real controls show each better result. If you edit the candidate, PRISM pins your value. The pin reads “You set this. PRISM keeps it.”

While you play a candidate in A/B or audition, Solstice pauses live preview so it does not play over the candidate. The page explains the pause. Live preview resumes when candidate playback stops.

In A/B, **Reference** and **Solstice** switch sounds at the same playback position and level. **Loop** repeats the active clip. **Root** plays the candidate at the first detected note in that clip. **+3rd**, **+5th**, and **+Oct** play 4, 7, and 12 semitones above it.

The **Changes** list shows one line for each control that PRISM changed. Each line shows the Equator2 label, `old → new` values, a short reason, and `clear` or `estimate`. The `clear` and `estimate` labels describe the strength of the audio evidence. Each changed control has a small PRISM marker. Its tooltip and the [Help strip](HELP.md) give the same reason as the list. For example: “Cut 1.0 kHz → 3.2 kHz: highs fall away above 2–3 kHz in the reference.”

Select a change to open its page and focus the control. Each change starts at the blank value. Bleed can hide resonance, decay, sustain, delay level, and reverb. PRISM marks those choices as estimates and keeps neutral settings where a change gives no audible improvement. An amber line explains missing evidence or a sound that the available controls cannot make.

**Stop** keeps the best complete match that respects your pins. If none exists, the candidate keeps your edits without a score. A new clip or stem cancels the old search.

**Save As** stops updates to the candidate before it writes a new preset to **My presets** through the [preset library](PRESET_LIBRARY.md#edit-and-save). If the save fails, the candidate and your edits stay unsaved. The match no longer updates them.

**Discard** stops the match. If the candidate is still open, Solstice asks before it discards pinned edits. When you discard the candidate, Solstice restores the preset that was open before the match. If you already opened another preset, **Discard** leaves that preset untouched.

### Keep working during a job

Source imports and downloads, tool and model downloads, separation, note analysis, and matching run in the background. PRISM shows the current stage, progress, and estimated time left if known. The shell job tray keeps running and finished jobs available after you close PRISM. **Cancel** stops work at the next safe point. **Retry** runs the job again from its recorded inputs.

Solstice saves the six stems when each clip finishes. Note chips appear as their analysis completes. The score and Changes list update after each match round. If you open another preset, Solstice uses the normal unsaved-changes prompt. The match updates the editor until you leave the candidate. If you cancel the prompt, the candidate stays open.

If you close Solstice during a job, the job stops. On launch, the tray shows **Interrupted**. The source keeps completed stems, analysis, and match results. When you start the job again, Solstice reuses completed parts that still match the inputs.

## Rules

Solstice stores downloaded audio, local working copies, stems, and cached results in the Solstice data folder. Import, separation, note detection, and matching keep audio on your computer. The saved preset contains settings, not reference audio.

Solstice never puts DeFormer, its weights, or its Python runtime in Git or the installer. They download only when you first select DeFormer, and they stay in the Solstice data folder. The notices list the CC BY-NC 4.0 terms of DeFormer, so the use stays noncommercial.

When you remove a source, Solstice disables **Retry** and cancels its jobs. After those jobs stop, Solstice removes the job records and cached source data. The original local file and saved presets stay intact.

**Save As** follows the [preset editing rules](PRESET_EDITING.md#save-or-make-a-copy). It writes a new UUID to an unused path in **My presets**. A name conflict leaves the existing preset intact. The result uses the built-in sounds and plays after you remove the source.

## Acceptance

PRISM must meet these results:

1. Import a local WAV file. Download a permitted YouTube recording. Reopen both from the source library after restart. The downloaded audio and stems for processed clips exist in the Solstice data folder.
2. Mark two nonadjacent clips of the same synth. Separation starts without another action and processes just those clips and their context. The automatic stem chip selects the stem with the largest part of the energy at the target pitches. Change the stem with one click. Solstice reuses the stems and updates the notes and match.
3. Analyze a clip with a single known note and a clip with two overlapping notes. The note chips show the single pitch and its frequency, and both pitches for the overlapping notes. Matching starts automatically.
4. Edit and audition a preset during source import, downloads, separation, note analysis, and matching. Play a candidate during matching. Live preview pauses and resumes when candidate playback stops. Cancel each job from the tray. The job stops, the tray keeps its outcome, and the preset edits remain. Close Solstice during a new separation job after one of two clips finishes. On launch, the job stays stopped. When you start separation again, Solstice reuses the first clip and separates the second.
5. Match the same clips with no preset open, then with a factory preset and an edited user sampler open. Use the same search seed and trial count. All three runs produce identical sound settings. Repeat with empty preset folders. The match reads zero library presets and needs no active filter. A clip without a tail still contributes to the pair.
6. Start a match and switch to **SYNTH** and back. The badge counts the job. The editor keeps its document until **Open Candidate**. Then the preset name shows `*` and each better result updates the score, changes, and controls together. Select a changed control on another page. The marker, tooltip, and Help strip identify the change. At narrow widths, PRISM shows one column.
7. Edit the open candidate. The next result keeps the pinned value. Stop the match. Solstice keeps the best completed candidate that respects the pin. A/B switches at the same loop position. **+5th** plays seven semitones above **Root**.
8. Reopen a saved match from **My presets**. The result has a new UUID. Force a save error during another match. The candidate stays unsaved and receives no more updates. The earlier preset and library files keep their original bytes.
9. Pin a control and select **Discard**. Decline the prompt and keep the edit. Select **Discard** again and accept. Solstice restores the preset from before the match. Start another match and open a different preset through the unsaved-changes prompt. Discard the old match. The newer preset stays open.
10. Observe network traffic during import, separation, and matching. No request contains audio or stems. Once the local models are ready, disconnect the network. Separation, note detection, matching, and playback still work on a local file. Remove the source during a job. **Retry** becomes unavailable. The job records and cached source data disappear after the job stops. The saved preset and original local file stay intact.
11. Select **DeFormer** for a marked clip on a computer without DeFormer. The activity row shows **Downloading DeFormer** with **Cancel**, and then Solstice separates the clip with DeFormer. The tray names DeFormer. Select **HTDemucs** again. Solstice shows the saved HTDemucs stems without a new separation. Mark a second clip with HTDemucs. Each clip keeps its own model. Disconnect the network and separate another clip with DeFormer.

### Sound and speed

The [release tests](../design/prism.md#judge-the-sound-on-notes-the-search-never-hears) use recordings and notes outside the development set. These are release targets. The current prototype measures sound in Solstice. Equator2 playback remains a release test.

1. Match 40 sounds from blank. On new notes, close at least 80% of the audible difference between the blank sound and the exact instrument. At least 32 sounds must pass with clean input. At least 24 must pass after mixing and separation. Count each sound once across five runs.
2. In one short session, listen to 12 single-synth clips from at least eight songs. For each reference, compare two level-matched results in random order with hidden names. Pick the closer sound and mark which results sound like the same kind of instrument. You are the sole listener. PRISM must beat an equal-time random search on at least ten clips and match the sound family on at least nine.
3. Open all 52 test presets in Equator2. At least 47 must keep the match within the [playback limits](../design/prism.md#prove-the-saved-result-in-equator2). A failure blocks release.
4. On the 12-thread ARM64 test computer, make the first complete result playable within 10 seconds after note analysis. The default search lasts at most 60 seconds. The longest search lasts at most 120 seconds. Live playback must report zero underruns.

## Delivery

PRISM uses editable fields from [Phase 4](https://github.com/sabbour/solstice/issues/6). The [preset library](https://github.com/sabbour/solstice/issues/57) saves the result.

| Feature | Issue | Release | Design | What it adds |
| --- | --- | --- | --- | --- |
| PRISM | [#68](https://github.com/sabbour/solstice/issues/68) | 0.2.0 | [PRISM design](../design/prism.md) | One full page for audio clips, automatic matching, and preset changes. |
| DeFormer separator | [#495](https://github.com/sabbour/solstice/issues/495) | 0.2.0 | [DeFormer separator design](../design/phase-495-deformer-option.md) | A choice of HTDemucs or DeFormer for each clip, 12 DeFormer stems, and separation progress. |

### Current prototype

The current build has the source import and the first part of [Mark clips and start a match](#mark-clips-and-start-a-match) for up to two clips. Drag across the source waveform to mark one clip of up to four seconds. With the keyboard, the arrow keys move the clip, Shift and the arrow keys change its end, and Return marks it. Solstice then separates that clip on the CPU in the background. The first separation downloads the 136 MB HTDemucs model to the Solstice data folder. The activity row shows the clip with **Cancel**, and a failure shows its reason in the error banner. When the separation finishes, **STEMS** shows the six stems that Solstice saved for the clip. The activity row then shows **Choosing the stem** with **Cancel**. Solstice finds the stable pitches of the clip in the source mix and selects the stem with the largest part of the energy at those pitches, also when another stem is louder. At each pitch, each stem gets its part of the energy at that pitch, and the stem with the largest mean part wins. A pitch with much energy therefore counts as much as a quiet pitch. In a real song, the mix often has a long low note at the pitch of the kick. The kick has more energy at that one pitch than a synth has at all of its pitches, but the synth still wins because it holds more of the pitches. The caption below the chips says "PRISM chose Piano. It has the largest part of the energy at the clip pitches." If the clip has no stable pitch, Solstice selects **Other**, and the caption says "PRISM chose Other as an estimate. The clip has no stable pitch." The chosen stem then goes on to note analysis and the match, as if you selected it. One click on another chip selects that stem from the saved stems without a new separation, and your choice replaces the automatic one. The chips stay available while PRISM chooses the stem or works on the notes or the match. A click then stops that work, and the stem that you select goes on to note analysis and the match. If you cancel the choice, no stem is selected and you select one. If the choice cannot run, for example because the note model did not download, the error banner gives the reason, and you select the stem. Each clip gets its own choice from its own audio. A new clip replaces the selected clip and its stem list. A mark of the same range again uses the saved stems and chooses again.

After you mark the first clip, **Add clip** adds a second clip of the same source. The chips **Clip 1** and **Clip 2** below the waveform select a clip, and the waveform shows both clips. A drag or the keyboard marks the selected clip. The two clips must not overlap or touch. If they do, the error banner asks you to leave a gap, and nothing starts. Each clip keeps its own stems, notes, match, candidate, and **Save As** name. Select a clip to show its results again without new work. Solstice separates, analyzes, and matches only the selected clip, and each match uses only the audio and notes of that clip. It never joins the two clips. While a job runs, you cannot select the other clip. **Cancel** stops the job of the selected clip, and the other clip keeps its results. A clip switch stops playback. If you edit the editor preset, the match of each clip becomes old, and the page asks you to match again when you select it. Save As checks the clip, so a candidate from the other clip is never saved.

When you select a stem, or Solstice chooses one, Solstice finds its notes with the Basic Pitch model on the CPU in the background. The first analysis downloads the 230 kB model to the Solstice data folder. The activity row shows the stem with **Cancel**. When the analysis finishes, **NOTES** shows the number of notes and one line for each of the first six notes. Each line gives the pitch, the frequency in Hz, and the start and end time in the source, for example “A4, 440.0 Hz, 0:12.05 to 0:12.62”. If the stem has no notes, an amber message asks you to mark another clip or select another stem. If you cancel the analysis, the page tells you to select the stem again. A different stem, a new clip, or a different source removes the old notes at once, so the page never shows notes from other audio.

The prototype changes cutoff, release, or source level in an editor copy. It tests the path from detected notes to a saved candidate. The [implementation history](../design/prism.md#slice-g-prism-panel) records its field limits and pair test.

**Play Reference** and **Play Candidate** share a playback position. **Loop** starts off. A switch keeps the position and loop choice. Playback follows the output level and stops on a device rate change. The note buttons play the first note for 0.25 to 2 seconds with one second for release. Each note plays once. A note above MIDI 127 is unavailable.

Direct **Save As** leaves the editor open. **Open Candidate** keeps the previous document in memory. After a successful save or discard, Solstice restores that document with its edits. If you leave the candidate and the earlier document has edits, each document gets its own unsaved-changes prompt. **Cancel** keeps the current document open.

When you leave the PRISM page, the jobs keep running. While a job runs, the **PRISM** entry in the top bar shows a badge with the number of running jobs. A **JOBS** tray below the top bar shows the job that runs now with its detail and **Cancel**. It also shows the result of the last job that ended: **Done**, **Stopped**, or **Failed** with its reason. **Cancel** in the tray stops the same job as **Cancel** on the page, and the tray shows **Cancelling** until the job stops. A click on **Cancel** after that job ended never stops the next job. Open PRISM to see the result. The tray hides while the PRISM page shows. It shows on every other page, also on **PRESETS** and **INSTALL**. The close button hides the tray until the next job starts or ends. Leaving the PRISM page stops the audio that plays and a note that renders for playback. It does not stop other jobs. The tray keeps the last result in memory only, so a restart does not show it.

If Solstice closes while it separates a clip, the next start shows that separation in the **JOBS** tray as **Interrupted**. The tray shows the row before you open PRISM. The row says "Separating a clip" and gives no source or file name. No job runs, so the tray says "0 running" and the **PRISM** entry shows no badge. Solstice does not start the separation again on its own and does not offer **Cancel**. The original audio, the preset files, and the stems of each clip that finished stay unchanged. The close button of the row removes the row, and the row does not come back. If more than one separation stopped in this way, the tray shows the newest one, and the next start shows the next one. More than one Solstice process can use the same data folder. Solstice shows a separation as **Interrupted** only after the process that ran it has exited, so a separation that runs in another Solstice process stays as it is.

**Retry** on the **Interrupted** row separates the same clip of the same source again, so you do not have to mark it again. Solstice first checks that the source is still in the data folder, that its audio is the same audio, that the clip fits in the source, and that the separation model and its settings did not change. If one check fails, nothing starts, the row stays without **Retry**, and the tray gives the reason. During the separation, the tray shows the job with **Cancel**, as for a clip that you marked. Retry keeps the selected source, clip, stem, notes, match, and editor preset as they are. If the clip already has six complete stems, Solstice uses them and does not load the model or write the stems again. When the job ends, mark the clip to use its stems. If Solstice closes during the Retry, the next start shows the row again with **Retry**. A separation that stopped in an earlier version of Solstice shows without **Retry**, so you open the source and mark the clip again. If two Solstice processes show the same row, only the first **Retry** starts a separation. The other process starts nothing and says that another Solstice process took the job. **Interrupted** rows for other jobs, a list of all finished jobs, and progress bars come in later steps.

## Related documents

- [PRISM mocks](../../.impeccable/mocks/README.md#prism-empty): Source selection, clip marking, progress, results, and alternate states.
- [Editor interface](EDITOR_UI.md): Equator2 control labels and the analyzer.
- [Field values](FIELD_VALUES.md): Evidence, ranges, and display units for preset fields.
- [Tooltips and context help](HELP.md): How Solstice explains controls and unavailable actions.
- [VST3 auditioning](VST3_HOST.md): Offline rendering and confirmation of plugin state.
- [Preset editing](PRESET_EDITING.md): Edit boundaries and the **Save As** rules.
- [Preset library](PRESET_LIBRARY.md): **Save As** and the **My presets** folder.
