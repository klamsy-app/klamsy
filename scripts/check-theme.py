#!/usr/bin/env python3
"""Validate brand/*/theme.json against design/theme.schema.json and WCAG AA contrast."""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCHEMA_PATH = ROOT / "design" / "theme.schema.json"
LABEL_INK = "#1A120C"
AA = 4.5


def parse_hex(value: str) -> tuple[float, float, float]:
    v = value.strip().lstrip("#")
    if len(v) != 6:
        raise ValueError(f"expected #RRGGBB, got {value!r}")
    r = int(v[0:2], 16) / 255.0
    g = int(v[2:4], 16) / 255.0
    b = int(v[4:6], 16) / 255.0
    return r, g, b


def channel(c: float) -> float:
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def relative_luminance(hex_color: str) -> float:
    r, g, b = parse_hex(hex_color)
    return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b)


def contrast_ratio(a: str, b: str) -> float:
    la, lb = relative_luminance(a), relative_luminance(b)
    lighter, darker = max(la, lb), min(la, lb)
    return (lighter + 0.05) / (darker + 0.05)


def validate_schema(theme: dict, schema: dict) -> list[str]:
    """Minimal draft-2020-12 subset for this schema (stdlib only)."""
    errors: list[str] = []

    def expect_type(value, expected, path: str) -> bool:
        mapping = {
            "object": dict,
            "array": list,
            "string": str,
            "boolean": bool,
            "integer": int,
        }
        if expected == "integer" and isinstance(value, bool):
            errors.append(f"{path}: expected integer")
            return False
        if not isinstance(value, mapping[expected]):
            errors.append(f"{path}: expected {expected}")
            return False
        return True

    def check_object(value, schema_obj: dict, path: str) -> None:
        if not expect_type(value, "object", path):
            return
        required = schema_obj.get("required", [])
        for key in required:
            if key not in value:
                errors.append(f"{path}: missing required '{key}'")
        props = schema_obj.get("properties", {})
        if schema_obj.get("additionalProperties") is False:
            for key in value:
                if key not in props:
                    errors.append(f"{path}: unexpected property '{key}'")
        for key, child in props.items():
            if key not in value:
                continue
            check_value(value[key], child, f"{path}.{key}")

    def check_value(value, schema_obj: dict, path: str) -> None:
        if "$ref" in schema_obj:
            ref = schema_obj["$ref"]
            if not ref.startswith("#/$defs/"):
                errors.append(f"{path}: unsupported $ref {ref}")
                return
            name = ref.split("/")[-1]
            check_value(value, schema["$defs"][name], path)
            return
        t = schema_obj.get("type")
        if t == "object":
            check_object(value, schema_obj, path)
            return
        if t == "array":
            if not expect_type(value, "array", path):
                return
            if "minItems" in schema_obj and len(value) < schema_obj["minItems"]:
                errors.append(f"{path}: need at least {schema_obj['minItems']} items")
            if "maxItems" in schema_obj and len(value) > schema_obj["maxItems"]:
                errors.append(f"{path}: need at most {schema_obj['maxItems']} items")
            item_schema = schema_obj.get("items")
            if item_schema:
                for i, item in enumerate(value):
                    check_value(item, item_schema, f"{path}[{i}]")
            return
        if t:
            if not expect_type(value, t, path):
                return
        if t == "string":
            if "minLength" in schema_obj and len(value) < schema_obj["minLength"]:
                errors.append(f"{path}: string too short")
            if "pattern" in schema_obj:
                import re
                if not re.match(schema_obj["pattern"], value):
                    errors.append(f"{path}: does not match {schema_obj['pattern']}")
        if t == "integer":
            if "minimum" in schema_obj and value < schema_obj["minimum"]:
                errors.append(f"{path}: below minimum {schema_obj['minimum']}")

    check_object(theme, schema, "$")
    return errors


def validate_contrast(theme: dict) -> list[str]:
    errors: list[str] = []
    colors = theme.get("colors", {})
    for scheme in ("light", "dark"):
        c = colors.get(scheme, {})
        pairs = [
            ("ink", "background"),
            ("ink2", "background"),
            ("ink", "surface"),
            ("ink2", "surface"),
            ("onPrimary", "primary"),
            ("dangerText", "background"),
            ("dangerText", "surface"),
            ("dangerText", "surface2"),
        ]
        for fg, bg in pairs:
            if fg not in c or bg not in c:
                continue
            ratio = contrast_ratio(c[fg], c[bg])
            if ratio + 1e-9 < AA:
                errors.append(
                    f"colors.{scheme}: {fg} on {bg} contrast {ratio:.2f} < {AA} "
                    f"({c[fg]} on {c[bg]})"
                )
    for i, swatch in enumerate(theme.get("detectionColors", [])):
        ratio = contrast_ratio(LABEL_INK, swatch)
        if ratio + 1e-9 < AA:
            errors.append(
                f"detectionColors[{i}]: {LABEL_INK} on {swatch} contrast {ratio:.2f} < {AA}"
            )
    return errors


def check_file(path: Path, schema: dict) -> int:
    try:
        theme = json.loads(path.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001 — report any load error
        print(f"FAIL {path}: {exc}")
        return 1
    errors = validate_schema(theme, schema) + validate_contrast(theme)
    if errors:
        print(f"FAIL {path}")
        for err in errors:
            print(f"  - {err}")
        return 1
    print(f"PASS {path}")
    return 0


def main(argv: list[str]) -> int:
    schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
    paths = [Path(a) for a in argv[1:]]
    if not paths:
        paths = sorted((ROOT / "brand").glob("*/theme.json"))
    if not paths:
        print("no theme.json files to check", file=sys.stderr)
        return 2
    status = 0
    for path in paths:
        status |= check_file(path, schema)
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
