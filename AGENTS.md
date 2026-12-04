# Agent instructions

Read `docs/ARCHITECTURE.md`, `docs/SPEC.md`, `docs/PRESET_FORMAT.md`, and `CONTRIBUTING.md` before editing Solstice.

- Preserve module direction: `app` composes feature modules. `ui`, `preset`, `host`, `setup`, `soundpacks`, and `win` do not depend on `app`.
- Keep `preset` pure C++ over bytes. No JUCE, VST3, or Windows path types.
- Keep UI components service-free. They consume typed view models and emit typed actions.
- Generate schema-owned controls. Reuse primitives in `src/ui/components` and composites in `src/ui/panels`.
- Preserve unknown `.equatorpreset` bytes and no-op exact output.
- Do not normalize `.equatorpreset` as standard XML.
- Keep audio-thread code allocation-free and parse-free.
- Keep onboarding pair-patch recovery separate from Soundpack per-pack recovery.
- Add a Changeset for user-visible changes.
- Commit complete, verified slices often. Keep each commit focused on one phase, design decision, or bug fix.
- Never mix generated build output, local binaries, ROLI assets, or unrelated changes in a commit.
- Do not add process gates, approval theater, or speculative abstractions. Keep the smallest design that proves the real behavior, prevents data loss, or removes a concrete build/runtime risk.
- Review findings must identify a reproducible failure, user harm, data-loss path, or architecture break. Do not add ceremony or blocker labels without direct evidence.
- Use `docs/CONTROL_MATRIX.md` and `preset-schema/2.0.11.document.json` as generated views from the same source.
- Never commit ROLI binaries, factory samples, or proprietary extracted assets.
- Use Simple Technical English and dehedge all user-facing text.

Validate the smallest relevant build and test target. For design changes, update the matching `.impeccable/mocks` image and design spec.
