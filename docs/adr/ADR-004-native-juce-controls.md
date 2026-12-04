# ADR 004: Native JUCE controls

## Decision

Interactive controls are native JUCE components with typed view models and accessibility/test IDs. SVG is limited to fixed icons and static art. Shared primitives compose into domain panels; controls do not call files, patching, installer, or VST3 services directly.

## Consequence

The behavior stays aligned with this decision unless a new ADR supersedes it.
