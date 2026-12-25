"""Authored clips over a figure built in code, and the overlays of this repository."""

import json
import math
import struct
import unittest
from pathlib import Path
from typing import Any

from core import SourceError, clip_patch
from core.pack import Pack, read_overlays
from core.schema import check
from core.skin import world
from tests import figures

NAMES = ["pelvis", "thigh_l", "foot_l"]
PARENTS = [-1, 0, 1]
STILL = (0.0, 0.0, 0.0, 1.0)
REST = [((0.0, 1.0, 0.0), STILL), ((0.0, 0.0, 0.0), STILL), ((0.0, -1.0, 0.0), STILL)]
ENTRY = {"file": "anims/a.json", "to": "data/fixture/a/clips.bin", "base": {"path": "data/fixture/a/clips.bin"}}


def clip(**changed: Any) -> dict[str, Any]:
    return {"name": "crouch", "over": "idle_breath", "frames": 3, "plant": [], "joints": {"thigh_l": [[0, -90, 0, 0]]},
            **changed}


def pack() -> Pack:
    out = Pack("fixture", figures.cartridge(0x100, 0x2000, b"x"), "fixture", "1")
    data = struct.pack("<4sIII", b"MTCL", 1, 3, 1) + b"".join(struct.pack("<7f", *p, *r) for p, r in REST)
    listing = {"schema": "motech.clips/1", "tracks": "data/fixture/a/clips.bin", "joints": 3, "clips": [
        {"name": "idle_breath", "source_clip": 0, "frames": 1, "rate": 30, "loop": True, "offset": 16}]}
    rig = {"joints": [{"name": n, "parent": p} for n, p in zip(NAMES, PARENTS, strict=True)]}
    for name, content in (("clips.bin", data), ("clips.json", json.dumps(listing).encode()),
                          ("rig.json", json.dumps(rig).encode())):
        out.files[f"data/fixture/a/{name}"] = content
        out.sources[f"data/fixture/a/{name}"] = []
    return out


class Patch(unittest.TestCase):
    def test_a_turn_bends_the_limb_about_the_axis_of_the_model(self) -> None:
        pose = clip_patch.patched(PARENTS, NAMES, [REST], clip())[0]
        foot = world(PARENTS, pose)[2][0]
        for got, want in zip(foot, (0, 1, 1), strict=True):  # minus 90 about x swings a leg forward
            self.assertAlmostEqual(want, got)

    def test_a_planted_foot_keeps_its_height(self) -> None:
        pose = clip_patch.patched(PARENTS, NAMES, [REST], clip(plant=["foot_l"]))[0]
        self.assertAlmostEqual(0, world(PARENTS, pose)[2][0][1])
        self.assertAlmostEqual(0, pose[0][0][1])

    def test_keys_are_linear_and_hold_at_the_ends(self) -> None:
        keys = [[1, 0, 0, 0], [3, 10, 0, 0]]
        self.assertEqual([0, 5, 10, 10], [clip_patch.angles(keys, f)[0] for f in (0, 2, 3, 9)])
        self.assertAlmostEqual(math.sin(math.radians(45)), clip_patch.turn([90, 0, 0])[0])

    def test_apply_appends_the_clip_and_keeps_the_others(self) -> None:
        made = pack()
        old = made.files["data/fixture/a/clips.bin"]
        clip_patch.apply(made, ENTRY, json.dumps({"clips": [clip()]}).encode())
        data = made.files["data/fixture/a/clips.bin"]
        listing = json.loads(made.files["data/fixture/a/clips.json"])
        self.assertEqual(old[16:], data[16 : len(old)])
        self.assertEqual(2, struct.unpack_from("<I", data, 12)[0])
        self.assertEqual((len(old), False), (listing["clips"][1]["offset"], listing["clips"][1]["name"] != "crouch"))
        self.assertEqual(len(old) + 3 * 3 * 28, len(data))
        self.assertEqual([{"overlay": "overlays/fixture/anims/a.json"}], made.sources["data/fixture/a/clips.bin"])

    def test_refusals(self) -> None:
        for bad in (clip(name="idle_breath"), clip(over="run"), clip(joints={"tail": [[0, 1, 1, 1]]}),
                    clip(joints={"thigh_l": [[3, 1, 1, 1]]}), clip(name="dance")):
            with self.assertRaises(SourceError):
                clip_patch.apply(pack(), ENTRY, json.dumps({"clips": [bad]}).encode())
        with self.assertRaises(SourceError):
            clip_patch.apply(pack(), {**ENTRY, "base": {"path": "source"}}, json.dumps({"clips": [clip()]}).encode())


class Overlays(unittest.TestCase):
    def test_every_listed_overlay_is_unchanged_and_well_formed(self) -> None:
        for pack_id in ("turok1", "turok2", "turok3"):
            for entry, data in read_overlays(Path(__file__).resolve().parent.parent / "overlays" / pack_id):
                if entry["kind"] == "clip-patch":
                    check(json.loads(data), clip_patch.SCHEMA, entry["file"])
