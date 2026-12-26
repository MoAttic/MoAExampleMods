"""Bakes the light of Rage Wars levels from their profiles, into the files of the pack ragewars-light.

    python3 -m tools.ragewars_light <pack file or folder> <folder of profiles> <output folder> <level>...

It joins the pieces of a level, measures the dark floor of the light that the cartridge gives them, bakes the lights of the
profile and writes the form motech.baked-light/1. Every file that the bake read stands in it with its digest, so a bake of
another build of the level is never shown.
"""

import json
import struct
import sys
import time
from pathlib import Path
from typing import Any

from core import SourceError
from core import light_look as look
from core.files import json_bytes
from core.light_air import measure
from core.light_files import Piece, write
from core.light_layers import bake, channels, judge
from core.light_scene import encode, from_glb, materials_json
from core.raybake import WIDTH
from games.ragewars.join import level_glb
from tools import light_profile
from tools.ragewars_level import reader

PACK = "ragewars-light"
STEP = 2.0  # metres between two probes
PLACES = [((i + 1 / 3) / 4, (j + 1 / 3) / 4) for i in range(4) for j in range(4 - i)]  # spread over a triangle


def source_floor(glb: bytes, percentile: float) -> float:
    """How bright the darkest share of the level surface shows by the vertex light of the cartridge, as a stored value."""
    size = struct.unpack_from("<I", glb, 12)[0]
    document, body = json.loads(glb[20 : 20 + size]), glb[28 + size :]

    def read(number: int, width: int, form: str) -> tuple[Any, ...]:
        accessor = document["accessors"][number]
        start = document["bufferViews"][accessor["bufferView"]]["byteOffset"]
        return struct.unpack_from(f"<{accessor['count'] * width}{form}", body, start)

    values, weights = [], []
    for part in (p for mesh in document["meshes"] for p in mesh["primitives"]):
        places = read(part["attributes"]["POSITION"], 3, "f")
        colours = _threes(read(part["attributes"]["COLOR_0"], 4, "B"))
        lights = [look.luma([look.decoded(v / 255) for v in rgb]) for rgb in colours]
        faces = read(part["indices"], 1, "I")
        for n in range(0, len(faces), 3):
            a, b, c = faces[n : n + 3]
            u, v = ([places[3 * end + k] - places[3 * a + k] for k in range(3)] for end in (b, c))
            across = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            area = sum(w * w for w in across) ** 0.5
            for s, t in PLACES:
                values.append((1 - s - t) * lights[a] + s * lights[b] + t * lights[c])
                weights.append(area)
    return look.encoded(look.floor_of(values, weights, percentile))


def _threes(rgba: tuple[int, ...]) -> list[tuple[int, ...]]:
    return [rgba[n : n + 3] for n in range(0, len(rgba), 4)]


def pieces_of(glb: bytes) -> list[Piece]:
    """The pieces of a joined level, in the order of its light scene."""
    size = struct.unpack_from("<I", glb, 12)[0]
    names = [node["extras"] for node in json.loads(glb[20 : 20 + size])["nodes"] if "mesh" in node]
    return [Piece(row["sector"], row["prop"], row["object"], row["variant"], row["corners"], row["turned"]) for row in names]


def light(pack: Path, profiles: Path, level: int, processes: int | None = None) -> tuple[dict[str, bytes], dict[str, Any]]:
    """The files of one level by their path, and what the bake measured."""
    began, used, name = time.monotonic(), dict[str, bytes](), f"ragewars:{level:04d}"
    given = reader(pack)

    def read(path: str) -> bytes:
        if path not in used:
            used[path] = given(path)
        return used[path]

    profile = light_profile.read(profiles).get(name)
    if profile is None:
        raise SourceError(f"no profile of {name} is in {profiles.name}")
    glb, held = level_glb(read, level)
    if held["painted"]:
        raise SourceError(f"{name}: {held['painted']} vertices hold a stored colour, and the bake does not read paint")
    scene = from_glb(glb, used, [])
    data, document = encode(scene), json.loads(json_bytes({"materials": materials_json(scene), "lamps": []}))
    pictures = {m.image: used[m.image] for m in scene.materials if m.cutout and m.image}
    lights = light_profile.placed(profile, {}, {m.image for m in scene.materials if m.image})
    baked, limits = profile["baked"], profile["look"]
    layers = bake(data, document, pictures, lights, baked, processes)
    floor = source_floor(glb, limits["floor"]["percentile"])
    exposure, ratio = judge(layers, floor, limits)
    chosen = channels(layers)
    air = measure(data, document, pictures, lights, baked, layers, STEP, processes)
    files = write(f"levels/{PACK}/{level:04d}", f"textures/{PACK}/{level:04d}", name,
                  (profiles / light_profile.path_of(name)).read_bytes(), used, pieces_of(glb), layers, chosen, air, exposure,
                  float(baked["texels_per_metre"]), float(limits["ceiling"]))
    return files, {
        "level": name, "key_to_fill": round(ratio, 3), "source_floor": round(floor, 4), "exposure": round(exposure, 4),
        "channels": chosen, "image": [WIDTH, layers.height], "probes": len(air.probes),
        "valid": sum(probe is not None for probe in air.probes),
        "bytes": sum(map(len, files.values())), "seconds": round(time.monotonic() - began, 1)}


def main(arguments: list[str]) -> None:
    if len(arguments) < 4:
        raise SystemExit(__doc__)
    pack, profiles, out = map(Path, arguments[:3])
    for level in map(int, arguments[3:]):
        files, measured = light(pack, profiles, level)
        for path, content in files.items():
            (out / path).parent.mkdir(parents=True, exist_ok=True)
            (out / path).write_bytes(content)
        print(json.dumps(measured), flush=True)


if __name__ == "__main__":
    main(sys.argv[1:])
