# <Feature name>

<!--
A spec says what the product does and why. It does not say how the code does it. The phase design owns the code plan.

Write for a person who reads the spec from start to end. Each section must make sense after the sections before it. Connect sentences into paragraphs. Use a list or a table when the reader compares items, and explain the list in a sentence first.

Use Simple Technical English and remove all fine print. See `Writing` in CONTRIBUTING.md. Delete these comments when you write the spec.
-->

<One paragraph. Say what the user can do with this feature and why it matters to them.>

## Background

<The facts that a reader needs before the behavior makes sense. Examples: how an external program behaves, which files exist, and what goes wrong without this feature. Link to the document that owns each fact.>

## Behavior

<What the product does, in the order that the user meets it. Use one subsection for each part of the feature. For each part, say what the user sees, what the user does, and what the product does in response. If a rule is not obvious, give the reason in the next sentence.>

### <Part of the feature>

<Text.>

## Rules

<Hard limits that protect user data, files, or compatibility. Give each rule with the harm that it prevents. Leave this section out if the feature has no such rules.>

## Acceptance

<Numbered, testable results. A reviewer can do each one and see pass or fail.>

1. <Result.>

## Delivery

<The phases and issues that build this feature, with a link to each phase design.>

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| <N> | #<issue> | [phase-<N>-<name>.md](../design/phase-<N>-<name>.md) | <Short description.> |

## Related documents

- <Link>: <what that document owns.>
