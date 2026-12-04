# ADR 006: Changesets native version source

## Decision

The project starts at 0.1.0. Changesets updates `package.json` and the changelog. CMake reads that version for native binary metadata and release artifact names. The repository ships focused increments through separate milestones and tags.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
