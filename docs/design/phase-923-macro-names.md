# Rename preset macros

Issue: #923. Spec: [Editor UI](../specs/EDITOR_UI.md). Visual contract: [macro names](../../.impeccable/mocks/macro-names.png).

The Synth macro header has a Rename button beside the layout switch. It replaces the live controls with five labeled text fields in the same panel. The labels keep the slot identities visible while the user changes their names. Done returns to the previous dial or fader layout.

The preset lexer records the `Value` attribute spans of the five direct `MacroDescription:N` children. The edit planner changes the selected span, or adds the missing record. It rejects ambiguous records. The editor commits the plan through the preset session so that names use the same history and save path as other preset edits. The shared macro projection supplies Synth, Perform, and the browser with the new labels.

The byte test compares the saved output to the original with a single substitution. The editor test checks the shared labels after rename, undo, redo, and reopen.
