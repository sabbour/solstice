# Phase <N> design: <name>

Issue: #<issue>. Spec: [<SPEC_FILE>.md](../specs/<SPEC_FILE>.md). Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md#<section>). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#<anchor>).

<!--
A design says how one phase issue is built. The spec owns the product behavior. Do not copy the spec here. Link to it.

Write for a person who reads the design from start to end. Start with the result, then the current code, then each problem and the reason for its solution. Connect sentences into paragraphs. Use a list or a table when the reader compares items, and explain the list in a sentence first.

Keep the smallest design that proves the real behavior. Do not add process steps or abstractions without a current use.

Use Simple Technical English and remove all fine print. See `Writing` in CONTRIBUTING.md. Delete these comments when you write the design.
-->

## What this phase delivers

<What the user can do at the end of this phase that they cannot do today. Say what stays the same and which later phase changes it.>

## Where we start

<The current code and the facts that drive the design. Name the files and types. Say what already works and what is missing. If a fact comes from an observation, link to the document that records it.>

## <Problem 1>

<One section for each problem. Explain the problem and its facts. Then give the decision and the reason for it. Show the public interface as a short code block when it helps. State the order of steps where the order prevents a bug, and say which bug.>

## <Problem 2>

<Text.>

## Build order

<A small diagram of the slices and their dependencies. Say which slices start together and why a slice waits for another.>

```text
A <slice> ──> B <slice>
C <slice> ───────────────> D <slice>
```

### Slice A: <name>

Branch `<area>/<slug>`. <What the slice adds, in one or two sentences.>

Tests:

- <A test that fails without this slice.>

## Not in this phase

- <Work that a reader can expect here but that a later phase does. Name the phase or issue.>
