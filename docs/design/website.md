# Website design: public landing page and user guide

Issue: [#199](https://github.com/sabbour/solstice/issues/199). Spec: [WEBSITE.md](../specs/WEBSITE.md). Design system: [DESIGN.md](../../DESIGN.md).

## What this phase delivers

This work delivers a public product landing page and a 0.1.0 end-user guide hosted at `https://sabbour.me/solstice/`. Visitors can read how Solstice works, follow step-by-step workflows for every 0.1.0 feature, and search the guide in the browser. All copy uses Simple Technical English, all screenshots come from real Solstice builds with original art, and download links remain hidden until a signed 0.1.0 release is published.

## Starting point

The repository currently holds contributor specifications in `docs/specs/`, phase designs in `docs/design/`, and architecture rules in `docs/ARCHITECTURE.md`. Root `package.json` manages Changesets for versioning the native desktop application, and `.github/workflows/` runs C++ builds, schema checks, SVG asset validation, and changed-prose checks.

[DESIGN.md](../../DESIGN.md) already defines the dark studio color palette, the Red Hat Display font files in `assets/fonts/RedHatDisplay/`, and the SVG brand marks in `assets/solstice-wordmark.svg` and `assets/solstice-app-icon.svg`. Original Soundpack cover images live in `assets/soundpack-covers/`. No static site generator, user guide content, or GitHub Pages deployment workflow exists yet.

## Isolated VitePress project under docs/site/

Putting website dependencies into the root `package.json` mixes web tooling with the native application's Changesets setup and adds unnecessary packages to release builds. Placing user guide markdown directly under `docs/` also exposes contributor specs and design plans alongside end-user pages.

To avoid both problems, the website lives as a self-contained VitePress project in `docs/site/` with its own `package.json`, `package-lock.json`, and `docs/site/.vitepress/config.mts`. VitePress compiles markdown pages into static HTML, validates internal links during the build, and provides built-in local mini-search so visitors can search headings and body text without a server.

Because GitHub Pages serves the repository site under a subpath, `config.mts` sets `base: '/solstice/'`. Every asset reference, stylesheet, and search index path resolves relative to `/solstice/`. Build output stays under `docs/site/.vitepress/dist/` and remains excluded from git.

## Tutorial library

The library uses guide headings so readers can search for an effect or jump to a group on a phone. Each lesson shows what to listen for before the reader opens its player. The written exercises stay on their original pages so existing links still work.

GitHub serves release files as attachments. The library uses the guide player for playback and separate links for downloads. The player reads English captions from `docs/site/public/captions/` because the browser restricts tracks from another site. For each new effect video, copy its matching VTT file into that folder with the same file name.

## Theme aligned with DESIGN.md tokens

Default VitePress light styling and blue accents do not match the Solstice studio control-room interface. Showing a bright marketing template around dark studio screenshots also breaks visual continuity between the website and the desktop app.

The custom theme in `docs/site/.vitepress/theme/` overrides VitePress CSS variables with the exact values from [DESIGN.md](../../DESIGN.md). Chrome `#0e0e10`, Window `#131315`, Panel `#1b1b1e`, Primary ink `#f2f2ef`, Secondary ink `#b8b8b4`, and Hairline `#222226` form the page surfaces and borders. Focus outlines and interactive links use `#27cbdd`, while brand highlights on the landing hero use Glide `#ff9a1f`.

The theme imports Red Hat Display font weights from `assets/fonts/RedHatDisplay/` and bundles them into the static build. The site makes zero requests to external font services or analytics endpoints. A configuration flag in `docs/site/.vitepress/config.mts` hides the installer download button until the signed 0.1.0 release is published on GitHub. When that release is published, a follow-up commit enables the flag and sets the signed installer URL and checksum, triggering the Pages workflow on `main`.

## Image capture and annotation pipeline

Static hand-drawn mocks belong in `.impeccable/mocks/` for UI review, not on the public product website. At the same time, taking ad-hoc desktop screenshots risks capturing non-Solstice windows, inconsistent window sizes, or factory artwork that cannot be published.

The capture pipeline produces deterministic screenshots directly from the built `Solstice.exe` or `solstice-component-gallery` using clean project fixtures and original cover art from `assets/soundpack-covers/`. An annotation script renders numbered callout badges and highlight rectangles onto the captured PNGs using `DESIGN.md` token colors and Red Hat Display, then writes the final web-ready images into `docs/site/public/images/`. Re-running the pipeline updates site visuals cleanly whenever the 0.1.0 UI changes. `tools/repo/validate_assets.py` checks tracked SVGs under `assets/`, and pull request review verifies that site PNGs under `docs/site/public/images/` contain only Solstice captures and original art.

## GitHub Pages deployment workflow

Manual site builds are easy to forget and can publish broken links or stale assets. Adding `.github/workflows/deploy-docs.yml` automates publication to `https://sabbour.me/solstice/` whenever changes land on `main` under `docs/site/**`, `assets/**`, or the workflow file itself, and also supports manual `workflow_dispatch` runs.

The workflow checks out the repository and sets up Node.js 22 with npm caching pointed at `docs/site/package-lock.json`. It then runs `npm ci` and `npm run build` inside `docs/site/`. Finally, it uploads `docs/site/.vitepress/dist` with `actions/upload-pages-artifact` and deploys with `actions/deploy-pages`. The workflow requests `contents: read`, `pages: write`, and `id-token: write` permissions. A single `pages` concurrency group prevents overlapping pushes from deploying out of order.

## Build order

The VitePress scaffold and theme come first because both content authoring and the capture pipeline target `docs/site/`. Content and captures can progress in parallel once the scaffold exists, followed by the deployment workflow.

```text
A Scaffold & theme ──> B Capture pipeline ──> D Pages workflow
                   └─> C User guide copy ───┘
```

### Slice A: VitePress scaffold and token theme

Branch `docs/site-scaffold`. Adds `docs/site/package.json`, `docs/site/.vitepress/config.mts` with `base: '/solstice/'` and local search enabled, and `docs/site/.vitepress/theme/` styled with `DESIGN.md` tokens and bundled Red Hat Display fonts.

Tests:

- `npm run build` in `docs/site/` exits 0 and emits `docs/site/.vitepress/dist/index.html` with `/solstice/` asset paths and local search chunks.

### Slice B: Image capture and annotation pipeline

Branch `docs/site-captures`. Adds the reproducible capture and SVG/PNG annotation script and generates the 0.1.0 screenshots in `docs/site/public/images/` using only original cover art.

Tests:

- Running the capture script produces every referenced image in `docs/site/public/images/`, and `python tools/repo/validate_assets.py` passes.

### Slice C: Landing page and 0.1.0 user guide

Branch `docs/site-content`. Writes `docs/site/index.md` and the 0.1.0 guide pages in Simple Technical English with the download button hidden until a signed 0.1.0 release exists.

Tests:

- `npm run build` passes with zero broken links, `cya_scan.py` reports zero hits, and a headline check confirms zero occurrences of "Equator2" or ".equatorpreset".

### Slice D: GitHub Pages deployment workflow

Branch `docs/site-deploy`. Adds `.github/workflows/deploy-docs.yml` to build `docs/site/` and deploy to GitHub Pages on `main`.

Tests:

- A workflow dispatch run builds `docs/site/` and deploys the artifact cleanly to `https://sabbour.me/solstice/`.

## Not in this phase

- User guide pages for 0.2.0 features such as PRISM and structural preset editing.
- Active installer download links before a signed 0.1.0 release is published on GitHub Releases.
- Server-side search, user accounts, or analytics scripts.
