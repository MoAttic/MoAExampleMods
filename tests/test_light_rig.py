"""The light tool and the seeded handlers on levels and region infos built in code."""

import copy
import json
import struct
import tempfile
import unittest
from pathlib import Path
from typing import Any

from core import SourceError
from core.files import INDICES, Glb
from core.image import Source
from core.pack import Pack, read_overlays
from core.schema import check, check_pack_file, load
from games import turok1
from games.turok1 import lights, sky
from tests.test_turok1_level import texture
from tools import light_rig, sight

# A dry square at the origin and a wet one 100 metres east.
VERTICES = [(x + dx, 0.0, z) for dx in (0, 100) for x, z in ((0, 0), (10, 0), (10, 10), (0, 10))]
TRIANGLES = [(0, 1, 2), (0, 2, 3), (4, 5, 6), (4, 6, 7)]
LEVEL = {"surfaces": [{"solid": True}, {"solid": True, "water_y": 2.0}],
         "starts": [{"position": [2, 0, 1]}, {"position": [8, 0, 1]}], "pickups": [{"position": [50, 0, 5]}]}


def collision(wet: int = 1) -> bytes:
    body = struct.pack("<4sIII", b"MTLM", 1, len(VERTICES), len(TRIANGLES))
    body += b"".join(struct.pack("<3f", *v) for v in VERTICES) + b"".join(struct.pack("<3I", *t) for t in TRIANGLES)
    return body + struct.pack("<4H", 0, 0, wet, wet)


def wall(x: float) -> bytes:
    """A drawn wall across the dry square at `x`, placed by the matrix of its node."""
    glb = Glb()
    corners = [0.0, 0.0, -5.0, 0.0, 9.0, -5.0, 0.0, 0.0, 25.0]
    position = glb.add(corners, "VEC3")
    indices = glb.add([0, 1, 2], "SCALAR", "u32", INDICES)
    matrix = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1]
    return glb.finish(meshes=[{"primitives": [{"attributes": {"POSITION": position}, "indices": indices}]}],
                      nodes=[{"mesh": 0, "matrix": matrix}, {"children": [0]}])


def seed(name: str, number: int, *move: float) -> dict[str, Any]:
    return {"list": name, "number": number, "move": list(move)}


def mood() -> dict[str, Any]:
    fog = {"color": [0, 0, 0], "near": 1, "far": 2}
    sun = {"color": [1, 1, 1], "intensity": 1, "direction": [0, -2, 0]}
    light = {"color": [1, 0, 0], "intensity": 1, "range": 5}
    return {"authentic": {"ambient": [0, 0, 0], "lights": []},
            "atmosphere": {"fog": fog, "underwater": fog, "sampling": "three-point",
                           "sky": {"top": [0, 0, 0], "horizon": [0, 0, 0]}},
            "dynamic": {"ambient": [0.1, 0.1, 0.1], "sun": sun, "fill": sun,
                        "lamps": {**light, "shadow": True, "at": [seed("starts", 0, 0, 3, 1)]},
                        "water": {**light, "height": 1}}}


def spec(*positions: dict[str, Any]) -> dict[str, Any]:
    look = seed("starts", 0, 0, 1, 5)
    return {"keys": [{"seconds": 4 * n, "position": at, "target": look} for n, at in enumerate(positions)]}


class Rig(unittest.TestCase):
    def test_propose_places_a_sun_lamps_and_water_light(self) -> None:
        rigs, air = light_rig.propose(LEVEL, collision(), mood())
        check_pack_file("levels/p/l/lights.json", json.dumps(rigs).encode())
        check_pack_file("levels/p/l/atmosphere.json", json.dumps(air).encode())
        sun, fill, lamp, water = rigs["dynamic"]["lights"]
        self.assertEqual(([0, -1, 0], True, False), (sun["direction"], sun["shadow"], fill["shadow"]))
        self.assertEqual([2, 3, 2], lamp["position"])
        self.assertEqual(3, water["position"][1])
        self.assertTrue(100 < water["position"][0] < 110)

    def test_refusals(self) -> None:
        no_water = mood()
        del no_water["atmosphere"]["underwater"]
        light_rig.propose(LEVEL, collision(0), no_water)
        no_sun, short, no_floor, no_row = mood(), mood(), mood(), mood()
        no_sun["dynamic"]["sun"] = {**no_sun["dynamic"]["sun"], "direction": [0, 0, 0]}
        del short["dynamic"]["fill"]
        no_floor["dynamic"]["lamps"]["at"] = [seed("pickups", 0, 0, 3, 0)]
        no_row["dynamic"]["lamps"]["at"] = [seed("pickups", 1, 0, 3, 0)]
        for bad in (no_water, no_sun, short, no_floor, no_row):
            with self.assertRaises(SourceError):
                light_rig.propose(LEVEL, collision(), bad)
        for data in (b"MTLM", collision()[:-4]):
            with self.assertRaises(SourceError):
                light_rig.read_collision(data)

    def test_a_tour_flies_between_the_places_of_its_seeds(self) -> None:
        document = light_rig.tour(LEVEL, collision(), wall(40),
                                  spec(seed("starts", 0, 0, 3, 0), seed("starts", 1, 0, 3, 0)))
        check_pack_file("levels/p/l/camera_tour.json", json.dumps(document).encode())
        self.assertEqual([[2, 3, 1], [8, 3, 1]], [k["position"] for k in document["keys"]])
        self.assertEqual([2, 1, 6], document["keys"][0]["target"])

    def test_a_tour_through_the_level_is_refused(self) -> None:
        low, high = seed("starts", 0, 0, 3, 0), seed("starts", 1, 0, 3, 0)
        under = seed("starts", 1, 0, -3, 0)  # the leg to it crosses the collision floor
        for geometry, keys in ((wall(5), spec(low, high)), (wall(40), spec(low, under))):
            with self.assertRaises(SourceError):
                light_rig.tour(LEVEL, collision(), geometry, keys)
        behind = spec(low, low)
        behind["keys"][0]["target"] = behind["keys"][1]["target"] = seed("starts", 1, 0, 1, 5)
        with self.assertRaises(SourceError):  # the leg is free and the view goes through the drawn wall
            light_rig.tour(LEVEL, collision(), wall(5), behind)
        late = spec(low, high)
        late["keys"][1]["seconds"] = 0
        with self.assertRaises(SourceError):
            light_rig.tour(LEVEL, collision(), wall(40), late)

    def test_a_cut_starts_a_new_shot_that_no_leg_leads_to(self) -> None:
        low, high = seed("starts", 0, 0, 3, 0), seed("starts", 1, 0, 3, 0)
        under = seed("starts", 0, 0, -3, 0)
        two = spec(low, high, under, seed("starts", 1, 0, -3, 0))
        for n, seconds in enumerate((0, 4, 4, 8)):
            two["keys"][n]["seconds"] = seconds
        two["keys"][2]["cut"] = True
        two["keys"][2]["target"] = two["keys"][3]["target"] = seed("starts", 0, 0, -1, 5)  # under the floor, as the eye
        document = light_rig.tour(LEVEL, collision(), wall(40), two)
        check_pack_file("levels/p/l/camera_tour.json", json.dumps(document).encode())
        self.assertEqual([False, False, True, False], ["cut" in k for k in document["keys"]])

    def test_the_refusals_of_a_cut(self) -> None:
        low, high = seed("starts", 0, 0, 3, 0), seed("starts", 1, 0, 3, 0)

        def cut_tour(seconds: tuple[int, ...], cut: int, *positions: dict[str, Any]) -> dict[str, Any]:
            out = spec(*positions)
            for row, second in zip(out["keys"], seconds, strict=True):
                row["seconds"] = second
            out["keys"][cut]["cut"] = True
            return out

        under = seed("starts", 1, 0, -3, 0)
        cases = {
            "without a cut": cut_tour((0, 4), 0, low, high),
            "must keep the second": cut_tour((0, 4, 5, 8), 2, low, high, low, high),
            "has one key": cut_tour((0, 4, 4), 2, low, high, low),
            "crosses the level": cut_tour((0, 4, 4, 8), 2, low, high, low, under),
        }
        for message, bad in cases.items():
            with self.subTest(message), self.assertRaisesRegex(SourceError, message):
                light_rig.tour(LEVEL, collision(), wall(40), bad)

    def test_a_seed_may_name_a_point_of_the_nav_graph(self) -> None:
        level = {**LEVEL, "nav": {"points": [[1.0, 2.0, 3.0]]}}
        self.assertEqual((1.5, 2.0, 3.0), light_rig.place(level, seed("nav", 0, 0.5, 0, 0)))
        with self.assertRaises(SourceError):
            light_rig.place(level, seed("nav", 1, 0, 0, 0))

    def test_a_node_without_a_matrix_is_refused(self) -> None:
        glb = Glb()
        glb.add([0.0, 0.0, 0.0], "VEC3")
        with self.assertRaises(SourceError):
            sight.drawn(glb.finish(meshes=[], nodes=[{"translation": [1, 0, 0]}]))

    def test_the_command_writes_both_files(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            at = Path(folder)
            (at / "level.json").write_text(json.dumps(LEVEL))
            (at / "collision.bin").write_bytes(collision())
            (at / "mood.json").write_text(json.dumps(mood()))
            light_rig.main([str(at / "level.json"), str(at / "collision.bin"), str(at / "mood.json"), folder])
            self.assertEqual("motech.lights/1", json.loads((at / "lights.json").read_bytes())["schema"])
            self.assertEqual("motech.atmosphere/1", json.loads((at / "atmosphere.json").read_bytes())["schema"])

    def test_the_overlays_of_the_arenas_have_the_form_of_the_tool(self) -> None:
        seen = 0
        for pack in ("turok1", "turok3"):
            for entry, data in read_overlays(Path(__file__).resolve().parent.parent / "overlays" / pack):
                if entry["kind"] == "seeded" and entry["to"].endswith("lights.json"):
                    check(copy.deepcopy(json.loads(data))["dynamic"], light_rig.DYNAMIC, entry["file"])
                    seen += 1
                if entry["to"].endswith("camera_tour.json"):
                    check(json.loads(data), light_rig.TOUR, entry["file"])
                    seen += 1
        self.assertEqual(6, seen)


class Authentic(unittest.TestCase):
    INFO = struct.pack(">4s4sII4f", b"\x4f\x5a\x7f\xff", b"\x00\x2a\xbe\x7f", 1000, 991, 1024, 47.5, 1024, 47.5) + bytes(40)

    def test_values_come_from_the_region_info_and_header(self) -> None:
        rig, air = lights.authentic(self.INFO, bytes(13) + b"\x38\x38\x38" + bytes(8))
        self.assertEqual([0.2196] * 3, rig["ambient"])
        self.assertLess(rig["lights"][0]["direction"][1], 0)
        self.assertEqual([0.2824, 0.3451, 0.4706], air["fog"]["color"])
        self.assertEqual(air["fog"]["color"], air["sky"]["horizon"])
        self.assertEqual([0.0, 0.1569, 0.7216], air["underwater"]["color"])
        self.assertEqual(20.48, air["fog"]["far"])
        self.assertAlmostEqual(15.574, air["fog"]["near"])  # 1000 is held at 995
        self.assertAlmostEqual(13.07, air["underwater"]["near"])
        with self.assertRaises(SourceError):
            lights.fog(self.INFO[:16] + bytes(56), False)

    def test_the_region_turns_the_clouds_on_and_the_archive_holds_their_texture(self) -> None:
        self.assertFalse(sky.clouds(self.INFO))
        self.assertTrue(sky.clouds(self.INFO[:52] + b"\x40\x10\x00\x01" + bytes(16)))
        source = Source(b"", {"kind": "n64-z64", "size": 0, "sha256": "0" * 64, "serial": "NTST", "revision": 0})
        pack = Pack("turok1", source, "turok1", "1")
        for arena in ("l01", "l01-pools"):  # both share the texture
            sky.add(pack, f"levels/turok1/{arena}", texture(4, 1), 20.48, {"index": 4}, [{"index": 4}])
        self.assertIn("levels/turok1/l01-pools/sky.json", pack.files)
        self.assertIn("textures/turok1/sky_0004.png", pack.files)
        document = json.loads(pack.files["levels/turok1/l01/sky.json"])
        check(document, load("sky"))
        self.assertEqual([0.2304, 0.4608], document["drift"])
        self.assertEqual(20.48, document["reach"])
        self.assertEqual([(6.8403, 13.6533), (4.1779, 27.3067)], [(v["height"], v["tile"]) for v in document["layers"]])

    def test_the_dispatcher_refuses_an_unknown_target(self) -> None:
        with self.assertRaises(SourceError):
            turok1.HANDLERS["seeded"](None,{"file": "x.json", "to": "levels/turok1/l01/other.json"}, b"")  # type: ignore[arg-type]
