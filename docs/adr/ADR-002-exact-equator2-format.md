# ADR 002: Exact Equator2 2.0.11 format

## Decision

Solstice reads, edits, and emits the exact Equator2 `.equatorpreset` 2.0.11 format. Imports use byte spans to preserve unknown content. New presets use a documented canonical emitter. No Solstice-specific preset format or translation layer is introduced.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
