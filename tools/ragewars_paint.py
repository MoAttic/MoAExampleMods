"""Adds painted lights to the baked light of a Rage Wars level, into the files of the pack ragewars-light.

    python3 -m tools.ragewars_paint <pack file or folder> <folder of the baked light> <places file>

The places file names the level, the sha256 of the light profile that the bake was made from, and each painted light by its kit,
a place on a wall in metres, a colour and an intensity. The intensity is the linear light that shows where the glow of the kit
is white. A kit is a text file in the folder paints, which becomes two pictures: the paint with its alpha, and the glow. All
their pixels are ours.
"""

import hashlib
import json
import sys
from pathlib import Path
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.light_paint import document, pictures
from core.light_scene import decode, encode, from_glb, materials_json
from core.rays import faces
from games.ragewars.join import level_glb
from tools.ragewars_level import reader
from tools.ragewars_light import PACK, pieces_of

FORM = "motech.paint-places/1"
KITS = Path(__file__).resolve().parent.parent / "paints"


def kit(name: str) -> tuple[bytes, bytes]:
    if not name.replace("/", "").replace("-", "").isalnum() or not (KITS / f"{name}.json").is_file():
        raise SourceError(f"there is no kit {name}")
    try:
        return pictures(json.loads((KITS / f"{name}.json").read_bytes()))
    except SourceError as error:
        raise SourceError(f"{name}: {error}") from error


def places_of(data: bytes) -> dict[str, Any]:
    value: dict[str, Any] = json.loads(data)
    if set(value) != {"schema", "level", "profile", "places"} or value["schema"] != FORM:
        raise SourceError(f"the places file has another form than {FORM}")
    for place in value["places"]:
        if set(place) != {"kit", "at", "color", "intensity"} or len(place["at"]) != 3 or len(place["color"]) != 3:
            raise SourceError(f"a painted light holds a kit, at, color and intensity: {place}")
    game, _, number = value["level"].partition(":")
    if game != "ragewars" or len(number) != 4 or not number.isdigit():
        raise SourceError(f"{value['level']} is no level of Rage Wars")
    return value


def paint(pack: Path, baked: Path, places: bytes) -> dict[str, bytes]:
    """The files that the painted lights add to a bake, by their path."""
    value = places_of(places)
    number = value["level"].partition(":")[2]
    base = f"levels/{PACK}/{number}"
    profile = (baked / base / "light_profile.json").read_bytes()
    if hashlib.sha256(profile).hexdigest() != value["profile"]:
        raise SourceError(f"{value['level']}: the places are for another light profile than the one of this bake")
    used, given = dict[str, bytes](), reader(pack)

    def read(path: str) -> bytes:
        if path not in used:
            used[path] = given(path)
        return used[path]

    glb = level_glb(read, int(number))[0]
    source = json.loads((baked / base / "baked_light.json").read_bytes())["source"]
    if changed := sorted(path for path, digest in source.items() if hashlib.sha256(read(path)).hexdigest() != digest):
        raise SourceError(f"{value['level']}: the bake read another {changed[0]}")
    scene = from_glb(glb, used, [])
    triangles = faces(decode(encode(scene), json.loads(json_bytes({"materials": materials_json(scene), "lamps": []}))))
    kits = {name: kit(name) for name in sorted({place["kit"] for place in value["places"]})}
    files = document(value["level"], profile, triangles, pieces_of(glb), value["places"], kits, f"textures/{PACK}/{number}")
    files[f"{base}/painted_light.json"] = files.pop("")
    return files


def main(arguments: list[str]) -> None:
    if len(arguments) != 3:
        raise SystemExit(__doc__)
    pack, baked, places = map(Path, arguments)
    files = paint(pack, baked, places.read_bytes())
    for path, content in files.items():
        (baked / path).write_bytes(content)
        print(path, len(content))


if __name__ == "__main__":
    main(sys.argv[1:])
