# Seaboard Block page

Issue: [#393](https://github.com/sabbour/solstice/issues/393). Specs: [MPE piano](../specs/MPE_PIANO.md#open-the-seaboard-block) and [Editor interface](../specs/EDITOR_UI.md#seaboard-block-page). Architecture: [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure) and [runtime threading](../ARCHITECTURE.md#runtime-threading). Visual contract: [Seaboard Block mock](../../.impeccable/mocks/README.md#seaboard-block).

## What this phase delivers

A musician clicks `SEABOARD` in the top bar and sees one large dark Seaboard Block on the dark page. Only the top bar stays above it. The instrument has a rounded body, 25 contoured keywaves, 10 raised sharp ridges with light lines, smooth glide ribbons, and two subtle octave chevrons. A compact preset selector above the body loads another preset while the page stays open. Each touch from the screen or from a physical MPE controller glows on the keywaves in the five dimension hues, and each change fades out softly. The footer and the preset browser show only the full Keytracking piano again, at their Equator2 bounds.

The input path of [#381](https://github.com/sabbour/solstice/issues/381) stays the same. This phase keeps the gesture tracker, the MPE messages, the channel allocation, the hit cells, and the feedback mapper as they are. It changes where the surface lives and how it draws.

## Starting point

[#392](https://github.com/sabbour/solstice/pull/392) put [`SeaboardSurface`](../../src/ui/components/SeaboardSurface.h) in two places. [`LowerWorkspace`](../../src/ui/panels/LowerWorkspace.cpp) shows it in a 943 by 67 px strip when its `Piano view` selector reads `Seaboard Block`. [`PresetBrowserPage`](../../src/ui/panels/PresetBrowserPage.cpp) shows a second copy in its audition strip. A `PianoViewAction` in [`PianoGesture.h`](../../src/ui/components/PianoGesture.h) carries the view and the first note, and `EditorController::attach` copies each change to both panels.

The strip has a 14:1 shape, and the hardware has a 2:1 shape. At 67 px the surface cannot show a body, a contour, or a shadow, so the keywaves became flat capsules and the marks became small rings. The `Piano view` column also took 136 px from the Keytracking curve and piano, which broke their measured Equator2 bounds. The committed mock was a capture of that build, so the build had no target to compare against.

`AppShell` already shows pages without a workspace. The preset browser uses `setPage(page, name, nullptr)`. `INSTALL` is a page that the top bar opens with its own button, and `EditorTab` names it. `LowerWorkspace::parentHierarchyChanged` releases its local notes when the shell removes it.

## Give the instrument its own page

`SeaboardPage` in `src/ui/panels` is a new page. `EditorController::showPage` shows it for the new `EditorTab::Seaboard` with no workspace, in the same way that it shows `SYNTH` with the workspace. The page owns one `SeaboardSurface` and two `IconButton` chevrons. It keeps the first note of the range for the life of the editor window, because the range is view state of one page and no other panel reads it. The editor still supplies the keyboard model, the bend range, readiness, the status text, and reduced motion. It sends gestures to `EditorEngine::pianoGesture` as before.

The top bar has three measured groups. The left group holds the wordmark, the three icon tabs, and `GLOBAL` with no free space. The right group has a free slot in the Ready state, but `Select VST3` and the error badge fill that slot in the Error state. Thus the `SEABOARD` tab starts the center group, before `<`, and the preset name gives up the width. The tab is a `TabButton` with a new `seaboard` keywave icon, so it looks like the three editor tabs. It is not part of the arrow-key tab group, as `INSTALL` is not. While the page shows, the shell selects the tab, hides the preset banner, and gives the page no help place. The banner and the help panel would put dark chrome between the top bar and the stage. Tooltips and accessible descriptions still carry the help.

`SeaboardPage::parentHierarchyChanged` ends the local notes when the shell removes the page. This is the same rule that the workspace uses. A tab click with the mouse does not move the keyboard focus, so focus loss alone does not cover a page change.

## Remove the inline views

The footer and the browser go back to their state before #392. `LowerWorkspace` and `PresetBrowserPage` lose the selector, the octave column, the inline surface, and the `PianoViewAction` API. `PianoView`, `MpePianoModel::view`, `PianoViewAction`, and `PianoViewCallback` have no other user, so they go too. The Keytracking curve and piano return to `(376, 896, 1065, 22)` and `(376, 918, 1065, 45)`. The browser piano returns to the full `(3, 882, 1453, 86)` audition strip.

## Draw the hardware from one SVG file

The [page geometry](../specs/EDITOR_UI.md#seaboard-block-page-geometry) puts a 1264 by 632 px body at the center of the page area. The body keeps the 2:1 shape of the hardware and leaves 98 px of stage at each side. A 32 px side bezel holds each chevron outside the playing surface, so a chevron never takes a touch from a note. The surface is 1200 px wide, so each of the 25 keywaves is 48 px wide. The upper and lower ribbons are 56 px high. The bottom bezel is wider than the top bezel, so the bottom band reads larger, as on the hardware.

The first drawn version used token fractions for capsule crests and narrow ridges. Next to the straight-on view of the hardware it looked like 25 equal bars, because the real body has fat ridges, narrow dark valleys, a curved shoulder where each ridge drops, and soft shadows. Those shapes are hard to keep right in drawing code, so the body art is one SVG file, `assets/seaboard/seaboard-block.svg`, with the view box of the body. `tools/ui/seaboard_art.py` writes it from the same body, surface, ribbon, and cell sizes as the tokens, so each ridge, groove, and light line has the centre of its hit cell. A test checks a light line on the centre of each sharp cell and on no natural cell.

JUCE `Drawable` renders paths, strokes, gradients, and opacity, but it has no blur. A soft light or shadow is therefore a stack of round strokes on one center line, from wide and faint to narrow and strong, with a combined opacity that follows a smooth curve. Stacks of one color saturate where they overlap, so a ridge can flow into the next crest with no seam. The page owns one stage layer that fills the page with the `window` color, paints the shadow, and draws the art. The layer is buffered to an image and takes no mouse input. It draws again only when the size, the scale, or the enabled state changes, and then a copy of the art takes the `caption` ink for the light lines. The surface has no art layer. A feedback tick copies the cached image and paints only the marks. JUCE renders a buffered image again at each new physical scale, so the light lines stay sharp at 200%.

Every value comes from new or changed tokens in [`Tokens.h`](../../src/ui/theme/Tokens.h): `seaboardBody`, `keywaveShadow`, `keywaveCrest`, `keywaveHighlight`, `seaboardShadow`, the body radius, the shadow blur and offset, the mark diameters, the fade times, the glow spread and opacity, and the page bounds. The SVG uses only these colors and `secondaryInk` and `caption`. The colors match the measured gray levels of the hardware view: the body near 41 of 255, the grooves near 23, the crests near 47, and the ridge tops near 52. The page has no light stage, so nothing bright surrounds the instrument. The ribbon and mark sizes change value. The old values fit the 67 px strip, which no longer exists.

## Make each touch glow and fade

Each mark keeps its shape and its hue, so color is not the only cue. Under each mark, a gradient in the same hue fades from half opacity at the mark edge to zero at twice the mark radius, so a glow costs one fill. Each ring, line, and tick also draws over a `chrome` stroke 2 px wider. Without it, Strike and Lift fall under 3:1 on the crest highlight. Press is a soft circle that grows with pressure up to 72 px. It is brightest just inside its edge and clear at the edge, so its size reads at once without a hard outline.

Each change fades out instead of stopping. The feedback model sets `attack` for one frame and keeps a released note for only 200 ms, and the keytracking piano needs that model as it is. The surface therefore keeps its own short list of fading marks. A new `attack` starts a Strike bloom that opens out and fades over 700 ms. A new release starts a Lift ripple that grows from the Press circle and fades over 900 ms, while the circle and the light dissolve. The ripple starts at the release time that the feedback gives, so a late frame does not restart it. A 60 Hz timer repaints the surface only while a mark fades, and it stops when the list is empty or the surface is off the screen. Each fade grows fast and then slows, and its light falls on a smooth curve. With reduced motion, the list stays empty and the fixed Strike bar and Lift ring show instead. The gallery fixes the clock, so each snapshot is the same.

The Slide trail fades from zero at the field bottom to full opacity at the light. This makes the trail read as the path of the touch. The selection dot shows only with the keyboard cue, so the instrument shows no blue dot to a touch or mouse player.

## Choose a preset on the page

The first build had no way to change the preset on the page except `<` and `>` in the top bar, which step one preset at a time. A player who wants a sound that is ten rows away had to leave the instrument for the preset browser and come back, and each trip put the hands and the eyes somewhere else. The page therefore gets one preset selector. It is the shared `ComboBox` primitive, because that control already has the list menu, the keyboard steps, the focus ring, the help, and the canvas scale.

The selector must list the same presets as the arrows, or the two controls would disagree about what comes next. `registerPresetBrowser` already decides the rows of the arrows: the open playlist, or the rows of the browser search and filters, without the rows that Solstice cannot read. That decision becomes one function. The arrows step through its rows, and the same rows go to the page as `SeaboardPresetsModel`, with the row of the open preset. `PresetLibrary::adjacent` had no other caller after this change, so it goes. The browser update sends the model, so a library scan, a filter change, and each load keep the selector current. The page has no service. A choice sends the typed `LoadPreset` action, and the registration loads it with the same function as a browser click. Thus a choice opens the unsaved dialog when the preset has edits, the page stays open, and the top bar and the selector show the new preset after the load.

A choice changes the sound under the fingers, so the page ends its local notes before it sends the action, as an octave change does. The surface already ends them when the selector takes the keyboard focus, but a second finger can hold a note while the first one opens the menu. Notes from a MIDI instrument stay with the engine.

The box has no label line, because it shows the preset name and the top bar names the preset too. It is a 24 px compact box, the height of the top bar controls, 32 px above the body and as wide as the seven centre keywaves. Thus it lines up with the instrument and leaves the stage clear. The Factory Library has about 2,400 presets. The menu normally measures each name to find its width, and that took about 300 ms under x64 emulation. The page gives the menu a fixed area under the box with the width of the box, so the menu opens in about 6 ms. The selector also builds its items again only when the list changes, because the browser update runs after each edit.

## Show the keyboard position on the played note

The first build used the shell focus ring for the surface. The page gives the surface the focus when it opens, so Space plays at once, and a click on a keywave keeps the focus there. The shell therefore drew a bright cyan frame around the whole playing surface for each player, also for a player who only used the mouse or a touch screen. The frame covered the bezel, competed with the touch marks, and still did not show which note Space would play.

The surface now draws its own cue, and a new `ownFocusCue` component property tells `AppShell` to skip its ring for that component. The cue is the shell focus ring around the selected keywave and the selection dot under it, in the `focus` token. It shows when Tab moves the focus to the surface and after each surface key, and a touch or a click hides it. JUCE gives the cause of each focus change, so the surface needs no global input tracker. The surface keeps the focus through a click, so the keys still work at once, and the screen reader still reads the surface and its selected note.

## Keep the chevrons and the type icons honest

The chevrons already called `stepOctave`, which moves the first note by 12 and ends the local gestures before the new range shows. The body art is the same in each octave, so a player cannot see the move, and only the pitch proves it. The tests therefore send real pointer events through a test peer to each chevron, play the same keywave before and after, and check a 12-semitone change. They also check that Tab from the surface reaches `Octave up` and that Return moves the range, that a chevron stops at each limit, and that a hardware note stays in the feedback.

The preset browser marks each row with an MPE or Standard icon in the Press or Glide hue, but the page selector showed names alone. The two pickers list the same presets, so they now show the same icons. `presetKindMarker` in `PresetBrowserModel.h` is the one source of the icon, the name, and the hue for both. `SeaboardPreset` carries the row type from the browser rows, and `SelectorChoice` gets an optional `RowMarker`. The list menu draws the marker before the label at the browser row size, and the closed box draws the marker of the open preset before its name. A screen reader hears the type name first on each menu row, as on a browser row. The page keeps its fixed menu area, its rebuild only on a list change, its order, and its load through the browser load function, so the speed, the favorites and playlist order, and the unsaved dialog stay as before.

Tests:

- The page contract finds `Preset`, `Octave down`, `Seaboard Block`, and `Octave up` in this Tab order, and the box matches its geometry row at full scale and at 75%.
- The box shows the open preset, or the name of a preset outside the list. An empty list disables it.
- A choice ends a held note once and then sends `LoadPreset`. The menu opens under the box with the width of the box.
- The selector lists the rows of the arrows without an unreadable row, follows each arrow step, and asks about unsaved edits before a load.
- In the editor, a choice loads the preset, the engine gets it, and the `SEABOARD` page stays open.
- The `seaboard-presets` gallery frames show the open list.

## Build order

The work is one pull request with ordered commits. The specs and the mock come first, so the build has a target. The page and the removal can then build in one step, because the removal changes the same panels that the page replaces.

```text
A  Spec, design, and target mock ──> B  Page, tab, and removal ──> C  Tests, snapshots, and Changeset
```

### Slice A: Spec, design, and target mock

Update the specs, this design, `DESIGN.md`, and the drawn `seaboard-block.png` target. Record the page in the mock manifest.

### Slice B: Page, tab, and removal

Add the tokens, the icon, `SeaboardPage`, the tab, and the controller wiring. Remove the inline views. Change only the drawing code of `SeaboardSurface`.

Tests:

- The shell contract finds `SEABOARD` in the center group in each host state and in the plug-in profile.
- The page contract finds `Octave down`, `Seaboard Block`, and `Octave up` and no other control.
- The page, the body, the surface, and the chevrons match the geometry rows at full scale and at 75%.
- A chevron changes the range, ends the local notes, and stops at each limit.
- Removal of the page ends the local notes once.
- An unchanged feedback list requests no repaint, and a changed list does not draw the body art again.
- A light line sits on the centre of each sharp cell and on no natural cell.
- The Press circle grows with pressure. A Strike bloom and a Lift ripple fade out on their own, and reduced motion starts no fade.
- The workspace and the browser have no `Piano view` control and keep their measured piano bounds.

### Slice C: Tests, snapshots, and Changeset

Refresh the `seaboard-*` gallery frames as page frames, and refresh the shell, workspace, and browser snapshots. Add the Changeset.

## Windows touch gestures

[#439](https://github.com/sabbour/solstice/issues/439) found that a three- or four-note chord on the page can switch apps or desktops on Windows 11. Windows keeps three- and four-finger touches for its own gestures while `Three and four-finger touch gestures` is on, and [an app cannot receive them](https://learn.microsoft.com/en-us/troubleshoot/windows/win32/finger3or4-touch-interaction-no-longer-works). Windows has no option that lets one window keep these touches. Solstice therefore cannot fix the problem on the playing surface, and it must not turn off a Windows-wide setting for the player.

The fix tells the player what to change and gives a direct path to it. The `seaboard.surface` and `tab.seaboard` help topics give the Settings path and name `Touch Settings`. The `Touch Settings` help also says that the touch screen stays on. The page stays clean, because a notice on the instrument would cover the playing surface for players who do not use chords of three or more notes. The app menu already holds the commands that leave Solstice, so it gets a `Touch Settings` row with the external link icon, before `Manual`. The menu shows its help in the Info panel, also over the `SEABOARD` page.

The row shows only when `win::touchScreen` reports a touch screen, because a computer without one never gets these gestures. `EditorController` sets `EditorParts::openTouchSettings` in that case, so the standalone app and Solstice VST3 get the same row and keep their other menu rows and host settings. A click calls `win::openTouchSettings`, which opens `ms-settings:devices-touch` with `ShellExecuteExW`. Solstice opens nothing before the click and writes no Windows setting. If the shell call fails, the editor shows the Windows error. The tokens keep the card height without the row, and `AppMenu` adds one row height when the row shows.

`TopBarRegistrationTests` checks that the row is absent without a touch screen, and that with one it shows, gives the Settings path in its help, and calls the opener once on a click without a change to the preset. The layout contract checks the row order in the `Touch screen` state, and the `menu-app-touch` gallery frames show the card.

## Not in this phase

- The Windows touch contact-area adapter stays separate. Without it, a touch without pressure uses the hold ramp.
