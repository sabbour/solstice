#!/usr/bin/env python3
"""Write the Dark and Contrast versions of the SEABOARD page body.

The art is one 1264 by 632 unit body, the size of tokens::canvas::seaboard::body. The playing surface starts 32 units
from the left and 12 units from the top. It has 25 keywaves of 48 units, between a 56 unit upper ribbon and a 56 unit
lower ribbon. Each keywave of the art has the same centre as its hit cell in SeaboardSurface. Outside the rounded body
the art is clear.

The art uses only colors from src/ui/theme/Tokens.h and only the SVG features that JUCE Drawable renders: paths,
rectangles, strokes, linear gradients, opacity, transforms, and one clip path. JUCE Drawable has no blur, so each soft
light and each soft shadow is a stack of round strokes on one center line. The strokes go from wide and faint to
narrow and strong, and their combined opacity follows a smooth curve. Run this script again after a change to the
geometry or the colors, and commit both SVG files.
"""

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "assets" / "seaboard" / "seaboard-block.svg"

# JUCE replaces the exact secondaryInk color with caption while the surface refuses input.
tokens = (ROOT / "src" / "ui" / "theme" / "Tokens.h").read_text(encoding="utf-8")
colors = dict(re.findall(r"uint32_t\s+(\w+)\s*\{\s*0xff([0-9a-fA-F]{6})\s*\}", tokens))
BODY = "#" + colors["seaboardBody"]
SHADOW = "#" + colors["keywaveShadow"]
CREST = "#" + colors["keywaveCrest"]
CONTRAST_CREST = "#" + colors["keywaveContrastCrest"]
HIGHLIGHT = "#" + colors["keywaveHighlight"]
LINE = "#" + colors["secondaryInk"]
RIM = "#" + colors["caption"]

# Body and surface geometry from tokens::canvas::seaboard and tokens::size.
WIDTH, HEIGHT, RADIUS = 1264, 632, 20
SURFACE_X, SURFACE_Y, SURFACE_WIDTH, SURFACE_HEIGHT = 32, 12, 1200, 588
RIBBON = 56
NOTES = 25
CELL = SURFACE_WIDTH / NOTES
FIELD_TOP = SURFACE_Y + RIBBON
FIELD_BOTTOM = SURFACE_Y + SURFACE_HEIGHT - RIBBON
FIELD_HEIGHT = FIELD_BOTTOM - FIELD_TOP
FIELD_LEFT = SURFACE_X
FIELD_RIGHT = SURFACE_X + SURFACE_WIDTH
SHARPS = {1, 3, 6, 8, 10}

# A sharp ridge is raised over the upper half of the field. Its left part ends at the shoulder, and its right part
# bends right into the next natural crest. The shadow at its left side bends right under the shoulder and continues as
# the groove of the sharp keywave between the two lower natural crests.
RIDGE_HALF = 29
SHOULDER = FIELD_TOP + 0.5 * FIELD_HEIGHT
STRIP_OFFSET = 38
VALLEY_OFFSET = 46
GROOVE_HALF = 15
SEAM_HALF = 9
LINE_TOP = FIELD_TOP + 0.12 * FIELD_HEIGHT
LINE_BOTTOM = SHOULDER - 14
LINE_WIDTH = 4
STEPS = 8

# Each soft stroke has a full width, a core width, a core opacity, and a shift of the core to the right.
STRIP = (30, 8, 0.85, 0)
VALLEY = (44, 16, 0.88, 0)
GROOVE = (44, 18, 0.9, 0)
SEAM = (30, 8, 0.8, 0)
WALL = (44, 16, 0.85, 0)
RIDGE_PART = (34, 22, 0.97, 0)
CAP = (46, 20, 0.8, 0)


def n(value):
    text = f"{value:.2f}".rstrip("0").rstrip(".")
    return "0" if text == "-0" else text


def smooth(value):
    return value * value * (3 - 2 * value)


def centre(index):
    return FIELD_LEFT + CELL * (index + 0.5)


def is_sharp(index):
    return index % 12 in SHARPS


def strip_offset(index):
    """Returns the distance from a ridge centre to its shadow strip. A strip beside a valley is wider and further out."""
    return VALLEY_OFFSET if index > 1 and is_sharp(index - 2) else STRIP_OFFSET


def soft(path, colour, profile):
    """Returns a stack of round strokes whose combined opacity rises on a smooth curve from the edge to the core.

    The path can be a function of the layer position from 0 at the faint edge to 1 at the core. A core that stops
    before the faint layers makes the stroke fade out along its length.
    """
    total, core, opacity, shift = profile
    strokes = []
    previous = 0.0
    for step in range(STEPS):
        t = step / (STEPS - 1)
        d = path(t) if callable(path) else path
        width = total - (total - core) * t
        target = opacity * smooth((step + 1) / STEPS)
        layer = 1 - (1 - target) / (1 - previous)
        previous = target
        move = f' transform="translate({n(shift * t)} 0)"' if shift else ""
        strokes.append(
            f'<path d="{d}" stroke="{colour}" stroke-opacity="{n(layer)}" stroke-width="{n(width)}"{move}/>'
        )
    return strokes


def eased(colour, start, end, count=9):
    """Returns gradient stops that move from one opacity to another on a smooth curve."""
    return [(i / (count - 1), colour, start + (end - start) * smooth(i / (count - 1))) for i in range(count)]


def stops(entries):
    return "".join(
        f'<stop offset="{n(offset)}" stop-color="{colour}"'
        + ("" if opacity == 1 else f' stop-opacity="{n(opacity)}"')
        + "/>"
        for offset, colour, opacity in entries
    )


def linear(identifier, x1, y1, x2, y2, entries):
    return (
        f'<linearGradient id="{identifier}" x1="{n(x1)}" y1="{n(y1)}" x2="{n(x2)}" y2="{n(y2)}" '
        'gradientUnits="userSpaceOnUse">' + stops(entries) + "</linearGradient>"
    )


def spans(index):
    """Returns the upper and the lower span of a natural keywave, or no upper span between two ridges."""
    left_sharp = index > 0 and is_sharp(index - 1)
    right_sharp = index < NOTES - 1 and is_sharp(index + 1)
    cell_left = FIELD_LEFT + CELL * index

    if index == 0:
        upper_left = lower_left = FIELD_LEFT + 2
    elif left_sharp:
        upper_left = centre(index - 1) + RIDGE_HALF + 2
        lower_left = centre(index - 1) + GROOVE_HALF
    else:
        upper_left = lower_left = cell_left + SEAM_HALF

    if index == NOTES - 1:
        upper_right = lower_right = FIELD_RIGHT + 14
    elif right_sharp:
        upper_right = centre(index + 1) - strip_offset(index + 1)
        lower_right = centre(index + 1) - GROOVE_HALF
    else:
        upper_right = lower_right = cell_left + CELL - SEAM_HALF

    upper = None if left_sharp and right_sharp else (upper_left, upper_right)
    return upper, (lower_left, lower_right)


def crest_profile(left, right):
    """A natural crest rises slowly at its left, holds its light, and falls fast at its right."""
    width = right - left
    return (width * 1.05, width * 0.42, 0.95, width * 0.16)


def vertical(x, top, bottom):
    return f"M{n(x)} {n(top)}V{n(bottom)}"


def build(contrast=False):
    defs = [f'<clipPath id="body"><rect width="{WIDTH}" height="{HEIGHT}" rx="{RADIUS}"/></clipPath>']
    defs.append(linear("topEdge", 0, 0, 0, 26, eased(HIGHLIGHT, 1, 0)))
    defs.append(linear("bottomEdge", 0, HEIGHT - 32, 0, HEIGHT, eased(SHADOW, 0, 0.75)))
    defs.append(linear("leftEdge", 0, 0, 26, 0, eased(SHADOW, 0.85, 0)))
    defs.append(linear("rightEdge", WIDTH - 30, 0, WIDTH, 0, eased(CREST, 0, 1)))
    # The natural keywaves sit lower than the ridges, so the upper field is dimmer than the lower field.
    defs.append(linear("upperField", 0, SHOULDER - 10, 0, SHOULDER + 34, eased(BODY, 0.36 if contrast else 0.6, 0)))
    if contrast:
        # Fade the dark shoulder into the lighter crest below it before the round stroke ends.
        defs.append(linear("shoulder", 0, SHOULDER - 10, 0, SHOULDER + 52, eased(CREST, 1, 0)))
    defs.append(linear("fieldTop", 0, FIELD_TOP - 6, 0, FIELD_TOP + 26, eased(BODY, 1, 0)))
    defs.append(linear("fieldBottom", 0, FIELD_BOTTOM - 26, 0, FIELD_BOTTOM + 10, eased(BODY, 0, 1)))
    defs.append(
        linear("rim", 0, HEIGHT, WIDTH, 0, [(0, RIM, 0.04), (0.4, RIM, 0.14), (0.6, RIM, 0.26), (1, RIM, 0.3)])
    )

    lights = []
    shadows = []
    ridges = []
    lines = []
    naturals = [index for index in range(NOTES) if not is_sharp(index)]
    sharps = [index for index in range(NOTES) if is_sharp(index)]

    for index in naturals:
        upper, (lower_left, lower_right) = spans(index)
        lower = (lower_left + lower_right) / 2
        if upper is None:
            # The round top of the crest starts under the valley shadow, so the shadow hides it.
            path = vertical(lower, SHOULDER - 30, FIELD_BOTTOM - 18)
        else:
            # One light runs down the keywave and bends from the upper span to the lower span under the shoulder.
            top = (upper[0] + upper[1]) / 2
            path = (
                f"M{n(top)} {n(FIELD_TOP + 20)}V{n(SHOULDER)}"
                f"C{n(top)} {n(SHOULDER + 20)} {n(lower)} {n(SHOULDER + 20)} {n(lower)} {n(SHOULDER + 40)}"
                f"V{n(FIELD_BOTTOM - 18)}"
            )
        lights += soft(path, CONTRAST_CREST if contrast else CREST, crest_profile(lower_left, lower_right))
        if index < NOTES - 1 and not is_sharp(index + 1):
            seam = FIELD_LEFT + CELL * (index + 1)
            shadows += soft(vertical(seam, FIELD_TOP + 20, FIELD_BOTTOM - 16), SHADOW, SEAM)

    # The field sits lower than the bezels. Its left wall is in shadow and its right wall takes the light.
    shadows += soft(vertical(14, FIELD_TOP + 16, FIELD_BOTTOM - 16), SHADOW, WALL)
    lights += soft(vertical(FIELD_RIGHT + 16, FIELD_TOP + 16, FIELD_BOTTOM - 16), CREST, (40, 16, 0.9, 0))

    for index in sharps:
        x = centre(index)
        strip = x - strip_offset(index)
        middle = SHOULDER + 14
        shadows += soft(
            vertical(strip, FIELD_TOP + 20, SHOULDER - 6), SHADOW, VALLEY if strip_offset(index) == VALLEY_OFFSET else STRIP
        )
        shadows += soft(
            f"M{n(strip)} {n(SHOULDER - 12)}C{n(strip)} {n(middle)} {n(x)} {n(middle - 6)} {n(x)} {n(SHOULDER + 40)}"
            f"V{n(FIELD_BOTTOM - 16)}",
            SHADOW,
            GROOVE,
        )

        # The left part of the ridge ends at the shoulder. The right part holds 18 units longer, then bends right.
        left = x - RIDGE_HALF / 2
        right = x + RIDGE_HALF / 2
        ridges += soft(vertical(left, FIELD_TOP + 14, SHOULDER - 14), CREST, RIDGE_PART)
        # The tail ends on the next natural crest, so its round end blends into the same light.
        ridges += soft(
            f"M{n(right)} {n(FIELD_TOP + 14)}V{n(SHOULDER + 2)}"
            f"C{n(right)} {n(SHOULDER + 24)} {n(right + 30)} {n(SHOULDER + 20)} {n(right + 30)} {n(SHOULDER + 48)}"
            f"V{n(SHOULDER + 52)}",
            "url(#shoulder)" if contrast else CREST,
            RIDGE_PART,
        )
        # The ridge top takes more light than the natural keywaves beside it.
        ridges += soft(vertical(x, FIELD_TOP + 20, SHOULDER - 40), HIGHLIGHT, (50, 26, 0.7, 0))
        ridges += soft(vertical(x, FIELD_TOP + 22, FIELD_TOP + 80), HIGHLIGHT, CAP)
        lines.append(
            f'<rect x="{n(x - LINE_WIDTH / 2)}" y="{n(LINE_TOP)}" width="{LINE_WIDTH}" '
            f'height="{n(LINE_BOTTOM - LINE_TOP)}" rx="{n(LINE_WIDTH / 2)}" fill="{LINE}"/>'
        )

    edges = [
        f'<rect width="{WIDTH}" height="26" fill="url(#topEdge)"/>',
        f'<rect y="{HEIGHT - 32}" width="{WIDTH}" height="32" fill="url(#bottomEdge)"/>',
        f'<rect width="26" height="{HEIGHT}" fill="url(#leftEdge)"/>',
        f'<rect x="{WIDTH - 30}" width="30" height="{HEIGHT}" fill="url(#rightEdge)"/>',
    ]
    stroke_group = '<g fill="none" stroke-linecap="round">'
    # Cover the faint round ends of the widest strokes after the ribbon fades reach full opacity.
    bleed = 16 if contrast else 0
    lines_out = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}" height="{HEIGHT}" viewBox="0 0 {WIDTH} {HEIGHT}" '
        'role="img" aria-labelledby="title desc">',
        '  <title id="title">Seaboard Block</title>',
        '  <desc id="desc">A dark rounded instrument body with 25 contoured keywaves between two flat glide ribbons. '
        'Ten raised sharp ridges in groups of two and three carry light lines. Each ridge drops on a curved shoulder, '
        'and its shadow bends into the groove of its lower keywave.</desc>',
        "  <defs>",
        *(f"    {item}" for item in defs),
        "  </defs>",
        '  <g clip-path="url(#body)">',
        f'    <rect width="{WIDTH}" height="{HEIGHT}" fill="{BODY}"/>',
        f"    {stroke_group}",
        *(f"      {item}" for item in lights),
        "    </g>",
        f'    <rect y="{n(FIELD_TOP - 10)}" width="{WIDTH}" height="{n(SHOULDER + 34 - FIELD_TOP + 10)}" fill="url(#upperField)"/>',
        f"    {stroke_group}",
        *(f"      {item}" for item in shadows + ridges),
        "    </g>",
        f'    <rect y="{n(FIELD_TOP - 6 - bleed)}" width="{WIDTH}" height="{32 + bleed}" fill="url(#fieldTop)"/>',
        f'    <rect y="{n(FIELD_BOTTOM - 26)}" width="{WIDTH}" height="{36 + bleed}" fill="url(#fieldBottom)"/>',
        *(f"    {item}" for item in lines + edges),
        "  </g>",
        f'  <rect x="0.5" y="0.5" width="{WIDTH - 1}" height="{HEIGHT - 1}" rx="{RADIUS - 0.5}" fill="none" '
        'stroke="url(#rim)" stroke-width="1"/>',
        "</svg>",
        "",
    ]
    return "\n".join(lines_out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    for contrast in (False, True):
        output = args.output.with_stem(args.output.stem + "-contrast") if contrast else args.output
        output.write_text(build(contrast), encoding="utf-8", newline="\n")
        print(f"Wrote {output}")


if __name__ == "__main__":
    main()
