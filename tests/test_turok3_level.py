"""The Turok 3 arena converter on a cartridge built in code."""

import dataclasses
import json
import struct
import unittest
from unittest import mock

from core import SourceError
from core.image import Source
from core.pack import Pack, sha256
from games.turok3 import level as converter
from games.turok3.level import rom, scene
from tests.made import make_set

EMPTY = struct.pack(">II", 0, 8)
NONE = make_set([make_set([rom.NO_COLLISION])])
SQUARE = [(0, 0, 0), (100, 0, 0), (100, 100, 0), (0, 100, 0)]  # z up, counter clockwise seen from above


def leaf(stride: int, rows: list[bytes], planes: bool = True) -> bytes:
    if not rows:
        return EMPTY
    body = b"".join(bytes(r[k] for r in rows) for k in range(stride)) if planes else b"".join(rows)
    return struct.pack(">II", stride, len(rows)) + body


def mesh(texture: int = 0, normal: tuple[int, int, int] = (0, 0, 127)) -> bytes:
    """The geometry set of one square on one node: the vertex block and one batch of two triangles."""
    block = leaf(16, [struct.pack(">3hH2h3bx", *p, 0, 32, 64, *normal) for p in SQUARE], planes=False)
    node = bytearray(112)
    node[100] = 0xFF
    head = struct.pack(">6I", texture, 0x48, 0, 0x40FF80FF, 0, 0x80008000)
    body = struct.pack(">3H", 0x2000 | 4, 0x8000 | 1 << 5 | 2, 0x8000 | 2 << 5 | 3)
    return make_set([make_set([block, EMPTY, EMPTY, EMPTY, leaf(112, [bytes(node)], planes=False)]),
                     make_set([make_set([head, body])])])


def solid() -> bytes:
    faces = b"".join(struct.pack(">4HQ", a, b, c, s, 0) for a, b, c, s in ((0, 1, 2, 0), (0, 2, 3, 1)))
    points = b"".join(struct.pack(">3f", *p) for p in SQUARE)
    counts = [struct.pack(">II", n, 0) for n in (1, 4, 2)]
    return make_set([make_set([EMPTY, faces, points, EMPTY, *counts])])


def model(texture: int = 0, collision: bytes = NONE, rise: float | None = None, **shape: tuple[int, int, int]) -> bytes:
    """One object. `rise` gives it a clip that stands its node that far up."""
    clips = EMPTY
    if rise is not None:
        rest = leaf(20, [struct.pack(">3f4h", 0, 0, rise, 0, 0, 0, 32767)], planes=False)
        clips = make_set([make_set([EMPTY, EMPTY, rest])])
    return make_set([EMPTY, mesh(texture, **shape), clips, EMPTY, collision])


def static(thing: int, x: float, high: float = 100.0, y: float = 0, z: float = 0, scale: float = 1, actor: int = 0) -> bytes:
    bounds = b"".join(struct.pack(">f", v)[:2] for v in (0, 0, 0, high * scale, 0, 100 * scale))
    place = struct.pack(">4x6f", x, y, z, scale, scale, scale)
    return place + bounds + struct.pack(">HHHB4b5x", thing, 7, actor, 1, 0, 0, 0, 127)


def instance(thing: int, actor: int, x: float, yaw: int = 0) -> bytes:
    return struct.pack(">4x6fHHHHhBB", x, 0, 0, 1, 1, 1, thing, 100, 3, actor, yaw, 0, 255)


def pickup(x: float) -> bytes:
    return struct.pack(">4x4fHHHHH2x", x, 0, 50, 10, 9, 1, 0, 0, 2)


def archive(statics: list[bytes], instances: list[bytes], points: list[float], links: list[tuple[int, int]]) -> bytes:
    cell = make_set([EMPTY, leaf(56, statics), leaf(32, [pickup(5)]), EMPTY, EMPTY])
    parts = [EMPTY] * rom.PARTS
    parts[3] = leaf(40, instances)
    parts[5] = make_set([cell, EMPTY])
    parts[9] = leaf(48, [struct.pack(">3f36x", x, 0, 10) for x in points], planes=False)
    parts[10] = leaf(6, [struct.pack(">HHBx", a, b, 1) for a, b in links], planes=False)
    return make_set(parts)


def platform(rise: float = -50, slide: float = 0, ticks: float = 30) -> bytes:
    record = bytearray(120)
    struct.pack_into(">I", record, 0, rom.PLATFORM)
    struct.pack_into(">2f", record, 0x44, rise, slide)
    struct.pack_into(">f", record, 0x50, ticks)
    struct.pack_into(">2f", record, 0x64, 15, 0)
    return bytes(record)


class Cart:
    """A source with the four banks at places that the converter is told."""

    def __init__(self, objects: list[bytes] | None = None, lift: bytes = platform(), high: float = 100) -> None:
        # Floors around both stops of the platform at x 1000, and around the top alone of the one at x 3000.
        floors = [static(0, x, high, y, -100, 3) for x, y in ((900, 10), (900, -40), (2900, 10))]
        first = archive([static(0, 0, high), static(1, 200, high), *floors, static(0, 5000, high, actor=3)],
                        [instance(0, 0, 0, 16384), instance(2, 1, 1000), instance(3, 2, 0), instance(4, 1, 3000)],
                        [0, 1], [(0, 1)])
        second = archive([static(0, 0, high)], [instance(3, 2, 0)], [2], [(0, 0), (0, 5)])
        texture = make_set([bytes([4, 0, 1, 1]), make_set([struct.pack(">4H", 1, 1, 1, 0)]), make_set([])])
        objects = objects or [model(collision=solid()), model(texture=0xFFFFFFFF, normal=(0, 0, 0)), model(rise=10), model(),
                              model(rise=10)]
        player = struct.pack(">I68x", rom.PLAYER)
        banks = {"LEVELS": make_set([first, second]), "OBJECTS": make_set(objects), "TEXTURES": make_set([texture]),
                 "ACTORS": make_set([player, lift, struct.pack(">I36x", 6), struct.pack(">2I", 0, rom.HIDDEN)])}
        data, self.places = bytearray(64), {}
        for name, bank in banks.items():
            self.places[name] = (len(data), len(data) + len(bank)) if name == "ACTORS" else len(data)
            data += bank
        identity = {"kind": "n64-z64", "size": len(data), "sha256": sha256(bytes(data)), "serial": "NTST", "revision": 0}
        self.source = Source(bytes(data), identity)

    def convert(self, seam: tuple[tuple[int, int, tuple[float, ...]], ...] = ()) -> tuple[Pack, list[dict[str, object]]]:
        pack = Pack("turok3", self.source, "turok3", "1")
        with mock.patch.multiple(rom, **self.places), mock.patch.multiple(converter, ARCHIVES=(0, 1), SEAM=seam):
            return pack, converter.convert(self.source, pack)


def glb_document(data: bytes) -> dict[str, list[dict[str, object]]]:
    return json.loads(data[20 : 20 + struct.unpack_from("<I", data, 12)[0]])  # type: ignore[no-any-return]


def triangles(data: bytes) -> list[list[tuple[float, ...]]]:
    _, _, points, faces = struct.unpack_from("<4sIII", data)
    xyz = [struct.unpack_from("<3f", data, 16 + 12 * i) for i in range(points)]
    return [[xyz[v] for v in struct.unpack_from("<3I", data, 16 + 12 * points + 12 * i)] for i in range(faces)]


class Arena(unittest.TestCase):
    pack: Pack
    level: dict[str, object]

    @classmethod
    def setUpClass(cls) -> None:
        cls.pack, arenas = Cart().convert()
        cls.arenas = arenas
        cls.level = json.loads(cls.pack.files["levels/turok3/c2/level.json"])

    def test_one_arena_of_both_archives_with_shared_rows_once(self) -> None:
        self.assertEqual([a["id"] for a in self.arenas], ["c2"])
        self.assertEqual(len(self.level["instances"]), 4)  # type: ignore[arg-type]
        self.assertEqual(len(self.level["pickups"]), 1)  # type: ignore[arg-type]
        nodes = glb_document(self.pack.files["levels/turok3/c2/level.glb"])["nodes"]
        self.assertEqual(sum("mesh" in n for n in nodes), 7)  # five statics and two platforms, not the hidden one

    def test_floors_face_up_and_the_world_z_turns_over(self) -> None:
        walls = triangles(self.pack.files["levels/turok3/c2/collision.bin"])
        self.assertEqual(len(walls), 12)  # five squares of scenery, one of them hidden, and the platform that stands still
        for a, b, c in walls:
            self.assertGreater(scene.normal(a, b, c)[1], 0)  # type: ignore[arg-type]
        self.assertAlmostEqual(min(p[2] for t in walls for p in t), -4)
        self.assertEqual(self.level["surfaces"], [{"solid": True}, {"solid": True}])
        self.assertEqual(self.level["starts"], [{"source": 0, "position": [0, 0, 0], "yaw": -1.57084}])

    def test_lift_record_deck_and_collision(self) -> None:
        [lift] = self.level["lifts"]  # type: ignore[misc]
        self.assertEqual(lift["stops"], [[21.0, 0.2, -1.0], [21.0, -0.8, -1.0]])
        self.assertEqual((lift["speed"], lift["rest"], lift["instance"]), (0.5, [1.0, 0.0], 1))
        self.assertEqual(lift["node"], "lift2")
        deck = triangles(self.pack.files[lift["collision"]])
        self.assertEqual({round(p[1], 4) for t in deck for p in t}, {0.2})
        document = glb_document(self.pack.files["levels/turok3/c2/level.glb"])
        roots = [document["nodes"][i]["name"] for i in document["scenes"][0]["nodes"]]  # type: ignore[call-overload]
        self.assertEqual(roots, ["lift2", "cluster000"])

    def test_a_platform_without_a_floor_at_one_stop_stands_still(self) -> None:
        self.assertEqual([lift["object"] for lift in self.level["lifts"]], [2])  # type: ignore[attr-defined]
        self.assertNotIn("levels/turok3/c2/lift4.bin", self.pack.files)
        walls = triangles(self.pack.files["levels/turok3/c2/collision.bin"])
        deck = [t for t in walls if min(p[0] for p in t) >= 60]  # the platform rests at source x 3000
        self.assertEqual({round(p[1], 4) for t in deck[-2:] for p in t}, {0.2})
        nodes = glb_document(self.pack.files["levels/turok3/c2/level.glb"])["nodes"]
        self.assertNotIn("lift4", [n.get("name") for n in nodes])
        with mock.patch("builtins.print") as printed:
            Cart().convert()
        self.assertIn("platform object 4 stands still", printed.call_args.args[0])

    def test_nav_links_number_the_joined_points_and_drop_a_missing_end(self) -> None:
        self.assertEqual(self.level["nav"], {"points": [[0, 0, -0.2], [0.02, 0, -0.2], [0.04, 0, -0.2]],
                                             "links": [[0, 1, 1], [2, 2, 1]]})

    def test_a_batch_without_texture_keeps_the_colour_of_its_header(self) -> None:
        materials = glb_document(self.pack.files["levels/turok3/c2/level.glb"])["materials"]
        [plain] = [m for m in materials if m["name"] == "plain"]
        factor = plain["pbrMetallicRoughness"]["baseColorFactor"]  # type: ignore[index]
        self.assertEqual(factor, [0.251, 1.0, 0.502, 1.0])
        self.assertIn("textures/turok3/0000.png", self.pack.files)


class Refusals(unittest.TestCase):
    def refused(self, text: str, cart: Cart) -> None:
        with self.assertRaisesRegex(SourceError, text):
            cart.convert()

    def test_a_seam_row_is_neither_drawn_nor_solid(self) -> None:
        pack, _ = Cart().convert(seam=((0, 0, (0.0, 0.0, 0.0)),))
        self.assertEqual(len(triangles(pack.files["levels/turok3/c2/collision.bin"])), 10)  # 12 with the slab
        nodes = glb_document(pack.files["levels/turok3/c2/level.glb"])["nodes"]
        self.assertEqual(sum("mesh" in n for n in nodes), 6)  # 7 with the slab

    def test_a_seam_row_that_is_not_there(self) -> None:
        for row in ((1, 1, (4.0, 0.0, 0.0)), (0, 1, (4.5, 0.0, 0.0)), (0, 3, (4.0, 0.0, 0.0))):
            with self.assertRaisesRegex(SourceError, "found 0 times"):
                Cart().convert(seam=(row,))

    def test_rows_that_do_not_fill_their_bounds(self) -> None:
        self.refused("fill their bounds", Cart(high=900))

    def test_a_platform_that_also_slides(self) -> None:
        self.refused("rise or sink", Cart(lift=platform(slide=5)))

    def test_a_platform_record_of_another_size(self) -> None:
        self.refused("holds 40 bytes", Cart(lift=struct.pack(">I36x", rom.PLATFORM)))

    def test_collision_with_a_moved_rest_pose(self) -> None:
        self.refused("not proved", Cart(objects=[model(collision=solid(), rise=9), model(), model(rise=10), model()]))

    def test_a_vertex_without_normal_takes_its_face(self) -> None:
        batch = rom.n64gfx.later_batches(
            rom.n64gfx.vertices(rom.members(rom.members(mesh(normal=(0, 0, 0)))[0])[0], planes=False),
            rom.members(rom.members(mesh())[1]), rom.FLAG_WORD)[0]
        self.assertEqual(scene.unit_normals(batch), [0.0, 0.0, 1.0] * 4)
        flat = dataclasses.replace(batch, faces=[])
        self.assertEqual(scene.unit_normals(flat), [0.0, 0.0, 1.0] * 4)


if __name__ == "__main__":
    unittest.main()
