# Product website and user guide

Visitors can learn what Solstice does, read the 0.1.0 user guide, and search every topic at `https://sabbour.me/solstice/`.

## Background

Solstice is a Windows desktop application that edits presets and installs Soundpacks for ROLI Studio Player 1.4.1. The repository stores developer specifications and phase designs in `docs/`, which target contributors. End users need a public landing page and a task-oriented guide written for musicians and sound designers.

The website covers only the features that ship in Solstice 0.1.0. Those features include first-launch onboarding, the preset library, the Synth, Routing, Effects, and Global views, the live MPE Keytracking piano, Soundpack creation and installation, and context help. Features planned for 0.2.0, such as [PRISM](PRISM.md) and structural preset editing, stay out of the 0.1.0 guide.

The site uses the colors, typography, and brand assets defined in [the Solstice design system](../../DESIGN.md).

## Behavior

### Landing page

The landing page introduces Solstice and shows the sound design tour beside the download options. The player shows the Synth view until the visitor starts the video. Visitors can turn on English captions or open the full screenshot.

The page shows what each part of the instrument does. Visitors can select a synth or performance feature to see its controls without leaving the page. Each screenshot opens at full size. Separate sections explain how PRISM matches a recording and how the library organizes presets and Soundpacks. Tutorials and audio comparisons stay in the guide.

Until a signed 0.1.0 release is published on GitHub Releases, the landing page hides all download links and shows a release status notice that links to the releases page. After the signed 0.1.0 release is published, a follow-up update enables the Windows installer download button and links the checksum and portable archive.

### End-user guide

The guide organizes tasks in the order that a user meets Solstice:

| Section | What the user learns | Source spec |
| --- | --- | --- |
| Getting started | Check ROLI Studio Player 1.4.1, patch the two binaries, and confirm preset and Soundpack folders. | [First-launch onboarding](ONBOARDING.md) |
| Preset library | Browse factory presets and **My presets**, audition with a keyboard or MPE controller, and save editable copies. | [Preset library](PRESET_LIBRARY.md) |
| Editing presets | Shape sound in Synth, Routing, Effects, and Global settings, and play live MPE gestures on the Keytracking piano. | [Editor interface](EDITOR_UI.md), [MPE piano](MPE_PIANO.md) |
| Soundpacks | Build a Soundpack from presets, set metadata and cover art, resolve file collisions, and install or recover a pack. | [Soundpack installation](SOUNDPACKS.md) |
| Help and diagnostics | Read tooltips and the Info panel with F1, and locate local log files when a preset or plugin fails. | [Tooltips and context help](HELP.md) |

Short videos beside the exercises show each control and play the result. Readers can start, pause, replay, and turn on English captions. The player waits for the reader to start the video so opening a guide does not download every lesson.

The tutorial library groups videos by task. Readers can open a player, download the video and captions, or follow the written instructions. The library also links to the patch exercises, audio comparisons, and listening lab.

### Static search and navigation

A static search index builds at compile time from all guide pages and headings. Visitors open search from the top bar and filter results inside the browser without a backend server.

The top bar and guide sidebar both link to the tutorial library. Each guide with a video links back to its topic in the library.

### Visuals and captures

Every screenshot on the site is a real capture from Solstice or `solstice-component-gallery`. Captures show only the Solstice interface, the Solstice wordmark and app icon, and original cover art from `assets/soundpack-covers/`.

Annotated images add numbered callouts and highlight boxes using the token colors and Red Hat Display font from [the Solstice design system](../../DESIGN.md).

### Deployment

GitHub Pages hosts the compiled static site at `https://sabbour.me/solstice/`. Changes to the site source or shared brand assets trigger an automated build and deployment workflow on `main`.

## Rules

1. Headlines, page titles, and navigation labels never contain "Equator2" or ".equatorpreset". Body text uses those terms only where the user must identify a file, folder, or preset format on disk.
2. All copy uses Simple Technical English and omits "we", "our", and "us". This keeps instructions direct and free of marketing filler.
3. Download links stay hidden until a signed 0.1.0 release exists. This prevents visitors from downloading unsigned binaries or hitting missing release assets.
4. Site images and examples exclude ROLI binaries, factory samples, proprietary extracted assets, and third-party application screenshots.
5. The site loads no external fonts, analytics, or tracking scripts. Red Hat Display font files bundle into the static output.

## Acceptance

1. Visiting `https://sabbour.me/solstice/` loads the landing page with the Solstice wordmark, real Solstice captures, and working navigation to every 0.1.0 guide page.
2. Searching in the top bar returns matching guide pages and headings without network calls to a search backend.
3. Inspecting all headlines and navigation items finds zero occurrences of "Equator2" and ".equatorpreset".
4. Inspecting the landing page before a signed 0.1.0 release confirms that download links are hidden and the release status notice is visible.
5. Inspecting all site images confirms that every capture comes from Solstice and uses only original art.
6. Running the prose and asset checks passes with zero errors.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Website and user guide | [#199](https://github.com/sabbour/solstice/issues/199) | [website.md](../design/website.md) | Isolated VitePress site under `docs/site/`, `DESIGN.md` theme, capture pipeline, and GitHub Pages workflow. |

## Related documents

- [Solstice design system](../../DESIGN.md): color tokens, Red Hat Display typography, and SVG brand assets.
- [Product specifications](README.md): index of all Solstice feature specifications.
- [First-launch onboarding](ONBOARDING.md): startup checks and binary patching steps.
- [Editor interface](EDITOR_UI.md): Synth, Routing, Effects, and Global screen layout.
- [Preset library](PRESET_LIBRARY.md): factory browsing, **My presets**, and **Save As** behavior.
- [Soundpack installation](SOUNDPACKS.md): Soundpack creation, collision handling, and recovery.
- [Tooltips and context help](HELP.md): tooltips, Info panel, and F1 keyboard navigation.
