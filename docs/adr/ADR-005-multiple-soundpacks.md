# ADR 005: Multiple Soundpack workspace

## Decision

Solstice persists multiple independent Soundpack drafts under stable workspace IDs. Each pack owns copied presets, cover art, metadata, target, validation, and install state. Batch installation freezes the selected pack snapshots and handles replacement and recovery per pack.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
