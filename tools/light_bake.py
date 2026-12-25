"""Adds the light scene of a level and its baked light to a pack. It names no game.

A person decides the lamps, the weak light from all sides and how fine the bake is. How bright the level is, nobody
decides: the bake takes it from the light that the cartridge gives the same level.
"""

import json
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.light_scene import Lamp, Vec, encode, from_glb, lamps_json, materials_json
from core.pack import Pack
from core.raybake import Settings, bake
from core.schema import check
from tools.light_rig import SIZE, VEC3, record

COUNT: dict[str, Any] = {"type": "integer", "minimum": 1, "maximum": 1024}
STRENGTHS: dict[str, Any] = {"type": "array", "minItems": 1, "maxItems": 32, "items": SIZE}
BAKE = record(lamps=record(color=VEC3, intensities=STRENGTHS, radius=SIZE, range=SIZE), ambient=VEC3, reach=SIZE,
              texels_per_metre=SIZE, rays=COUNT, bounces={"type": "integer", "minimum": 0, "maximum": 8})


def add(pack: Pack, base: str, spec: dict[str, Any], rigs: dict[str, Any], sources: list[dict[str, Any]]) -> None:
    """Writes the scene in two files, the light image and its coordinates. `rigs` is the lights.json of the level: its
    point lights that cast shadows are the lamps, so the live rig and the bake share their places."""
    check(spec, BAKE, "bake")
    if not spec["texels_per_metre"] or not spec["reach"] or not spec["lamps"]["range"] or not spec["lamps"]["radius"]:
        raise SourceError("the bake needs a density, a reach and lamps with a range and a radius")
    look = spec["lamps"]
    places = [_vec(row["position"]) for row in rigs["dynamic"]["lights"] if row["type"] == "point" and row["shadow"]]
    if len(places) != len(look["intensities"]):
        raise SourceError(f"the level has {len(places)} lamps and the bake gives {len(look['intensities'])} intensities")
    lamps = [Lamp(place, _vec(look["color"]), float(intensity), float(look["radius"]), float(look["range"]))
             for place, intensity in zip(places, look["intensities"], strict=True)]
    scene = from_glb(pack.files[f"{base}/level.glb"], pack.files, lamps)
    data = encode(scene)
    document: dict[str, Any] = {"schema": "motech.light-scene/1", "geometry": f"{base}/light_scene.bin",
                                "materials": materials_json(scene), "lamps": lamps_json(scene), "ambient": spec["ambient"]}
    document = json.loads(json_bytes(document))  # the bake reads what a renderer will read, and nothing else
    pictures = {m.image: pack.files[m.image] for m in scene.materials if m.cutout and m.image}
    settings = Settings(float(spec["texels_per_metre"]), spec["rays"], spec["bounces"], _vec(spec["ambient"]),
                        float(spec["reach"]))

    def source(normal: Vec) -> Vec:
        """The light that the cartridge gives a surface: the ambient colour and its directional lights."""
        rgb = list(rigs["authentic"]["ambient"])
        for light in rigs["authentic"]["lights"]:
            if light["type"] != "directional":
                raise SourceError("the light of the cartridge is no directional one")
            facing = -sum(a * b for a, b in zip(normal, light["direction"], strict=True))
            if facing > 0:
                rgb = [have + facing * light["intensity"] * part for have, part in zip(rgb, light["color"], strict=True)]
        return rgb[0], rgb[1], rgb[2]

    baked = bake(data, document, pictures, settings, source)
    level = base.rsplit("/", 1)[-1]
    image = f"textures/{pack.id}/{level}_lightmap.png"
    document["lightmap"] = {
        "image": image, "corners": f"{base}/lightmap.bin", "width": baked.width, "height": baked.height,
        "texels_per_metre": spec["texels_per_metre"], "exposure": round(baked.exposure, 6), "brightness": round(baked.mean, 6),
    }
    pack.add(f"{base}/light_scene.bin", data, sources)
    pack.add(f"{base}/lightmap.bin", baked.corners, sources)
    pack.add(image, baked.image, sources)
    pack.add(f"{base}/light_scene.json", json_bytes(document), sources)


def _vec(values: list[float]) -> Vec:
    x, y, z = map(float, values)
    return x, y, z
