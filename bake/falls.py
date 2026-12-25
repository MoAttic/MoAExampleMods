"""Where a fighter can fall and never come back. Every such landing place needs a kill box, or the bake refuses.

From each polygon that a start reaches, the check steps off each open edge until a wall stands in the way at knee height
or the floor drops further than a step. An edge with nothing beyond it is a wall. The first floor below is where the
fighter lands. It is a trap when no polygon there has a way back to a start. A lift deck counts as floor at both stops.
"""

import itertools
import math
from typing import Any

from bake import geometry, navmesh
from core import SourceError

CELL, STEP = 2.0, 0.2  # metres: the side of a square of the lookup grid, and one step past an edge
WALK_BACK = 6.0  # metres that the check walks from a landing to find floor with a way back
Grid = dict[tuple[int, int], list[geometry.Triangle]]


def grid(triangles: list[geometry.Triangle]) -> Grid:
    """The triangles of each square of the ground plan."""
    out: Grid = {}
    for t in triangles:
        spans = [range(int(min(p[k] for p in t) // CELL), int(max(p[k] for p in t) // CELL) + 1) for k in (0, 2)]
        for x, z in itertools.product(*spans):
            out.setdefault((x, z), []).append(t)
    return out


def under(floors: Grid, x: float, z: float, top: float) -> float | None:
    """The highest floor at or below `top`."""
    near = floors.get((int(x // CELL), int(z // CELL)), [])
    return max((h for t in near if (h := geometry.height_at(t, (x, 0, z))) is not None and h <= top), default=None)


def bridged(floors: Grid, decks: Grid, x: float, y: float, z: float, away: tuple[float, float], s: dict[str, float]) -> bool:
    """True where the floor goes on at this height within one radius ahead, a crack that no body falls into."""
    for n in range(1, int(s["radius"] / STEP) + 1):
        px, pz = x + n * STEP * away[0], z + n * STEP * away[1]
        heights = (under(floors, px, pz, y + s["climb"]), under(decks, px, pz, y + s["climb"]))
        if any(h is not None and y - h <= s["climb"] for h in heights):
            return True
    return False


def landings(mesh: navmesh.Mesh,numbers: set[int], floors: Grid, decks: Grid, walls: Grid,
             s: dict[str, float]) -> list[navmesh.Point]:
    """Where a fighter lands who steps off an open edge of these polygons. A lift deck is no landing."""
    out = []
    for number in sorted(numbers):
        poly = mesh.polys[number]
        centre = [sum(v[k] for v in poly.verts) / len(poly.verts) for k in range(3)]
        for i, other in enumerate(poly.neighbours):
            a, b = poly.verts[i], poly.verts[(i + 1) % len(poly.verts)]
            length = math.hypot(b[0] - a[0], b[2] - a[2])
            if other >= 0 or length < STEP:
                continue
            away = ((b[2] - a[2]) / length, (a[0] - b[0]) / length)
            if (centre[0] - a[0]) * away[0] + (centre[2] - a[2]) * away[1] > 0:
                away = (-away[0], -away[1])
            for part in (0.25, 0.5, 0.75):
                x, y, z = (a[k] + part * (b[k] - a[k]) for k in range(3))
                for _ in range(int((2 * s["radius"] + 0.6) / STEP)):
                    last, x, z = (x, y + s["climb"] + 0.1, z), x + STEP * away[0], z + STEP * away[1]
                    # The centre of a fighter stays one radius off a wall, so a narrower gap takes nobody.
                    body = (x + s["radius"] * away[0], last[1], z + s["radius"] * away[1])
                    cells = {(int(p[0] // CELL), int(p[2] // CELL)) for p in (last, body)}
                    if geometry.blocked(last, body, [t for cell in cells for t in walls.get(cell, [])]):
                        break
                    floor, deck = under(floors, x, z, y + s["climb"]), under(decks, x, z, y + s["climb"])
                    if floor is None and deck is None:
                        break
                    ground = max(h for h in (floor, deck) if h is not None)
                    if y - ground <= s["climb"]:
                        y = ground
                    elif not bridged(floors, decks, x, y, z, away, s):
                        if ground != deck:
                            out.append((x, ground, z))
                        break
    return out


def returns(mesh: navmesh.Mesh, place: navmesh.Point, good: set[int], floors: Grid, walls: Grid, s: dict[str, float]) -> bool:
    """True where the fighter walks from the landing to a polygon with a way back: over collision floor, past no wall,
    until that polygon is one radius away. The navmesh keeps off every ledge, so a landing is often just beside it."""
    stack, seen = [place], {(0, 0)}
    while stack:
        x, y, z = stack.pop()
        for number in good:
            away, at = navmesh.nearest(mesh.polys[number], (x, y, z))
            if away <= s["radius"] + STEP and abs(at[1] - y) <= s["climb"]:
                return True
        for dx, dz in ((STEP, 0), (-STEP, 0), (0, STEP), (0, -STEP)):
            key = (round((x + dx - place[0]) / STEP), round((z + dz - place[2]) / STEP))
            if key in seen or math.hypot(*key) * STEP > WALK_BACK:
                continue
            ground = under(floors, x + dx, z + dz, y + s["climb"])
            knee = y + s["climb"] + 0.1
            cells = {(int(x // CELL), int(z // CELL)), (int((x + dx) // CELL), int((z + dz) // CELL))}
            if ground is None or y - ground > s["climb"] or geometry.blocked(
                    (x, knee, z), (x + dx, knee, z + dz), [t for cell in cells for t in walls.get(cell, [])]):
                continue
            seen.add(key)
            stack.append((x + dx, ground, z + dz))
    return False


def overlaps(box: dict[str, Any], ground: list[tuple[float, float]], bottom: float, top: float) -> bool:
    """True where the box and an upright prism over a convex outline share room. `ground` holds its x and z corners."""
    low, high = box["low"], box["high"]
    if not (bottom < high[1] and top > low[1]):
        return False
    rect = [(low[0], low[2]), (high[0], low[2]), (high[0], high[2]), (low[0], high[2])]
    axes = [(1.0, 0.0), (0.0, 1.0)]
    axes += [(b[1] - a[1], a[0] - b[0]) for a, b in zip(ground, ground[1:] + ground[:1], strict=True)]
    for x, z in axes:
        one, two = [x * px + z * pz for px, pz in ground], [x * px + z * pz for px, pz in rect]
        if max(one) <= min(two) or max(two) <= min(one):
            return False
    return True


def fighter(box: dict[str, Any], at: navmesh.Point, s: dict[str, float]) -> bool:
    """True where the box touches a fighter who stands at this place."""
    x, y, z, r = *at, s["radius"]
    return overlaps(box, [(x - r, z - r), (x + r, z - r), (x + r, z + r), (x - r, z + r)], y, y + s["height"])


def caught(mesh: navmesh.Mesh, normal: set[int], box: dict[str, Any], places: list[list[float]], lifts: list[dict[str, Any]],
           decks: list[bytes], s: dict[str, float]) -> list[str]:
    """Everything normal that a kill box touches: polygons with a way back, starts, items and waypoints, the way of a
    lift deck and the paths of links that leave a normal polygon."""
    out = []
    for number in sorted(normal):
        verts = mesh.polys[number].verts
        heights = [v[1] for v in verts]
        if overlaps(box, [(v[0], v[2]) for v in verts], min(heights), max(heights) + s["height"]):
            out.append(f"the floor at {[round(v, 1) for v in verts[0]]}")
    out += [f"the start, item or waypoint at {p}" for p in places if fighter(box, (p[0], p[1], p[2]), s)]
    for lift, deck in zip(lifts, decks, strict=True):
        verts_of = geometry.read_collision(deck, [{"solid": True}])[0]
        xs, zs = [v[0] for v in verts_of], [v[2] for v in verts_of]
        heights = [stop[1] for stop in lift["stops"]]
        shaft = [(min(xs), min(zs)), (max(xs), min(zs)), (max(xs), max(zs)), (min(xs), max(zs))]
        if overlaps(box, shaft, min(heights), max(heights) + s["height"]):
            out.append(f"the way of the lift at {lift['stops'][0]}")
    for link in mesh.links:
        hit = navmesh.snap(mesh, link.start)
        if link.kind == navmesh.LIFT or not hit or hit[0] not in normal:
            continue
        a, b = link.start, link.end
        turn = (b[0], a[1], b[2]) if link.kind == navmesh.DROP else b  # a drop goes out over the edge, then down
        for first, second in ((a, turn), (turn, b)):
            steps = int(math.dist(first, second) / STEP) + 1
            path = [[first[k] + (second[k] - first[k]) * n / steps for k in range(3)] for n in range(steps + 1)]
            if any(fighter(box, (p[0], p[1], p[2]), s) for p in path):
                out.append(f"the link of kind {link.kind} from {[round(v, 1) for v in a]}")
                break
    return out


def check(mesh: navmesh.Mesh, triangles: list[geometry.Triangle], water: list[float | None], lifts: list[dict[str, Any]],
          decks: list[bytes], starts: list[dict[str, Any]], places: list[list[float]], kill: list[dict[str, Any]],
          s: dict[str, float]) -> int:
    """Refuses an arena with a trap that no kill box covers, or with a box that touches a normal place. `triangles` is
    the whole collision, `places` are starts, items and waypoints. Returns the number of landings in kill boxes."""
    soup = geometry.areas(triangles, water, s)
    decked = []
    for lift, deck in zip(lifts, decks, strict=True):
        verts, tris, _ = geometry.read_collision(deck, [{"solid": True}])
        low, high = lift["stops"]
        for shift in (0.0, high[1] - low[1]):
            moved = [(x, y + shift, z) for x, y, z in verts]
            decked += [t for a, b, c in tris if geometry.is_floor(t := (moved[a], moved[b], moved[c]), s["slope"])]
    steps = navmesh.graph(mesh)
    seeds = [hit[0] for start in starts if (hit := navmesh.snap(mesh, tuple(start["position"])))]
    back: list[set[int]] = [set() for _ in steps]
    for number, others in enumerate(steps):
        for other in others:
            back[other].add(number)
    good = navmesh.reached(back, seeds)
    normal = good & navmesh.reached(steps, seeds)
    for box in kill:
        if hits := caught(mesh, normal, box, places, lifts, decks, s):
            raise SourceError(f"the kill box {box} touches {len(hits)} normal places: {'; '.join(hits[:6])}")
    floors, walls = grid([t for t, area in soup if area]), grid([t for t, area in soup if not area])
    covered, open_ = 0, []
    for place in landings(mesh, navmesh.reached(steps, seeds), floors, grid(decked), walls, s):
        if any(all(box["low"][k] <= place[k] <= box["high"][k] for k in range(3)) for box in kill):
            covered += 1
        elif not returns(mesh, place, good, floors, walls, s):
            open_.append(place)
    if open_:
        groups: dict[tuple[int, ...], list[navmesh.Point]] = {}
        for place in open_:
            groups.setdefault((int(place[0] // 8), round(place[1]), int(place[2] // 8)), []).append(place)
        names = "; ".join(f"{len(g)} at {[round(v, 1) for v in g[0]]}" for g in sorted(groups.values(), key=len, reverse=True))
        raise SourceError(f"a fighter can fall and never come back, and no kill box covers it: {names}")
    return covered
