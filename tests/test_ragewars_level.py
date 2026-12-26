"""The Rage Wars level join on a pack built in code."""

import json
import struct
import unittest
from typing import Any

from core import SourceError
from core.files import INDICES, Glb, png
from core.light_scene import from_glb
from games.ragewars import join, placed, shade

PICTURE, FENCE = "textures/world/wall.png", "textures/world/fence.png"
FAR, SHARE, TINT = placed.FAR, placed.SHARE, placed.TINT


def pack(parts: list[bytes]) -> bytes:
    """A pack directory with its parts at steps of eight bytes."""
    at = (8 + 4 * len(parts) + 7) // 8 * 8
    marks, body = [], b""
    for part in parts:
        marks.append(at + len(body))
        body += part + bytes(-len(part) % 8)
    head = struct.pack(f"<{len(parts) + 2}I", len(parts), *marks, at + len(body))
    return head + bytes(at - len(head)) + body


def planes(size: int, records: list[bytes]) -> bytes:
    return struct.pack("<2I", size, len(records)) + b"".join(bytes(r[k] for r in records) for k in range(size))


def packed(x: int, z: int, bits: int = 0, height: int = 0, flags: int = 0, scale: float = 1.0) -> bytes:
    return placed.PACKED.pack(0, scale, 7, 0xFFFF, flags, 0, height, 0, 10, 0, 1, 0, 10, bits, x, z, 0)


def free(place: tuple[float, float, float], turn: tuple[int, int, int, int] = (0, 0, 0, 127), actor: int = 0,
         scale: tuple[float, float, float] = (1, 1, 1)) -> bytes:
    box = [struct.unpack("<I", struct.pack("<f", v))[0] >> 16 for v in (-200, -200, -200, 200, 200, 200)]
    return placed.FREE.pack(0, *place, *scale, *box, 7, 0xFFFF, actor, 0, *turn)


def light(place: tuple[float, float, float], wide: float, colour: tuple[float, float, float], shape: int = 0,
          falloff: float = 1.0, least: float = 1.0, darkens: int = 0, chosen: int = 0) -> bytes:
    far = [round(v / FAR) for v in place]
    size = [round(wide / FAR)] * 3
    tint = [round(v / TINT) for v in colour]
    return placed.VOLUME.pack(*far, 0, 0, 0, *size, round(falloff / SHARE), round(least / SHARE), shape, 0, darkens, 0,
                              *tint, chosen)


def sector(near: list[bytes], loose: list[bytes], lamps: list[bytes], members: bytes = b"") -> bytes:
    return pack([planes(28, near), planes(52, loose), planes(32, []), planes(76, lamps), members])


def thing(lit: float = 1.0, baked: tuple[float, float, float] = (10, 20, 30), picture: str = PICTURE) -> bytes:
    """A floor of one face, z up, that turns counter clockwise seen from above, and a vertex that no face uses."""
    glb = Glb()
    attributes = {
        "POSITION": glb.add([0, 0, 0, 100, 0, 0, 0, 100, 0, 9, 9, 9], "VEC3"),
        "NORMAL": glb.add([0, 0, 1] * 4 if lit else [0] * 12, "VEC3"),
        "TEXCOORD_0": glb.add([0, 0, 1, 0, 0, 1, 0, 0], "VEC2"),
        "COLOR_0": glb.add([200, 100, 50, 255] * 4, "VEC4", "u8"),
        "_BAKED_LIGHT": glb.add([*baked, lit] * 4, "VEC4"),
    }
    indices = glb.add([0, 1, 2], "SCALAR", "u16", INDICES)
    materials = [{"extras": {"variations": [picture, FENCE], "prim": [255] * 4}, "doubleSided": True}]
    return glb.finish(meshes=[{"primitives": [{"attributes": attributes, "indices": indices, "material": 0}]}],
                      materials=materials, samplers=[{"wrapS": join.MIRROR, "wrapT": 10497}])


def actor(variant: int = 0, variation: int = 0) -> bytes:
    return bytes(14) + struct.pack("<bxxxb", variant, variation) + bytes(21)


def files(sectors: list[bytes], sun: tuple[int, int, int] = (0, 127, 0), **more: bytes) -> dict[str, bytes]:
    solid, holes = png(1, 1, bytes((255, 0, 0, 255))), png(2, 1, bytes((255, 0, 0, 255, 0, 0, 0, 0)))
    return {
        "levels/0003/level_info.bin": struct.pack("<f13x3b", 100.0, *sun) + bytes(4),
        "levels/0003/scene_index.bin": pack(sectors),
        "data/world/scene_geometry.bin": pack([actor(), actor(-1), actor(0, 1), actor(2)]),
        "models/0007.glb": thing(), "models/0007_02.glb": thing(0.0), PICTURE: solid, FENCE: holes, **more,
    }


def opened(glb: bytes) -> tuple[dict[str, Any], bytes]:
    size = struct.unpack_from("<I", glb, 12)[0]
    return json.loads(glb[20 : 20 + size]), glb[28 + size :]


def colours(glb: bytes, mesh: int = 0) -> list[tuple[int, ...]]:
    document, body = opened(glb)
    accessor = document["accessors"][document["meshes"][mesh]["primitives"][0]["attributes"]["COLOR_0"]]
    start = document["bufferViews"][accessor["bufferView"]]["byteOffset"]
    return [tuple(body[start + 4 * n : start + 4 * n + 3]) for n in range(accessor["count"])]


class Placement(unittest.TestCase):
    def test_a_packed_piece_stands_on_the_grid(self) -> None:
        piece = placed.packed_piece(packed(3, 2, bits=0x10 | 1, height=10, scale=2.0), 100.0)
        x, y, z = placed.apply(piece.matrix, (1.0, 0.0, 0.0))
        self.assertAlmostEqual(x, -300)  # a quarter turn takes the x of the piece to -z
        self.assertAlmostEqual(y, 51.2, 4)
        self.assertAlmostEqual(z, 198)
        self.assertAlmostEqual(placed.apply(piece.matrix, (0.0, 0.0, 1.0))[1], 53.2, 4)  # its z is up
        self.assertAlmostEqual(piece.low[0], -300.5)
        self.assertAlmostEqual(piece.high[0], -300 + 102.4 + 0.5, 4)

    def test_a_free_piece_turns_and_scales(self) -> None:
        piece = placed.free_piece(free((5, 6, 7), (0, 90, 0, 90), scale=(1, 2, 3)))
        for point, wanted in (((1, 0, 0), (5, 6, 6)), ((0, 1, 0), (8, 6, 7)), ((0, 0, 1), (5, 8, 7))):
            for value, right in zip(placed.apply(piece.matrix, point), wanted, strict=True):
                self.assertAlmostEqual(value, right)
        self.assertEqual((piece.low, piece.high), ((-195.5, -194.5, -193.5), (205.5, 206.5, 207.5)))

    def test_marks_leave_the_number_of_a_piece(self) -> None:
        self.assertEqual([placed._number(n) for n in (5, 2005, 4005, 6005, 9000, -1)], [5, 5, 5, 5, 3000, -1])

    def test_the_first_volume_has_the_last_list(self) -> None:
        lists = pack([struct.pack(">Hh", 1, 2001), struct.pack(">H2h", 2, 0, 4002)])
        lamps = [light((0, 0, 0), 100, (1, 1, 1), chosen=1), light((0, 0, 0), 100, (1, 1, 1))]
        first, second = placed.sector(sector([], [], lamps, lists), 100.0).volumes
        self.assertEqual((first.members, second.members), (frozenset({0, 2}), None))

    def test_a_flat_volume_lights_nothing(self) -> None:
        self.assertEqual(placed.sector(sector([], [], [light((0, 0, 0), 0, (1, 1, 1))]), 100.0).volumes, [])

    def test_a_sector_without_parts_is_empty(self) -> None:
        self.assertEqual(placed.sector(pack([]), 100.0), placed.Sector([], []))
        with self.assertRaises(SourceError):
            placed.sector(pack([b""] * 4), 100.0)

    def test_broken_parts_are_refused(self) -> None:
        for data in (b"", struct.pack("<I", 9), struct.pack("<4I", 2, 12, 8, 4), struct.pack("<3I", 1, 12, 99)):
            with self.assertRaises(SourceError):
                placed.directory(data)
        for part in (b"", struct.pack("<2I", 27, 1) + bytes(27), struct.pack("<2I", 28, 2) + bytes(28)):
            with self.assertRaises(SourceError):
                placed.rows(part, 28)


class Shade(unittest.TestCase):
    def volume(self, **more: Any) -> placed.Volume:
        found = placed.volume(light((0, 0, 0), 100, (100, 50, 0), **more), None)
        assert found
        return found

    def test_a_ball_fades_and_turns_away(self) -> None:
        ball = self.volume(least=0.0)
        self.assertAlmostEqual(shade.reaches(ball, (0, -25, 0), (0, 127, 0)), 0.5)
        self.assertEqual(shade.reaches(ball, (0, -25, 0), (0, -127, 0)), 0.0)
        self.assertEqual(shade.reaches(ball, (0, -101, 0), (0, 127, 0)), 0.0)
        self.assertEqual(shade.reaches(ball, (70, 70, 70), (0, 127, 0)), 0.0)

    def test_a_cone_shines_along_its_x(self) -> None:
        cone = self.volume(shape=placed.CONE)
        self.assertAlmostEqual(shade.reaches(cone, (50, 0, 0), (0, 127, 0)), 1.0)
        self.assertAlmostEqual(shade.reaches(cone, (50, 25, 0), (0, 127, 0)), 0.5)
        self.assertEqual(shade.reaches(cone, (-50, 0, 0), (0, 127, 0)), 0.0)

    def test_a_block_shines_down(self) -> None:
        block = self.volume(shape=placed.BLOCK, least=0.0, falloff=0.5)
        self.assertAlmostEqual(shade.reaches(block, (10, 40, 0), (0, 127, 0)), 1.0)
        self.assertAlmostEqual(shade.reaches(block, (75, 0, 0), (0, 127, 0)), 0.5)
        self.assertEqual(shade.reaches(block, (0, 0, 0), (0, -127, 0)), 0.0)

    def test_a_volume_can_darken(self) -> None:
        dark = self.volume(darkens=1)
        self.assertEqual(shade.shade((200, 200, 200), (0, 0, 0), (0, 127, 0), [dark], None), (100, 150, 200))

    def test_a_colour_stays_in_its_span(self) -> None:
        self.assertEqual(shade.shade((-90, 3, 999), (0, 0, 0), (0, 127, 0), [], None), (5, 5, 255))


class Join(unittest.TestCase):
    def join(self, sectors: list[bytes], **more: bytes) -> tuple[bytes, dict[str, Any]]:
        return join.level_glb(files(sectors, **more).__getitem__, 3)

    def test_the_level_reads_as_a_light_scene(self) -> None:
        lamp = light((0, 0, 0), 1000, (100, 50, 0))
        glb, held = self.join([sector([packed(1, 2)], [free((0, 0, 0))], [lamp])])
        scene = from_glb(glb, files([]), [])
        self.assertEqual((held["pieces"], held["triangles"], held["volumes"], held["front"]), (2, 2, 1, 1.0))
        self.assertEqual(len(scene.instances), 2)
        self.assertEqual(list(scene.normals[:3]), [0, 1, 0])
        self.assertEqual(scene.instances[0].matrix[3::4], (0.0, 0.0, 0.0))
        for value, wanted in zip(scene.positions[:3], (100, 0, 200), strict=True):
            self.assertAlmostEqual(value, wanted * join.METRES, 5)
        a, b, c = (tuple(scene.positions[3 * scene.indices[n] + k] for k in range(3)) for n in range(3))
        self.assertGreater(join.across(a, b, c)[1], 0)  # the front of the floor looks up
        self.assertTrue(scene.materials[0].mirror)

    def test_two_pieces_of_one_object_keep_their_own_light(self) -> None:
        lamp = light((0, 0, 0), 50, (100.5, 50.5, 0))
        glb, _ = self.join([sector([packed(9, 9)], [free((0, 0, 0))], [lamp])])
        self.assertEqual(colours(glb, 0)[0], (10, 20, 30))
        self.assertEqual(colours(glb, 1)[0], (110, 70, 30))

    def test_a_node_names_its_piece_as_the_game_numbers_it(self) -> None:
        near = [packed(0, 0, flags=0x40), packed(1, 1)]
        loose = [free((0, 0, 0), actor=3), free((9, 0, 0), scale=(-1, 1, 1))]
        glb, _ = self.join([sector([], [], []), sector(near, loose, [])])
        named = [node["extras"] for node in opened(glb)[0]["nodes"] if "mesh" in node]
        self.assertEqual([(1, 1, 7, 0, True), (1, 2, 7, 2, True), (1, 3, 7, 0, False)],
                         [tuple(row[k] for k in ("sector", "prop", "object", "variant", "turned")) for row in named])
        self.assertEqual({3}, {row["corners"] for row in named})

    def test_a_volume_lights_only_its_members(self) -> None:
        lamp = light((0, 0, 0), 1000, (100, 50, 0), chosen=1)
        lists = pack([struct.pack(">Hh", 1, 2001)])
        glb, _ = self.join([sector([packed(0, 0)], [free((0, 0, 0))], [lamp], lists)])
        self.assertEqual(colours(glb, 0)[0], (10, 20, 30))
        self.assertGreater(colours(glb, 1)[0][0], 100)

    def test_a_level_without_volumes_has_its_sun(self) -> None:
        glb, held = self.join([sector([packed(0, 0)], [], [])])
        self.assertTrue(held["sun"])
        self.assertEqual(colours(glb)[0], (255, 255, 255))

    def test_a_kept_colour_takes_no_light(self) -> None:
        glb, _ = self.join([sector([], [free((0, 0, 0), actor=3)], [light((0, 0, 0), 1000, (100, 50, 0))])])
        self.assertEqual(colours(glb)[0], (200, 100, 50))

    def test_hidden_and_undrawn_pieces_stay_out(self) -> None:
        _, held = self.join([sector([packed(0, 0), packed(1, 1, flags=0x40)], [free((0, 0, 0), actor=1)], [])])
        self.assertEqual((held["pieces"], held["hidden"], held["undrawn"]), (1, 1, 1))
        with self.assertRaises(SourceError):
            self.join([sector([packed(1, 1, flags=0x40)], [], [])])

    def test_the_actor_picks_the_picture_and_holes_are_cut_out(self) -> None:
        glb, _ = self.join([sector([packed(0, 0)], [free((0, 0, 0), actor=2)], [])])
        wall, fence = opened(glb)[0]["materials"]
        self.assertEqual((wall["extras"]["image"], fence["extras"]["image"]), (PICTURE, FENCE))
        self.assertNotIn("alphaMode", wall)
        self.assertEqual(fence["alphaMode"], "MASK")

    def test_neighbours_that_miss_the_grid_meet_on_it(self) -> None:
        near = placed.free_piece(free((0, 0, 0))).matrix
        far = placed.free_piece(free((51.2, 0, 0), (0, 127, 0, 0))).matrix
        self.assertEqual(join.weld(near, (25.41, 7.0, 0.0))[0], join.weld(far, (25.78, 7.0, 0.0))[0])
        self.assertEqual(join.weld(near, (12.0, 0.0, 0.0))[0], 12.0)

    def test_a_piece_with_a_mirrored_scale_keeps_its_front(self) -> None:
        for scale in ((1.0, 1.0, 1.0), (-1.0, 1.0, 1.0), (2.0, 1.0, 0.5)):
            glb, _ = self.join([sector([], [free((0, 0, 0), scale=scale)], [])])
            scene = from_glb(glb, files([]), [])
            corners = [scene.positions[3 * scene.indices[n] : 3 * scene.indices[n] + 3] for n in range(3)]
            a, b, c = ((p[0], p[1], p[2]) for p in corners)
            front = join.across(a, b, c)
            self.assertGreater(sum(u * v for u, v in zip(front, scene.normals[:3], strict=True)), 0)
            self.assertEqual([round(v, 6) for v in scene.normals[:3]], [0, 1, 0])

    def test_a_level_inside_out_is_refused(self) -> None:
        turned = join.read_model(thing())
        part = turned.parts[0]
        self.assertEqual(join.agreement(turned)[0], join.agreement(turned)[1])
        back = join.Part(part.material, part.places, part.normals, part.coordinates, part.colours, part.baked, [(0, 2, 1)])
        self.assertEqual(join.agreement(join.Model([back], []))[0], 0.0)

    def test_the_corner_of_a_pillar_is_hard_and_a_gentle_bend_is_smooth(self) -> None:
        def bend(x: float, y: float) -> list[tuple[float, ...]]:
            # two walls that share the edge at 0, 0. The stored normal of the edge is that of the second one.
            places = [(-1.0, 0.0, 0.0), (0.0, 0.0, 0.0), (0.0, 0.0, 1.0), (x, y, 0.0)]
            part = join.Part(0, places, [(1.0, 0.0, 0.0)] * 4, [(0.0, 0.0)] * 4, [(255, 255, 255)] * 4,
                             [(0.0, 0.0, 0.0, 1.0)] * 4, [(0, 1, 2), (1, 3, 2)])
            made = join.creased(part)
            before, after = ([[each.places[n] for n in face] for face in each.faces] for each in (part, made))
            self.assertEqual(before, after)
            rows, _ = join.unit_normals(made, ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0)))
            return [tuple(round(v, 3) for v in rows[3 * made.faces[face][corner]:][:3]) for face, corner in ((0, 1), (1, 0))]

        self.assertEqual([(0.0, -1.0, 0.0), (1.0, 0.0, 0.0)], bend(0.0, 1.0))
        first, second = bend(0.9, 0.436)
        self.assertEqual(first, second)
        self.assertTrue(first[0] > 0 > first[1])

    def test_equal_packs_give_equal_bytes(self) -> None:
        level = [sector([packed(1, 2)], [free((0, 0, 0))], [light((0, 0, 0), 1000, (100, 50, 0))])]
        self.assertEqual(self.join(level), self.join(level))


if __name__ == "__main__":
    unittest.main()
