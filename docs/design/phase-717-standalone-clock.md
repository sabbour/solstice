# Phase 717 design: Standalone clock

Issue: #717. Spec: [GLOBAL preset settings](../specs/EDITOR_UI.md#global-preset-settings). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Standalone Solstice can set its own tempo and tap a beat in GLOBAL. The Solstice audio engine uses the selected value for synced playback. The preset stays unchanged. The desktop Studio Player engine and the Solstice VST3 keep their existing behavior.

## Starting point

`GlobalPanel` already has the clock segments, tempo arrows and field, and TAP button. The panel currently disables them. The native `PresetProcessorEngine` makes a `PerformanceSnapshot` for each audio block and currently leaves its tempo at 120 BPM. The desktop `HostService` can keep settings before audio opens and pass them to replacement native engines. The VST3 processor already reads host tempo independently.

The [Equator2 clock evidence](https://github.com/sabbour/solstice/issues/717#issuecomment-8175220662) establishes the default, range, arrows, tap timer and averaging. The standalone state lives in the shared editor only when the desktop Solstice engine is selected. The desktop adapter passes it to `HostService`; the plug-in uses the default editor boundary and does not expose standalone editing.

## Tempo and audio handoff

`StandaloneClock` owns the user tempo and tap timestamp. Its actions use elapsed milliseconds supplied by the editor, so tests can give exact intervals without sleeping. The first tap leaves the tempo unchanged. A reset clears the timestamp and count. The setter clamps each tempo to 30–240 BPM and keeps a fractional float. The display truncates only when it formats the value.

The native engine stores tempo in an atomic, reads it at block entry, and copies it to `PerformanceSnapshot`. `LiveAudio` stores the accepted tempo and sends it to active and future native engines. The service keeps it before audio opens. A preset reload or a native settings change keeps it. A foreign engine ignores it. The VST3 processor and host clock code stay unchanged.

## Build order

The editor clock and its action wiring can be built together with the host handoff. The panel uses its existing controls and tokens. No component or layout is created or rearranged. The existing value field can accept a drag through the existing value-control helpers.

Focused tests cover 120 BPM at startup, the clamp and arrow steps, first tap and reset, fractional values and truncation, continued averaging after four taps, and the 500/750/400/1,000 ms sequence. Native tests cover tempo at the audio boundary and preservation across engine replacement. The preset test checks that clock actions never enter the preset session.

## Not in this phase

External standalone clock selection remains unavailable.

## VST3 clock follow-up

The [Equator2 VST3 tests](https://github.com/sabbour/solstice/pull/961) measured a constant 101 BPM in internal mode. External mode used the latest DAW tempo, even when the DAW supplied that tempo during internal playback. A fresh instance restored the source and user tempo but started its external clock at 120 BPM.

The processor owns both settings so the editor can close without a clock change. State version 7 adds a source byte and a user tempo float after the tuning fields. At block entry the processor reads the selected clock and updates the DAW rate independently. The grid still needs current transport data. The shared editor uses the existing clock controls and tap calculation.
