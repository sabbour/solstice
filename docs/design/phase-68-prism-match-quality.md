# Phase 68 design: What to build and train for the next PRISM

Issue: [#68](https://github.com/sabbour/solstice/issues/68). Spec: [PRISM match quality](../specs/PRISM_MATCH_QUALITY.md). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## The recommendation

### Note articulation in the native search

A sustained chord can hide a melody in the energy of the whole clip. Both modes compare the energy at each note frequency and its harmonics in short stereo windows. The comparison uses the original note times because a global time shift can hide a late attack. Repeated early peaks followed by decay distinguish a rhythmic phrase from a pad. A single peak gives too little evidence.

The search compares the early level, decay and residual sound relative to each note peak. A new attack at the same pitch hides the release. A different pitch can leave usable evidence when its harmonics do not overlap the old pitch. Without release evidence, the release control stays fixed.

The detector uses the strongest of the first three harmonics in the first 80 ms. It needs early peaks with at least 20% decay at three distinct onsets. At least one third of the audible notes must meet this condition. Without a final tail, two exposed note endings or one clear rest give the search release evidence.

For an unsynced envelope, two proposals replace random draws. One adjusts the attack alone. The other scales attack, decay and release to the median note length, lowers sustain and removes wet delay. Both use the same score as the starting sound. The normal pair rules select the winner. Synthetic phrases test the score, proposals and release limits in both modes.

### Separate decay and release comparisons (#1041)

When a long release fills a rest, the reference can sound like a held note. A fixed cut in note length can also shorten a real chord. The separate envelope comparisons keep the same note times.

A short search can end after one generation. Both modes reserve the third draw for attack alone. They use the last two draws of the eight-draw population to compare decay alone and release alone. This keeps the earlier random draws available for a search that stops partway through the generation. The attack evidence and active controls determine which comparisons apply.

Decay alone uses the same time as the tight envelope. In the keyboard test, the same short release reduced total loss but made the attacks less accurate. The separate release comparison uses the geometric mean of the tight release and the starting release. PRISM caps the starting time at one median note for this calculation so a long tail cannot dominate the comparison.

### Rests between attacks (#1041)

The search checks stereo power in 10 ms blocks before the first render. It looks for a drop of 16 dB over 60 ms, relative to both the preceding 80 ms and the next attack. This separates a rest from a quiet passage. If the notes already leave a gap, the search tries a 20 ms release without changing other controls.

For a note that reaches the next attack, the drop must persist until the last 20 ms before that attack. The search can shorten one note or aligned octaves together. It leaves chords, overlapping notes and uncertain groups alone. It uses the same copy of the notes for the first sound, refinement and replay.

A long attack and echoes can still fill this gap. For a shortened note, the release comparison also limits attack to 7.5 ms and delay and reverb mix to 10%. It replaces a random draw in the first generation. Pins and envelope sync still apply.

The initial From scratch patch can have the wrong mix of sources. A short release on that patch can lose even when it helps a better mix. After two generations, From scratch tries these limits on the best patch so far. This comparison replaces one random draw and keeps all other values from that patch.

### Model training

After the engine reproduces the reference sounds, train both models again for different jobs. **Factory** needs to learn which instruments sound alike. **From scratch** needs to learn several ways to build the instrument it hears. Keep the native search that adjusts the controls. First improve how that search decides which sound to keep.

Consider a pluck with a sharp attack and a soft body. Factory can find a library preset with the right decay but too much reverb. From scratch can build a dry patch with the right tone but a slow attack. The search can fix either mistake. It cannot recover a discarded patch if the score rewards the louder reverb or misses the attack.

```text
                 Marked audio and detected notes
                              |
              +---------------+---------------+
              |                               |
     Factory: find similar sounds    From scratch: predict patches
              |                               |
       Installed presets             Different synth settings
              |                               |
              +---------------+---------------+
                              |
              Apply pins and play the same notes
                              |
             Compare attack, tone, motion and tails
                              |
              Refine the most promising candidates
                              |
                Up to three playable alternatives
```

The models propose sounds. The synth produces the audio that decides the ranking. This lets a new Soundpack compete with a generated patch even though the two models produce different kinds of predictions.

## Why a larger corpus alone did not solve it

`PrismMatch.cpp` and `PrismJointMatch.cpp` use the bundled models to choose starting sounds. The native engine renders the candidates, and `PrismSpectralScore.cpp` compares them with the recording. The existing search then adjusts controls. Keep that search fixed while comparing starting sounds.

The installed models at `380176dc` provide the baseline. File size measures the ONNX weights and graph, not peak memory.

| Mode | Bundled model | Training evidence |
| --- | --- | --- |
| Factory | [12,529,865 bytes](../../tools/prism/factory-match-model.json), about 3.13 million parameters | [1,042 mapped Equator 2 presets](prism.md#factory-training-evidence), 106,024 clean and 53,189 separated examples |
| From scratch | [115,592 bytes](../../tools/prism/scratch-match-model.json), about 27,000 parameters | [7,500 patches](../../tools/prism/scratch-match-manifest.json), 17,061 training and 5,439 validation examples |

Factory put the intended preset in its first four choices on 75.85% of clean examples but only 46.62% of separated examples. A musician usually supplies a separated stem. Report both results so an improvement on clean sounds cannot hide a loss on stems.

The Scratch pilot fits in about 116 KB. Factory has roughly 115 times as many parameters. That gap makes a larger Scratch model worth testing, but it does not explain every failure.

The [200,000-patch run](https://github.com/sabbour/solstice/issues/68#issuecomment-8216993583) supplied 600,000 examples. Training error fell while validation error rose from 34.38 to 45.75. On six development sounds, its final model improved one audio measure and worsened the other before refinement. Neither original training split contained a single Pulse example.

[Mixed batches](https://github.com/sabbour/solstice/issues/829#issuecomment-8245453636) recovered Pulse on 378 of 1,187 unseen patches. Triangle, Square and Scratch Morph suffered. A bigger dataset that repeats the same imbalance gives the model more examples of the wrong distribution.

## A. Freeze the sound and the comparison

The engine determines what a patch sounds like. First use [#237](https://github.com/sabbour/solstice/issues/237) and [#271](https://github.com/sabbour/solstice/issues/271) to identify stable sources, controls and effects. Small experiments can start on those sounds. Freeze the production corpus after the relevant parity fixes land. Regenerate affected examples whenever the engine changes their sound.

Record the engine commit, schema, asset versions, sample rate, note events, render seed and feature settings with each dataset. Split by patch identity and effective control values before rendering. Keep related variations and separated copies together. Hold out entire Soundpacks for the new-library test. Every supported waveform needs training and evaluation examples.

Create a separate development set with short plucks, sustained notes, chords, moving filters, intentional noise, stereo delays and quiet tails. Keep the [60-patch pilot and 6,000-patch acceptance set](../specs/PRISM.md#delivery) out of model selection. Use known notes first. Repeat with detected notes to distinguish a pitch error from a synthesis error.

Fit one passage, freeze the winner, save it and reopen it. Then play a different passage with new pitches, velocities and durations. Never use that passage to choose a winner for the first passage. Keep the [sealed listening examples](prism.md#one-blind-listening-test) outside all development comparisons.

## B. Measure what the listener hears

Build the first comparison without training a model. Give the existing scorer and the proposed scorer identical audio. Split the note at its onset, the end of the attack and key release. This prevents a long sustain from drowning out a short but distinctive attack in the average.

| What can go wrong | What to measure against the reference |
| --- | --- |
| A pluck turns into a pad | Time to peak, decay toward the sustained level and the release curve |
| The pitch matches but the instrument sounds hollow | Relative strengths of the harmonics and how brightness changes through the note |
| A lead sounds static | Pitch trajectory, vibrato depth and rate, and periodic changes in level or tone |
| A faint metallic layer appears | Energy between harmonics during sustain, separate from the noise burst at onset |
| Reverb hides the direct sound | Stereo width, echo spacing, direct sound level and energy after release |

Use pitch-based measurements on stable pitched notes. For chords and noise, compare energy across frequency bands instead. Keep the existing spectral comparison as a control. Log the individual differences so a developer can tell why the search preferred one patch.

Use the [residue controls](https://github.com/sabbour/solstice/issues/948#issuecomment-8248904120) to compare a clean sound, added sparkle, intentional noise and deliberate brightness. Add one defect at a time. A blinded listener ranks the pairs before the score weights change. Test those weights on different pairs. Reject a change that removes intended noise or rewards a duller attack.

Measure raw peaks before level matching. Reject invalid samples and overloads before ranking. Replay each finalist on a fixed development note pattern to catch unstable levels. This pattern is separate from the unseen evaluation passage. The [effect experiment](https://github.com/sabbour/solstice/issues/941#issuecomment-8251348550) produced a winner that peaked at 0.631 during fitting and 1.512 on new notes.

## C. Train Factory to retrieve sounds instead of names

The current classifier asks which of 1,042 presets produced the recording. A preset installed tomorrow has no place in that list. Replace that question with a distance between sounds. First measure how well the existing audio features work as a search index. That gives the trained model a simple alternative to beat.

Train an audio encoder to produce an **embedding**, a short list of numbers that describes a sound. Give it two performances of the same preset at different pitches and velocities. Teach it to put those descriptions close together. Then give it a different instrument on the same notes. Teach it to separate those descriptions even though the melody matches.

For the pluck, use a pad with the same waveform and a longer attack as a difficult comparison. Pair clean renders with stems from permitted mixes. A trace of drums from separation must not make two unrelated instruments look alike.

On installation, render each eligible preset locally at several pitches and velocities. Keep several descriptions per preset so a bright hard strike does not erase a soft one. At match time, encode the reference with the same model. Search by distance and group results by preset before choosing copies to render.

Store the numeric description of each render with the preset identity and content hash. Include the engine, assets, feature settings and encoder version in the cache key. Rebuild changed entries on a background worker. Publish complete entries together and check availability again before loading a preset. Never use an old index with a new encoder.

Retrieve a short list, apply pins to copies and render the actual notes. Compare the first four choices with the existing four at equal cost. Test a wider list separately. Measure correct-preset recall and the sound of the best reopened result. An unfamiliar Soundpack must work without another training run.

For the development baseline, compare four classifier choices with four distinct presets from the feature index. Expand the index search to 16 presets separately. Record the classifier rank of the best wider candidate. Use a different performance for the index and the query. Song excerpts have no known preset, so report their sound differences separately from preset recall.

## D. Train From scratch to propose different instruments

The model must choose the parts of the synth before the search adjusts their settings. More cutoff adjustments cannot turn a single oscillator into a layered patch. Predict several plausible structures, then let the native engine reveal which one gets closest.

| | Installed pilot | Proposed experiments |
| --- | ---: | ---: |
| Parameters | About 27,000 | 5 million, then 20 million |
| Model size | 116 KB ONNX file | About 20 to 80 MB of 32-bit weights |
| Unique patches | 7,500 | 500,000 to 2 million after the pilot |
| Audio examples | 22,500 | 3 to 12 million at six performances per patch |
| Starting patches per clip | One | Compare one with four distinct starts |

First retrain the small model on a balanced pilot. Compare it with a 5-million-parameter model on exactly the same examples. This separates the value of a better dataset from the value of a larger network. Test 20 million parameters if the smaller model improves the sound and leaves enough CPU time for refinement.

Start with the existing stereo spectrogram input. A spectrogram shows which frequencies are present at each moment. Give the encoder short windows for the strike and longer windows for the evolving tone. Combine the two descriptions before predicting the patch. Compare that approach with the current encoder on the same short attacks and long notes.

### What one training example teaches

Generate a playable patch first. For the pluck, record which sources produce the body and the attack, which envelope closes the filter and where the delay receives its input. Render the patch at different pitches, velocities and note lengths. Each performance has the same target patch. The model must learn which settings describe the instrument and which changes come from the player.

Give the model both clean renders and separated versions of permitted synthetic mixes. Keep the clean patch as the target so the model does not learn to synthesize leaked drums or separation noise. Include deliberate noise as a source in other patches. This teaches the difference between part of the instrument and a defect in the recording.

Train the model to predict source types and assets, filter types, modulation connections and effect choices. For each structure, predict initial values for the active controls, including wavetable position, envelope times, unison spread, modulation depth and effect levels. Use a separate error for each choice and each active value. Ignore the unused settings of disabled parts.

Balance families and combinations across batches. Count examples for every waveform and active control before training. Compare the training decoder with the native decoder after pins. A predicted control must reach the search when its chosen source needs it.

### How to use multiple predictions

For each clip, keep the most likely valid combinations of sources, filters and routes. Predict the continuous controls for each combination separately. A sawtooth with a closing filter and a sine with a noise burst need different envelopes. Averaging the two envelopes can spoil both patches.

Apply pins, discard impossible combinations and remove duplicates. Render each surviving patch once on the detected notes. Divide the remaining budget among the best starts. Compare against one prediction with the same total number of renders.

Repeat the best pilot on a corrected 200,000-patch split before increasing the corpus again. Stop increasing size when replay quality stops improving or the CPU budget fails. Follow the [training data rules](../specs/PRISM.md#rules). Keep Factory audio and user material local.

## E. Combine the results and decide what ships

Reuse the two searches behind **Compare both**. Give each available mode a first render before either consumes the remaining budget. Rank both sets with the same score. Break ties by stable source and candidate order. Remove identical effective patches and identical renders. Keep the best three distinct sounds and their origin.

Compare the baseline, scorer alone, each new search alone and the combined result. Use the same engine, notes, pins and seeds. Run once with equal render counts and again with the existing 300-second limit on the target CPU. Include model loading and search time. Report index construction separately for cold and warm runs.

Record time to first sound, total renders, peak memory, model size, cancellation and audio underruns. Report the initial and reopened errors per family and per passage. Freeze the evaluation method before comparing candidates. A new scorer cannot declare itself better by changing its own scale.

For each unseen passage, compare spectral convergence and the log-mel error of the stereo sum and difference. A win reduces at least one error without increasing the other. A loss increases either error. Count equal results separately. Measure repeat variation on unchanged renders before the comparison and treat differences within that range as equal.

A candidate must win more passages than it loses and reduce at least one mean error. Neither mean can increase overall or within a sound family. Reject a new overload, broken pin, missing result or playback underrun. If two candidates tie on quality, keep the smaller one. If neither improves the result, keep the current bundle.

Freeze the selected models, score, search and ranking before the [one blind listening test](prism.md#one-blind-listening-test). Test the packaged CPU models offline, including missing files, stale indexes and incompatible metadata. Ship the winning weights, matching manifests and pins together. Retain the previous compatible bundle for rollback.

## Build order

Start with a replay tool that saves the starting sound, the refined preset and its performance on a second phrase. Use it to answer these questions in order.

| Order | Build | Decision |
| --- | --- | --- |
| 1 | Stable engine renders and the replay tool | Can the engine reproduce the target from its known patch? If not, fix playback first. |
| 2 | A comparison that measures audible defects | Can it choose the better sound from an existing pair? If not, fix the score before training. |
| 3 | Balanced patches and realistic separated stems | Does every family appear in training and in independent evaluation? |
| 4 | Several From scratch predictions | Does a larger model beat the balanced small model on new notes at equal cost? |
| 5 | Factory similarity search | Does the trained index beat both the classifier and a simple feature search, including on unfamiliar packs? |
| 6 | Best Match | Does the combined search beat the stronger individual mode within one time limit? |

The two model experiments can run independently after the score and examples are fixed. Ship each proven improvement separately. If the combined search loses, keep the individual modes and **Compare both**.
