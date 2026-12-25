"""Checks JSON files against the schemas of this repository.

The schemas use the part of JSON Schema below. A keyword outside of it is an error, so no rule is ever skipped. `$ref`
names an entry of schemas/defs.json.
"""

import json
import re
from functools import cache
from pathlib import Path
from typing import Any

from core import SourceError

FOLDER = Path(__file__).resolve().parent.parent / "schemas"
KNOWN = {"type", "properties", "required", "additionalProperties", "items", "minItems", "maxItems"}
KNOWN |= {"enum", "const", "pattern", "minimum", "maximum", "$ref", "description"}  # a description is read by people only
TYPES: dict[str, Any] = {"object": dict, "array": list, "string": str, "number": (int, float), "integer": int, "boolean": bool}
PACK_FILES = (  # the JSON files of a pack: folder, pack id, then the file, which is named after its schema
    r"data/[^/]+/(pack|extract-manifest|cue-table)\.json",
    r"data/[^/]+/[^/]+/(rig|ragdoll|clips)\.json",
    r"levels/[^/]+/[^/]+/(level|spawns|waypoints|lights|light_scene|atmosphere|sky|camera_tour)\.json",
)


@cache
def load(name: str) -> Any:
    return json.loads((FOLDER / f"{name}.json").read_text(encoding="utf-8"))


def check(value: Any, schema: Any, at: str = "$") -> None:
    """Raises SourceError with the place of the first break."""
    if unknown := set(schema) - KNOWN:
        raise SourceError(f"{at}: the schema uses {sorted(unknown)}, which this checker does not know")
    if "$ref" in schema:
        check(value, load("defs")[schema["$ref"]], at)
    kind = schema.get("type")
    if kind and (not isinstance(value, TYPES[kind]) or isinstance(value, bool) != (kind == "boolean")):
        raise SourceError(f"{at}: {value!r:.60} is no {kind}")
    if ("const" in schema and value != schema["const"]) or ("enum" in schema and value not in schema["enum"]):
        raise SourceError(f"{at}: {value!r:.60} is not allowed")
    if "pattern" in schema and not re.fullmatch(schema["pattern"], value):
        raise SourceError(f"{at}: {value!r:.60} does not have the form {schema['pattern']}")
    if kind in ("number", "integer") and not schema.get("minimum", value) <= value <= schema.get("maximum", value):
        raise SourceError(f"{at}: {value} is out of range")
    if kind == "array":
        if not schema.get("minItems", 0) <= len(value) <= schema.get("maxItems", len(value)):
            raise SourceError(f"{at}: {len(value)} entries are too few or too many")
        for i, item in enumerate(value):
            check(item, schema["items"], f"{at}[{i}]")
    if kind == "object":
        named, other = schema.get("properties", {}), schema["additionalProperties"]
        if absent := set(schema.get("required", [])) - set(value):
            raise SourceError(f"{at}: {sorted(absent)} is missing")
        for key, item in value.items():
            if key not in named and other is False:
                raise SourceError(f"{at}: {key} is not a known field")
            check(item, named.get(key, other), f"{at}.{key}")


def check_pack_file(path: str, data: bytes) -> None:
    """Checks one JSON file of a pack. A JSON file that no schema covers is refused."""
    if not any(re.fullmatch(form, path) for form in PACK_FILES):
        raise SourceError(f"{path}: no schema covers this file")
    try:
        value = json.loads(data)
    except ValueError as error:
        raise SourceError(f"{path} is no JSON: {error}") from error
    check(value, load(Path(path).stem), path)
