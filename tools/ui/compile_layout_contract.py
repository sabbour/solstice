#!/usr/bin/env python3
"""Generate the Equator2 layout fixture from EDITOR_UI.md."""

import argparse
import json
import re
from pathlib import Path


CONTROL_TYPES = {
    "Bipolar slider",
    "Button",
    "Checkbox",
    "Chip",
    "Crop handle",
    "Curve selector",
    "Diagram tile",
    "Draggable value",
    "Drop target",
    "Drag handle",
    "Editable graph",
    "Expandable row",
    "Filter tile",
    "Graph handle",
    "Icon button",
    "Icon tab",
    "Icon toggle",
    "Image",
    "Knob",
    "Link",
    "Load row",
    "Menu item",
    "Meter",
    "Multiline text field",
    "Piano",
    "Preview",
    "Read-only badge",
    "Read-only graph",
    "Read-only row",
    "Read-only selector",
    "Read-only text",
    "Read-only value",
    "Search field",
    "Segment button",
    "Selectable badge",
    "Selectable card",
    "Selectable row",
    "Selectable tile",
    "Selector",
    "Slider",
    "Source dot",
    "Source tab",
    "Square selector button",
    "Status badge",
    "Status banner",
    "Tab",
    "Text field",
    "Toggle",
    "Vertical fader",
    "Waveform button",
    "X/Y pad",
}

PENDING_REGIONS = (
    ("B", "Fixed canvas and measured panel geometry"),
    ("N", "Shared selection and cross-panel actions"),
    ("C", "Shell controls and overlays after dirty file actions"),
    ("D", "SYNTH"),
    ("E", "ROUTING"),
    ("F", "EFFECTS"),
    ("G", "Lower workspace"),
    ("H", "GLOBAL"),
    ("I", "Modulation pop-up"),
    ("J", "Shared gestures and selector menus"),
    ("K", "Unsaved dialog"),
    ("L", "Preset browser"),
    ("M", "SAVE AS"),
)

RECTANGLE = re.compile(
    r"\((-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\)"
)
RANGE = re.compile(r"^(\d+)[–-](\d+)$")
CONTROL_HEADER = (
    "Page",
    "State",
    "Region",
    "Side",
    "Occurrence",
    "Label",
    "Type",
)
GEOMETRY_HEADER = ("State", "Panel", "Canvas bounds", "Evidence")


def cells(line):
    if not line.startswith("|") or not line.endswith("|"):
        return ()
    return tuple(cell.strip() for cell in line[1:-1].split("|"))


def text(value):
    return value.replace("`", "").strip()


def variants(value):
    return tuple(text(item) for item in value.split(" + "))


def occurrences(value):
    value = text(value)
    if value == "—":
        return (value,)
    match = RANGE.match(value)
    if match:
        return tuple(str(index) for index in range(int(match.group(1)), int(match.group(2)) + 1))
    return (value,)


def order_expansions(rows):
    groups = {}
    order = []
    for row in rows:
        key = (row[0], row[2], row[3])
        if key not in groups:
            order.append(key)
            groups[key] = []
        groups[key].append(row)

    result = []
    for key in order:
        group = groups[key]
        if any(row[4].isdigit() for row in group):
            group = sorted(
                group,
                key=lambda row: (int(row[4]) if row[4].isdigit() else 10**9),
            )
        result.extend(group)
    return result


def expand_side(value, occurrence):
    value = text(value)
    choices = {}
    for item in value.split(","):
        parts = item.strip().split(" ", 1)
        if len(parts) == 2 and parts[0].isdigit():
            choices[parts[0]] = parts[1]
    return choices.get(occurrence, value)


def parse_controls(document):
    if "## Layout contract" not in document:
        return []
    lines = document.splitlines()
    result = []
    inside = False
    expected_header = None

    for line in lines:
        if line.startswith("## Layout contract"):
            inside = True
            continue
        if inside and line.startswith("### "):
            expected_header = None
        if inside and line.startswith("## ") and not line.startswith("### "):
            break
        row = cells(line)
        if row == CONTROL_HEADER:
            expected_header = row
            continue
        if len(row) == 0 or expected_header is None:
            continue
        if len(row) != 7:
            if all(cell and set(cell) <= {"-"} for cell in row):
                continue
            raise SystemExit(f"layout contract row has {len(row)} columns, expected 7: {line}")
        if all(cell and set(cell) <= {"-"} for cell in row):
            continue

        page, state, region, side, occurrence, label, control_type = row
        control_type = text(control_type)
        if control_type not in CONTROL_TYPES:
            raise SystemExit(f"unknown layout control type {control_type!r} in {line}")

        for page_value in variants(page):
            for state_value in variants(state):
                for occurrence_value in occurrences(occurrence):
                    result.append(
                        (
                            page_value,
                            state_value,
                            text(region),
                            expand_side(side, occurrence_value),
                            occurrence_value,
                            text(label),
                            control_type,
                        )
                    )

    if not result:
        raise SystemExit("EDITOR_UI.md has no layout contract controls")

    seen = set()
    for row in result:
        key = row[:6]
        if key in seen:
            raise SystemExit(f"layout contract contains a duplicate entry: {row}")
        seen.add(key)

    return order_expansions(result)


def parse_geometry(document):
    if "## Equator2 geometry" not in document:
        return [], []
    lines = document.splitlines()
    result = []
    rows = []
    inside = False
    expected_header = None

    for line in lines:
        if line.startswith("## Equator2 geometry"):
            inside = True
            continue
        if inside and line.startswith("### "):
            expected_header = None
        if inside and line.startswith("## "):
            break
        row = cells(line)
        if row == GEOMETRY_HEADER:
            expected_header = row
            continue
        if len(row) == 0 or expected_header is None:
            continue
        if len(row) != 4:
            if all(cell and set(cell) <= {"-"} for cell in row):
                continue
            raise SystemExit(f"geometry row has {len(row)} columns, expected 4: {line}")
        if all(cell and set(cell) <= {"-"} for cell in row):
            continue

        state, panel, bounds, evidence = map(text, row)
        if not evidence.startswith("Bounds"):
            continue
        rows.append((state, panel, bounds, evidence))
        rectangles = RECTANGLE.findall(bounds)
        for index, rectangle in enumerate(rectangles, start=1):
            result.append(
                (
                    state,
                    panel,
                    str(index),
                    *(int(value) for value in rectangle),
                    evidence,
                )
            )

    if not result:
        raise SystemExit("EDITOR_UI.md has no measured Bounds rectangles")
    return result, rows


def cpp(value):
    return json.dumps(value, ensure_ascii=True)


def emit(controls, geometry, geometry_rows, output):
    lines = [
        "#pragma once",
        "",
        "#include <array>",
        "#include <string_view>",
        "",
        "namespace solstice::layout_contract",
        "{",
        "struct Control",
        "{",
        "    std::string_view page;",
        "    std::string_view state;",
        "    std::string_view region;",
        "    std::string_view side;",
        "    std::string_view occurrence;",
        "    std::string_view label;",
        "    std::string_view type;",
        "};",
        "",
        "struct Rectangle",
        "{",
        "    std::string_view state;",
        "    std::string_view panel;",
        "    std::string_view occurrence;",
        "    int x;",
        "    int y;",
        "    int width;",
        "    int height;",
        "    std::string_view evidence;",
        "};",
        "",
        "struct PendingRegion",
        "{",
        "    std::string_view slice;",
        "    std::string_view region;",
        "};",
        "",
        "struct GeometryRule",
        "{",
        "    std::string_view state;",
        "    std::string_view panel;",
        "    std::string_view bounds;",
        "    std::string_view evidence;",
        "};",
        "",
        "inline constexpr std::array controls",
        "{",
    ]
    for row in controls:
        lines.append("    Control{" + ", ".join(cpp(value) for value in row) + "},")
    lines.extend(
        [
            "};",
            "",
            "inline constexpr std::array rectangles",
            "{",
        ]
    )
    for row in geometry:
        values = [cpp(row[0]), cpp(row[1]), cpp(row[2])]
        values.extend(str(value) for value in row[3:7])
        values.append(cpp(row[7]))
        lines.append("    Rectangle{" + ", ".join(values) + "},")
    lines.extend(
        [
            "};",
            "",
            "inline constexpr std::array geometryRules",
            "{",
        ]
    )
    for row in geometry_rows:
        lines.append("    GeometryRule{" + ", ".join(cpp(value) for value in row) + "},")
    lines.extend(
        [
            "};",
            "",
            "inline constexpr std::array pendingRegions",
            "{",
        ]
    )
    for slice, region in PENDING_REGIONS:
        lines.append(f"    PendingRegion{{{cpp(slice)}, {cpp(region)}}},")
    lines.extend(
        [
            "};",
            "}",
            "",
        ]
    )

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--spec", type=Path, action="append", required=True)
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()

    all_controls = []
    all_geometry = []
    all_geometry_rows = []
    for spec in arguments.spec:
        document = spec.read_text(encoding="utf-8")
        all_controls.extend(parse_controls(document))
        geometry, geometry_rows = parse_geometry(document)
        all_geometry.extend(geometry)
        all_geometry_rows.extend(geometry_rows)

    seen = set()
    for row in all_controls:
        key = row[:6]
        if key in seen:
            raise SystemExit(f"layout contracts contain a duplicate entry: {row}")
        seen.add(key)
    if not all_controls:
        raise SystemExit("specs have no layout contract controls")
    if not all_geometry:
        raise SystemExit("specs have no measured Bounds rectangles")
    emit(all_controls, all_geometry, all_geometry_rows, arguments.output)


if __name__ == "__main__":
    main()
