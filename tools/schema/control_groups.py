"""Read the control groups that supplement the preset schema."""

import json


def load_groups(schema, path):
    fields = schema.get("fields")
    if not isinstance(fields, list) or schema.get("paramCount") != len(fields):
        raise SystemExit("schema field count is invalid")
    by_id = {}
    for field in fields:
        if not isinstance(field, dict) or not isinstance(field.get("id"), str) or not field["id"]:
            raise SystemExit("schema contains an invalid field")
        if field["id"] in by_id:
            raise SystemExit(f'duplicate schema ID "{field["id"]}"')
        if not isinstance(field.get("rawDefault"), str):
            raise SystemExit(f'schema field "{field["id"]}" has no raw default')
        by_id[field["id"]] = field["rawDefault"]

    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not isinstance(data.get("sections"), list):
        raise SystemExit("control groups need a sections list")
    sections = []
    seen_sections = set()
    seen_fields = set()
    for section in data["sections"]:
        if not isinstance(section, dict):
            raise SystemExit("invalid control group")
        name, ids = section.get("name"), section.get("fields")
        if not isinstance(name, str) or not name.strip() or name in seen_sections:
            raise SystemExit(f"invalid or duplicate control group: {name!r}")
        if not isinstance(ids, list) or not ids:
            raise SystemExit(f'control group "{name}" has no fields')
        seen_sections.add(name)
        rows = []
        for field_id in ids:
            if not isinstance(field_id, str) or field_id not in by_id:
                raise SystemExit(f"unknown control group field: {field_id!r}")
            if field_id in seen_fields:
                raise SystemExit(f'duplicate control group field "{field_id}"')
            seen_fields.add(field_id)
            rows.append((field_id, by_id[field_id]))
        sections.append((name, tuple(rows)))
    missing = set(by_id) - seen_fields
    if missing:
        raise SystemExit(f"control groups are missing fields: {sorted(missing)!r}")
    return sections
