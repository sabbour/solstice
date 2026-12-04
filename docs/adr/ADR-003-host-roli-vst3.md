# ADR 003: Host ROLI Studio Player VST3

## Decision

Solstice hosts the patched `ROLI Studio Player.vst3` through JUCE for sound. It does not implement a second DSP engine. Macros update through exposed VST3 parameters. Other edits use a tested preset-to-state adapter and reload on control release.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
