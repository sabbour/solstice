#!/usr/bin/env python3
"""Generate the Equator2 layout fixture from structured test data."""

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
    "Disclosure button",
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
    "Segmented selector",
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
)

RECTANGLE = re.compile(
    r"\((-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\)"
)
CONTROL_KEYS = ("page", "state", "region", "side", "occurrence", "label", "type", "row")
GEOMETRY_KEYS = ("state", "panel", "bounds", "evidence")


def load_rows(path, name, keys):
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not isinstance(data.get(name), list) or not data[name]:
        raise SystemExit(f"{path} needs a non-empty {name} list")
    rows = []
    for item in data[name]:
        if not isinstance(item, dict) or set(item) != set(keys):
            raise SystemExit(f"invalid {name} entry in {path}: {item!r}")
        row = tuple(item[key] for key in keys)
        for key, value in zip(keys, row):
            if key == "row":
                if type(value) is not int or value < 0:
                    raise SystemExit(f"invalid row index in {path}: {value!r}")
            elif not isinstance(value, str) or not value.strip():
                raise SystemExit(f"invalid {key} in {path}: {value!r}")
        rows.append(row)
    return rows


def load_controls(path):
    rows = load_rows(path, "controls", CONTROL_KEYS)
    if any(row[6] not in CONTROL_TYPES for row in rows):
        raise SystemExit(f"unknown layout control type in {path}")
    if len({row[7] for row in rows}) != len(rows):
        raise SystemExit(f"duplicate layout row index in {path}")
    return rows


def load_geometry(path):
    rows = load_rows(path, "rules", GEOMETRY_KEYS)
    if len(set(rows)) != len(rows):
        raise SystemExit(f"duplicate geometry rule in {path}")
    rectangles = []
    for state, panel, bounds, evidence in rows:
        if not evidence.startswith("Bounds"):
            raise SystemExit(f"invalid geometry evidence in {path}")
        matches = RECTANGLE.findall(bounds)
        for index, rectangle in enumerate(matches, start=1):
            rectangles.append((state, panel, str(index), *(int(value) for value in rectangle), evidence))
    return rectangles, rows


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
        "    int row; // the table order of the row in its spec",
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
            f"inline constexpr std::array<PendingRegion, {len(PENDING_REGIONS)}> pendingRegions",
            "{{",
        ]
    )
    for slice, region in PENDING_REGIONS:
        lines.append(f"    PendingRegion{{{cpp(slice)}, {cpp(region)}}},")
    lines.extend(
        [
            "}};",
            "}",
            "",
        ]
    )

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--controls", type=Path, action="append", required=True)
    parser.add_argument("--geometry", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()

    all_controls = []
    for path in arguments.controls:
        all_controls.extend(load_controls(path))
    all_geometry, all_geometry_rows = load_geometry(arguments.geometry)

    seen = set()
    for row in all_controls:
        key = row[:6]
        if key in seen:
            raise SystemExit(f"layout contracts contain a duplicate entry: {row}")
        seen.add(key)
    if not all_controls:
        raise SystemExit("fixtures have no layout contract controls")
    if not all_geometry:
        raise SystemExit("fixtures have no measured Bounds rectangles")
    emit(all_controls, all_geometry, all_geometry_rows, arguments.output)


if __name__ == "__main__":
    main()
