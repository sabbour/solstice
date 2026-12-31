# PRISM match quality

You want the synth from a song to sound right when you play your own melody. In **Best Match**, PRISM compares presets from your library with sounds it creates from scratch. You can audition the closest matches, change the notes and save the sound you prefer.

## Background

This is the proposed next phase of [PRISM](PRISM.md). Today, **Factory** starts from installed presets. **From scratch** predicts a new patch. Both modes play the detected notes and adjust the sound. **Compare both** keeps the results separate so you can hear what each mode found.

A good match on one note can fail on the next. For example, a pluck can start correctly but leave a faint metallic sound under a held note. A louder reverb can hide the difference on the original clip and overload the output on a chord. The saved preset needs to work in both situations.

## Behavior

### Choose where to start

**Best Match** gives both searches the same marked clips, notes and pins. They share one time limit. PRISM compares the sounds they produce and shows up to three distinct results in one list. Each result identifies its source. A Factory result also names the original preset and its Soundpack.

**Factory** searches by sound. An installed preset can qualify even if the model never saw its name during training. After a Soundpack changes, PRISM updates its local search index. You can keep matching while it adds new entries. A removed preset cannot start a new match.

**From scratch** tries several ways to make the sound without a factory preset. For example, a bright attack can come from a short filter sweep or a second source. Each starting patch must respect the same pinned controls. If a pin rules out one approach, PRISM tries the other valid starts.

You can still choose either mode alone or use **Compare both** for separate results. **Best Match** becomes the default for new desktop users after acceptance. Solstice keeps an existing mode preference. The command line accepts `--mode best` and keeps `factory` as its default so existing scripts get the same search.

### Compare the sound

PRISM compares the start of a note, its sustained tone and the sound after release. It also compares pitch movement, harmonics, stereo width, noise and echoes. A closer attack cannot hide a new continuous buzz under the note. Noise that belongs to the reference must remain audible.

The comparison adjusts listening levels without changing the saved preset. PRISM checks both output channels before that adjustment. A render with a nonfinite sample or a peak above full scale cannot win. PRISM must not turn down the comparison to hide an overload.

For two marked clips, PRISM plays the same preset on both passages. Each passage counts equally. A refinement must improve the combined result without making either passage worse. The result shows both scores so you can hear where the difference remains.

### Keep or reject a result

The existing [time limit and playback controls](PRISM.md#mark-clips-and-start-a-match) apply once per match. **Stop and keep** retains the best completed result. **Cancel** leaves the editor unchanged. You can listen to each result before you load or save it.

If one search fails, **Best Match** identifies the unavailable mode and labels results from the other mode. It does not claim to have compared both. A request for a single mode never switches modes. If no valid result exists, PRISM explains why and keeps the open preset intact.

## Rules

Matching runs locally on the CPU with the installed models. It needs no first-use model download. Reference audio, Soundpack contents and the search index stay on the computer. The [PRISM data rules](PRISM.md#rules) apply to training and evaluation.

PRISM edits copies and preserves pinned values and unrelated preset data. **Save As** writes a new preset. The result must play after you remove the reference recording. A preset that uses installed samples still needs those samples.

## Acceptance

1. Match a known sound with each mode. Compare the saved results on a second phrase that neither search received. Record the starting and final results separately.
2. Install a Soundpack outside the training set. Find a matching preset without retraining. Remove the pack and repeat the search. No result can select a removed preset.
3. Pin a source and an effect control. Verify every starting patch and reopened winner against both pins. The source files and open preset must remain unchanged.
4. Compare a clean sustain with a copy that has added metallic residue. Prefer the clean match. Repeat with deliberate noise in the reference. Prefer the match that keeps that noise.
5. Reject a clipped winner even if level adjustment improves its score. Check the saved preset on new pitches, velocities and chords at the original gain.
6. Match two clips under one time limit. Reject a refinement that harms either clip. Verify ranking, distinct results, source labels, cancellation and each missing-model case offline.
7. Run the [blind listening test](PRISM.md#sound-and-speed) once on the selected release candidate. At least 10 of 12 sounds must resemble the same instrument on both passages.

## Delivery

The [phase design](../design/phase-68-prism-match-quality.md) separates scoring, Factory search, From scratch prediction and the combined result. Each improvement must beat its current counterpart before it replaces the bundled version. [#68](https://github.com/sabbour/solstice/issues/68) tracks delivery.
