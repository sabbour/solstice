# ADR 001: Native C++ patcher

## Decision

The application implements EXE and VST3 patching in a bundled elevated C++ helper. It never invokes PowerShell. The repository retains `Patch-RoliStudioPlayer.ps1` as a manual fallback and reference implementation. The editor stays unelevated. The helper revalidates both targets, backups, hashes, and the pair journal.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
