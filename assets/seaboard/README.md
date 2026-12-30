# Seaboard Block art

`seaboard-block.svg` is the body of the Seaboard Block on the `SEABOARD` page. It is 1264 by 632 units, the size of `tokens::canvas::seaboard::body`, and the page scales it to the body rectangle.

The art follows a straight-on view of the hardware. It has a rounded dark body with a soft rim, two smooth glide ribbons, and 25 contoured keywaves. Ten sharp ridges rise over the upper half of the field in groups of two and three, and each has a crisp light line down its centre. Each ridge drops on a curved shoulder, and its soft shadow bends into the groove of its lower keywave. Each keywave has the centre of its hit cell in `SeaboardSurface`, so the marks and the touches land on the drawn keywaves. Outside the body the art is clear.

[`tools/ui/seaboard_art.py`](../../tools/ui/seaboard_art.py) writes both appearances. Change the script, run `python tools/ui/seaboard_art.py`, and commit the script and the changed SVG files together. The script takes the body, surface, ribbon, and cell sizes from the tokens, so change both if a size changes.

`seaboard-block-contrast.svg` uses the same paths as Dark. The natural crests take more light, and each ridge shoulder fades into the crest below it. The two glide ribbons keep the body color.

The art uses only the Seaboard colors in [DESIGN.md](../../DESIGN.md), `secondaryInk` for the light lines, and `caption` for the rim. The page draws the light lines in `caption` while the surface refuses input. JUCE `Drawable` has no blur, so each soft light and shadow is a stack of round strokes with a smooth opacity curve. The file also uses paths, rectangles, linear gradients, opacity, transforms, and one clip path, which JUCE `Drawable` renders.

The art is original vector work for Solstice. No ROLI file, image, or 3D model went into it. It is part of Solstice and uses the MIT License in [LICENSE](../../LICENSE).
