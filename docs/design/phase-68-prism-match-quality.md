# Phase 68 design: Match the instrument on new notes

Issue: [#68](https://github.com/sabbour/solstice/issues/68). Spec: [PRISM match quality](../specs/PRISM_MATCH_QUALITY.md). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

The player gets one list of sounds to try on a different melody. The first question is whether PRISM can recognize the better sound when it already has both candidates. A larger model cannot fix a comparison that rewards the wrong one.

## Starting point

`PrismMatch.cpp` and `PrismJointMatch.cpp` use the bundled models to choose starting sounds. The native engine renders the candidates, and `PrismSpectralScore.cpp` compares them with the recording. The existing search then adjusts controls. Keep that search fixed while comparing starting sounds.

The installed models at `380176dc` provide the baseline. File size measures the ONNX weights and graph, not peak memory.

| Mode | Bundled model | Training evidence |
| --- | --- | --- |
| Factory | [12,529,865 bytes](../../tools/prism/factory-match-model.json), about 3.13 million parameters | [1,042 mapped Equator 2 presets](prism.md#factory-training-evidence), 106,024 clean and 53,189 separated examples |
| From scratch | [115,592 bytes](../../tools/prism/scratch-match-model.json), about 27,000 parameters | [7,500 patches](../../tools/prism/scratch-match-manifest.json), 17,061 training and 5,439 validation examples |

Factory put the intended preset in its first four choices on 75.85% of clean examples but only 46.62% of separated examples. A musician usually supplies a separated stem. Report both results so an improvement on clean sounds cannot hide a loss on stems.

The [200,000-patch comparison](https://github.com/sabbour/solstice/issues/68#issuecomment-8216993583) did not beat the smaller Scratch model on both audio measures. Neither original training split included Pulse. [Mixed batches](https://github.com/sabbour/solstice/issues/829#issuecomment-8245453636) recovered Pulse but lost recall on three other waveforms. Test coverage and model capacity separately before increasing the corpus.

## A. Freeze the sound and the comparison

The engine determines what a patch sounds like. First use [#237](https://github.com/sabbour/solstice/issues/237) and [#271](https://github.com/sabbour/solstice/issues/271) to identify stable sources, controls and effects. Small experiments can start on those sounds. Freeze the production corpus after the relevant parity fixes land. Regenerate affected examples whenever the engine changes their sound.

Record the engine commit, schema, asset versions, sample rate, note events, render seed and feature settings with each dataset. Split by patch identity and effective control values before rendering. Keep related variations and separated copies together. Hold out entire Soundpacks for the new-library test. Every supported waveform needs training and evaluation examples.

Start with the existing 60-patch development comparison. Add short plucks, sustained notes, chords, moving filters, intentional noise, stereo delays and quiet tails. Include clean audio and stems from the same permitted mixes. Use known notes first. Repeat with detected notes to distinguish a pitch error from a synthesis error.

Fit one passage, freeze the winner, save it and reopen it. Then play a different passage with new pitches, velocities and durations. Never use that passage to choose a winner for the first passage. Keep the [sealed listening examples](prism.md#one-blind-listening-test) outside all development comparisons.

## B. Measure what the listener hears

Start with the same rendered pairs for both scorers. Keep the existing spectral comparison and measure attack timing, sustained harmonics, pitch movement, stereo energy and release tails separately. Compare unwanted energy between harmonics against the reference during sustained notes. A global treble cut can hide the residue and dull the instrument.

Use the [residue controls](https://github.com/sabbour/solstice/issues/948#issuecomment-8248904120) to compare a clean sound, added sparkle, intentional noise and deliberate brightness. Add one defect at a time. A blinded listener ranks the pairs before the score weights change. Test those weights on different pairs. Reject a change that removes intended noise or rewards a duller attack.

Measure raw peaks before level matching. Reject invalid samples and overloads before ranking. Replay each finalist on a fixed development note pattern to catch unstable levels. This pattern is separate from the unseen evaluation passage. The [effect experiment](https://github.com/sabbour/solstice/issues/941#issuecomment-8251348550) produced a winner that peaked at 0.631 during fitting and 1.512 on new notes.

## C. Find similar Factory sounds

Compare the current classifier with a search over local preset renders. First try the existing audio features. Then train an encoder that maps recordings of the same instrument to nearby points, despite changes in pitch, velocity or separation. Include similar instruments with different attacks or tails so the encoder must distinguish them.

Store the numeric description of each render with the preset identity and content hash. Include the engine, assets, feature settings and encoder version in the cache key. Rebuild changed entries on a background worker. Publish complete entries together and check availability again before loading a preset. Never use an old index with a new encoder.

Retrieve a short list, apply pins to copies and render the actual notes. Compare the first four choices with the existing four at equal cost. Test a wider list separately. Measure correct-preset recall and the sound of the best reopened result. An unfamiliar Soundpack must work without another training run.

## D. Learn several From scratch starts

First retrain the small model on a balanced pilot. Compare it with larger encoders on exactly the same examples. Try 5 million parameters before 20 million. Those sizes correspond to about 20 MB and 80 MB of 32-bit weights. They are experiment sizes, not installer requirements.

Balance source families, wavetable position, filters, envelopes, modulation, unison and effects. Vary note patterns independently of patch choices. Check the active controls after pins in both the training decoder and the native decoder. A disabled source must not spend search time on its controls.

Compare one prediction with several distinct source and filter combinations from the same input. Remove duplicates after pins. Divide the same render budget among the remaining starts. A model that proposes more starts must still leave time for refinement.

Repeat the best pilot on a corrected 200,000-patch split before testing 500,000 to 2 million patches with six performances each. That larger range produces 3 to 12 million examples. Increase one variable at a time. Stop increasing size when replay quality stops improving or the CPU budget fails. Follow the [training data rules](../specs/PRISM.md#rules). Keep Factory audio and user material local.

## E. Combine the results and decide what ships

Reuse the two searches behind **Compare both**. Give each available mode a first render before either consumes the remaining budget. Rank both sets with the same score. Break ties by stable source and candidate order. Remove identical effective patches and identical renders. Keep the best three distinct sounds and their origin.

Compare the baseline, scorer alone, each new search alone and the combined result. Use the same engine, notes, pins and seeds. Run once with equal render counts and again with the existing 300-second limit on the target CPU. Include model loading and search time. Report index construction separately for cold and warm runs.

Record time to first sound, total renders, peak memory, model size, cancellation and audio underruns. Report the initial and reopened errors per family and per passage. Freeze the evaluation method before comparing candidates. A new scorer cannot declare itself better by changing its own scale.

For each unseen passage, compare spectral convergence and the log-mel error of the stereo sum and difference. A win reduces at least one error without increasing the other. A loss increases either error. Count equal results separately. Measure repeat variation on unchanged renders before the comparison and treat differences within that range as equal.

A candidate must win more passages than it loses and reduce at least one mean error. Neither mean can increase overall or within a sound family. Reject a new overload, broken pin, missing result or playback underrun. If two candidates tie on quality, keep the smaller one. If neither improves the result, keep the current bundle.

Freeze the selected models, score, search and ranking before the [one blind listening test](prism.md#one-blind-listening-test). Test the packaged CPU models offline, including missing files, stale indexes and incompatible metadata. Ship the winning weights, matching manifests and pins together. Retain the previous compatible bundle for rollback.

## Build order

The fixed examples in A let B compare scorers without retraining. C and D can then run independently against the same evaluator. E compares the winners with the current product before changing the default. The first implementation slice is the replay comparison, not a cloud training job.
