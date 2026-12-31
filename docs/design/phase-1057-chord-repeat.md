# Phase 1057 design: Chord Repeat

Issue: #1057. Spec: [Performance](../specs/PERFORMANCE.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance).

## What this phase delivers

One layer can repeat a hand-played chord or a Smart Chord while another layer plays individual notes. The new `5+12` shape gives a player two fifths an octave apart above one root.

## Starting point

Both players use the [performance scheduler](performance-layers.md). `MidiTransformer::choices` already filters tones by Strum time and combines matching pitches by channel, origin and tuning. The first hit and later hits each select one note and store its release details on the clock. A second note would overwrite the first release.

## Keep one clock for the whole hit

Both hit paths call one strike function. Chord Repeat takes the full choice list and advances the octave cursor once per hit. Each note keeps its own strike serial, tuning and source key. Each layer needs at most 80 active notes across all streams because 16 keys can supply five tones each. A fixed table per layer keeps this storage off the allocator and avoids a separate table for each stream.

The clock still sets one gate deadline. At that deadline the scheduler releases every note for that stream and layer before the next hit. A key release transfers each shared note to a remaining eligible key or ends that note. Hold keeps released keys eligible. A change of order takes effect on the next step. The activity report marks every active pitch and keeps the existing ring position.

## Preserve saved choices

The two new choices each use ID 8 after the existing IDs 0 through 7. The shape adds an octave to the actual scale fifth so it also works on scales with fewer than seven degrees. The existing selectors and performance state fields carry these values. The sound preset stays separate.

## Build order

The implementation branch `feature/1057-chord-repeat` adds both choices to the scheduler, settings and selectors together. Focused tests cover an original phrase, shared notes, Strum, gates, rests, Hold, order changes and transport resets. State tests reload old and new choices. Headless desktop and VST3 tests compare pitches and ring positions across hits and releases.

## Not in this phase

The existing layout, clocks and preset format stay the same.
