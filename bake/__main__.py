"""Bakes one arena on the machine of the author:

python3 -m bake --tool <navbake> --arena <folder with level.json and collision.bin> --seeds <seeds.json> --out <navmesh.bin>

`navbake` is built from bake/CMakeLists.txt on a rented machine with made up input only. Source data stays at home.
"""

import argparse
import json
import struct
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from bake import falls, geometry, navmesh, seeded
from core.pack import sha256

FOLDER = Path(__file__).resolve().parent


def settings() -> dict[str, float]:
    values = json.loads((FOLDER / "settings.json").read_text(encoding="utf-8"))
    del values["sources"]
    values["swim_depth"] = round(0.9 * values["climb"], 4)
    return {name: float(values[name]) for name in navmesh.SETTINGS}


def recast(tool: Path, soup: list[tuple[geometry.Triangle, int]], links: list[navmesh.Link], s: dict[str, float]) -> bytes:
    """One Detour tile from the triangles, their areas and the off mesh links."""
    verts: dict[navmesh.Point, int] = {}
    tris = [[verts.setdefault(p, len(verts)) for p in triangle] for triangle, _ in soup]
    data = bytearray(b"NVIN" + struct.pack("<5f", s["cell"], s["cell_height"], s["height"], s["climb"], s["radius"]))
    data += struct.pack("<3I", len(verts), len(tris), len(links))
    for point in verts:
        data += struct.pack("<3f", *point)
    for triangle in tris:
        data += struct.pack("<3i", *triangle)
    data += bytes(area for _, area in soup)
    for link in links:
        data += struct.pack("<6f2I", *link.start, *link.end, link.kind, link.both)
    with tempfile.TemporaryDirectory() as folder:
        source, result = Path(folder, "in"), Path(folder, "out")
        source.write_bytes(data)
        subprocess.run([tool.resolve(), source, result], check=True)
        return result.read_bytes()


def bake(tool: Path, level: dict[str, Any], collision: bytes, decks: list[bytes], seeds: dict[str, Any],
         s: dict[str, float]) -> bytes:
    """The whole navmesh.bin. It is made only when every check of the seeds passes. `decks` holds the collision file of
    each lift of the level."""
    verts, tris, water = geometry.read_collision(collision, level["surfaces"])
    chosen = geometry.island(verts, tris, seeded.place(level, seeds["island"])) if "island" in seeds else range(len(tris))
    triangles = [(verts[tris[i][0]], verts[tris[i][1]], verts[tris[i][2]]) for i in chosen]
    soup = geometry.areas(triangles, [water[i] for i in chosen], s)
    plain = navmesh.read_tile(recast(tool, soup, [], s))
    walls = [t for t, area in soup if area == 0]
    links = geometry.links(plain, walls, s)
    lifts = zip(level.get("lifts", []), decks, strict=True)
    links += [geometry.lift_link(plain, lift["stops"], deck, walls, s) for lift, deck in lifts]
    tile = recast(tool, soup, links, s)
    data = navmesh.pack(tile, sha256(collision), sha256(tool.read_bytes()), s)
    mesh = navmesh.unpack(data, sha256(collision))
    spawns, waypoints = seeded.seed_level(level, mesh, seeds, seeded.kill_boxes(level, collision, seeds))
    whole = [(verts[a], verts[b], verts[c]) for a, b, c in tris]
    places = [row["position"] for row in spawns["starts"] + spawns["items"] + waypoints["points"]]
    killed = falls.check(mesh, whole, water, level.get("lifts", []), decks, spawns["starts"], places, spawns["kill"], s)
    print(f"kill boxes {len(spawns['kill'])}, falls that end in them {killed}")
    kinds = [link.kind for link in mesh.links]
    print(f"polygons {len(mesh.polys)}, swim {sum(p.area == navmesh.SWIM for p in mesh.polys)}, links jump "
          f"{kinds.count(navmesh.JUMP)} drop {kinds.count(navmesh.DROP)} shore {kinds.count(navmesh.SHORE)} lift "
          f"{kinds.count(navmesh.LIFT)} dive {kinds.count(navmesh.DIVE)}, starts {len(spawns['starts'])}, items "
          f"{len(spawns['items'])}, waypoints "
          f"{len(waypoints['points'])}, {len(data)} bytes")
    return data


def main() -> None:
    parser = argparse.ArgumentParser(prog="python3 -m bake")
    for name in ("tool", "arena", "seeds", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    args = parser.parse_args()
    level = json.loads((args.arena / "level.json").read_text(encoding="utf-8"))
    collision = (args.arena / "collision.bin").read_bytes()
    decks = [(args.arena / Path(lift["collision"]).name).read_bytes() for lift in level.get("lifts", [])]
    data = bake(args.tool, level, collision, decks, seeded.read_seeds(args.seeds.read_bytes()), settings())
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    print(f"sha256 {sha256(data)}")


if __name__ == "__main__":
    main()
