# Phase 878 design: Seaboard key contrast

Issue: #878. Spec: [MPE piano](../specs/MPE_PIANO.md#choose-the-seaboard-key-appearance).
Architecture: [UI state](../ARCHITECTURE.md#ui-state).
Visual contract: [Seaboard key contrast](../../.impeccable/mocks/SCREENS.md#seaboard-key-contrast).

## What this phase delivers

Players can distinguish natural notes from accidentals with the Contrast appearance.
The original Dark appearance stays the default.
A compact Keys selector sits at the upper right, clear of the preset selector and the instrument.

## Starting point

`SeaboardPage::Stage` draws cached SVG artwork under `SeaboardSurface`.
The surface owns 25 equal note cells and draws tuning labels and gesture marks.
The page survives view changes, so it already owns the octave range for the life of the editor window.
It can retain the appearance in the same way.

## Change the drawing, keep the instrument

The page owns a typed Dark or Contrast choice and a shared `SegmentedSelector`.
The selector changes the stage and the surface together.
An appearance change leaves the gesture tracker and the feedback list intact.
The model update path leaves the appearance intact, so engine and preset updates cannot reset the choice.

The 25 equal touch cells describe the gestures, not the shape of the rubber.
Drawing those cells as keys would cut across the curved shoulders and hide the valleys.
Instead, `tools/ui/seaboard_art.py` generates both appearances from the same paths.
Contrast gives the natural crests more light and fades each dark shoulder into the crest below it.
The valleys, ridge highlights, light lines, and ribbon transitions follow the original contours.
The stage caches the selected artwork. The surface keeps the equal touch targets and one-semitone Glide distance.

Contrast uses bright tuning text across the whole surface.
Pressure circles gain an outlined ring that stays visible as Glide crosses a crest.
The focus cue also gains a dark underlay on the light field.

## Build order

The spec and target mock come first.
The next slice adds the selector, cached drawing, contrast treatment, and focused UI tests.
The tests cover keyboard access, view retention, unchanged gesture geometry, stage caching, and the two editor profiles at minimum scale.
The comparison follows each ridge shadow as it bends into the groove and checks the fade from each crest into the ribbon.
Gallery captures show Dark and Contrast at full scale and 75%, plus Contrast at the 68% minimum.

## Related work

Issue #877 owns the Tuning control beside View.
This change keeps that placement and adds Keys at the other edge of the page.
