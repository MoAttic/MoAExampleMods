"""The light profiles of levels and the maths of their look, on profiles and lights built in code."""

import copy
import json
import math
import tempfile
import unittest
from collections.abc import Callable
from pathlib import Path
from typing import Any

from core import SourceError
from core import light_look as look
from tools import light_profile

HOME, SILO = "ragewars:0000", "turok3:c2"
SUN = {"name": "key", "color": [1.0, 0.5, 0.25], "intensity": 2.0, "direction": [0.6, -0.8, 0.0], "angle": 0.5}
LEVEL = {"starts": [], "pickups": [], "instances": [], "nav": {"points": [[1.0, 2.0, 3.0], [10.0, 0.0, 0.0]]}}
Change = Callable[[dict[str, Any]], Any]


def lamp(name: str, origin: bool, **other: Any) -> dict[str, Any]:
    at = {"list": "level", "number": 0, "move": [1.0, 2.0, 3.0]}
    if not origin:
        at = {"list": "nav", "number": 1, "move": [0.5, 3.0, -1.0]}
    return {"name": name, "at": at, "color": [1.0, 0.8, 0.6], "intensity": 1.5, "radius": 0.2, "range": 12.0, "shadow": True,
            "live": True, **other}


def profile(level: str) -> dict[str, Any]:
    home = level == HOME
    spot = lamp("wall", False, direction=[0.0, -1.0, 0.0], inner=25, outer=45)
    return {
        "schema": "motech.light-profile/2", "level": level,
        "scene": {"suns": [copy.deepcopy(SUN)] if home else [], "points": [lamp("door", True)] if home else [],
                  "spots": [] if home else [spot],
                  "sky": {"color": [0.5, 0.5, 1.0], "intensity": 0.1, "reach": 3.0, "contact": 1.0},
                  "ground": {"color": [1.0, 0.5, 0.25], "intensity": 0.04},
                  "shadow_tint": {"color": [0.2, 0.2, 1.0], "intensity": 0.0},
                  "rim": {"color": [1.0, 0.9, 0.8], "intensity": 0.3, "direction": [0.0, -0.6, 0.8]},
                  "glows": [{"texture": "textures/a/lava.png", "color": [1.0, 0.5, 0.0], "intensity": 2.0}]},
        "baked": {"texels_per_metre": 2.0, "rays": 48, "bounces": 2},
        "look": {"style": "clean-directional", "floor": {"percentile": 5, "match": 1.0}, "ceiling": 0.9,
                 "key_to_fill": {"least": 2, "most": 40}},
    }


class Files(unittest.TestCase):
    def folder(self, change: Change | None = None, level: str = HOME,
               manifest: Change | None = None) -> dict[str, dict[str, Any]]:
        """Reads a folder of two profiles after a change to one of them or to the manifest."""
        with tempfile.TemporaryDirectory() as name:
            top, named = Path(name), {}
            for each in (HOME, SILO):
                value, named[each] = profile(each), light_profile.path_of(each)
                if change and each == level:
                    change(value)
                (top / named[each]).parent.mkdir()
                (top / named[each]).write_text(json.dumps(value))
            index = {"schema": "motech.light-manifest/1", "profiles": named}
            if manifest:
                manifest(index)
            (top / "manifest.json").write_text(json.dumps(index))
            (top / "README.md").write_text("Notes may lie beside the profiles.")
            return light_profile.read(top)

    def refused(self, says: str, change: Change | None = None, level: str = HOME, manifest: Change | None = None) -> None:
        with self.subTest(says), self.assertRaisesRegex(SourceError, says):
            self.folder(change, level, manifest)

    def test_a_folder_gives_each_level_its_profile(self) -> None:
        self.assertEqual({HOME: profile(HOME), SILO: profile(SILO)}, self.folder())
        self.assertEqual("ragewars/0000.bake-profile.json", light_profile.path_of(HOME))
        self.assertEqual("mod-levels/turok3-c2.bake-profile.json", light_profile.path_of(SILO))

    def test_the_manifest_and_the_folder_name_each_other(self) -> None:
        self.refused("do not agree", manifest=lambda m: m["profiles"].pop(SILO))
        self.refused("do not agree", manifest=lambda m: m["profiles"].update(
            {"ragewars:0001": "ragewars/0001.bake-profile.json"}))
        self.refused("does not belong", manifest=lambda m: m.update(
            profiles={HOME: light_profile.path_of(SILO), SILO: light_profile.path_of(HOME)}))
        with tempfile.TemporaryDirectory() as name, self.assertRaisesRegex(SourceError, "no manifest"):
            light_profile.read(Path(name))

    def test_a_profile_that_breaks_a_rule_is_refused(self) -> None:
        self.refused("mood is not a known field", lambda p: p.update(mood="dark"))
        self.refused("glows'. is missing", lambda p: p["scene"].pop("glows"))
        self.refused("holds ragewars:0001", lambda p: p.update(level="ragewars:0001"))
        self.refused("same name", lambda p: p["scene"]["points"].append(p["scene"]["points"][0]))
        self.refused("glows twice", lambda p: p["scene"]["glows"].append(p["scene"]["glows"][0]))
        self.refused("nothing gives light", lambda p: p["scene"].update(suns=[], points=[], glows=[]))
        self.refused("8 of them live", lambda p: p["scene"].update(points=[lamp(f"l{i}", True) for i in range(9)]))
        self.refused("length 2.0000", lambda p: p["scene"]["suns"][0].update(direction=[0, -2, 0]))
        self.refused("light-profile/1. is not allowed", lambda p: p.update(schema="motech.light-profile/1"))
        self.refused("rim: the direction", lambda p: p["scene"]["rim"].update(direction=[0, 0, 0]))
        self.refused("ground: a colour", lambda p: p["scene"]["ground"].update(color=[0, 0, 0]))
        self.refused("shadow_tint", lambda p: p["scene"].pop("shadow_tint"))
        self.refused("sky: a colour", lambda p: p["scene"]["sky"].update(color=[1.2, 1, 1]))
        self.refused("radius is not below", lambda p: p["scene"]["points"][0].update(radius=1.0, range=0.5))
        self.refused("least is not below", lambda p: p["look"]["key_to_fill"].update(least=40))
        self.refused("inner cone", lambda p: p["scene"]["spots"][0].update(inner=45), SILO)
        self.refused("from level 0", lambda p: p["scene"]["spots"][0]["at"].update(list="level", number=0), SILO)
        self.refused("from level 0", lambda p: p["scene"]["points"][0]["at"].update(list="nav"))
        self.refused("from level 0", lambda p: p["scene"]["points"][0]["at"].update(number=1))

    def test_a_field_that_stands_twice_is_refused(self) -> None:
        with self.assertRaisesRegex(SourceError, "stands twice"):
            light_profile.parse(b'{"schema": 1, "schema": 1}', "light_manifest", "manifest.json")
        with self.assertRaisesRegex(SourceError, "manifest.json"):
            light_profile.parse(b"{", "light_manifest", "manifest.json")


class Places(unittest.TestCase):
    DRAWN: frozenset[str] = frozenset({"textures/a/lava.png"})

    def test_lights_stand_in_the_level(self) -> None:
        home = light_profile.placed(profile(HOME), {}, set(self.DRAWN))
        self.assertEqual((1.0, 2.0, 3.0), home.lamps[0].position)
        self.assertIsNone(home.lamps[0].direction)
        self.assertEqual(light_profile.Sun("key", (2.0, 1.0, 0.5), (0.6, -0.8, 0.0), 0.5), home.suns[0])
        self.assertEqual({"textures/a/lava.png": (2.0, 1.0, 0.0)}, home.glows)
        self.assertEqual((0.05, 0.05, 0.1), home.sky)
        silo = light_profile.placed(profile(SILO), LEVEL, set(self.DRAWN)).lamps[0]
        self.assertEqual((10.5, 3.0, -1.0), silo.position)
        self.assertAlmostEqual(math.cos(math.radians(45)), silo.outer)

    def test_a_place_or_a_texture_that_the_level_lacks_is_refused(self) -> None:
        lost = profile(SILO)
        lost["scene"]["spots"][0]["at"]["number"] = 2
        with self.assertRaisesRegex(SourceError, "no number 2"):
            light_profile.placed(lost, LEVEL, set(self.DRAWN))
        with self.assertRaisesRegex(SourceError, "draws no"):
            light_profile.placed(profile(HOME), {}, set())


class Look(unittest.TestCase):
    def test_the_hue_of_a_room_stays_and_black_has_none(self) -> None:
        r, g, b = look.hue((0.8, 0.1, 0.1))
        self.assertEqual(1.0, r)
        self.assertAlmostEqual(1 / 6, g)
        self.assertEqual(g, b)
        self.assertEqual((1.0, 1.0, 1.0), look.hue((0.0, 0.0, 0.0)))

    def test_dark_light_shows_as_it_is_and_bright_light_stays_below_the_ceiling(self) -> None:
        for value in (0.0, 0.02, 0.2, 0.735, 1.0):
            self.assertAlmostEqual(value, look.encoded(look.decoded(value)), places=6)
        self.assertAlmostEqual(0.5, look.shown((look.decoded(0.5) / 2, 0, 0), 2.0, 0.9)[0])
        self.assertEqual((0.54, 0.1, 0.0), look.bend((0.54, 0.1, 0.0), 0.9))
        r, g, b = look.bend((8.0, 4.0, 0.0), 0.9)
        self.assertAlmostEqual(0.9, r, places=6)
        self.assertAlmostEqual(r / 2, g)
        self.assertEqual(0.0, b)
        steps = [look.bend((0.01 * i, 0, 0), 0.9)[0] for i in range(400)]
        self.assertEqual(sorted(steps), steps)
        self.assertLessEqual(steps[-1], 0.9)

    def test_the_floor_is_measured_by_surface_and_not_by_count(self) -> None:
        self.assertEqual(0.1, look.floor_of([0.9, 0.1, 0.5], [90, 5, 5], 5))
        self.assertEqual(0.5, look.floor_of([0.9, 0.1, 0.5], [90, 5, 5], 6))
        self.assertEqual(0.9, look.floor_of([0.9, 0.1, 0.5], [90, 5, 5], 50))
        for values, weights, percentile in (([], [], 5), ([1.0], [0.0], 5), ([1.0], [1.0, 2.0], 5), ([1.0], [1.0], 0)):
            with self.assertRaises(SourceError):
                look.floor_of(values, weights, percentile)

    def test_the_exposure_matches_the_dark_floor_and_not_the_mean(self) -> None:
        dark, bright = (0.02, 0.02, 0.02), (5.0, 5.0, 5.0)
        few = look.expose([dark, bright], [50, 50], 5, 0.1, 1.0)
        many = look.expose([dark, bright], [10, 90], 5, 0.1, 1.0)
        self.assertAlmostEqual(few, many)  # more bright surface changes the mean and leaves the floor
        self.assertAlmostEqual(0.1, look.luma(look.shown(dark, few, 1.0)), places=6)

    def test_a_floor_that_no_light_can_match_is_refused(self) -> None:
        for lights, target in (([(0.0, 0.0, 0.0)], 0.1), ([(1.0, 1.0, 1.0)], 0.0), ([(1.0, 1.0, 1.0)], 0.8)):
            with self.assertRaises(SourceError):
                look.expose(lights, [1.0], 5, target, 0.9)

    def test_key_to_fill_counts_the_surface_that_key_light_reaches(self) -> None:
        key, fill = [(4.0, 4.0, 4.0), (0.0, 0.0, 0.0)], [(1.0, 1.0, 1.0), (9.0, 9.0, 9.0)]
        self.assertAlmostEqual(4.0, look.key_to_fill(key, fill, [1.0, 5.0]))
        with self.assertRaises(SourceError):
            look.key_to_fill([(0.0, 0.0, 0.0)], [(1.0, 1.0, 1.0)], [1.0])

    def test_a_beam_fades_between_its_cones_and_contact_holds_the_sky_off(self) -> None:
        inner, outer = math.cos(math.radians(20)), math.cos(math.radians(40))
        self.assertEqual((1.0, 0.0), (look.beam(1.0, inner, outer), look.beam(0.0, inner, outer)))
        self.assertAlmostEqual(0.5, look.beam((inner + outer) / 2, inner, outer))
        self.assertEqual((0.0, 1.0, 0.5), (look.sky(0.0, 1.0), look.sky(0.0, 0.0), look.sky(0.5, 1.0)))


if __name__ == "__main__":
    unittest.main()
