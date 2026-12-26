"""Measures the weak light in the air of a level, for the things that move through it. It names no game.

A probe stands every few metres. For six directions it holds what a surface with that normal would get there: the light of
the sky, and the light that the level gives back together with the light of the ground. Suns and lamps are left out, since
the game lights a moving body with those itself. A probe that stands inside a wall sees mostly the backs of surfaces, and
is marked as not valid. A thin plate has two faces in one place, back to back, and neither counts as the back of a wall.
"""

import math
import os
from array import array
from collections.abc import Sequence
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from typing import Any

from core import light_look as look
from core.light_layers import PARTS, Layers, Lit, Placed
from core.light_scene import Vec
from core.raybake import Place, Rgb, Settings
from core.raybake import _turned as turned
from core.rays import across, unit

SIDES: tuple[Vec, ...] = (
    (1.0, 0.0, 0.0), (-1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, -1.0, 0.0), (0.0, 0.0, 1.0), (0.0, 0.0, -1.0))
CORNERS: tuple[Vec, ...] = tuple((x, y, z) for x in (-1.0, 1.0) for y in (-1.0, 1.0) for z in (-1.0, 1.0))
BACKS = 0.25  # a probe that sees more backs than this share stands in a wall
JOB = 64  # probes that one job of a process handles
Probe = tuple[list[Rgb], list[Rgb]]  # the sky and the bounce of the six sides


@dataclass(frozen=True)
class Air:
    origin: Vec
    step: float
    count: tuple[int, int, int]
    probes: list[Probe | None]  # x fastest, then y, then z. None stands in a wall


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


class _Measure:
    def __init__(self, arguments: Any, light: "array[float]") -> None:
        self.lit = Lit(*arguments)
        self.lights: Placed = arguments[4]
        self.where: list[Place] = self.lit.places()
        self.light = light
        self.albedo = [m.albedo for m in self.lit.scene.materials]
        self.thin = _thin([face.corners for face in self.lit.triangles])

    def inside(self, place: Vec) -> bool:
        backs = 0
        for way in SIDES + CORNERS:
            hit = self.lit.tracer.hit(place, way)
            if hit is not None and hit[1] not in self.thin:
                facing = across(*self.lit.triangles[hit[1]].corners)
                backs += sum(a * b for a, b in zip(way, facing, strict=True)) > 0
        return backs > BACKS * len(SIDES + CORNERS)

    def at(self, place: Vec) -> Probe | None:
        if self.inside(place):
            return None
        sky, bounce = [], []
        for number, side in enumerate(SIDES):
            p, q = turned(side, number)
            open_part, back = 0.0, [0.0, 0.0, 0.0]
            for a, b, c in self.lit.directions:
                way = (a * p[0] + b * q[0] + c * side[0], a * p[1] + b * q[1] + c * side[1], a * p[2] + b * q[2] + c * side[2])
                hit = self.lit.tracer.hit(place, way)
                if hit is None:
                    open_part += 1
                    continue
                open_part += min(hit[0] / self.lights.reach, 1.0)
                texel = self.lit.texel(self.where[hit[1]], hit[2], hit[3])
                gives = self.albedo[self.lit.triangles[hit[1]].material]
                back = [have + self.light[3 * texel + k] * gives[k] for k, have in enumerate(back)]
            rays, up = len(self.lit.directions), (1 + side[1]) / 2
            part = look.sky(open_part / rays, self.lights.contact)
            sky.append([part * up * v for v in self.lights.sky])
            bounce.append([v / rays + part * (1 - up) * g for v, g in zip(back, self.lights.ground, strict=True)])
        return sky, bounce


_measure: _Measure | None = None


def _start(arguments: Any, light: "array[float]") -> None:
    global _measure
    _measure = _Measure(arguments, light)


def _job(places: list[Vec]) -> list[Probe | None]:
    if _measure is None:
        raise RuntimeError("the process was not started")
    return [_measure.at(place) for place in places]


def measure(data: bytes, document: dict[str, Any], pictures: dict[str, bytes], lights: Placed, baked: dict[str, Any],
            layers: Layers, step: float, processes: int | None = None) -> Air:
    """The probes of a level that is baked already. The grid covers the box of the level and starts half a step inside."""
    settings = Settings(float(baked["texels_per_metre"]), baked["rays"], 0, lights.sky, lights.reach)
    arguments = data, document, pictures, settings, lights
    light = array("d", (sum(each) for each in zip(*(layers.parts[part] for part in PARTS), strict=True)))
    corners = [p for face in Lit(*arguments).triangles for p in face.corners]
    low, high = ([edge(p[k] for p in corners) for k in range(3)] for edge in (min, max))
    nx, ny, nz = (max(1, math.ceil((b - a) / step)) for a, b in zip(low, high, strict=True))
    x0, y0, z0 = (a + step / 2 for a in low)
    places = [(x0 + step * x, y0 + step * y, z0 + step * z) for z in range(nz) for y in range(ny) for x in range(nx)]
    jobs, count = [places[i : i + JOB] for i in range(0, len(places), JOB)], processes or os.cpu_count() or 1
    if count == 1 or len(jobs) < 4:
        _start(arguments, light)
        found = [probe for job in jobs for probe in _job(job)]
    else:
        with ProcessPoolExecutor(count, initializer=_start, initargs=(arguments, light)) as pool:
            found = [probe for part in pool.map(_job, jobs) for probe in part]
    return Air((x0, y0, z0), step, (nx, ny, nz), found)
