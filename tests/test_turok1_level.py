"""The Turok 1 level converter on a cartridge built in code."""

import dataclasses
import json
import struct
import unittest
from unittest import mock

from core import SourceError
from core.catalog import Arena, Fighter, Layout, Track
from core.files import png
from core.image import Source
from core.n64music import Score
from core.pack import Pack, sha256
from games import turok1
from games.turok1 import level as converter
from games.turok1.level import ground, model, proof, rom, scene
from tests.made import make_set

EMPTY = bytes(8)


def planes(stride: int, rows: list[bytes], tail: bytes = b"") -> bytes:
    body = b"".join(bytes(row[k] for row in rows) for k in range(stride))
    return struct.pack(">II", stride, len(rows)) + body + tail


def leaf(stride: int, rows: list[bytes]) -> bytes:
    return struct.pack(">II", stride, len(rows)) + b"".join(rows)


def batch(texture: int) -> bytes:
    """One triangle in the x and z plane, counter clockwise seen from above, with normals up."""
    head = struct.pack(">6I", texture, 0x48, 0, 0, 0x80008000, 0)
    words = leaf(2, [struct.pack(">H", 0x8000 | 0 << 10 | 1 << 5 | 2)])
    corners = [(0, 0, 0), (0, 0, 100), (100, 0, 0)]
    vertices = [struct.pack(">3hH2h4b", *c, 0, 64, 32, 0, 127, 0, -1) for c in corners]
    return make_set([head, words, planes(16, vertices)])


def thing(batches: list[bytes]) -> bytes:
    node = make_set([EMPTY, EMPTY, make_set([make_set(batches)] if batches else [])])
    return make_set([EMPTY, make_set([EMPTY, make_set([node])])])


def texture(kind: int, frames: int) -> bytes:
    if kind == 4:
        data, palettes = [struct.pack(">4H", 0xF801, 0x07C1, 0x003F, 0) + bytes(4)] * frames, []
    else:
        data, palettes = [bytes((0x01, 0x10))] * frames, [struct.pack(">2H", 0xFFFF, 0)] * 2
    return make_set([bytes((kind, 1, 1, 1, 0, 0, 0, 0)), make_set(data), make_set(palettes) if palettes else EMPTY])


def compact(x: int, z: int, bits: int, obj: int = 0) -> bytes:
    box = struct.pack(">6b", 0, 10, 0, 0, 0, 10)
    return struct.pack(">f4HhBBBB", 1.0, obj, 0, 7, 0, 0, bits, 255, x, z) + box


def static(x: float, z: float) -> bytes:
    box = b"".join(struct.pack(">f", v)[:2] for v in (0, 0, 0, 100, 0, 100))
    return struct.pack(">6f", x, 0, z, 1, 1, 1) + box + struct.pack(">4H4b", 0, 0, 0, 0, 0, 0, 0, 127)


def cartridge(water: float = 100.0, wet_flag: int = 1) -> Source:
    infos = [bytes(72), bytes(32) + struct.pack(">f", water) + bytes(36)]
    # Three triangles in a row on island 0: dry, wet, and dry beyond the margin of the pool.
    xs = (0, 1000, 4000, 9000)
    points = [struct.pack(">4i", round(x / 0.029296875), 0, round(z / 0.029296875), 0) for x in xs for z in (0, 1000)]
    links = ((0, 0, (0, 1, 2), (1, 0xFFFF, 0xFFFF)), (1, wet_flag, (2, 1, 3), (0, 2, 0xFFFF)),
             (0, 0, (6, 7, 4), (1, 0xFFFF, 0xFFFF)))
    triangles = [struct.pack(">8H", info, flags, *corners, *near) for info, flags, corners, near in links]
    geometry = make_set([planes(72, infos), planes(16, points), planes(16, triangles)])
    instance = struct.pack(">4HI6f", 482, 0, 3, 0, 0, 100, 0, 100, 0.5, 0.5, 0.5)
    pickup = struct.pack(">4f5HbB", 9000, 0, 0, 50, 9, 2, 4, 0, 0, 0, 0)
    cell = make_set([planes(24, [compact(1, 0, 0), compact(1, 1, 0x31)]), planes(48, [static(8000, 0)]),
                     planes(28, [pickup], tail=bytes(4))])
    archive = make_set([b"B" + bytes(23), geometry, planes(36, [instance]), EMPTY, make_set([bytes(4), cell]), EMPTY])
    keys = leaf(4, [struct.pack(">I", k) for k in (208, 753)])
    warps = leaf(20, [struct.pack(">4f2H", 500, 0, 500, 1.5, 4, 0), struct.pack(">4f2H", 0, 0, 0, 0, 2, 0)])
    slots = [EMPTY] * 9
    slots[rom.OBJECTS] = make_set([thing([batch(0), batch(model.NO_TEXTURE)]), thing([])])
    slots[rom.TEXTURES] = make_set([texture(4, 2), texture(1, 1)])
    slots[rom.LEVELS] = make_set([EMPTY] * 4 + [archive])
    slots[rom.WARPS] = make_set([keys, warps])
    data = bytes(rom.ROOT) + make_set(slots)
    return Source(data, {"kind": "n64-z64", "size": len(data), "sha256": sha256(data), "serial": "NTST", "revision": 0})


def glb_json(data: bytes) -> dict:  # type: ignore[type-arg]
    return json.loads(data[20 : 20 + struct.unpack_from("<I", data, 12)[0]])  # type: ignore[no-any-return]


class Converted(unittest.TestCase):
    def setUp(self) -> None:
        self.pack = Pack(converter.PACK_ID, cartridge(), "turok1", "1")
        self.arenas = converter.convert(self.pack.source, self.pack)

    def read(self, level: str, name: str) -> bytes:
        return self.pack.files[f"levels/turok1/{level}/{name}"]

    def test_both_arenas_and_every_texture_frame_are_in_the_pack(self) -> None:
        self.assertEqual([a.id for a in self.arenas], ["l01", "l01-pools"])
        frames = [p for p in self.pack.files if p.startswith("textures/")]
        self.assertEqual(frames, ["textures/turok1/0000_00.png", "textures/turok1/0000_01.png"])
        self.pack.finish()
        rows = self.pack.sources["levels/turok1/l01/level.glb"]
        self.assertEqual([(r["slot"], r["index"]) for r in rows], [(6, 4), (0, 0)])

    def test_the_glb_has_one_mesh_for_an_object_and_a_node_for_a_placement_in_a_cluster(self) -> None:
        document = glb_json(self.read("l01", "level.glb"))
        self.assertEqual(len(document["meshes"]), 1)
        nodes = document["nodes"]
        self.assertEqual(nodes[document["scenes"][0]["nodes"][0]]["children"], [0, 1, 2])
        # The second row is negative in x and z and turned a quarter: +z of the object goes to +x of the level.
        turned = nodes[1]["matrix"]
        self.assertEqual((turned[8], turned[9], turned[10]), (0.02, 0.0, 0.0))
        self.assertEqual((turned[12], turned[14]), (round(-38.272 * 0.02, 7), round(-38.272 * 0.02, 7)))
        self.assertEqual(nodes[0]["extras"], {"variation": 7})
        self.assertEqual(document["materials"][0]["extras"]["frames"][1], "textures/turok1/0000_01.png")
        self.assertEqual(document["materials"][1]["name"], "plain")

    def test_collision_is_in_metres_with_a_water_surface(self) -> None:
        data = self.read("l01", "collision.bin")
        self.assertEqual(struct.unpack_from("<4s3I", data), (b"MTLM", 1, 7, 3))
        self.assertAlmostEqual(struct.unpack_from("<3f", data, 16 + 12 * 2)[0], 20.0, places=2)
        self.assertEqual(struct.unpack_from("<3H", data, 16 + 7 * 12 + 3 * 12), (0, 1, 0))
        document = json.loads(self.read("l01", "level.json"))
        self.assertEqual(document["surfaces"], [{"solid": True}, {"solid": True, "water_y": 2.0}])

    def test_level_json_keeps_source_numbers_and_the_pools_are_cut_around_the_water(self) -> None:
        whole = json.loads(self.read("l01", "level.json"))
        self.assertEqual(whole["starts"], [{"source": 208, "position": [10.0, 0.0, 10.0], "yaw": 1.5}])
        self.assertEqual(whole["instances"][0]["object"], 482)
        self.assertEqual(whole["pickups"][0], {"object": 9, "actor": 4, "position": [180.0, 0.0, 0.0], "radius": 1.0})
        cut = json.loads(self.read("l01-pools", "level.json"))
        self.assertEqual(cut["pickups"], [])
        self.assertEqual(struct.unpack_from("<4s3I", self.read("l01-pools", "collision.bin"))[3], 2)


class Composed(unittest.TestCase):
    def test_the_pack_lists_the_arenas_and_the_character(self) -> None:
        entry = Fighter("hero", "Hero", "models/turok1/hero.glb", ("idle_breath",), "textures/turok1/0001.png")
        pack = Pack(converter.PACK_ID, cartridge(), "turok1", "1")

        def character(target: Pack) -> Fighter:
            target.add("models/turok1/hero.glb", b"model", [target.source.span(0, 64, slot=0)])
            return entry

        def music(target: Pack, layout: Layout, score: Score, arenas: list[Arena]) -> list[Arena]:
            return [dataclasses.replace(arena, music=(Track("music/turok1/0000.mid", 0.5, 0),)) for arena in arenas]

        with mock.patch.object(turok1.character, "add", side_effect=character) as add, \
                mock.patch.object(turok1.n64music, "add", side_effect=music):
            turok1.PACKS["turok1"].convert(pack.source, pack)
        add.assert_called_once_with(pack)
        pack.finish()  # the manifest is checked against its schema here
        document = json.loads(pack.files["data/turok1/pack.json"])
        self.assertEqual([{"id": "hero", "title": "Hero", "order": 0, "model": entry.model, "moves": ["idle_breath"],
                           "portrait": entry.portrait}], document["characters"])
        self.assertEqual([("l01", 0), ("l01-pools", 1)], [(a["id"], a["order"]) for a in document["arenas"]])
        self.assertEqual([1, 1], [len(a["music"]) for a in document["arenas"]])


class Rules(unittest.TestCase):
    def test_the_ring_refills_the_oldest_sixteen_slots(self) -> None:
        words = (0x8000 | 0 << 10 | 1 << 5 | 2, 0x8000 | 0 << 10 | 16 << 5 | 31)
        self.assertEqual(model.ring_faces(words, 48), [(0, 1, 2), (32, 16, 31)])
        self.assertEqual(model.ring_faces((0x8000,), 3), [])
        for bad, count in (((0x0000,), 3), ((0x8000,), 40), ((0x8000 | 5,), 3)):
            with self.assertRaises(SourceError):
                model.ring_faces(bad, count)

    def test_the_flag_says_what_is_wet_and_a_wet_floor_lies_under_its_water(self) -> None:
        with self.assertRaisesRegex(SourceError, "no water above"):
            converter.convert(cartridge(0.0, 1), Pack("turok1", cartridge(0.0, 1), "t", "1"))
        dry = rom.read_level(rom.Cart(cartridge(100.0, 0)), converter.ARCHIVE)
        self.assertEqual(ground.collision(dry, {0, 1, 2})[1], [{"solid": True}])

    def test_one_frame_with_two_palettes_is_two_variations(self) -> None:
        cart = rom.Cart(cartridge())
        read = model.read_texture(cart, 1)
        self.assertEqual((read.kind, len(read.images)), ("variations", 2))
        self.assertEqual(model.read_texture(cart, 0).kind, "frames")

    def test_a_grey_texture_takes_the_two_tints_of_its_batch(self) -> None:
        self.assertEqual(model.tinted(0xFF00, (0x4E4D5BFF, 0x0B0738FF)), bytes((0x4E, 0x4D, 0x5B, 255)))
        self.assertEqual(model.tinted(0x00FF, (0x4E4D5BFF, 0x0B0738FF)), bytes((0x0B, 0x07, 0x38, 255)))
        self.assertEqual(model.tinted(0x8011, (0xFFFFFFFF, 0xFFFFFFFF)), bytes((255, 255, 255, 0x11)))
        grey = texture(3, 1)
        self.assertEqual(model.decode_texture(grey, {}, "grey", (0xFF0000FF, 0x0000FFFF)).images[0],
                         png(2, 2, bytes((255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255))))
        for raw, tint in ((grey, None), (texture(1, 1), (0, 0))):
            with self.assertRaisesRegex(SourceError, "tints"):
                model.decode_texture(raw, {}, "wrong", tint)

    def test_an_island_without_water_has_no_pool(self) -> None:
        level = rom.read_level(rom.Cart(cartridge(0.0, 0)), converter.ARCHIVE)
        with self.assertRaisesRegex(SourceError, "no water"):
            ground.pools(level)

    def test_clusters_split_until_each_is_within_the_limit(self) -> None:
        items = [(float(i % 3), float(i), 40) for i in range(8)]
        groups = scene.clusters(items, limit=100)
        self.assertEqual(sorted(i for g in groups for i in g), list(range(8)))
        self.assertTrue(all(sum(items[i][2] for i in g) <= 100 for g in groups))
        self.assertEqual(scene.clusters([]), [])

    def test_the_proof_tells_the_two_turn_directions_apart(self) -> None:
        cart = rom.Cart(cartridge())
        library, level = scene.Library(cart, "turok1"), rom.read_level(cart, converter.ARCHIVE)
        place = rom.compact(compact(0, 0, 1))
        turned = dataclasses.replace(place, bounds=(0.0, 0.0, -100.0, 100.0, 0.0, 0.0))
        self.assertTrue(proof.fits(library, turned))
        self.assertFalse(proof.fits(library, proof.reversed_turn(turned)))
        self.assertEqual(proof.winding(library, level)[:2], (2, 2))
        self.assertEqual(set(proof.signs(level)), {(1, 1), (-1, 1), (1, -1), (-1, -1)})


if __name__ == "__main__":
    unittest.main()
