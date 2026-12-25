"""The nav bake and the seeds on made up meshes. The last class runs the real program named by NAVBAKE."""

import copy
import json
import os
import struct
import unittest
from pathlib import Path
from typing import Any
from unittest import mock

from bake import __main__ as cli
from bake import falls, geometry, navmesh, seeded
from core import SourceError
from core.files import json_bytes
from core.pack import Pack, sha256
from games import turok1
from tests.made import source

SETTINGS = cli.settings()
DIGEST = "ab" * 32


def square(x: float, z: float, size: float, y: float = 0.0) -> list[geometry.Triangle]:
    """Two triangles that face up."""
    a, b, c, d = (x, y, z), (x, y, z + size), (x + size, y, z + size), (x + size, y, z)
    return [(a, b, c), (a, c, d)]


def mtlm(triangles: list[geometry.Triangle], surfaces: list[int]) -> bytes:
    verts: dict[navmesh.Point, int] = {}
    numbers = [[verts.setdefault(p, len(verts)) for p in t] for t in triangles]
    data = struct.pack("<4sIII", b"MTLM", 1, len(verts), len(numbers))
    data += b"".join(struct.pack("<3f", *p) for p in verts) + b"".join(struct.pack("<3I", *t) for t in numbers)
    return data + struct.pack(f"<{len(surfaces)}H", *surfaces)


def tile(polys: list[tuple[list[navmesh.Point], list[int], int]], links: list[navmesh.Link] = []) -> bytes:  # noqa: B006
    """A Detour tile of version 7 as dtCreateNavMeshData lays it out. `polys` holds corners, neighbour fields and area."""
    verts: list[navmesh.Point] = []
    rows = []
    for corners, near, area in [*polys, *(([k.start, k.end], [0, 0], 0x40 | k.kind) for k in links)]:
        first = len(verts)
        verts += corners
        index = [first + i for i in range(len(corners))] + [0] * (6 - len(corners))
        rows.append(struct.pack("<I6H6HHBB", 0, *index, *near, *[0] * (6 - len(near)), 1, len(corners), area))
    head = navmesh.TILE.pack(navmesh.DETOUR_MAGIC, 7, 0, 0, 0, 0, len(rows), len(verts), 0, 0, 0, 0, 0, len(links),
                             len(polys), 1.8, 0.8, 0.6, *[0.0] * 6, 1.0)
    cons = [struct.pack("<6ffHBBI", *k.start, *k.end, 0.8, len(polys) + n, int(k.both), 0, n) for n, k in enumerate(links)]
    return head + b"".join(struct.pack("<3f", *p) for p in verts) + b"".join(rows) + b"".join(cons)


def quad(x: float, z: float, size: float, y: float = 0.0) -> list[navmesh.Point]:
    return [(x, y, z), (x, y, z + size), (x + size, y, z + size), (x + size, y, z)]


FLOOR = tile([(quad(0, 0, 40), [0, 0, 0, 0], navmesh.WALK)])


def arena() -> tuple[dict[str, Any], dict[str, Any]]:
    """A level with eight pickups on a 40 m floor and seeds that name them as starts."""
    spots = [[x, 0.0, z] for x in (5.0, 15.0, 25.0, 35.0) for z in (10.0, 30.0)]
    level = {
        "schema": "motech.level/1", "name": "a", "geometry": "levels/turok1/a/level.glb",
        "collision": "levels/turok1/a/collision.bin", "surfaces": [{"solid": True}],
        "starts": [{"source": 1, "position": [20.0, -0.35, 20.0], "yaw": 1.5}], "instances": [],
        "pickups": [{"object": 1, "actor": 1, "position": p, "radius": 1} for p in spots],
    }
    seeds = {
        "schema": "modinstaller.nav-seeds/1", "island": {"list": "pickups", "number": 0}, "kill": [],
        "starts": [{"list": "pickups", "number": n} for n in range(8)],
        "items": [{"list": "starts", "number": 0, "kind": "health", "seconds": 30}],
        "points": [{"list": "pickups", "number": 0, "kind": "roam", "move": [1, 0, 1]}],
    }
    return level, seeds


# Two wet floors 5 m and 2 m under water at height 0, and a wall of 88 degrees between them, all of it under water.
SUNK = [  # low floor, wall, high floor, two triangles each
    ((x0, y0, z0), b, c)
    for (x0, y0, x1, y1) in ((0.0, -5.0, 10.0, -5.0), (10.0, -5.0, 10.105, -2.0), (10.105, -2.0, 20.0, -2.0))
    for z0, b, c in ((0.0, (x0, y0, 10.0), (x1, y1, 10.0)), (0.0, (x1, y1, 10.0), (x1, y1, 0.0)))
]


class Format(unittest.TestCase):
    def test_the_header_names_its_base_and_the_tile_reads_back(self) -> None:
        link = navmesh.Link((1.0, 0.0, 1.0), (3.0, 0.0, 3.0), navmesh.LIFT, True)
        data = navmesh.pack(tile([(quad(0, 0, 4), [0, 0, 0, 0], navmesh.SWIM)], [link]), DIGEST, DIGEST, SETTINGS)
        self.assertEqual(struct.unpack_from("<4sII", data), (b"MTNV", 1, 136))
        self.assertEqual(data[44:64].hex(), navmesh.RECAST_COMMIT)
        self.assertEqual(struct.unpack_from("<9fI", data, 96)[9], 1)
        mesh = navmesh.unpack(data, DIGEST)
        self.assertEqual((mesh.polys[0].area, mesh.links), (navmesh.SWIM, [link]))
        for bad, digest in ((data, "cd" * 32), (b"XXXX" + data[4:], DIGEST), (data[:-4], DIGEST)):
            with self.assertRaises(SourceError):
                navmesh.unpack(bad, digest)

    def test_the_recast_commit_is_the_one_that_is_built(self) -> None:
        self.assertIn(navmesh.RECAST_COMMIT, (cli.FOLDER / "CMakeLists.txt").read_text())


class Seeds(unittest.TestCase):
    def setUp(self) -> None:
        self.level, self.seeds = arena()
        self.mesh = navmesh.read_tile(FLOOR)

    def refused(self, why: str) -> None:
        with self.assertRaisesRegex(SourceError, why):
            seeded.seed_level(self.level, self.mesh, self.seeds, [])

    def test_seeds_become_spawns_and_waypoints(self) -> None:
        spawns, waypoints = seeded.seed_level(self.level, self.mesh, self.seeds, [])
        self.assertEqual(spawns["starts"][0]["position"], [5.0, 0.0, 10.0])
        self.assertEqual(spawns["items"], [{"kind": "health", "position": [20.0, 0.0, 20.0], "seconds": 30}])
        self.assertEqual([p["kind"] for p in waypoints["points"]], ["item", "roam"])
        self.assertEqual(spawns["bounds"]["high"], [40.0, 10.0, 40.0])

    def test_a_seed_snaps_one_metre_sideways_and_two_down_and_no_further(self) -> None:
        self.assertEqual(navmesh.snap(self.mesh, (40.9, 0.0, 5.0))[1][0].__round__(3), 40.0)  # type: ignore[index]
        self.assertIsNotNone(navmesh.snap(self.mesh, (5.0, 2.0, 5.0)))
        for far in ((41.1, 0.0, 5.0), (5.0, 2.1, 5.0), (5.0, -0.6, 5.0)):
            self.assertIsNone(navmesh.snap(self.mesh, far))
        self.seeds["starts"][3]["move"] = [0, 5, 0]
        self.refused("no floor .*starts pickups 3")

    def test_too_few_or_too_close_starts_are_refused(self) -> None:
        self.seeds["starts"][1]["move"] = [0, 0, -17]
        self.refused("closer than 4")
        del self.seeds["starts"][1]
        self.refused("7 starts")

    def test_a_start_that_cannot_reach_another_is_refused(self) -> None:
        self.mesh = navmesh.read_tile(tile([(quad(0, 0, 20), [0] * 4, 1), (quad(20.5, 0, 20), [0] * 4, 1),
                                            (quad(0, 20, 20), [0] * 4, 1), (quad(20, 20, 20), [0] * 4, 1)]))
        self.refused("no way to")

    def test_a_swim_area_without_a_way_out_is_refused(self) -> None:
        polys = [(quad(0, 0, 40), [0] * 4, 1), (quad(50, 0, 5), [0] * 4, navmesh.SWIM)]
        self.mesh = navmesh.read_tile(tile(polys))
        self.refused("no way out")
        link = navmesh.Link((52.0, 0.0, 2.0), (38.0, 0.0, 2.0), navmesh.SHORE, True)
        self.mesh = navmesh.read_tile(tile(polys, [link]))
        seeded.seed_level(self.level, self.mesh, self.seeds, [])
        with self.assertRaisesRegex(SourceError, "lies in a kill box"):
            seeded.seed_level(self.level, self.mesh, self.seeds, [{"low": [0, -1, 0], "high": [9, 1, 39]}])

    def test_the_handler_writes_both_files_beside_the_navmesh(self) -> None:
        collision = mtlm(square(0, 0, 40), [0, 0])
        pack = Pack("turok1", source(), "turok1", "1")
        base = "levels/turok1/a"
        entry = {"file": "nav/a/seeds.json", "to": f"{base}/spawns.json", "base": {"path": f"{base}/level.json"}}
        row = [pack.source.span(0, 64, slot=0)]
        pack.add(f"{base}/level.json", json_bytes(self.level), row)
        pack.add(f"{base}/collision.bin", collision, row)
        with self.assertRaisesRegex(SourceError, "comes before"):
            turok1.HANDLERS["seeded"](pack, entry, json_bytes(self.seeds))
        pack.add(f"{base}/navmesh.bin", navmesh.pack(FLOOR, sha256(collision), DIGEST, SETTINGS), row)
        turok1.HANDLERS["seeded"](pack, entry, json_bytes(self.seeds))
        self.assertEqual(len(json.loads(pack.files[f"{base}/spawns.json"])["starts"]), 8)
        self.assertIn(f"{base}/waypoints.json", pack.files)
        bad = copy.deepcopy(self.seeds) | {"extra": 1}
        with self.assertRaisesRegex(SourceError, "not a known field"):
            seeded.read_seeds(json_bytes(bad))


class Geometry(unittest.TestCase):
    def test_deep_floor_becomes_water_surface_and_shallow_floor_stays(self) -> None:
        ramp = [((0.0, 0.0, 0.0), (0.0, 0.0, 10.0), (10.0, -4.0, 0.0))]
        soup = geometry.areas(ramp, [0.001], SETTINGS)
        self.assertEqual({area for _, area in soup}, {0, navmesh.WALK, navmesh.SWIM})
        for triangle, area in soup:
            if area == navmesh.WALK:
                self.assertGreaterEqual(min(p[1] for p in triangle), -SETTINGS["swim_depth"] - 1e-6)
            if area == navmesh.SWIM:
                self.assertEqual({round(p[1], 3) for p in triangle}, {0.001})
        with self.assertRaisesRegex(SourceError, "no water above"):
            geometry.areas(square(0, 0, 1, 2.0), [1.0, 1.0], SETTINGS)

    def test_an_unknown_surface_is_refused_and_the_island_holds_only_what_joins(self) -> None:
        verts, tris, water = geometry.read_collision(mtlm(square(0, 0, 4) + square(9, 0, 4), [0, 0, 0, 0]), [{"solid": True}])
        self.assertEqual(water, [None] * 4)
        self.assertEqual(geometry.island(verts, tris, (10.0, 0.0, 1.0)), [2, 3])
        with self.assertRaisesRegex(SourceError, "no floor"):
            geometry.island(verts, tris, (20.0, 0.0, 1.0))
        with self.assertRaisesRegex(SourceError, "water height is unknown"):
            geometry.read_collision(mtlm(square(0, 0, 4), [0, 1]), [{"solid": True}])

    def test_a_wall_under_water_gets_the_surface_over_it_and_stays_a_wall(self) -> None:
        soup = geometry.areas(SUNK, [0.0] * len(SUNK), SETTINGS)
        wall = SUNK[2]  # the first triangle of the wall
        self.assertIn((wall, 0), soup)
        over = [t for t, area in soup if area == navmesh.SWIM and all(10.0 <= p[0] <= 10.11 for p in t)]
        self.assertTrue(over)

    def test_links_join_shores_and_floors_but_not_through_a_wall(self) -> None:
        polys = [(quad(0, 0, 4), [0] * 4, navmesh.SWIM), (quad(5, 0, 4, 1.0), [0] * 4, navmesh.WALK),
                 (quad(10, 0, 4, -2.0), [0] * 4, navmesh.WALK)]
        mesh = navmesh.read_tile(tile(polys))
        found = geometry.links(mesh, [], SETTINGS)
        self.assertEqual(sorted((k.kind, k.both) for k in found), [(navmesh.DROP, False), (navmesh.SHORE, True)])
        wall = [((4.5, -9.0, -9.0), (4.5, 9.0, -9.0), (4.5, 0.0, 30.0))]
        self.assertNotIn(navmesh.SHORE, [k.kind for k in geometry.links(mesh, wall, SETTINGS)])


class Dive(unittest.TestCase):
    """Deep water at height 0 beside water at height 2 whose floor lies at -3: the opening under water is 3 m."""

    POLYS = ((quad(0, 0, 4), [0] * 4, navmesh.SWIM), (quad(5, 0, 4, 2.0), [0] * 4, navmesh.SWIM))

    def kinds(self, floor: float, wall: bool = False) -> list[tuple[int, bool]]:
        walls = square(-1, -1, 5.5, -5.0) + square(4.5, -1, 6, floor)
        walls += [((4.5, -9.0, -9.0), (4.5, 9.0, -9.0), (4.5, 0.0, 30.0))] if wall else []
        return [(k.kind, k.both) for k in geometry.links(navmesh.read_tile(tile(self.POLYS)), walls, SETTINGS)]

    def test_two_water_surfaces_are_joined_by_a_dive_through_a_wide_opening_only(self) -> None:
        self.assertEqual(self.kinds(-3.0), [(navmesh.DIVE, True)])
        self.assertEqual(self.kinds(-1.0), [])  # an opening of 1 m is under the agent height
        self.assertEqual(self.kinds(-3.0, wall=True), [])


class Falls(unittest.TestCase):
    """A floor of 10 m at height 0 and a pit floor 6 m below it on its east side."""

    FLOOR = tuple(square(0, 0, 10))
    PIT = tuple(square(10, 0, 10, -6.0))
    MESH = tile([(quad(0.9, 0.9, 8.2), [0] * 4, 1)])

    def check(self, floors: list[geometry.Triangle], kill: list[dict[str, Any]], lifts: list[dict[str, Any]] = [],  # noqa: B006
              decks: list[bytes] = []) -> int:  # noqa: B006
        start = [{"position": [5.0, 0.0, 5.0]}]
        return falls.check(navmesh.read_tile(self.MESH), floors, [None] * len(floors), lifts, decks, start,
                           [[5.0, 0.0, 5.0]], kill, SETTINGS)

    def test_a_kill_box_that_touches_a_normal_place_is_refused(self) -> None:
        floors = [*self.FLOOR, *self.PIT]
        for box, what in (({"low": [8, -7, 0], "high": [20, 0.5, 10]}, "the floor"),
                          ({"low": [8, 1.0, 0], "high": [20, 3, 10]}, "the floor"),
                          ({"low": [-5, -7, -5], "high": [20, -4.5, 10]}, None)):
            if what:
                with self.assertRaisesRegex(SourceError, f"touches .*{what}"):
                    self.check(floors, [box])
            else:
                self.check(floors, [box])
        lifts = [{"stops": [[14.0, 0.0, 5.0], [14.0, -6.0, 5.0]]}]
        with self.assertRaisesRegex(SourceError, "way of the lift"):
            self.check(floors, [{"low": [10, -3, 0], "high": [20, -2, 10]}], lifts, [mtlm(square(10, 0, 10), [0, 0])])
        drop = navmesh.Link((9.0, 0.0, 5.0), (12.0, -6.0, 5.0), navmesh.DROP, False)
        mesh = navmesh.read_tile(tile([(quad(0.9, 0.9, 8.2), [0] * 4, 1), (quad(11, 1, 8, -6.0), [0] * 4, 1)], [drop]))
        box = {"low": [10, -7, 0], "high": [20, -4.5, 10]}
        self.assertIn("link of kind 4", " ".join(falls.caught(mesh, {0}, box, [], [], [], SETTINGS)))

    def test_a_fall_without_a_way_back_needs_a_kill_box(self) -> None:
        floors = [*self.FLOOR, *self.PIT]
        with self.assertRaisesRegex(SourceError, "no kill box covers it"):
            self.check(floors, [])
        self.assertGreater(self.check(floors, [{"low": [10, -7, 0], "high": [20, -4.5, 10]}]), 0)

    def test_a_wall_an_open_end_a_crack_and_a_lift_deck_are_no_traps(self) -> None:
        self.assertEqual(self.check(list(self.FLOOR), []), 0)  # nothing beyond the edge
        wall = [((10.5, -9.0, -9.0), (10.5, 9.0, -9.0), (10.5, 0.0, 30.0))]
        self.assertEqual(self.check([*self.FLOOR, *self.PIT, *wall], []), 0)
        crack = [*self.FLOOR, *square(10, 0, 0.6, -6.0), *square(10.6, 0, 10)]
        self.assertEqual(self.check(crack, []), 0)
        lifts = [{"stops": [[14.0, 0.0, 5.0], [14.0, -6.0, 5.0]]}]
        deck = mtlm(square(10, 0, 10), [0, 0])
        self.assertEqual(self.check([*self.FLOOR, *self.PIT], [], lifts, [deck]), 0)

    def test_a_kill_box_is_the_floor_piece_under_its_seed(self) -> None:
        level = {"surfaces": [{"solid": True}], "nav": {"points": [[15.0, -6.0, 5.0]]}}
        collision = mtlm([*self.FLOOR, *self.PIT], [0] * 4)
        boxes = seeded.kill_boxes(level, collision, {"kill": [{"list": "nav", "number": 0}]})
        self.assertEqual(boxes, [{"low": [10.0, -7.0, 0.0], "high": [20.0, -4.5, 10.0]}])


class Lift(unittest.TestCase):
    def test_a_lift_links_the_floor_beside_its_deck_and_a_stop_without_floor_is_refused(self) -> None:
        mesh = navmesh.read_tile(tile([(quad(0, 0, 4), [0] * 4, 1), (quad(8, 0, 4, 6.0), [0] * 4, 1)]))
        deck = mtlm(square(5, 1, 2), [0, 0])
        link = geometry.lift_link(mesh, [[6.0, 0.0, 2.0], [6.0, 6.0, 2.0]], deck, [], SETTINGS)
        self.assertEqual((link.start, link.end, link.kind), ((4.0, 0.0, 2.0), (8.0, 6.0, 2.0), navmesh.LIFT))
        with self.assertRaisesRegex(SourceError, "no floor beside"):
            geometry.lift_link(mesh, [[6.0, 0.0, 2.0], [6.0, 9.0, 2.0]], deck, [], SETTINGS)

    def test_a_seed_may_name_a_point_of_the_source_nav_graph(self) -> None:
        level = {"nav": {"points": [[1.0, 2.0, 3.0]]}}
        self.assertEqual(seeded.place(level, {"list": "nav", "number": 0, "move": [1, 0, 0]}), (2.0, 2.0, 3.0))
        with self.assertRaisesRegex(SourceError, "holds only 1"):
            seeded.place(level, {"list": "nav", "number": 1})


class Bake(unittest.TestCase):
    def test_links_and_lifts_go_into_the_second_run(self) -> None:
        level, seeds = arena()
        level["lifts"] = [{"stops": [[10.0, 0.0, 10.0], [30.0, 0.0, 30.0]]}]
        lift = navmesh.Link((10.0, 0.0, 10.0), (30.0, 0.0, 30.0), navmesh.LIFT, True)
        seen: list[list[navmesh.Link]] = []

        def recast(_: Path, soup: Any, links: list[navmesh.Link], s: Any) -> bytes:
            seen.append(links)
            return tile([(quad(0, 0, 40), [0] * 4, 1)], links)

        with mock.patch.object(cli, "recast", recast):
            data = cli.bake(Path(__file__), level, mtlm(square(0, 0, 40), [0, 0]), [mtlm(square(8, 8, 4), [0, 0])], seeds,
                            SETTINGS)
        self.assertEqual(seen, [[], [lift]])
        self.assertEqual(navmesh.unpack(data, sha256(mtlm(square(0, 0, 40), [0, 0]))).links, [lift])


@unittest.skipUnless(os.environ.get("NAVBAKE"), "NAVBAKE names no built program")
class Native(unittest.TestCase):
    """A floor at height 0 with a pool 3 m deep in its middle, whose water stands `drop` below the floor."""

    def pool(self, drop: float) -> tuple[navmesh.Mesh, bytes]:
        deep = -3.0 - drop
        floor = [t for x in (0, 10, 20) for z in (0, 10, 20) if (x, z) != (10, 10) for t in square(x, z, 10)]
        walls = []
        for a, b in (((10, 10), (20, 10)), ((20, 10), (20, 20)), ((20, 20), (10, 20)), ((10, 20), (10, 10))):
            low_a, low_b, high_a, high_b = (a[0], deep, a[1]), (b[0], deep, b[1]), (a[0], 0, a[1]), (b[0], 0, b[1])
            walls += [(low_a, low_b, high_b), (low_a, high_b, high_a)]
        triangles = floor + walls + square(10, 10, 10, deep)
        surfaces = [0] * (len(floor) + len(walls)) + [1, 1]
        level = arena()[0] | {"surfaces": [{"solid": True}, {"solid": True, "water_y": -drop}]}
        level["pickups"] = [{"object": 1, "actor": 1, "radius": 1, "position": [x, 0.0, z]}
                            for x, z in ((5, 5), (15, 5), (25, 5), (25, 15), (25, 25), (15, 25), (5, 25), (5, 15))]
        data = cli.bake(Path(os.environ["NAVBAKE"]), level, mtlm(triangles, surfaces), [],
                        arena()[1] | {"items": [], "points": []}, SETTINGS)
        return navmesh.unpack(data, sha256(mtlm(triangles, surfaces))), data

    def test_a_pool_gets_a_swim_area_with_shore_links_and_the_bake_repeats(self) -> None:
        mesh, data = self.pool(1.0)
        self.assertTrue(any(p.area == navmesh.SWIM for p in mesh.polys))
        self.assertTrue(any(k.kind == navmesh.SHORE for k in mesh.links))
        self.assertEqual(self.pool(1.0)[1], data)
        steps = navmesh.graph(mesh)
        swim = navmesh.snap(mesh, (15.0, -1.0, 15.0), navmesh.SWIM)
        dry = navmesh.snap(mesh, (5.0, 0.0, 5.0))
        assert swim and dry
        self.assertIn(dry[0], navmesh.reached(steps, [swim[0]]))
        self.assertIn(swim[0], navmesh.reached(steps, [dry[0]]))

    def test_water_over_a_sunk_wall_is_one_swim_area(self) -> None:
        soup = geometry.areas(SUNK, [0.0] * len(SUNK), SETTINGS)
        mesh = navmesh.read_tile(cli.recast(Path(os.environ["NAVBAKE"]), soup, [], SETTINGS))
        self.assertEqual({p.area for p in mesh.polys}, {navmesh.SWIM})
        self.assertEqual(len(set(geometry.parts(mesh))), 1)

    def test_water_too_far_below_the_floor_has_no_way_out(self) -> None:
        with self.assertRaisesRegex(SourceError, "no way out"):
            self.pool(3.0)


if __name__ == "__main__":
    unittest.main()
