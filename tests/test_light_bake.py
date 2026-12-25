"""The light scene, its rays and its bake on a small room built in code."""

import json
import unittest
from typing import Any, ClassVar

from core import SourceError
from core.files import INDICES, Glb, json_bytes, png, read_png
from core.light_scene import MOVING, Lamp, decode, encode, from_glb, lamps_json, materials_json
from core.pack import Pack
from core.raybake import Settings, bake, charts, expose, hemisphere
from core.rays import Alpha, Tracer, faces
from tests.made import source
from tools import light_bake

IMAGE = "textures/test/grate.png"
BASE = "levels/test/room"
LAMP = Lamp((5.0, 4.0, 5.0), (1.0, 1.0, 1.0), 10.0, 0.2, 40.0)
GREY = {"name": "grey",
        "pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.5, 0.5, 1], "metallicFactor": 0, "roughnessFactor": 1}}
GRATE = {"name": "grate", "pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 1}, "alphaMode": "MASK",
         "alphaCutoff": 0.5, "extras": {"image": IMAGE, "frames": [IMAGE], "mirror_s": False}}
SOLID, OPEN = b"\xff\xff\xff\xff", b"\0\0\0\0"
SAME = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]


def grate() -> bytes:
    """An image whose left half is solid and whose right half is a hole."""
    return png(2, 1, SOLID + OPEN)


def room(material: int = 0, name: str | None = None) -> bytes:
    """A floor of 10 by 10 metres and, 2 metres above its west half, a slab that faces down and up."""
    glb = Glb()

    def square(x0: float, x1: float, y: float, up: bool, look: int) -> dict[str, Any]:
        corners = [(x0, y, 0.0), (x0, y, 10.0), (x1, y, 10.0), (x1, y, 0.0)]
        faces_of = [0, 1, 2, 0, 2, 3] if up else [0, 2, 1, 0, 3, 2]
        return {"attributes": {"POSITION": glb.add([v for c in corners for v in c], "VEC3"),
                               "NORMAL": glb.add([0.0, 1.0 if up else -1.0, 0.0] * 4, "VEC3"),
                               "TEXCOORD_0": glb.add([0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0, 0.0], "VEC2")},
                "indices": glb.add(faces_of, "SCALAR", "u32", INDICES), "material": look}

    meshes = [{"primitives": [square(0, 10, 0, True, 0)]},
              {"primitives": [square(0, 4, 2, True, material), square(0, 4, 2, False, material)]}]
    slab: dict[str, Any] = {"mesh": 1, "matrix": SAME}
    if name:
        slab["name"] = name
    return glb.finish(meshes=meshes, materials=[GREY, GRATE], nodes=[{"mesh": 0, "matrix": SAME}, slab, {"children": [0, 1]}])


def files_of(glb: bytes) -> tuple[bytes, dict[str, Any]]:
    scene = from_glb(glb, {IMAGE: grate()}, [LAMP])
    return encode(scene), json.loads(json_bytes({"materials": materials_json(scene), "lamps": lamps_json(scene)}))


def grey(_: Any) -> tuple[float, float, float]:
    return 0.4, 0.4, 0.4


SETTINGS = Settings(2.0, 16, 1, (0.01, 0.01, 0.01), 3.0)


class Files(unittest.TestCase):
    def test_an_image_reads_back(self) -> None:
        self.assertEqual((2, 1, SOLID + OPEN), read_png(grate()))
        for broken in (b"", grate()[:40], b"\x89PNG\r\n\x1a\n" + bytes(30)):
            with self.assertRaises(SourceError):
                read_png(broken)

    def test_a_scene_reads_back_and_keeps_its_instances(self) -> None:
        data, document = files_of(room(1, "lift1"))
        scene = decode(data, document)
        self.assertEqual(data, encode(scene))
        self.assertEqual([2, 4], [m.triangles for m in scene.meshes])
        self.assertEqual([0, MOVING], [i.flags for i in scene.instances])
        self.assertEqual((0.25, 0.25, 0.25), scene.materials[0].albedo)  # half of the brightness is a quarter of the light
        self.assertEqual((1.0, 1.0, 1.0), scene.materials[1].albedo)  # the hole does not count
        self.assertEqual([False, True], [m.cutout for m in scene.materials])

    def test_a_damaged_scene_is_refused(self) -> None:
        data, document = files_of(room())
        faces_at = 32 + 32 * 12
        broken = [data[:20], data[:-4], b"XXXX" + data[4:], data[:faces_at] + b"\xff\0\0\0" + data[faces_at + 4 :],
                  data[:-4] + b"\x02\0\0\0", data[:-8] + b"\x09\0\0\0" + data[-4:]]
        for part in broken:
            with self.assertRaises(SourceError):
                decode(part, document)
        with self.assertRaises(SourceError):
            decode(data, {**document, "materials": document["materials"][:1]})


class Rays(unittest.TestCase):
    def tracer(self, material: int = 0, name: str | None = None) -> Tracer:
        scene = decode(*files_of(room(material, name)))
        return Tracer(faces(scene), [None, Alpha(2, 1, b"\1\0")], [m.mirror for m in scene.materials])

    def test_the_nearest_surface_stops_a_ray(self) -> None:
        tracer = self.tracer()
        hit = tracer.hit((2.0, 5.0, 5.0), (0.0, -1.0, 0.0))
        assert hit is not None
        self.assertAlmostEqual(3.0, hit[0], 6)
        beside = tracer.hit((8.0, 5.0, 5.0), (0.0, -1.0, 0.0))
        assert beside is not None
        self.assertAlmostEqual(5.0, beside[0], 6)
        self.assertIsNone(tracer.hit((2.0, 5.0, 5.0), (0.0, -1.0, 0.0), 2.9, True))
        self.assertIsNone(tracer.hit((2.0, 5.0, 5.0), (0.0, 1.0, 0.0)))

    def test_a_hole_and_a_moving_part_let_light_pass(self) -> None:
        grated = self.tracer(1)
        solid, hole = (grated.hit((x, 5.0, 5.0), (0.0, -1.0, 0.0)) for x in (1.0, 3.0))
        assert solid is not None and hole is not None
        self.assertAlmostEqual(3.0, solid[0], 6)
        self.assertAlmostEqual(5.0, hole[0], 6)
        moved = self.tracer(0, "lift1").hit((2.0, 5.0, 5.0), (0.0, -1.0, 0.0))
        assert moved is not None
        self.assertAlmostEqual(5.0, moved[0], 6)

    def test_every_gathered_ray_leaves_the_surface(self) -> None:
        rays = hemisphere(64)
        self.assertEqual(64, len(set(rays)))
        self.assertTrue(all(z > 0 and abs(x * x + y * y + z * z - 1) < 1e-9 for x, y, z in rays))


class Bake(unittest.TestCase):
    def test_flat_neighbours_share_a_chart_and_no_chart_overlaps(self) -> None:
        placed, height = charts(faces(decode(*files_of(room()))), 2.0)
        self.assertEqual([[0, 1], [2, 3], [4, 5]], [chart.members for chart in placed])
        taken = set()
        for chart in placed:
            for y in range(chart.size[1]):
                for x in range(chart.size[0]):
                    place = chart.corner[0] + x, chart.corner[1] + y
                    self.assertNotIn(place, taken)
                    self.assertLess(place[1], height)
                    taken.add(place)

    def test_the_slab_casts_a_shadow_and_the_mood_is_kept(self) -> None:
        data, document = files_of(room())
        baked = bake(data, document, {IMAGE: grate()}, SETTINGS, grey)
        self.assertEqual(baked, bake(data, document, {IMAGE: grate()}, SETTINGS, grey))
        width, height, rgba = read_png(baked.image)
        self.assertEqual((baked.width, baked.height), (width, height))
        self.assertAlmostEqual(0.4, baked.mean, 6)
        floor = charts(faces(decode(data, document)), 2.0)[0][0]

        def bright(x: float, z: float) -> int:
            u = [x * a + z * b for a, b in ((floor.axes[0][0], floor.axes[0][2]), (floor.axes[1][0], floor.axes[1][2]))]
            at = [round((v - low) * scale) for v, low, scale in zip(u, floor.low, floor.scale, strict=True)]
            return rgba[4 * ((floor.corner[1] + at[1]) * width + floor.corner[0] + at[0])]

        self.assertGreater(bright(5.5, 5), 3 * bright(0.5, 5))
        self.assertGreater(bright(0.5, 5), 0)  # light that the slab and the floor give back
        self.assertLess(max(rgba[0::4]), 255)

    def test_exposure_meets_the_target_and_refuses_the_impossible(self) -> None:
        lights = [[0.1, 0.1, 0.1], [0.4, 0.4, 0.4]]
        exposure = expose(lights, [1.0, 3.0], 0.5)
        shown = [(exposure * v[0] / (1 + exposure * v[0])) ** 0.5 for v in lights]
        self.assertAlmostEqual(0.5, (shown[0] + 3 * shown[1]) / 4, 5)
        for lit, target in (([[0.0, 0.0, 0.0]], 0.5), (lights[:1], 1.0), (lights[:1], 0.0)):
            with self.assertRaises(SourceError):
                expose(lit, [1.0], target)


class Handler(unittest.TestCase):
    SPEC: ClassVar[dict[str, Any]] = {"lamps": {"color": [1, 1, 1], "intensities": [10], "radius": 0.2, "range": 40},
                            "ambient": [0.01, 0.01, 0.01], "reach": 3, "texels_per_metre": 1, "rays": 8, "bounces": 1}

    def rigs(self, shadow: bool = True) -> dict[str, Any]:
        point = {"type": "point", "color": [1, 1, 1], "intensity": 1, "range": 5, "shadow": shadow, "position": [5, 4, 5]}
        down = {"type": "directional", "color": [1, 1, 1], "intensity": 1, "shadow": False, "direction": [0, -1, 0]}
        return {"authentic": {"ambient": [0.2, 0.2, 0.2], "lights": [down]},
                "dynamic": {"ambient": [0, 0, 0], "lights": [point]}}

    def pack(self) -> Pack:
        pack = Pack("test", source(), "test", "1")
        pack.add(f"{BASE}/level.glb", room(1), [{"made": "test"}])
        pack.add(IMAGE, grate(), [{"made": "test"}])
        return pack

    def test_the_pack_gets_the_scene_and_the_light(self) -> None:
        pack = self.pack()
        light_bake.add(pack, BASE, self.SPEC, self.rigs(), [{"made": "test"}])
        document = json.loads(pack.files[f"{BASE}/light_scene.json"])
        scene = decode(pack.files[document["geometry"]], document)
        self.assertEqual([(5.0, 4.0, 5.0)], [lamp.position for lamp in scene.lamps])
        self.assertIn(document["lightmap"]["image"], pack.files)
        corners = pack.files[document["lightmap"]["corners"]]
        self.assertEqual((b"MTLU", 12 + 8 * 3 * 6), (corners[:4], len(corners)))
        self.assertTrue(0.2 < document["lightmap"]["brightness"] < 1)

    def test_refusals(self) -> None:
        for spec, rigs in ((self.SPEC, self.rigs(False)), ({**self.SPEC, "rays": 0}, self.rigs()),
                           ({**self.SPEC, "reach": 0}, self.rigs())):
            with self.assertRaises(SourceError):
                light_bake.add(self.pack(), BASE, spec, rigs, [{"made": "test"}])
