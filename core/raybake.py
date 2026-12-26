"""Bakes the light of a still level into one image, with rays, while its pack is built. It names no game.

The bake lights every surface with the lamps of the light scene and their soft shadows, then with the light that other
surfaces give back, then with a weak light from all sides that corners and gaps hold off. Light adds up as linear light. The
image holds the square root of it, the value that a pixel of a texture is multiplied by.

The level keeps the mood of its own game: one number scales all light so that the mean brightness of the level, over its
area, is the one that the light of the source gives it. A shoulder holds every texel below 1, so no surface ever shows
brighter than its texture.

`lightmap.bin` is little endian: the magic `MTLU`, the version 1, the number of corners, then the image coordinates of
each corner, two floats, for each triangle of each instance in the order of the light scene.
"""

import os
import struct
from array import array
from collections.abc import Callable, Iterable, Sequence
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import png, read_png
from core.light_scene import Lamp, Vec, decode
from core.rays import Alpha, Face, Tracer, across, faces, unit

MAGIC, VERSION = b"MTLU", 1
WIDTH = 1024  # texels of a row of the image
HIGHEST = 4096
FLAT = 0.999  # the least cosine between two triangles of one chart
LIFT = 0.01  # metres from the surface at which a ray starts, so it does not hit its own triangle
COARSE = 4  # texels between two places at which the light of other surfaces is gathered
BALL = ((1.0, 1.0, 1.0), (1.0, -1.0, -1.0), (-1.0, 1.0, -1.0), (-1.0, -1.0, 1.0))  # corners of the lamp, times 3 ** -0.5
LUMA = (0.2126, 0.7152, 0.0722)
JOB = 256  # places that one job of a process handles
STEPS = 16  # places along an edge of a large triangle at which its brightness is measured
Rgb = list[float]


@dataclass(frozen=True)
class Settings:
    """`ambient` is linear light. `reach` is the distance in metres within which a surface holds it off."""

    texels_per_metre: float
    rays: int
    bounces: int
    ambient: Vec
    reach: float


@dataclass(frozen=True)
class Chart:
    """Triangles of one instance that lie in one plane and share edges, with their place in the image."""

    members: list[int]
    axes: tuple[Vec, Vec]
    low: tuple[float, float]
    scale: tuple[float, float]  # texels for each metre along each axis
    size: tuple[int, int]
    corner: tuple[int, int]

    def normal(self) -> Vec:
        return across((0.0, 0.0, 0.0), *self.axes)


Place = tuple[Chart, list[tuple[float, float]]]  # the chart of a triangle and the texels of its corners in it


def _dot(a: Vec, b: Vec) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _groups(triangles: Sequence[Face]) -> list[list[int]]:
    """Joins the triangles of one instance over shared edges where they lie in one plane."""
    parent = list(range(len(triangles)))

    def top(i: int) -> int:
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    normals = [unit(across(*face.corners)) for face in triangles]
    edges: dict[Any, list[int]] = {}
    for i, face in enumerate(triangles):
        a, b, c = face.corners
        for edge in ((a, b), (b, c), (c, a)):
            edges.setdefault((face.instance, *sorted(edge)), []).append(i)
    for sharing in edges.values():
        for i in sharing:
            # A thin wall has the triangles of both its sides on one edge. Three that face one way lie on each other.
            same = [k for k in sharing if _dot(normals[i], normals[k]) > FLAT]
            if len(same) == 2:
                one, other = sorted(top(k) for k in same)
                parent[other] = one
    found: dict[int, list[int]] = {}
    for i in range(len(triangles)):
        found.setdefault(top(i), []).append(i)
    return list(found.values())


def charts(triangles: Sequence[Face], density: float) -> tuple[list[Chart], int]:
    """The charts and the height of the image. A chart has a texel in the middle of its border on each side, so the
    renderer may blend neighbours and never reads another chart."""
    flat = []
    for members in _groups(triangles):
        largest = max(members, key=lambda i: _dot(across(*triangles[i].corners), across(*triangles[i].corners)))
        first, second = _along([triangles[i].corners for i in members], unit(across(*triangles[largest].corners)))
        us = [_dot(p, first) for i in members for p in triangles[i].corners]
        vs = [_dot(p, second) for i in members for p in triangles[i].corners]
        wide, tall = max(us) - min(us), max(vs) - min(vs)
        size = int(wide * density) + 2, int(tall * density) + 2
        if size[0] > WIDTH:
            raise SourceError(f"a wall of {wide:.0f} metres does not fit the light image")
        scale = (size[0] - 1) / wide if wide > 1e-6 else 0.0, (size[1] - 1) / tall if tall > 1e-6 else 0.0
        flat.append((members, (first, second), (min(us), min(vs)), scale, size))
    out: list[Chart | None] = [None] * len(flat)
    x = y = row = 0
    for i in sorted(range(len(flat)), key=lambda i: (-flat[i][4][1], -flat[i][4][0], i)):
        members, axes, low, scale, size = flat[i]
        if x + size[0] > WIDTH:
            x, y, row = 0, y + row, 0
        out[i] = Chart(members, axes, low, scale, size, (x, y))
        x, row = x + size[0], max(row, size[1])
    height = y + row
    if not flat or height > HIGHEST:
        raise SourceError(f"the light image would be {height} texels high")
    return [chart for chart in out if chart], height


def _along(faces: Sequence[Sequence[Vec]], normal: Vec) -> tuple[Vec, Vec]:
    """Two axes of a wall. The first runs along the side that gives the smallest rectangle around it, so the texels of a
    square wall follow its sides and not the diagonal that its two triangles share. Of equal ones the longest side wins."""
    points = sorted({p for corners in faces for p in corners})
    best, chosen = (float("inf"), 0.0), None
    for corners in faces:
        for a, b in zip(corners, (*corners[1:], corners[0]), strict=True):
            way = b[0] - a[0], b[1] - a[1], b[2] - a[2]
            if not any(way):
                continue
            first = unit(way)
            second = unit(across((0.0, 0.0, 0.0), normal, first))
            us, vs = [_dot(p, first) for p in points], [_dot(p, second) for p in points]
            size = round((max(us) - min(us)) * (max(vs) - min(vs)), 6), -round(_dot(way, way), 6)
            if size < best:
                best, chosen = size, (first, second)
    if chosen is None:
        raise SourceError("a wall has no side with a length")
    return chosen


def _nearest(u: float, v: float, triangle: Sequence[tuple[float, float]]) -> tuple[float, tuple[float, float, float]]:
    """How far a place lies outside of a triangle in the plane, squared, and the weights of its nearest place in it."""
    (ax, ay), (bx, by), (cx, cy) = triangle
    area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
    if area:
        second = ((u - ax) * (cy - ay) - (cx - ax) * (v - ay)) / area
        third = ((bx - ax) * (v - ay) - (u - ax) * (by - ay)) / area
        if second >= 0 and third >= 0 and second + third <= 1:
            return 0.0, (1 - second - third, second, third)
    best, weights = 1e30, (1.0, 0.0, 0.0)
    for i in range(3):
        (px, py), (qx, qy) = triangle[i], triangle[(i + 1) % 3]
        long = (qx - px) * (qx - px) + (qy - py) * (qy - py)
        part = min(max(((u - px) * (qx - px) + (v - py) * (qy - py)) / long, 0.0), 1.0) if long else 0.0
        away = (px + (qx - px) * part - u) ** 2 + (py + (qy - py) * part - v) ** 2
        if away < best:
            row = [0.0, 0.0, 0.0]
            row[i], row[(i + 1) % 3] = 1 - part, part
            best, weights = away, (row[0], row[1], row[2])
    return best, weights


def _surface(chart: Chart, triangles: Sequence[Face]) -> Callable[[float, float], tuple[Vec, Vec]]:
    """Gives the place and the normal under a texel. A texel outside of the triangles takes their nearest place."""
    planes = [[(_dot(p, chart.axes[0]), _dot(p, chart.axes[1])) for p in triangles[i].corners] for i in chart.members]

    def at(x: float, y: float) -> tuple[Vec, Vec]:
        u = chart.low[0] + (x / chart.scale[0] if chart.scale[0] else 0.0)
        v = chart.low[1] + (y / chart.scale[1] if chart.scale[1] else 0.0)
        best, weights, member = 1e30, (1.0, 0.0, 0.0), chart.members[0]
        for number, plane in zip(chart.members, planes, strict=True):
            away, have = _nearest(u, v, plane)
            if away < best:
                best, weights, member = away, have, number
                if not away:
                    break
        face = triangles[member]
        # A hundredth of the way to the middle, so a ray from a border does not start in the wall that meets it there.
        a, b, c = (0.99 * w + 0.01 / 3 for w in weights)
        (px, py, pz), (qx, qy, qz) = (
            (a * p[0] + b * q[0] + c * r[0], a * p[1] + b * q[1] + c * r[1], a * p[2] + b * q[2] + c * r[2])
            for p, q, r in (face.corners, face.normals))
        flat = unit(across(*face.corners))
        smooth = unit((qx, qy, qz))
        if _dot(smooth, flat) <= 0:
            smooth = flat
        return (px + flat[0] * LIFT, py + flat[1] * LIFT, pz + flat[2] * LIFT), smooth

    return at


def hemisphere(count: int) -> list[Vec]:
    """Directions around +z, more of them where the cosine is large, so every ray counts the same. The points of a Halton
    sequence that fall in the unit disc are lifted onto the ball."""
    out: list[Vec] = []
    index = 0
    while len(out) < count:
        index += 1
        x, y = (2 * _halton(index, base) - 1 for base in (2, 3))
        left = 1 - x * x - y * y
        if left > 0:
            out.append((x, y, left ** 0.5))
    return out


def _halton(index: int, base: int) -> float:
    out, part = 0.0, 1.0
    while index:
        part /= base
        index, digit = divmod(index, base)
        out += part * digit
    return out


def _turned(normal: Vec, turn: int) -> tuple[Vec, Vec]:
    """Two axes across the normal, turned by one of 16 steps, so that neighbours do not use the same rays."""
    x, y, z = normal
    sign = 1.0 if z >= 0 else -1.0
    a = -1 / (sign + z)
    b = x * y * a
    p, q = (1 + sign * x * x * a, sign * b, -sign * x), (b, sign + y * y * a, -y)
    s, c = 2 * _halton(turn + 1, 2) - 1, 2 * _halton(turn + 1, 3) - 1
    long = (s * s + c * c) ** 0.5 or 1.0
    s, c = (s / long, c / long) if s or c else (0.0, 1.0)
    return ((c * p[0] + s * q[0], c * p[1] + s * q[1], c * p[2] + s * q[2]),
            (c * q[0] - s * p[0], c * q[1] - s * p[1], c * q[2] - s * p[2]))


class Worker:
    """What each process holds: the triangles, their tree and the lamps."""

    def __init__(self, data: bytes, document: dict[str, Any], pictures: dict[str, bytes], settings: Settings) -> None:
        self.scene = decode(data, document)
        self.settings = settings
        self.triangles = faces(self.scene)
        alphas: list[Alpha | None] = []
        for material in self.scene.materials:
            if material.cutout and material.image:
                width, height, rgba = read_png(pictures[material.image])
                alphas.append(Alpha(width, height, bytes(value >= 128 for value in rgba[3::4])))
            else:
                alphas.append(None)
        self.tracer = Tracer(self.triangles, alphas, [m.mirror for m in self.scene.materials])
        self.charts, self.height = charts(self.triangles, settings.texels_per_metre)
        self.directions = hemisphere(settings.rays)

    def lamp(self, lamp: Lamp, place: Vec, normal: Vec, flat: Vec) -> float:
        """The light of one lamp, before its colour: four rays to its corners, each with its cosine. A ray that starts behind
        the wall, whose own normal is `flat`, is blocked: a rounded normal leans over the rim and would let it in."""
        way = (lamp.position[0] - place[0], lamp.position[1] - place[1], lamp.position[2] - place[2])
        square = _dot(way, way)
        if square >= lamp.range * lamp.range:
            return 0.0
        fade = square / (lamp.range * lamp.range)
        strength = lamp.intensity * (1 - fade * fade) ** 2 / (square + lamp.radius * lamp.radius)
        size, total = lamp.radius * 3 ** -0.5, 0.0
        for x, y, z in BALL:
            ray = (way[0] + x * size, way[1] + y * size, way[2] + z * size)
            cosine = _dot(ray, normal)
            if cosine > 0 and _dot(ray, flat) > 0 and self.tracer.hit(place, ray, 1.0, True) is None:
                total += cosine / _dot(ray, ray) ** 0.5
        return strength * total / len(BALL)

    def direct(self, chart: Chart) -> list[Rgb]:
        """The light of the lamps on each texel of a chart, row by row."""
        surface, flat = _surface(chart, self.triangles), chart.normal()
        out = []
        for y in range(chart.size[1]):
            for x in range(chart.size[0]):
                place, normal = surface(x, y)
                rgb = [0.0, 0.0, 0.0]
                for lamp in self.scene.lamps:
                    light = self.lamp(lamp, place, normal, flat)
                    if light:
                        rgb = [have + light * part for have, part in zip(rgb, lamp.color, strict=True)]
                out.append(rgb)
        return out

    def texel(self, where: Place, u: float, v: float) -> int:
        """The texel under a place of a triangle."""
        chart, ((ax, ay), (bx, by), (cx, cy)) = where
        x = min(int(ax + (bx - ax) * u + (cx - ax) * v + 0.5), chart.size[0] - 1)
        y = min(int(ay + (by - ay) * u + (cy - ay) * v + 0.5), chart.size[1] - 1)
        return (chart.corner[1] + max(y, 0)) * WIDTH + chart.corner[0] + max(x, 0)

    def gather(self, chart: Chart, where: Sequence[Place]) -> list[tuple[float, list[int]]]:
        """For each coarse place of a chart: how open it is, and the texel and material that each ray meets."""
        surface = _surface(chart, self.triangles)
        out = []
        for y in coarse(chart.size[1]):
            for x in coarse(chart.size[0]):
                place, normal = surface(x, y)
                p, q = _turned(normal, (5 * (x // COARSE) + 3 * (y // COARSE)) % 16)
                open_part, met = 0.0, []
                for a, b, c in self.directions:
                    way = (a * p[0] + b * q[0] + c * normal[0], a * p[1] + b * q[1] + c * normal[1],
                           a * p[2] + b * q[2] + c * normal[2])
                    hit = self.tracer.hit(place, way)
                    if hit is None:
                        open_part += 1
                        continue
                    open_part += min(hit[0] / self.settings.reach, 1.0)
                    met += [self.texel(where[hit[1]], hit[2], hit[3]), self.triangles[hit[1]].material]
                out.append((open_part / len(self.directions), met))
        return out

    def places(self) -> list[Place]:
        """For each triangle its chart and the texel coordinates of its corners in the chart."""
        out: list[Any] = [None] * len(self.triangles)
        for chart in self.charts:
            for i in chart.members:
                out[i] = chart, [((_dot(p, chart.axes[0]) - chart.low[0]) * chart.scale[0],
                                  (_dot(p, chart.axes[1]) - chart.low[1]) * chart.scale[1]) for p in self.triangles[i].corners]
        return out


def coarse(size: int) -> list[int]:
    """The coarse places of a row. A small row has one in its middle."""
    if size <= COARSE:
        return [size // 2]
    steps = -(-(size - 1) // COARSE)
    return [i * (size - 1) // steps for i in range(steps + 1)]


_worker: tuple[Worker, list[Place]] | None = None


def _start(*arguments: Any) -> None:
    global _worker
    worker = Worker(*arguments)
    _worker = worker, worker.places()


def _job(numbers: list[int]) -> list[tuple[list[Rgb], list[tuple[float, list[int]]]]]:
    if _worker is None:
        raise SourceError("a bake process did not start")
    worker, where = _worker
    return [(worker.direct(worker.charts[i]), worker.gather(worker.charts[i], where)) for i in numbers]


def _jobs(all_charts: Sequence[Chart]) -> list[list[int]]:
    out: list[list[int]] = [[]]
    size = 0
    for i, chart in enumerate(all_charts):
        if size >= JOB:
            out.append([])
            size = 0
        out[-1].append(i)
        size += chart.size[0] * chart.size[1]
    return out


def _spread(chart: Chart, values: Sequence[Rgb]) -> Iterable[Rgb]:
    """The values of the coarse places, blended over every texel of the chart."""
    columns, rows = coarse(chart.size[0]), coarse(chart.size[1])

    def between(steps: list[int], at: int) -> tuple[int, int, float]:
        if len(steps) == 1:
            return 0, 0, 0.0
        i = max(k for k, step in enumerate(steps[:-1]) if step <= at)
        return i, i + 1, (at - steps[i]) / (steps[i + 1] - steps[i])

    across_row = [between(columns, x) for x in range(chart.size[0])]
    for y in range(chart.size[1]):
        top, bottom, down = between(rows, y)
        for left, right, part in across_row:
            corners = [values[r * len(columns) + c] for r, c in ((top, left), (top, right), (bottom, left), (bottom, right))]
            weights = ((1 - part) * (1 - down), part * (1 - down), (1 - part) * down, part * down)
            yield [sum(w * corner[k] for w, corner in zip(weights, corners, strict=True)) for k in range(3)]


@dataclass(frozen=True)
class Baked:
    """The image, the coordinates of the corners in it, and how the light was scaled."""

    width: int
    height: int
    image: bytes
    corners: bytes
    exposure: float
    mean: float


def _shoulder(value: float) -> float:
    """Dark light stays as it is, and bright light nears 1 and never gets there."""
    return value / (1 + value)


def _brightness(light: Sequence[float], exposure: float) -> float:
    """How bright the light shows, from 0 to 1."""
    return sum(part * _shoulder(exposure * value) ** 0.5 for part, value in zip(LUMA, light, strict=True))


def expose(lights: Sequence[Rgb], weights: Sequence[float], target: float) -> float:
    """The exposure at which the weighted mean brightness is the target."""
    if not 0 < target < 1 or not any(any(rgb) for rgb in lights):
        raise SourceError(f"no exposure gives the level a mean brightness of {target}")
    low, high = 0.0, 1.0

    def mean(exposure: float) -> float:
        total = sum(weight * _brightness(rgb, exposure) for rgb, weight in zip(lights, weights, strict=True))
        return total / sum(weights)

    while mean(high) < target:
        low, high = high, 2 * high
        if high > 1e9:
            raise SourceError("the lamps reach too little of the level to give it the brightness of its source")
    for _ in range(30):
        middle = (low + high) / 2
        if mean(middle) < target:
            low = middle
        else:
            high = middle
    return (low + high) / 2


def bake(data: bytes, document: dict[str, Any], pictures: dict[str, bytes], settings: Settings,
         source: Callable[[Vec], Vec]) -> Baked:
    """The light image of a scene in its two files. `source` gives the light of the source game for a normal, as the value
    that it multiplies a texture by."""
    whole = Worker(data, document, pictures, settings)
    jobs = _jobs(whole.charts)
    arguments = data, document, pictures, settings
    if len(jobs) < 8:
        _start(*arguments)
        results = list(map(_job, jobs))
    else:
        with ProcessPoolExecutor(os.cpu_count(), initializer=_start, initargs=arguments) as pool:
            results = list(pool.map(_job, jobs))
    rows = [row for result in results for row in result]

    size = 3 * WIDTH * whole.height
    lamps = array("d", bytes(8 * size))
    for chart, (direct, _) in zip(whole.charts, rows, strict=True):
        _put(lamps, chart, direct)
    albedo = [m.albedo for m in whole.scene.materials]
    light = lamps
    for bounce in range(settings.bounces + 1):
        # Each round starts from the lamps again and adds what the light of the round before gives back.
        after = array("d", lamps)
        for chart, (_, gathered) in zip(whole.charts, rows, strict=True):
            values = []
            for open_part, met in gathered:
                rgb = [open_part * settings.ambient[k] for k in range(3)]
                if bounce:
                    for texel, material in zip(met[::2], met[1::2], strict=True):
                        for k in range(3):
                            rgb[k] += light[3 * texel + k] * albedo[material][k] / settings.rays
                values.append(rgb)
            _put(after, chart, list(_spread(chart, values)))
        light = after

    lights, weights, target, total = [], [], 0.0, 0.0
    for face, where in zip(whole.triangles, whole.places(), strict=True):
        cross = across(*face.corners)
        area = _dot(cross, cross) ** 0.5
        if area < 1e-9:
            continue
        steps = min(int(area ** 0.5) + 1, STEPS)
        for i in range(steps):
            for j in range(steps - i):
                texel = whole.texel(where, (i + 1 / 3) / steps, (j + 1 / 3) / steps)
                lights.append([light[3 * texel + k] for k in range(3)])
                weights.append(2 * area / (steps * (steps + 1)))
        a, b, c = face.normals
        shown = source(unit((a[0] + b[0] + c[0], a[1] + b[1] + c[1], a[2] + b[2] + c[2])))
        target += area * sum(part * min(value, 1.0) for part, value in zip(LUMA, shown, strict=True))
        total += area
    target /= total
    exposure = expose(lights, weights, target)
    pixels = bytearray(b"\0\0\0\xff" * (WIDTH * whole.height))
    for i in range(WIDTH * whole.height):
        for k in range(3):
            pixels[4 * i + k] = int(255 * _shoulder(exposure * light[3 * i + k]) ** 0.5 + 0.5)
    return Baked(WIDTH, whole.height, png(WIDTH, whole.height, bytes(pixels)), _corners(whole), exposure, target)


def _put(image: "array[float]", chart: Chart, values: Sequence[Rgb]) -> None:
    """Adds the texels of a chart to the image."""
    at = 0
    for y in range(chart.size[1]):
        start = 3 * ((chart.corner[1] + y) * WIDTH + chart.corner[0])
        for x in range(chart.size[0]):
            for k in range(3):
                image[start + 3 * x + k] += values[at][k]
            at += 1


def _corners(worker: Worker) -> bytes:
    """`lightmap.bin`."""
    out = array("f")
    for chart, plane in worker.places():
        for x, y in plane:
            out.append((chart.corner[0] + x + 0.5) / WIDTH)
            out.append((chart.corner[1] + y + 0.5) / worker.height)
    return struct.pack("<4sII", MAGIC, VERSION, len(out) // 2) + struct.pack(f"<{len(out)}f", *out)
