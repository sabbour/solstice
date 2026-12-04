# Changesets

Solstice starts at version `0.1.0`. Every user-visible change adds one Changeset file with the release type and a concise entry for the changelog.

Create a changeset:

```bash
npm run changeset
```

Inspect the pending release:

```bash
npm run version:plan
```

Apply planned versions and changelog entries:

```bash
npm run version:apply
```

Solstice is a private native application package. Changesets manages versioning and release notes. It does not publish an npm package.
