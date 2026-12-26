"""Bakes the light of a level in parts that stay apart: suns, live lamps, lamps, sky and bounce. It names no game.

A style weighs the parts later, so a change of style needs no new bake. A texture that glows counts as a lamp: its own
surface shines, and what it gives to others comes back as bounce. The walls of the level hold off every sun, and every lamp
that has a shadow. A part that moves holds nothing off, since the bake does not know where it stands.

The game lights surfaces itself with the suns and the live lamps, so that a fighter can hold one of them off. For each of them
the bake keeps its visibility: the share that the walls let through to a texel. Four of them fit into the channels of one image.
"""

import math
import os
from array import array
from collections.abc import Sequence
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from typing import Any, NamedTuple

from core import SourceError
from core import light_look as look
from core.light_scene import Vec
from core.raybake import (
    BALL,
    STEPS,
    WIDTH,
    Chart,
    Place,
    Rgb,
    Settings,
    Worker,
    _corners,
    _dot,
    _jobs,
    _put,
    _spread,
    _surface,
    coarse,
)
from core.raybake import _turned as turned
from core.rays import across, unit

SUN_RAYS = ((0.5, 0.0), (-0.25, 0.433), (-0.25, -0.433))  # places on the disc of a sun, and one more in its middle
PARTS = ("suns", "live", "lamps", "sky", "bounce")
CHANNELS = "rgba"
SIDES: tuple[Vec, ...] = (
    (1.0, 0.0, 0.0), (-1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, -1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, -1.0))
CORNERS: tuple[Vec, ...] = tuple((x, y, z) for x in (-1.0, 1.0) for y in (-1.0, 1.0) for z in (-1.0, 1.0))
BACKS = 0.25  # a place that sees more backs than this share lies in a wall
EDGE = 0.01  # two texels beside each other between which a light differs by more hold the edge of a shadow
RIM = 2  # texels that open light runs on under a wall: the renderer blends one, and one more for the coarse mips


class Direct(NamedTuple):
    """The light that a place gets without a bounce."""

    suns: Rgb
    live: Rgb
    lamps: Rgb
    reached: dict[str, tuple[float, float]]  # for each light its share without walls, and the part that the walls let through


@dataclass(frozen=True)
class Sun:
    name: str
    color: Vec  # times the intensity
    direction: Vec  # the way the light travels
    angle: float  # degrees across


@dataclass(frozen=True)
class Light:
    """A lamp. One without a direction shines to all sides, and the cones of a spot are cosines."""

    name: str
    position: Vec
    color: Vec
    intensity: float
    radius: float
    range: float
    shadow: bool
    live: bool
    direction: Vec | None
    inner: float
    outer: float


@dataclass(frozen=True)
class Placed:
    """The lights of one level at their places. `sky`, `ground` and the glow of a texture hold their colour times their
    intensity. A surface that faces up gets the sky, one that faces down the ground, and a wall half of each."""

    suns: list[Sun]
    lamps: list[Light]
    sky: Vec
    ground: Vec
    reach: float
    contact: float
    glows: dict[str, Vec]


@dataclass(frozen=True)
class Layers:
    """Linear light. Each part holds three numbers for each texel. `texels` and `weights` are the places of the surface at
    which the level is measured, and the surface of each."""

    height: int
    parts: dict[str, "array[float]"]
    texels: list[int]
    weights: list[float]
    corners: bytes
    visibility: dict[str, "array[float]"]  # for each sun and live lamp the share that the walls let through, one number a texel
    meet: set[frozenset[str]]  # pairs of them whose reach holds one texel, with a wall between or not

    def light(self, part: str) -> list[Rgb]:
        """A part at the measured places."""
        values = self.parts[part]
        return [[values[3 * t + k] for k in range(3)] for t in self.texels]


def _thin(faces: Sequence[tuple[Vec, Vec, Vec]]) -> set[int]:
    """The faces that lie in one plane with a face that looks the other way."""
    planes: dict[tuple[int, ...], list[int]] = {}
    for number, (a, b, c) in enumerate(faces):
        normal = across(a, b, c)
        if any(normal):
            x, y, z = unit(normal)
            far = x * a[0] + y * a[1] + z * a[2]
            planes.setdefault(tuple(round(v * 1000) for v in (x, y, z, far)), []).append(number)
    return {number for plane, held in planes.items() if tuple(-v for v in plane) in planes for number in held}


def _beside(size: tuple[int, int], buried: set[int]) -> list[tuple[int, list[int]]]:
    """Each buried texel near the open ones, with the texels whose mean it takes. A later one may take from an earlier."""
    out: list[tuple[int, list[int]]] = []
    left = set(buried)
    for _ in range(RIM):
        found = []
        for n in sorted(left):
            y, x = divmod(n, size[0])
            open_ones = [k for v in range(max(y - 1, 0), min(y + 2, size[1])) for u in range(max(x - 1, 0), min(x + 2, size[0]))
                         if (k := v * size[0] + u) not in left]
            if open_ones:
                found.append((n, open_ones))
        out += found
        left -= {n for n, _ in found}
    return out


def _edges(size: tuple[int, int], texels: Sequence[Direct], buried: set[int]) -> list[int]:
    """The open texels beside which the walls let another part of some light through: the edge of a shadow runs there."""
    out = []
    for n, light in enumerate(texels):
        if n in buried:
            continue
        y, x = divmod(n, size[0])
        around = [texels[k].reached for v in range(max(y - 1, 0), min(y + 2, size[1]))
                  for u in range(max(x - 1, 0), min(x + 2, size[0])) if (k := v * size[0] + u) not in buried]
        if any(abs(open_part - reached[name][1]) > EDGE for reached in around
               for name, (_, open_part) in light.reached.items() if name in reached):
            out.append(n)
    return out


def _mean(lights: Sequence[Direct]) -> Direct:
    """The mean of the light of some places. The part of a light that the walls let through counts by its share, so the light
    without walls times that part is again the light that the places get."""
    def middle(values: Sequence[Rgb]) -> Rgb:
        return [sum(value[k] for value in values) / len(values) for k in range(3)]

    reached = {}
    for name in sorted({name for light in lights for name in light.reached}):
        given = [light.reached[name] for light in lights if name in light.reached]
        whole = sum(share for share, _ in given)
        if whole:
            reached[name] = whole / len(lights), sum(share * open_part for share, open_part in given) / whole
        else:
            reached[name] = 0.0, sum(open_part for _, open_part in given) / len(given)
    return Direct(middle([light.suns for light in lights]), middle([light.live for light in lights]),
                  middle([light.lamps for light in lights]), reached)


class Lit(Worker):
    """A worker that also holds suns, spots and lamps without a shadow."""

    def __init__(self, data: bytes, document: dict[str, Any], pictures: dict[str, bytes], settings: Settings,
                 lights: Placed) -> None:
        super().__init__(data, document, pictures, settings)
        self.lights = lights
        self.thin = _thin([face.corners for face in self.triangles])
        self.glow = [lights.glows.get(m.image or "", (0.0, 0.0, 0.0)) for m in self.scene.materials]

    def inside(self, place: Vec) -> bool:
        """Whether a place lies in a wall, which mostly shows it the backs of its faces."""
        backs = 0
        for way in SIDES + CORNERS:
            hit = self.tracer.hit(place, way)
            if hit is not None and hit[1] not in self.thin:
                backs += _dot(way, across(*self.triangles[hit[1]].corners)) > 0
        return backs > BACKS * len(SIDES + CORNERS)

    def gather(self, chart: Chart, where: Sequence[Place]) -> list[tuple[float, list[int]]]:
        """As for any worker, but a place in a wall takes what the nearest open one meets. Its dark would else spread over the
        floor round a pillar, as far as the next place."""
        rows, surface = super().gather(chart, where), _surface(chart, self.triangles)
        spots = [(x, y) for y in coarse(chart.size[1]) for x in coarse(chart.size[0])]
        buried = {n for n, (x, y) in enumerate(spots) if self.inside(surface(x, y)[0])}
        free = [n for n in range(len(spots)) if n not in buried]
        if free:
            for n in buried:
                x, y = spots[n]
                rows[n] = rows[min(free, key=lambda k: ((spots[k][0] - x) ** 2 + (spots[k][1] - y) ** 2, k))]
        return rows

    def sun(self, sun: Sun, place: Vec, normal: Vec, flat: Vec) -> tuple[float, float]:
        """What a sun gives to a place without walls, with its cosine, and the share that the walls let through: rays to the
        middle of its disc and around it. A ray from behind the wall, whose own normal is `flat`, is blocked: a rounded normal
        leans over the rim and would let it in. Where only the rounded normal looks away the share is still that of the walls:
        the game weighs it with an angle of its own, and a zero there would show as a shadow that nothing throws."""
        toward = -sun.direction[0], -sun.direction[1], -sun.direction[2]
        facing = sum(a * b for a, b in zip(toward, normal, strict=True))
        if facing <= 0 and _dot(toward, flat) <= 0:
            return 0.0, 0.0
        wide = math.tan(math.radians(sun.angle / 2))
        p, q = turned(toward, 0)
        ways = [toward]
        if wide:
            ways += [(toward[0] + wide * (a * p[0] + b * q[0]), toward[1] + wide * (a * p[1] + b * q[1]),
                      toward[2] + wide * (a * p[2] + b * q[2])) for a, b in SUN_RAYS]
        return max(facing, 0.0), sum(_dot(way, flat) > 0 and self.tracer.hit(place, way, any_hit=True) is None
                           for way in ways) / len(ways)

    def shine(self, light: Light, place: Vec, normal: Vec, flat: Vec) -> tuple[float, float]:
        """What a lamp gives to a place without walls, before its colour, and the share that the walls let through: four rays
        to its corners, each with its cosine. The wall itself blocks what lies behind it, as for a sun. A rounded normal that
        looks away from the whole lamp leaves the share of the walls to the cosines of the wall itself."""
        way = light.position[0] - place[0], light.position[1] - place[1], light.position[2] - place[2]
        square = way[0] * way[0] + way[1] * way[1] + way[2] * way[2]
        if square >= light.range * light.range:
            return 0.0, 0.0
        fade = square / (light.range * light.range)
        strength = light.intensity * (1 - fade * fade) ** 2 / (square + light.radius * light.radius)
        if light.direction and square:
            cosine = -sum(a * b for a, b in zip(way, light.direction, strict=True)) / square ** 0.5
            strength *= look.beam(cosine, light.inner, light.outer)
        if not strength:
            return 0.0, 0.0
        size, total, through = light.radius * 3 ** -0.5, 0.0, 0.0
        rays = [(way[0] + x * size, way[1] + y * size, way[2] + z * size) for x, y, z in BALL]
        away = all(_dot(ray, normal) <= 0 for ray in rays)
        for ray in rays:
            cosine = _dot(ray, flat if away else normal)
            if cosine > 0:
                cosine /= (ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]) ** 0.5
                total += cosine
                if not light.shadow or (_dot(ray, flat) > 0 and self.tracer.hit(place, ray, 1.0, True) is None):
                    through += cosine
        return 0.0 if away else strength * total / len(BALL), through / total if total else 0.0

    def direct_light(self, place: Vec, normal: Vec, flat: Vec, glow: Vec) -> Direct:
        """What the suns, the live lamps and the other lamps give to a place. Each light that reaches it has its share there
        without walls, and the part of it that the walls let through."""
        day, near, night, reached = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], list(glow), {}
        for sun in self.lights.suns:
            share, open_part = self.sun(sun, place, normal, flat)
            if share or open_part:
                reached[sun.name] = share, open_part
                day = [have + share * open_part * part for have, part in zip(day, sun.color, strict=True)]
        for light in self.lights.lamps:
            share, open_part = self.shine(light, place, normal, flat)
            if share or open_part:
                reached[light.name] = share, open_part
                into = near if light.live else night
                into[:] = [have + share * open_part * part for have, part in zip(into, light.color, strict=True)]
        return Direct(day, near, night, reached)

    def buried(self, light: Direct, place: Vec) -> bool:
        """Whether a place gets nothing since it lies in a wall."""
        return not any(share * open_part for share, open_part in light.reached.values()) and self.inside(place)

    def lit(self, chart: Chart) -> tuple[list[Rgb], list[Rgb], list[Rgb], list[dict[str, float]]]:
        """The light of the suns, the live lamps and the other lamps on each texel of a chart, row by row, and for each texel
        the visibility of the suns and live lamps whose reach holds it. A texel that the edge of a shadow crosses takes the mean
        of four places in it, so a slanted edge has no steps. A texel in a wall takes the mean of the open ones beside it, since
        the renderer blends it into the floor that a player sees."""
        surface, flat = _surface(chart, self.triangles), chart.normal()
        glow = self.glow[self.triangles[chart.members[0]].material]
        texels: list[Direct] = []
        buried: set[int] = set()
        for y in range(chart.size[1]):
            for x in range(chart.size[0]):
                place, normal = surface(x, y)
                light = self.direct_light(place, normal, flat, glow)
                if self.buried(light, place):
                    buried.add(len(texels))
                texels.append(light)
        smooth = {}
        for n in _edges(chart.size, texels, buried):
            y, x = divmod(n, chart.size[0])
            places = [surface(x + right, y + down) for down in (-0.25, 0.25) for right in (-0.25, 0.25)]
            parts = [(self.direct_light(place, normal, flat, glow), place) for place, normal in places]
            smooth[n] = _mean([light for light, place in parts if not self.buried(light, place)] or [texels[n]])
        for n, light in smooth.items():
            texels[n] = light
        suns, live = [light.suns for light in texels], [light.live for light in texels]
        lamps = [light.lamps for light in texels]
        shown = {lamp.name for lamp in self.lights.lamps if lamp.live} | {sun.name for sun in self.lights.suns}
        seen = [{name: open_part for name, (_, open_part) in light.reached.items() if name in shown} for light in texels]
        for n, beside in _beside(chart.size, buried):
            for values in (suns, live, lamps):
                values[n] = [sum(values[k][c] for k in beside) / len(beside) for c in range(3)]
            names = sorted({name for k in beside for name in seen[k]})
            held = {name: [seen[k][name] for k in beside if name in seen[k]] for name in names}
            seen[n] = {name: sum(given) / len(given) for name, given in held.items()}
        return suns, live, lamps, seen


_lit: tuple[Lit, list[Place]] | None = None


def _start(*arguments: Any) -> None:
    global _lit
    worker = Lit(*arguments)
    _lit = worker, worker.places()


def _job(numbers: list[int]) -> list[tuple[Any, list[tuple[float, list[int]]]]]:
    if _lit is None:
        raise SourceError("a bake process did not start")
    worker, where = _lit
    return [(worker.lit(worker.charts[i]), worker.gather(worker.charts[i], where)) for i in numbers]


def _measured(whole: Worker) -> tuple[list[int], list[float]]:
    """Places spread over every triangle by its surface: the texel under each, and the surface that it stands for."""
    texels, weights = [], []
    for face, where in zip(whole.triangles, whole.places(), strict=True):
        cross = across(*face.corners)
        area = sum(v * v for v in cross) ** 0.5 / 2
        if area < 1e-9:
            continue
        steps = min(int((2 * area) ** 0.5) + 1, STEPS)
        for i in range(steps):
            for j in range(steps - i):
                texels.append(whole.texel(where, (i + 1 / 3) / steps, (j + 1 / 3) / steps))
                weights.append(2 * area / (steps * (steps + 1)))
    return texels, weights


def bake(data: bytes, document: dict[str, Any], pictures: dict[str, bytes], lights: Placed, baked: dict[str, Any],
         processes: int | None = None) -> Layers:
    """The four parts of the light of a scene. `baked` is the block of that name of a light profile."""
    settings = Settings(float(baked["texels_per_metre"]), baked["rays"], baked["bounces"], lights.sky, lights.reach)
    arguments = data, document, pictures, settings, lights
    whole = Lit(*arguments)
    jobs, count = _jobs(whole.charts), processes or os.cpu_count() or 1
    if len(jobs) < 8 or count == 1:
        _start(*arguments)
        results = list(map(_job, jobs))
    else:
        with ProcessPoolExecutor(count, initializer=_start, initargs=arguments) as pool:
            results = list(pool.map(_job, jobs))
    rows = [row for result in results for row in result]
    size = 3 * WIDTH * whole.height
    parts = {name: array("d", bytes(8 * size)) for name in PARTS}
    below = array("d", bytes(8 * size))  # the light of the ground, which a style weighs with the bounce
    names = [sun.name for sun in lights.suns] + [lamp.name for lamp in lights.lamps if lamp.live]
    visibility = {name: array("f", bytes(4 * size // 3)) for name in names}
    meet: set[frozenset[str]] = set()
    for chart, ((suns, live, lamps, seen), gathered) in zip(whole.charts, rows, strict=True):
        for name, values in (("suns", suns), ("live", live), ("lamps", lamps)):
            _put(parts[name], chart, values)
        for place, through in enumerate(seen):
            row, column = divmod(place, chart.size[0])
            texel = (chart.corner[1] + row) * WIDTH + chart.corner[0] + column
            for name, open_part in through.items():
                visibility[name][texel] = open_part
            if len(through) > 1:
                meet |= {frozenset((a, b)) for a in through for b in through if a < b}
        up = min(1.0, max(0.0, (1 + chart.normal()[1]) / 2))
        opened = [look.sky(open_part, lights.contact) for open_part, _ in gathered]
        _put(parts["sky"], chart, list(_spread(chart, [[part * up * v for v in lights.sky] for part in opened])))
        _put(below, chart, list(_spread(chart, [[part * (1 - up) * v for v in lights.ground] for part in opened])))
    albedo = [m.albedo for m in whole.scene.materials]
    given = [parts["suns"], parts["live"], parts["lamps"], parts["sky"], below]
    first = array("d", (sum(each) for each in zip(*given, strict=True)))
    for _ in range(settings.bounces):
        # Each round gathers the first light and the bounce of the round before, so light adds up and is counted once.
        light = array("d", (a + b for a, b in zip(first, parts["bounce"], strict=True)))
        back = array("d", bytes(8 * size))
        for chart, (_, gathered) in zip(whole.charts, rows, strict=True):
            values = []
            for _, met in gathered:
                rgb = [0.0, 0.0, 0.0]
                for texel, material in zip(met[::2], met[1::2], strict=True):
                    for k in range(3):
                        rgb[k] += light[3 * texel + k] * albedo[material][k] / settings.rays
                values.append(rgb)
            _put(back, chart, list(_spread(chart, values)))
        parts["bounce"] = back
    parts["bounce"] = array("d", (a + b for a, b in zip(parts["bounce"], below, strict=True)))
    texels, weights = _measured(whole)
    return Layers(whole.height, parts, texels, weights, _corners(whole), visibility, meet)


def channels(layers: Layers) -> dict[str, str]:
    """A channel for each sun and live lamp. Two whose reach meets never share one: the value of the one would let the other
    shine through a wall."""
    beside = {name: {other for pair in layers.meet if name in pair for other in pair - {name}} for name in layers.visibility}
    chosen: dict[str, str] = {}
    for name in sorted(beside, key=lambda n: (-len(beside[n]), n)):
        free = [c for c in CHANNELS if c not in {chosen.get(other) for other in beside[name]}]
        if not free:
            raise SourceError(f"{name} meets lights in all four channels: fewer lamps may be live, or their ranges must shrink")
        chosen[name] = free[0]
    return dict(sorted(chosen.items()))


def judge(layers: Layers, floor: float, limits: dict[str, Any]) -> tuple[float, float]:
    """The exposure of the level and its key to fill ratio. `floor` is the dark floor of the source, and `limits` the block
    `look` of a light profile. A level outside its limits is refused."""
    suns, live, lamps, sky, bounce = (layers.light(part) for part in PARTS)

    def both(a: Sequence[Rgb], b: Sequence[Rgb]) -> list[Rgb]:
        return [[x + y for x, y in zip(p, q, strict=True)] for p, q in zip(a, b, strict=True)]

    key, fill, allowed = both(both(suns, live), lamps), both(sky, bounce), limits["key_to_fill"]
    ratio = look.key_to_fill(key, fill, layers.weights)
    if not allowed["least"] <= ratio <= allowed["most"]:
        raise SourceError(f"key to fill is {ratio:.2f} and the profile allows {allowed['least']} to {allowed['most']}")
    target = floor * limits["floor"]["match"]
    return look.expose(both(key, fill), layers.weights, limits["floor"]["percentile"], target, limits["ceiling"]), ratio
