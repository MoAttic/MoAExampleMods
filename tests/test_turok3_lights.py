"""The light handler of the third game on records built in code."""

import json
import struct
import unittest
from pathlib import Path

from core import SourceError
from games import turok3
from games.turok3 import lights

REGION = struct.pack(">4s4sII4f", b"\x80\x40\xc0\xff", b"\x10\x20\x30\x7f", 999, 990, 4000, 60, 2000, 40) + bytes(104)
# The ambient twice, the light twice and the direction towards it, each in four bytes.
BLOCK = b"\x40\x40\x40\x00" * 2 + b"\xff\xff\xff\x00" * 2 + struct.pack(">3bx4x", -10, 20, -30)


class LiveRig(unittest.TestCase):
    def test_the_live_rig_lights_a_floor_without_the_bake(self) -> None:
        """The game reads lights.json alone, so a rig that waits for its bake leaves the arena dark."""
        path = Path(__file__).parents[1] / "overlays/turok3/lights/c2.json"
        rig = json.loads(path.read_bytes())["dynamic"]
        sun = rig["sun"]
        x, y, z = sun["direction"]
        facing = -y / (x * x + y * y + z * z) ** 0.5
        floor = [a + facing * sun["intensity"] * c for a, c in zip(rig["ambient"], sun["color"], strict=True)]
        self.assertGreater(min(floor), 0.5)


class Authentic(unittest.TestCase):
    def test_values_come_from_the_region_record_and_light_block(self) -> None:
        rig, air = lights.authentic(REGION, BLOCK)
        self.assertEqual([0.251] * 3, rig["ambient"])
        self.assertEqual([1.0] * 3, rig["lights"][0]["color"])
        x, y, z = rig["lights"][0]["direction"]
        self.assertTrue(x > 0 > y and z < 0, "the light travels away from where it stands, with z turned over")
        self.assertEqual([0.502, 0.251, 0.7529], air["fog"]["color"])
        self.assertEqual(air["fog"]["color"], air["sky"]["top"])
        self.assertEqual(80.0, air["fog"]["far"])
        self.assertAlmostEqual(35.635, air["fog"]["near"], 3)  # 999 is held at 995
        self.assertNotIn("underwater", air)
        self.assertEqual([0.0627, 0.1255, 0.1882], lights.fog(REGION, True)["color"])
        self.assertEqual(40.0, lights.fog(REGION, True)["far"])

    def test_refusals(self) -> None:
        with self.assertRaises(SourceError):
            lights.authentic(REGION, BLOCK[:16] + bytes(8))
        with self.assertRaises(SourceError):
            lights.fog(REGION[:16] + bytes(120), False)
        for spec in (b'{"archive": 18, "region": 0}', b'{"archive": 20, "region": 0, "dynamic": {}, "bake": {}}'):
            with self.assertRaises(SourceError):
                lights.lights(None, {"file": "x.json"}, spec)  # type: ignore[arg-type]
        with self.assertRaises(SourceError):
            turok3.SEEDED(None, {"file": "x.json", "to": "levels/turok3/c2/other.json"}, b"")  # type: ignore[arg-type]
