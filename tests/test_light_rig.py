"""The light tool and the seeded handlers on levels and region infos built in code."""

import json
import struct
import tempfile
import unittest
from pathlib import Path
from typing import Any

from core import SourceError
from core.schema import check_pack_file
from games import turok1
from games.turok1 import lights
from tools import light_rig

# Two separate squares: a dry one at the origin and a wet one 100 metres east.
VERTICES = [(x + dx, 0.0, z) for dx in (0, 100) for x, z in ((0, 0), (10, 0), (10, 10), (0, 10))]
TRIANGLES = [(0, 1, 2), (0, 2, 3), (4, 5, 6), (4, 6, 7)]
LEVEL = {"surfaces": [{"solid": True}, {"solid": True, "water_y": 2.0}], "starts": [{"source": 7, "position": [1, 0, 1]}]}


def collision(wet: int = 1) -> bytes:
    body = struct.pack("<4sIII", b"MTLM", 1, len(VERTICES), len(TRIANGLES))
    body += b"".join(struct.pack("<3f", *v) for v in VERTICES) + b"".join(struct.pack("<3I", *t) for t in TRIANGLES)
    return body + struct.pack("<4H", 0, 0, wet, wet)


def mood(focus: Any = "all") -> dict[str, Any]:
    fog = {"color": [0, 0, 0], "near": 1, "far": 2}
    sun = {"color": [1, 1, 1], "intensity": 1, "direction": [0, -2, 0]}
    light = {"color": [1, 0, 0], "intensity": 1, "range": 5}
    return {"focus": focus, "authentic": {"ambient": [0, 0, 0], "lights": []},
            "atmosphere": {"fog": fog, "underwater": fog, "sampling": "three-point",
                           "sky": {"top": [0, 0, 0], "horizon": [0, 0, 0]}},
            "dynamic": {"ambient": [0.1, 0.1, 0.1], "sun": sun, "fill": sun,
                        "lamps": {**light, "count": 4, "radius": 1, "height": 3},
                        "water": {**light, "height": 1}}}


class Rig(unittest.TestCase):
    def test_propose_places_a_sun_lamps_and_water_light(self) -> None:
        rigs, air = light_rig.propose(LEVEL, collision(), mood(7))
        check_pack_file("levels/p/l/lights.json", json.dumps(rigs).encode())
        check_pack_file("levels/p/l/atmosphere.json", json.dumps(air).encode())
        sun, fill, *lamps, water = rigs["dynamic"]["lights"]
        self.assertEqual(([0, -1, 0], True, False), (sun["direction"], sun["shadow"], fill["shadow"]))
        self.assertEqual(4, len(lamps))
        for lamp in lamps:  # around the square of start 7 only
            self.assertLess(abs(lamp["position"][0] - 5), 8)
        self.assertEqual([105, 3, 5], water["position"])

    def test_focus_choices(self) -> None:
        mesh = light_rig.read_collision(collision())
        self.assertEqual(55, light_rig.focus(LEVEL, mesh, "all").centre[0])
        self.assertEqual(105, light_rig.focus(LEVEL, mesh, "water").centre[0])
        self.assertEqual(5, light_rig.focus(LEVEL, mesh, 7).centre[0])
        for choice in (8, "nothing"):
            with self.assertRaises(SourceError):
                light_rig.focus(LEVEL, mesh, choice)

    def test_refusals(self) -> None:
        no_water = mood()
        del no_water["atmosphere"]["underwater"]
        light_rig.propose(LEVEL, collision(0), no_water)
        no_sun = mood()
        no_sun["dynamic"]["sun"] = {**no_sun["dynamic"]["sun"], "direction": [0, 0, 0]}
        short = mood()
        del short["dynamic"]["fill"]
        for bad in (no_water, no_sun, short):
            with self.assertRaises(SourceError):
                light_rig.propose(LEVEL, collision(), bad)
        for data in (b"MTLM", collision()[:-4]):
            with self.assertRaises(SourceError):
                light_rig.read_collision(data)

    def test_tour_circles_the_focus_and_goes_forward(self) -> None:
        key = {"seconds": 0, "angle": 90, "radius": 1, "height": 3, "aim": 0, "look": 1}
        spec = {"focus": 7, "keys": [key, {**key, "seconds": 4}]}
        document = light_rig.tour(LEVEL, collision(), spec)
        check_pack_file("levels/p/l/camera_tour.json", json.dumps(document).encode())
        self.assertEqual([5, 1, 5], document["keys"][0]["target"])
        self.assertAlmostEqual(5 + 50**0.5, document["keys"][0]["position"][0], places=3)
        with self.assertRaises(SourceError):
            light_rig.tour(LEVEL, collision(), {"focus": 7, "keys": [key, key]})

    def test_the_command_writes_both_files(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            at = Path(folder)
            (at / "level.json").write_text(json.dumps(LEVEL))
            (at / "collision.bin").write_bytes(collision())
            (at / "mood.json").write_text(json.dumps(mood()))
            light_rig.main([str(at / "level.json"), str(at / "collision.bin"), str(at / "mood.json"), folder])
            self.assertEqual("motech.lights/1", json.loads((at / "lights.json").read_bytes())["schema"])
            self.assertEqual("motech.atmosphere/1", json.loads((at / "atmosphere.json").read_bytes())["schema"])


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

    def test_the_dispatcher_refuses_an_unknown_target(self) -> None:
        with self.assertRaises(SourceError):
            turok1.seeded(None, {"file": "x.json", "to": "levels/turok1/l01/other.json"}, b"")  # type: ignore[arg-type]
