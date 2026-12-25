"""Turok 1 Level 1, cartridge archive 4: the Frag arena `l01` and the swimming arena `l01-pools`.

`convert` adds the level and texture files to a pack of id `turok1` and returns the arena entries of its pack.json.
"""

from typing import Any

from core.files import json_bytes
from core.image import Source
from core.pack import Pack
from games.turok1.level.ground import Box, collision, pools
from games.turok1.level.rom import Cart, Level, read_level, read_warps
from games.turok1.level.scene import METRES, Library, Skin, level_glb

PACK_ID = "turok1"
SOURCES = frozenset({"0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44"})  # NTUP revision 1
ARCHIVE = 4
ARENAS = (("l01", "Hub Ruins"), ("l01-pools", "Hub Ruins Pools"))


def metres(values: list[float]) -> list[float]:
    return [round(v * METRES, 4) for v in values]


def inside(position: list[float] | tuple[float, ...], box: Box | None) -> bool:
    return box is None or (box[0] <= position[0] <= box[2] and box[1] <= position[2] <= box[3])


def level_json(level_id: str, surfaces: list[dict[str, object]], level: Level, warps: list[dict[str, Any]],
               box: Box | None) -> dict[str, Any]:
    """Starts are warps. Lists keep source order, so S4 names a source placement by list and number."""
    base = f"levels/{PACK_ID}/{level_id}"
    return {
        "schema": "motech.level/1", "name": level_id, "geometry": f"{base}/level.glb",
        "collision": f"{base}/collision.bin", "surfaces": surfaces,
        "starts": [
            {"source": w["source"], "position": metres(w["position"]), "yaw": round(w["yaw"], 5)}
            for w in warps if inside(w["position"], box)
        ],
        "instances": [
            {"object": i["object"], "actor": i["actor"], "position": metres(i["position"]),
             "scale": [round(v, 5) for v in i["scale"]]}
            for i in level.instances if inside(i["position"], box)
        ],
        "pickups": [
            {"object": p["object"], "actor": p["actor"], "position": metres(p["position"]),
             "radius": round(p["radius"] * METRES, 4)}
            for p in level.pickups if inside(p["position"], box)
        ],
    }


def convert(source: Source, pack: Pack) -> list[dict[str, Any]]:
    cart = Cart(source)
    level = read_level(cart, ARCHIVE)
    warps, warp_row = read_warps(cart, ARCHIVE)
    library = Library(cart, pack.id)
    arenas = []
    textures: set[Skin] = set()
    for level_id, title in ARENAS:
        chosen, box = set(range(len(level.triangles))), None
        if level_id.endswith("-pools"):
            chosen, box = pools(level)
        placements = [p for p in level.placements if inside(p.position, box)]
        glb, objects, used = level_glb(library, placements)
        textures |= set(used)
        mesh, surfaces = collision(level, chosen)
        base = f"levels/{PACK_ID}/{level_id}"
        pack.add(f"{base}/level.glb", glb, [level.source] + [library.object(o)[1] for o in objects])
        pack.add(f"{base}/collision.bin", mesh, [level.source])
        document = level_json(level_id, surfaces, level, warps, box)
        pack.add(f"{base}/level.json", json_bytes(document), [level.source, warp_row])
        arenas.append({"id": level_id, "title": title, "level": f"{base}/level.json", "modes": ["frag"]})
    for skin in sorted(textures, key=lambda s: (s[0], s[1] or (0, 0))):
        texture = library.texture(skin)
        for path, image in zip(library.frame_paths(skin), texture.images, strict=True):
            pack.add(path, image, [texture.source])
    return arenas
