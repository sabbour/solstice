#!/usr/bin/env python3
"""Write or check the record-level facts of the Equator2 structural fixtures.

Each evidence folder can hold a `structural.json` file. Its `pairs` list names
a before export, an after export, the edit kind, and the Equator2 gesture. This
tool computes the changed spans, the added and removed PARAM records, the
native defaults, and the affected routes from the export bytes. `--write`
stores the computed facts. `--check` fails if a stored fact is missing or
differs from the bytes.
"""

import argparse
import difflib
import hashlib
import json
import re
import sys
from pathlib import Path

UUID = re.compile(rb'uuid="([0-9a-f]{32})"')
PARAM = re.compile(r'^<PARAM id="([^"]*)" value="([^"]*)"/>$')
CONNECTION = re.compile(r'^<CONNECTION source="([^"]*)" dest="([^"]*)" weight="([^"]*)">')
NODE = re.compile(r'<NODE ([^/]*)/>')
KINDS = {"effect-type", "effect-empty", "effect-move", "effect-swap", "route-add",
         "route-remove", "source-type", "value", "power", "wavetable",
         "keytracking-add", "keytracking-move", "no-change"}
DEFAULT_KINDS = {"effect-type", "source-type"}
ROUTE_KINDS = {"route-add", "route-remove", "effect-move", "effect-swap"}
COMPUTED = ("before", "after", "changedSpans", "addedParams", "removedParams",
            "nativeDefaults", "affectedRoutes")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def units(data):
    """Split a document into records. A CONNECTION block is one record.

    Each record is (start, end, text, raw). The diff compares `raw`, so a
    change in whitespace or line endings is a changed span.
    """
    out = []
    pos = 0
    block = None
    for line in data.splitlines(keepends=True):
        text = line.decode("utf-8").strip()
        if block is not None:
            block[1] = pos + len(line)
            block[2].append(text)
            if text == "</CONNECTION>":
                out.append((block[0], block[1], " ".join(block[2]), data[block[0]:block[1]]))
                block = None
        elif text.startswith("<CONNECTION "):
            block = [pos, pos + len(line), [text]]
        else:
            out.append((pos, pos + len(line), text, line))
        pos += len(line)
    if block is not None:
        out.append((block[0], block[1], " ".join(block[2]), data[block[0]:block[1]]))
    return out


def uuid_span(data):
    match = UUID.search(data)
    if match is None:
        raise ValueError("root uuid is missing")
    return match.start(1), match.end(1), match.group(1).decode("ascii")


def mask_uuid(data):
    start, end, _ = uuid_span(data)
    return data[:start] + b"0" * (end - start) + data[end:]


def route(text):
    match = CONNECTION.match(text)
    if match is None:
        return None
    nodes = [dict(re.findall(r'(\w+)="([^"]*)"', node)) for node in NODE.findall(text)]
    return {"source": match.group(1), "dest": match.group(2),
            "weight": match.group(3), "curve": nodes}


def compute(before, after, kind):
    b_start, b_end, b_uuid = uuid_span(before)
    a_start, a_end, a_uuid = uuid_span(after)
    spans = []
    if b_uuid != a_uuid:
        spans.append({"span": "root.uuid",
                      "before": {"start": b_start, "end": b_end, "raw": b_uuid},
                      "after": {"start": a_start, "end": a_end, "raw": a_uuid}})
    b_units = units(mask_uuid(before))
    a_units = units(mask_uuid(after))
    matcher = difflib.SequenceMatcher(
        a=[u[3] for u in b_units], b=[u[3] for u in a_units], autojunk=False)
    added, removed, routes = {}, {}, []
    b_routes = [u[2] for u in b_units if u[2].startswith("<CONNECTION ")]
    a_routes = [u[2] for u in a_units if u[2].startswith("<CONNECTION ")]
    for op, i1, i2, j1, j2 in matcher.get_opcodes():
        if op == "equal":
            continue
        old = b_units[i1:i2]
        new = a_units[j1:j2]
        b_at = old[0][0] if old else (b_units[i1][0] if i1 < len(b_units) else len(before))
        a_at = new[0][0] if new else (a_units[j1][0] if j1 < len(a_units) else len(after))
        spans.append({
            "span": op,
            "before": {"start": b_at, "end": old[-1][1] if old else b_at,
                       "records": [u[2] for u in old]},
            "after": {"start": a_at, "end": new[-1][1] if new else a_at,
                      "records": [u[2] for u in new]},
        })
        for _, _, text, _ in old:
            param = PARAM.match(text)
            if param:
                removed[param.group(1)] = param.group(2)
            conn = route(text)
            if conn:
                conn.update(change="removed", index=b_routes.index(text))
                routes.append(conn)
        for _, _, text, _ in new:
            param = PARAM.match(text)
            if param:
                added[param.group(1)] = param.group(2)
            conn = route(text)
            if conn:
                conn.update(change="added", index=a_routes.index(text))
                routes.append(conn)
    # A changed value keeps its PARAM id, so it is not an added or a removed record.
    for key in set(added) & set(removed):
        added.pop(key)
        removed.pop(key)
    if kind in DEFAULT_KINDS:
        defaults = dict(added)
    elif kind == "route-add":
        new_routes = [r for r in routes if r["change"] == "added"]
        old_keys = {(r["source"], r["dest"]) for r in routes if r["change"] == "removed"}
        fresh = [r for r in new_routes if (r["source"], r["dest"]) not in old_keys]
        defaults = {"weight": fresh[0]["weight"], "curve": fresh[0]["curve"]} if fresh else {}
    else:
        defaults = {}
    return {
        "changedSpans": spans,
        "addedParams": added,
        "removedParams": removed,
        "nativeDefaults": defaults,
        "affectedRoutes": routes,
    }


def rebuild(before, after, spans):
    """Apply the spans of a pair to the before bytes."""
    edits = sorted((s["before"]["start"], s["before"]["end"],
                    after[s["after"]["start"]:s["after"]["end"]]) for s in spans)
    out, pos = [], 0
    for start, end, text in edits:
        if start < pos and end <= pos:
            # The root uuid span can sit inside a changed root line.
            continue
        if start < pos:
            raise ValueError("spans overlap")
        out.append(before[pos:start])
        out.append(text)
        pos = end
    out.append(before[pos:])
    return b"".join(out)


def pair_facts(repo, pair):
    before_path = repo / pair["before"]["path"]
    after_path = repo / pair["after"]["path"]
    before = before_path.read_bytes()
    after = after_path.read_bytes()
    facts = compute(before, after, pair["kind"])
    facts["before"] = {"path": pair["before"]["path"], "sha256": sha256(before)}
    facts["after"] = {"path": pair["after"]["path"], "sha256": sha256(after)}
    facts["rebuilds"] = rebuild(before, after, facts["changedSpans"]) == after
    return facts


def check_pair(record_path, number, pair, facts):
    errors = []
    label = f"{record_path}: pair {number} ({pair.get('after', {}).get('path')})"
    for key in ("kind", "gesture"):
        if not pair.get(key):
            errors.append(f"{label}: missing {key}")
    kind = pair.get("kind")
    if kind and kind not in KINDS:
        errors.append(f"{label}: unknown kind {kind!r}")
    if not facts["rebuilds"]:
        errors.append(f"{label}: bytes outside changedSpans differ")
    if kind in DEFAULT_KINDS and not facts["addedParams"]:
        errors.append(f"{label}: a {kind} pair must add PARAM records")
    if kind == "no-change" and [s["span"] for s in facts["changedSpans"]] != ["root.uuid"]:
        errors.append(f"{label}: a no-change pair must change only the root uuid")
    for key in COMPUTED:
        if key not in pair:
            errors.append(f"{label}: missing {key}")
        elif pair[key] != facts[key]:
            errors.append(f"{label}: {key} differs from the export bytes")
    if not facts["changedSpans"]:
        errors.append(f"{label}: the exports have no changed span")
    if pair.get("kind") in DEFAULT_KINDS | {"route-add"} and not facts["nativeDefaults"]:
        errors.append(f"{label}: a {pair['kind']} pair must name its native defaults")
    if pair.get("kind") in ROUTE_KINDS and not facts["affectedRoutes"]:
        errors.append(f"{label}: a {pair['kind']} pair must name its affected routes")
    return errors


def run(evidence, repo, write):
    records = sorted(evidence.rglob("structural.json"))
    if not records:
        raise SystemExit(f"no structural.json files found under {evidence}")
    errors = []
    for record_path in records:
        record = json.loads(record_path.read_text(encoding="utf-8"))
        pairs = record.get("pairs") or []
        if not pairs:
            errors.append(f"{record_path}: no pairs")
        for number, pair in enumerate(pairs, 1):
            facts = pair_facts(repo, pair)
            if write:
                pair.update({key: facts[key] for key in COMPUTED})
            else:
                errors.extend(check_pair(record_path, number, pair, facts))
        if write:
            record_path.write_text(json.dumps(record, indent=2, ensure_ascii=False) + "\n",
                                   encoding="utf-8", newline="\n")
    return errors


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--repo", type=Path, default=Path("."))
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    errors = run(args.evidence, args.repo, args.write)
    for error in errors:
        print(error, file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
