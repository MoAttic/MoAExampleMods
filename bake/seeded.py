"""The `seeded` overlay: source placements by list and number become spawns.json and waypoints.json.

It runs on the machine of the user and needs no native code. Git holds numbers and moves, never an extracted coordinate.
"""

import json
import math
from pathlib import Path
from typing import Any

from bake.geometry import is_floor, island, read_collision
from bake.navmesh import SWIM, Mesh, Point, check_swim, graph, reached, snap, unpack
from core import SourceError
from core.files import json_bytes
from core.pack import Pack, sha256
from core.schema import check

FEWEST_STARTS, APART = 8, 4.0
SETTINGS = Path(__file__).with_name("settings.json")


def read_seeds(data: bytes) -> dict[str, Any]:
    seeds: dict[str, Any] = json.loads(data)
    check(seeds, json.loads(Path(__file__).with_name("seeds.schema.json").read_text(encoding="utf-8")), "seeds")
    return seeds


def place(level: dict[str, Any], seed: dict[str, Any]) -> Point:
    """Where the named source placement stands, with the small move of the seed. The list `nav` holds the points of
    the nav graph of the source."""
    name, number = seed["list"], seed["number"]
    rows = level["nav"]["points"] if name == "nav" else [row["position"] for row in level[name]]
    if number >= len(rows):
        raise SourceError(f"{name} {number}: the level holds only {len(rows)}")
    x, y, z = (p + m for p, m in zip(rows[number], seed.get("move", (0, 0, 0)), strict=True))
    return x, y, z


def kill_boxes(level: dict[str, Any], collision: bytes, seeds: dict[str, Any]) -> list[dict[str, Any]]:
    """For each `kill` seed the box over the piece of collision floor under it, from 1 m below to 1.5 m above."""
    verts, tris, _ = read_collision(collision, level["surfaces"])
    slope = json.loads(SETTINGS.read_text(encoding="utf-8"))["slope"]
    floors = [t for t in tris if is_floor((verts[t[0]], verts[t[1]], verts[t[2]]), slope)]
    boxes = []
    for seed in seeds["kill"]:
        points = [verts[v] for i in island(verts, floors, place(level, seed)) for v in floors[i]]
        low, high = [min(p[k] for p in points) for k in range(3)], [max(p[k] for p in points) for k in range(3)]
        boxes.append({"low": [round(low[0], 4), round(low[1] - 1, 4), round(low[2], 4)],
                      "high": [round(high[0], 4), round(high[1] + 1.5, 4), round(high[2], 4)]})
    return boxes


def seed_level(level: dict[str, Any], mesh: Mesh, seeds: dict[str, Any],
               kill: list[dict[str, Any]]) -> tuple[dict[str, Any], dict[str, Any]]:
    """spawns.json and waypoints.json. Every seed that fails is named, and nothing is dropped."""
    lost: list[str] = []
    snapped: dict[str, list[tuple[dict[str, Any], int, list[float]]]] = {}
    for group in ("starts", "items", "points"):
        snapped[group] = []
        for seed in seeds[group]:
            hit = snap(mesh, place(level, seed), SWIM if seed.get("kind") == "swim" else None)
            if hit is None:
                lost.append(f"{group} {seed['list']} {seed['number']}")
            else:
                snapped[group].append((seed, hit[0], [round(v, 4) for v in hit[1]]))
    if lost:
        raise SourceError(f"no floor within 1 m sideways and 2 m down: {', '.join(lost)}")
    starts = snapped["starts"]
    if len(starts) < FEWEST_STARTS:
        raise SourceError(f"{len(starts)} starts are left and {FEWEST_STARTS} are needed")
    name = [f"{s['list']} {s['number']}" for s, _, _ in starts]
    for i, (_, _, a) in enumerate(starts):
        for j, (_, _, b) in enumerate(starts[i + 1 :], i + 1):
            if math.dist(a, b) < APART:
                raise SourceError(f"the starts {name[i]} and {name[j]} stand closer than {APART} m")
    steps = graph(mesh)
    for i, (_, poly, _) in enumerate(starts):
        way = reached(steps, [poly])
        if missed := [name[j] for j, (_, other, _) in enumerate(starts) if other not in way]:
            raise SourceError(f"the start {name[i]} has no way to {', '.join(missed)}")
    check_swim(mesh, steps)
    verts = [v for poly in mesh.polys for v in poly.verts]
    low = [round(min(v[k] for v in verts), 4) for k in range(3)]
    high = [round(max(v[k] for v in verts), 4) for k in range(3)]
    centre = [(low[k] + high[k]) / 2 for k in range(3)]

    def yaw(seed: dict[str, Any], at: list[float]) -> float:
        """A warp keeps its heading. Every other start looks to the middle of the arena."""
        if seed["list"] == "starts":
            return float(level["starts"][seed["number"]]["yaw"])
        return round(math.atan2(centre[0] - at[0], centre[2] - at[2]), 5)

    spawns: dict[str, Any] = {
        "schema": "motech.spawns/1","bounds": {"low": low, "high": [high[0], round(high[1] + 10, 4), high[2]]},
        "starts": [{"position": at, "yaw": yaw(seed, at)} for seed, _, at in starts],
        "items": [{"kind": s["kind"], "position": at, "seconds": s["seconds"]} for s, _, at in snapped["items"]],
        "kill": kill,
    }
    for row in spawns["starts"] + spawns["items"]:
        if any(all(box["low"][k] <= row["position"][k] <= box["high"][k] for k in range(3)) for box in kill):
            raise SourceError(f"a start or item lies in a kill box at {row['position']}")
    points = [{"kind": "item", "position": at} for _, _, at in snapped["items"]]
    points += [{"kind": s["kind"], "position": at} for s, _, at in snapped["points"]]
    return spawns, {"schema": "motech.waypoints/1", "points": points}


def apply(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """The handler of the converter. `to` is the spawns.json of an arena, and waypoints.json goes beside it."""
    folder, _, name = entry["to"].rpartition("/")
    if name != "spawns.json" or entry["base"]["path"] != f"{folder}/level.json":
        raise SourceError(f"{entry['file']}: a seeded overlay goes to spawns.json and is made for the level.json beside it")
    needed = [f"{folder}/{n}" for n in ("level.json", "collision.bin", "navmesh.bin")]
    if missing := [path for path in needed if path not in pack.files]:
        raise SourceError(f"{entry['file']}: {missing} is not in the pack. The navmesh entry comes before the seeds")
    level, collision, navmesh = (pack.files[path] for path in needed)
    mesh = unpack(navmesh, sha256(collision))
    document, seeds = json.loads(level), read_seeds(data)
    spawns, waypoints = seed_level(document, mesh, seeds, kill_boxes(document, collision, seeds))
    sources = [{"overlay": f"overlays/{pack.id}/{entry['file']}"}, *pack.sources[needed[0]]]
    pack.add(entry["to"], json_bytes(spawns), sources)
    pack.add(f"{folder}/waypoints.json", json_bytes(waypoints), sources)
