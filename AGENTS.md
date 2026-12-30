# Agent instructions

Read `docs/ARCHITECTURE.md`, `docs/specs/README.md` and the feature spec that you change, `docs/specs/PRESET_FORMAT.md`, and `CONTRIBUTING.md` before editing Solstice. Before you work on a phase issue, read its design in `docs/design/`.

- Start new features with the `New feature` steps in `CONTRIBUTING.md`: specs in `docs/specs/`, design in `docs/design/`, then one worktree and branch for each pull request.
- Put product behavior in `docs/specs/`, phase build plans in `docs/design/`, and long-lived decisions in the document that owns them. Do not create ADR files.
- Preserve module direction: `app` composes feature modules. `ui`, `editor`, `plugin`, `preset`, `host`, `setup`, `soundpacks`, and `win` do not depend on `app`.
- Keep `preset` pure C++ over bytes. No JUCE, VST3, or Windows path types.
- Keep UI components service-free. They consume typed view models and emit typed actions.
- Put every screen in `AppShell` as a page. Components and panels use only the values in `src/ui/theme/Tokens.h`. Do not use raw colors or sizes.
- Use only `microsoft-foundry/gpt-6.2-astra` or `microsoft-foundry/gpt-6.3-astra` for UI design, layout, and other visual work. Verify image input before screenshot checks.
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
- Use `docs/specs/CONTROL_MATRIX.md` and `preset-schema/2.0.11.document.json` as generated views from the same source.
- Never commit ROLI binaries, factory samples, or proprietary extracted assets.
- Keep parity WAV files, MP3 files, and web bundles in local run folders outside Git. Do not publish them.
- Document each public header: ownership and lifetime, the thread that can call each function, and the failure contract. In source files, add comments only for behavior that is not obvious from the code.
- Write code comments, commit messages, docs, issue text, pull request text, and UI strings in Simple Technical English. Remove all fine print. See `Writing` in `CONTRIBUTING.md`.
- Write designs and specs for a human reader. Explain what the work delivers, the problem, and the reason for each decision in connected paragraphs. Do not stitch rule-compliant sentences into a list. Start from `docs/specs/TEMPLATE.md` or `docs/design/TEMPLATE.md`.

Validate the smallest relevant build and test target. For design changes, update the matching `.impeccable/mocks` image and design spec.

Batch related builds and tests across open Solstice issues when they share targets.
Update each issue with its results. Close an issue only after its full acceptance criteria pass.

## Team responsibilities

For parallel work, the main agent acts as CTO and answers to the user for the overall result.
Assign one lead to each independent area. Give each lead a clear outcome and a way to verify it.
Prefer Astra for complex decisions. Choose models for leads and their agents according to the task and available token budgets.
If a deployment reaches its limit, move the work to another suitable deployment or stagger the starts.
Include the issue and pull request numbers in agent session names. Use `no-pr` until a pull request exists.

Each lead assigns specific tasks to its own agents, checks their work, and reports the combined result to the CTO.
If a lead cannot start agents, the CTO starts them on the lead's behalf and routes their results back to the lead.
The CTO coordinates shared resources, checks the evidence against the agreed outcome, and resolves or reassigns stalled work.

While work continues, the CTO gives the user regular updates at the agreed interval.
Start with the highest priority. Compare the latest verified result with the next delivery milestone and explain what remains.
If the gap is unknown, name the test that will measure it. Do not estimate progress from task counts.
For each blocker, explain its effect on delivery, who owns it, and what that person or agent is doing.
State when to change course and what to try next.
Raise decisions that need the user as soon as they arise.
