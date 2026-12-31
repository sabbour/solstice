# The next PRISM: Recreate the instrument behind the recording

Imagine a short synth pluck in a song. You want to play it an octave lower, hold the last note and hear the same instrument. The first few milliseconds give the pluck its bite. The filter closes as the note rings out. A quiet echo continues after you release the key.

Two presets can sound almost identical on the short note. Hold it down and one has a metallic shimmer under the tone. Play a chord and the other gets too loud. The next PRISM must tell those sounds apart, even if both score well on the original passage.

## What changes

[PRISM today](PRISM.md) already plays the detected notes through the synth and adjusts the controls. Keep that part. Give it better sounds to start from and a better way to decide which changes sound right.

| Today | Proposed change | What you hear |
| --- | --- | --- |
| Factory identifies a preset from a fixed list. | Search installed presets by how they sound. | A pluck from a new Soundpack can beat a familiar preset with the wrong decay. |
| From scratch starts with one predicted patch. | Try several ways to produce the same tone. | A poor first guess about the waveform no longer decides the entire search. |
| Compare both gives you two sets of results. | Best Match ranks the sounds together. | You can hear the closest alternatives without deciding which method to try first. |

## Behavior

### Follow one sound through Best Match

Mark the pluck and select **Best Match**. PRISM gives both searches the same clips, notes and pinned settings. They share one time limit.

**Factory** looks for the bite and decay of the pluck across the installed library. A preset recorded on a lower note can still be a good starting point. PRISM plays the closest presets with the notes from your clip before it decides which copies to adjust.

**From scratch** builds alternatives without a factory preset. One patch uses a bright sawtooth and a filter that closes quickly. Another combines a mellow tone with a short burst of noise. If you pin the waveform, PRISM keeps it and explores other ways to shape the attack.

PRISM plays each alternative, adjusts the most promising ones and returns up to three distinct sounds. The best result can come from either search. A second Factory preset can outrank every new patch. Each result names its source, including the original preset and Soundpack for a library match.

Play the results on the keyboard. Try a lower note, a harder strike and a chord. You can keep a less exact match if you prefer how it responds to your playing. **Save As** gives you an editable preset, not a recording of the phrase.

### Choose a different search

The desktop starts in **Compare both** when both modes are available. You can hear the same phrase at matched levels and choose either result. A higher score never removes the other choice. **Best Match** remains an option, as does either mode alone. The command line accepts `--mode best` and keeps `factory` as its default so existing scripts get the same search.

### Compare the sound

PRISM compares what happens over the life of a note. The same difference can be useful at one point and a defect at another.

| Listen for | What a close match preserves |
| --- | --- |
| Attack and decay | The bite of the first strike and how quickly it softens |
| Sustain and release | The body of a held note and what remains after key release |
| Tone | The balance of the fundamental and its harmonics as the filter opens and closes |
| Movement | The pitch glide, vibrato rate and depth, and changes in brightness or level |
| Noise and distortion | A deliberate noisy attack or rough tone without a new layer of fizz under the sustain |
| Space | Stereo width, the timing of each echo and the length of the reverb tail |

For the pluck, a brief noise burst can be exactly right. The same noise throughout the sustain is a different sound. A filter that removes both also removes the bite. PRISM must prefer the result that keeps the burst and loses the unwanted layer.

The comparison adjusts listening levels without changing the saved preset. PRISM checks both output channels before that adjustment. A render with a nonfinite sample or a peak above full scale cannot win. PRISM must not turn down the comparison to hide an overload.

For two marked clips, PRISM plays the same preset on both passages. Each passage counts equally. A refinement must improve the combined result without making either passage worse. The result shows both scores so you can hear where the difference remains.

### Sounds the training set must distinguish

A bright keyboard part can turn into a soft string section even when PRISM finds the right notes. The strings fill the gaps between strikes. More distortion adds treble, but the extra sound continues after each strike. The training examples must separate these differences so that PRISM can learn which one matters.

Each pair below plays the same notes at the same velocities. Both sounds take turns as the reference. This teaches PRISM to preserve a long tail or a dark tone when the player wants it.

| Presets to render | What changes between the two sounds | What to listen for |
| --- | --- | --- |
| Bright plucked keys and a sustained keyboard patch | Keep the waveform and attack. Vary decay and sustain separately. | Repeated chords have distinct strikes even when each note ends at the next strike. |
| A clean saw or pulse lead and a layered string or brass patch | Match the middle frequencies. Vary the upper harmonics and the level of the low layer. | The lead keeps its bite without extra bass. |
| A clean bright patch and a dull copy with added noise or distortion | Compare an open filter, a short noise burst and continuous distortion at similar treble levels. | The brightness follows the pitch. A noisy attack stops before the sustain. |
| A plucked bass and a soft pad in the same register | Vary attack and release on repeated and held low notes. | The bass stops between strikes. The pad stays smooth across connected notes. |
| A short mallet and a sustained organ | Keep the pitches and rhythm. Vary the level after the first strike. | A held note exposes the difference even when the short notes sound alike. |
| A dry patch and copies with longer tails | Change release, delay and reverb one at a time. | A quiet gap reveals whether the note continues, repeats or fades into the room. |

Each preset also plays a different phrase at other pitches, velocities and note lengths. A model must recognize the same instrument across performances. Clean renders and stems from permitted mixes cover the same contrasts. Song comparisons guide the choice of examples. The songs stay outside the training set.

**Factory** needs real preset pairs from the installed library. Its first four candidates must compete against a wider search on the same notes. If the wider search finds a closer sound, record where the model ranked it. If the first four already include that sound, check the score and the edits before retraining.

**From scratch** needs editable patches that isolate each difference. The set covers every supported waveform, including Pulse at different widths. It includes single sources and layers, with and without effects. A control change counts as a new example only when it changes the audio.

Training starts with sounds that pass the relevant engine comparisons. When an engine fix changes a sound, regenerate its examples before the next full run. Keep each preset, its variations and all its performances in one data split. Reserve entire Soundpacks for evaluation.

### Keep or reject a result

The existing [time limit and playback controls](PRISM.md#mark-clips-and-start-a-match) apply once per match. **Stop and keep** retains the best completed result. **Cancel** leaves the editor unchanged. You can listen to each result before you load or save it.

If one search fails, **Best Match** identifies the unavailable mode and labels results from the other mode. It does not claim to have compared both. A request for a single mode never switches modes. If no valid result exists, PRISM explains why and keeps the open preset intact.

## Rules

After a Soundpack changes, PRISM updates its local search index without retraining. Matching continues with the available entries. A removed preset cannot start a new match.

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
8. Test each contrast on unfamiliar presets in both directions. Compare known notes with detected notes. Record the initial choice, the best candidate before edits and the reopened result on a new phrase.
9. Compare score weights on identical renders before changing the search. Report note shape, whole-clip error and treble relative to the reference separately. Check the 3 to 8 kHz band on bright attacks. Reject a change that rewards extra distortion or turns a smooth pad into a pluck.

## Delivery

The [phase design](../design/phase-68-prism-match-quality.md) separates scoring, Factory search, From scratch prediction and the combined result. Each improvement must beat its current counterpart before it replaces the bundled version. [#68](https://github.com/sabbour/solstice/issues/68) tracks delivery.
