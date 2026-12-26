"""The four parts of the baked light, on the small room of the light bake tests: a floor with a slab over its west half."""

import unittest
from typing import Any, ClassVar

from core import SourceError
from core import light_look as look
from core.files import INDICES, Glb
from core.light_layers import Direct, Layers, Light, Lit, Placed, Sun, _mean, bake, channels, judge
from core.raybake import WIDTH, Settings, Worker, _along
from tests.test_light_bake import GREY, IMAGE, SAME, files_of, grate, room

BAKED = {"texels_per_metre": 1.0, "rays": 16, "bounces": 1}
DOWN = (0.0, -1.0, 0.0)
NONE = (0.0, 0.0, 0.0)


def lamp(**other: Any) -> Light:
    values: dict[str, Any] = {
        "name": "lamp", "position": (5.0, 4.0, 5.0), "color": (1.0, 1.0, 1.0), "intensity": 10.0, "radius": 0.2, "range": 40.0,
        "shadow": True, "live": False, "direction": None, "inner": -1.0, "outer": -1.0, **other}
    return Light(**values)


def baked(suns: list[Sun] | None = None, lamps: list[Light] | None = None, sky: tuple[float, float, float] = NONE,
          ground: tuple[float, float, float] = NONE,
          reach: float = 3.0, contact: float = 1.0, glows: dict[str, tuple[float, float, float]] | None = None,
          material: int = 0, **form: Any) -> Layers:
    data, document = files_of(room(material))
    lights = Placed(suns or [], lamps or [], sky, ground, reach, contact, glows or {})
    return bake(data, document, {IMAGE: grate()}, lights, {**BAKED, **form}, 1)


def floor(layers: Layers, part: str, density: float = 1.0) -> tuple[float, float]:
    """A part on the floor under the middle of the slab, and on the floor beside it."""
    data, document = files_of(room())
    whole = Worker(data, document, {IMAGE: grate()}, Settings(density, 1, 0, NONE, 1.0))
    out = []
    for x, z in ((2.5, 5.0), (7.5, 5.0)):
        for number, where in enumerate(whole.places()[:2]):  # the two triangles of the floor
            a, b, c = whole.triangles[number].corners
            across = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])
            u = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / across
            v = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / across
            if min(u, v, 1 - u - v) >= 0:
                out.append(layers.parts[part][3 * whole.texel(where, u, v)])
                break
    return out[0], out[1]


def pillar() -> bytes:
    """A floor of 10 by 10 metres with a pillar on it from 4 to 6 metres, open at its foot as in a cartridge level."""
    glb = Glb()

    def wall(corners: list[tuple[float, float, float]], look: tuple[float, float, float]) -> dict[str, Any]:
        return {"attributes": {"POSITION": glb.add([v for c in corners for v in c], "VEC3"),
                               "NORMAL": glb.add([*look] * 4, "VEC3"),
                               "TEXCOORD_0": glb.add([0.0] * 8, "VEC2")},
                "indices": glb.add([0, 1, 2, 0, 2, 3], "SCALAR", "u32", INDICES), "material": 0}

    a, b, h = 4.0, 6.0, 3.0
    faces = [wall([(0.0, 0.0, 0.0), (0.0, 0.0, 10.0), (10.0, 0.0, 10.0), (10.0, 0.0, 0.0)], (0.0, 1.0, 0.0)),
             wall([(a, h, a), (a, h, b), (b, h, b), (b, h, a)], (0.0, 1.0, 0.0)),
             wall([(a, 0.0, b), (b, 0.0, b), (b, h, b), (a, h, b)], (0.0, 0.0, 1.0)),
             wall([(b, 0.0, a), (a, 0.0, a), (a, h, a), (b, h, a)], (0.0, 0.0, -1.0)),
             wall([(b, 0.0, b), (b, 0.0, a), (b, h, a), (b, h, b)], (1.0, 0.0, 0.0)),
             wall([(a, 0.0, a), (a, 0.0, b), (a, h, b), (a, h, a)], (-1.0, 0.0, 0.0))]
    return glb.finish(meshes=[{"primitives": faces}], materials=[GREY], nodes=[{"mesh": 0, "matrix": SAME}])


class Parts(unittest.TestCase):
    def test_the_floor_under_a_pillar_takes_the_light_beside_it(self) -> None:
        data, document = files_of(pillar())
        lights = Placed([Sun("sun", (2.0, 2.0, 2.0), DOWN, 0.0)], [], (1.0, 1.0, 1.0), NONE, 3.0, 1.0, {})
        whole = Lit(data, document, {IMAGE: grate()}, Settings(1.0, 16, 0, NONE, 3.0), lights)
        self.assertTrue(whole.inside((5.0, 0.01, 5.0)))
        self.assertFalse(whole.inside((3.9, 0.01, 5.0)) or whole.inside((5.0, 3.01, 5.0)) or whole.inside((6.01, 1.0, 5.0)))
        layers = bake(data, document, {IMAGE: grate()}, lights, BAKED, 1)
        chart = whole.charts[0]
        for y in range(chart.size[1]):
            for x in range(chart.size[0]):
                texel = (chart.corner[1] + y) * WIDTH + chart.corner[0] + x
                self.assertAlmostEqual(2.0, layers.parts["suns"][3 * texel])
                self.assertAlmostEqual(1.0, layers.visibility["sun"][texel])
                self.assertGreater(layers.parts["sky"][3 * texel], 0.4)

    def test_a_roof_blocks_a_sun(self) -> None:
        layers = baked([Sun("sun", (2.0, 1.0, 0.5), DOWN, 0.0)])
        under, beside = floor(layers, "suns")
        self.assertEqual(0.0, under)
        self.assertAlmostEqual(2.0, beside)
        self.assertFalse(any(layers.parts["lamps"]) or any(layers.parts["sky"]))

    def test_a_low_sun_gives_less_and_a_wide_one_has_a_soft_edge(self) -> None:
        low = floor(baked([Sun("sun", (1.0, 1.0, 1.0), (0.0, -0.6, 0.8), 0.0)]), "suns")[1]
        self.assertAlmostEqual(0.6, low)
        crisp, soft = (set(baked([Sun("sun", (1.0, 1.0, 1.0), DOWN, angle)], texels_per_metre=5.0, rays=1).parts["suns"])
                       for angle in (0.0, 10.0))
        self.assertEqual({0.0, 1.0}, {round(v, 6) for v in crisp})
        self.assertTrue(any(0.01 < v < 0.99 for v in soft))

    def test_no_light_from_behind_a_wall_reaches_its_rim(self) -> None:
        # The rounded normal of a rim leans over it, and a ray that starts there passes the edge of the wall itself.
        data, document = files_of(room())
        whole = Lit(data, document, {IMAGE: grate()}, Settings(1.0, 1, 0, NONE, 1.0), Placed([], [], NONE, NONE, 3.0, 1.0, {}))
        place, leaning = (9.98, 0.05, 5.0), (0.8, 0.6, 0.0)
        below, sun = lamp(position=(12.0, -0.5, 5.0)), Sun("sun", (1.0, 1.0, 1.0), (-0.96, 0.28, 0.0), 0.0)
        self.assertEqual(1.0, whole.shine(below, place, leaning, leaning)[1])
        self.assertEqual(0.0, whole.shine(below, place, leaning, (0.0, 1.0, 0.0))[1])
        self.assertEqual(1.0, whole.sun(sun, place, leaning, leaning)[1])
        self.assertEqual(0.0, whole.sun(sun, place, leaning, (0.0, 1.0, 0.0))[1])

    def test_a_rounded_normal_that_looks_away_throws_no_shadow(self) -> None:
        # At the corner of a pillar the normal of a point may be that of the next side. The lamp still sees the wall.
        data, document = files_of(room())
        whole = Lit(data, document, {IMAGE: grate()}, Settings(1.0, 1, 0, NONE, 1.0), Placed([], [], NONE, NONE, 3.0, 1.0, {}))
        place, flat, away = (8.0, 0.05, 5.0), (0.0, 1.0, 0.0), (-1.0, 0.0, 0.0)
        near, sun = lamp(position=(9.5, 1.5, 5.0)), Sun("sun", (1.0, 1.0, 1.0), (-0.6, -0.8, 0.0), 0.0)
        self.assertEqual((0.0, 1.0), whole.shine(near, place, away, flat))
        self.assertEqual((0.0, 1.0), whole.sun(sun, place, away, flat))
        under = lamp(position=(9.5, -1.5, 5.0))
        self.assertEqual((0.0, 0.0), whole.shine(under, place, away, flat))
        seen = {near.name: (0.0, 1.0)}
        self.assertEqual(seen, _mean([Direct([0.0] * 3, [0.0] * 3, [0.0] * 3, seen)] * 2).reached)

    def test_the_edge_of_a_shadow_is_blended_and_the_rest_stays(self) -> None:
        # The slab ends at 4 metres, and a sun that leans throws its edge across the texels of the floor.
        data, document = files_of(room())
        lean = Sun("sun", (1.0, 1.0, 1.0), (0.31, -0.93, 0.196), 0.0)
        lights = Placed([lean], [], NONE, NONE, 3.0, 1.0, {})
        whole = Lit(data, document, {IMAGE: grate()}, Settings(1.0, 1, 0, NONE, 3.0), lights)
        chart = whole.charts[0]
        suns, _, _, seen = whole.lit(chart)
        parts = [through["sun"] for through in seen]
        self.assertEqual({0.0, 0.25, 0.5, 0.75, 1.0} | set(parts), {0.0, 0.25, 0.5, 0.75, 1.0})
        self.assertTrue({0.0, 1.0} < set(parts))
        for light, part in zip(suns, parts, strict=True):
            self.assertAlmostEqual(0.93 * part, light[0], 3)

    def test_the_texels_of_a_square_wall_follow_its_sides(self) -> None:
        wall = [((2.0, 0.0, 0.0), (0.0, 7.0, 0.0), (0.0, 0.0, 0.0)), ((0.0, 7.0, 0.0), (2.0, 0.0, 0.0), (2.0, 7.0, 0.0))]
        for turned in (wall, [(b, c, a) for a, b, c in wall]):
            first, second = _along(turned, (0.0, 0.0, 1.0))
            self.assertEqual([0.0, 1.0, 0.0], [abs(v) for v in first])
            self.assertEqual([1.0, 0.0, 0.0], [abs(v) for v in second])

    def test_a_lamp_without_a_shadow_shines_through_the_slab(self) -> None:
        held, through = (floor(baked(lamps=[lamp(position=(2.0, 6.0, 5.0), shadow=shadow)]), "lamps")
                         for shadow in (True, False))
        self.assertLess(held[0], 0.05 * held[1])
        self.assertGreater(min(through), 0.05)

    def test_a_spot_lights_what_its_beam_meets(self) -> None:
        spot = lamp(position=(7.5, 4.0, 5.0), direction=DOWN, inner=0.95, outer=0.9)
        up = lamp(position=(7.5, 4.0, 5.0), direction=(0.0, 1.0, 0.0), inner=0.95, outer=0.9)
        self.assertGreater(floor(baked(lamps=[spot]), "lamps")[1], 0.1)
        self.assertEqual((0.0, 0.0), floor(baked(lamps=[up]), "lamps"))
        lit = sum(v > 0 for v in baked(lamps=[spot]).parts["lamps"])
        self.assertLess(lit, sum(v > 0 for v in baked(lamps=[lamp(position=(7.5, 4.0, 5.0))]).parts["lamps"]))

    def test_the_sky_is_held_off_by_near_surfaces_unless_contact_is_zero(self) -> None:
        under, beside = floor(baked(sky=(0.1, 0.1, 0.1), reach=30.0), "sky")
        self.assertLess(under, 0.8 * beside)
        even = baked(sky=(0.1, 0.1, 0.1), ground=(0.3, 0.3, 0.3), contact=0.0, bounces=0)
        # a surface that faces up gets the sky alone, and one that faces down the ground alone
        self.assertEqual({0.0, 0.1}, {round(v, 6) for v in even.parts["sky"]})
        self.assertEqual({0.0, 0.3}, {round(v, 6) for v in even.parts["bounce"]})

    def test_a_glowing_texture_shines_and_lights_its_surroundings(self) -> None:
        dark, bright = baked(material=1), baked(material=1, glows={IMAGE: (3.0, 1.0, 0.0)})
        self.assertFalse(any(dark.parts["lamps"]) or any(dark.parts["bounce"]))
        self.assertAlmostEqual(3.0, max(bright.parts["lamps"]))
        self.assertGreater(floor(bright, "bounce")[1] + floor(bright, "bounce")[0], 0.0)

    def test_light_comes_back_once_for_each_round(self) -> None:
        sun = [Sun("sun", (1.0, 1.0, 1.0), DOWN, 0.0)]
        none, one, two = (sum(baked(sun, bounces=n).parts["bounce"]) for n in (0, 1, 2))
        self.assertEqual(0.0, none)
        self.assertLess(0.0, one)
        self.assertLessEqual(one, two)
        self.assertLess(two, 2 * one)

    def test_two_bakes_are_equal(self) -> None:
        first, second = (baked([Sun("sun", (1.0, 1.0, 1.0), DOWN, 1.0)], [lamp()], (0.1, 0.1, 0.1)) for _ in range(2))
        self.assertEqual(first, second)


class Channels(unittest.TestCase):
    def test_a_live_lamp_leaves_the_lamps_part_and_keeps_its_visibility(self) -> None:
        still, live = baked(lamps=[lamp()]), baked(lamps=[lamp(live=True)])
        self.assertEqual(still.parts["lamps"], live.parts["live"])
        self.assertFalse(any(live.parts["lamps"]) or still.visibility)
        self.assertEqual(still.parts["bounce"], live.parts["bounce"])
        seen = live.visibility["lamp"]
        self.assertEqual((0.0, 1.0), (min(seen), max(seen)))  # the slab holds it off somewhere, and elsewhere nothing does

    def test_lights_that_a_wall_keeps_apart_still_meet(self) -> None:
        above, under = lamp(name="above", live=True), lamp(name="under", live=True, position=(2.5, 0.5, 5.0), range=6.0)
        layers = baked(lamps=[above, under])
        self.assertEqual({frozenset(("above", "under"))}, layers.meet)
        self.assertEqual({"above": "r", "under": "g"}, channels(layers))

    def test_lights_far_apart_share_a_channel_and_a_fifth_that_meets_is_refused(self) -> None:
        near = [lamp(name=f"l{i}", live=True, position=(x, 0.5, 5.0), range=1.5) for i, x in enumerate((1.0, 9.0))]
        self.assertEqual({"l0": "r", "l1": "r"}, channels(baked(lamps=near)))
        with self.assertRaisesRegex(SourceError, "all four channels"):
            channels(baked(lamps=[lamp(name=f"l{i}", live=True) for i in range(5)]))


class Judge(unittest.TestCase):
    LIMITS: ClassVar[dict[str, Any]] = {
        "floor": {"percentile": 5, "match": 0.5}, "ceiling": 0.9, "key_to_fill": {"least": 1, "most": 1000}}

    def test_the_dark_floor_shows_as_the_profile_asks(self) -> None:
        layers = baked([Sun("sun", (1.0, 1.0, 1.0), DOWN, 0.5)], sky=(0.02, 0.02, 0.02))
        exposure, ratio = judge(layers, 0.2, self.LIMITS)
        whole = [[sum(layers.parts[p][3 * t + k] for p in layers.parts) for k in range(3)] for t in layers.texels]
        shown = [look.luma(look.shown(light, exposure, 0.9)) for light in whole]
        self.assertAlmostEqual(0.1, look.floor_of(shown, layers.weights, 5), places=6)
        self.assertGreater(ratio, 1.0)

    def test_a_level_outside_its_limits_is_refused_with_its_value(self) -> None:
        layers = baked([Sun("sun", (1.0, 1.0, 1.0), DOWN, 0.5)], sky=(0.02, 0.02, 0.02))
        with self.assertRaisesRegex(SourceError, r"key to fill is \d+\.\d\d and the profile allows 1 to 1\.5"):
            judge(layers, 0.2, {**self.LIMITS, "key_to_fill": {"least": 1, "most": 1.5}})


if __name__ == "__main__":
    unittest.main()
