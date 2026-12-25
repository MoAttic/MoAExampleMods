"""Traces rays through the triangles of a light scene. It uses no trigonometry, so every machine gets the same bits.

A tree of boxes holds the triangles. Its nodes are pairs of children, and a ray only opens a box that it enters. A cut out
pixel of an image lets a ray pass.
"""

from collections.abc import Sequence
from dataclasses import dataclass

from core.light_scene import MOVING, Scene, Vec

LEAF = 4  # triangles, the most in one leaf
FAR = 1e30
SMALLEST = 1e-12


@dataclass(frozen=True)
class Alpha:
    """Where an image is solid: one byte for each pixel, 1 for solid."""

    width: int
    height: int
    solid: bytes


@dataclass(frozen=True)
class Face:
    """One triangle of one instance, in metres."""

    corners: tuple[Vec, Vec, Vec]
    normals: tuple[Vec, Vec, Vec]
    coordinates: tuple[tuple[float, float], ...]
    material: int
    instance: int
    moving: bool


def unit(v: Vec) -> Vec:
    length = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) ** 0.5
    return (v[0] / length, v[1] / length, v[2] / length) if length > SMALLEST else (0.0, 0.0, 0.0)


def across(a: Vec, b: Vec, c: Vec) -> Vec:
    ux, uy, uz, vx, vy, vz = b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]
    return uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx


def faces(scene: Scene) -> list[Face]:
    """Every triangle of every instance. A normal turns by the cofactors of the matrix, so an uneven scale keeps it right."""
    out = []
    for number, instance in enumerate(scene.instances):
        m, mesh = instance.matrix, scene.meshes[instance.mesh]
        rows = (m[0:3], m[4:7], m[8:11])
        cofactors = [[rows[(r + 1) % 3][(c + 1) % 3] * rows[(r + 2) % 3][(c + 2) % 3]
                      - rows[(r + 1) % 3][(c + 2) % 3] * rows[(r + 2) % 3][(c + 1) % 3] for c in range(3)] for r in range(3)]
        points: list[Vec] = []
        turned: list[Vec] = []
        for i in range(mesh.first_vertex, mesh.first_vertex + mesh.vertices):
            x, y, z = scene.positions[3 * i : 3 * i + 3]
            points.append((m[0] * x + m[1] * y + m[2] * z + m[3], m[4] * x + m[5] * y + m[6] * z + m[7],
                           m[8] * x + m[9] * y + m[10] * z + m[11]))
            x, y, z = scene.normals[3 * i : 3 * i + 3]
            a, b, c = (row[0] * x + row[1] * y + row[2] * z for row in cofactors)
            turned.append(unit((a, b, c)))
        for t in range(mesh.first_triangle, mesh.first_triangle + mesh.triangles):
            a, b, c = scene.indices[3 * t : 3 * t + 3]
            uv = tuple((scene.coordinates[2 * (mesh.first_vertex + i)], scene.coordinates[2 * (mesh.first_vertex + i) + 1])
                       for i in (a, b, c))
            out.append(Face((points[a], points[b], points[c]), (turned[a], turned[b], turned[c]), uv, scene.material_of[t],
                            number, bool(instance.flags & MOVING)))
    return out


class Tracer:
    """The still triangles of a scene. A moving one casts no shadow, since the bake does not know where it stands."""

    def __init__(self, triangles: Sequence[Face], alphas: Sequence[Alpha | None], mirrors: Sequence[bool]) -> None:
        self.rows: list[tuple[float, ...]] = []
        self.number: list[int] = []
        self.holes: list[tuple[Alpha, bool, tuple[tuple[float, float], ...]] | None] = []
        self.nodes: list[tuple[float, ...]] = []
        boxes = []
        for number, face in enumerate(triangles):
            a, b, c = face.corners
            normal = across(a, b, c)
            if face.moving or normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] < SMALLEST:
                continue
            low = tuple(min(p[k] for p in face.corners) for k in range(3))
            high = tuple(max(p[k] for p in face.corners) for k in range(3))
            boxes.append((low, high, number))
        self.root = self._split(boxes, triangles, alphas, mirrors) if boxes else 0
        self.empty = not boxes

    def _leaf(self, boxes: Sequence[tuple[tuple[float, ...], tuple[float, ...], int]], triangles: Sequence[Face],
              alphas: Sequence[Alpha | None], mirrors: Sequence[bool]) -> int:
        """Leaves are negative: the first row and the count in one number."""
        first = len(self.rows)
        for _, _, number in boxes:
            face = triangles[number]
            a, b, c = face.corners
            self.rows.append((*a, b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]))
            self.number.append(number)
            alpha = alphas[face.material]
            self.holes.append(None if alpha is None else (alpha, mirrors[face.material], face.coordinates))
        return -(first * (LEAF + 1) + len(boxes)) - 1

    def _split(self, boxes: list[tuple[tuple[float, ...], tuple[float, ...], int]], triangles: Sequence[Face],
               alphas: Sequence[Alpha | None], mirrors: Sequence[bool]) -> int:
        """Halves the triangles along the axis on which their middles lie furthest apart."""
        if len(boxes) <= LEAF:
            return self._leaf(boxes, triangles, alphas, mirrors)
        spread = [max(b[0][k] + b[1][k] for b in boxes) - min(b[0][k] + b[1][k] for b in boxes) for k in range(3)]
        axis = spread.index(max(spread))
        boxes = sorted(boxes, key=lambda b: (b[0][axis] + b[1][axis], b[2]))
        half = len(boxes) // 2
        pair: list[float] = []
        children = []
        for part in (boxes[:half], boxes[half:]):
            pair += [min(b[0][k] for b in part) for k in range(3)] + [max(b[1][k] for b in part) for k in range(3)]
            children.append(self._split(part, triangles, alphas, mirrors))
        self.nodes.append((*pair, *children))
        return len(self.nodes) - 1

    def _passes(self, row: int, u: float, v: float) -> bool:
        """Whether the ray goes through a hole of the image."""
        hole = self.holes[row]
        if hole is None:
            return False
        alpha, mirror, ((s0, t0), (s1, t1), (s2, t2)) = hole
        s, t = s0 + (s1 - s0) * u + (s2 - s0) * v, t0 + (t1 - t0) * u + (t2 - t0) * v
        if mirror and int(s // 1) & 1:
            s = 1 - s % 1
        x, y = int(s % 1 * alpha.width) % alpha.width, int(t % 1 * alpha.height) % alpha.height
        return not alpha.solid[y * alpha.width + x]

    def hit(self, origin: Vec, way: Vec, reach: float = FAR, any_hit: bool = False) -> tuple[float, int, float, float] | None:
        """The distance, the triangle and the place in it of the nearest hit, or of any hit. `way` need not be a unit."""
        if self.empty:
            return None
        ox, oy, oz = origin
        dx, dy, dz = way
        ix, iy, iz = 1 / dx if dx else FAR, 1 / dy if dy else FAR, 1 / dz if dz else FAR
        nodes, rows = self.nodes, self.rows
        found, best = None, reach
        stack = [self.root]
        while stack:
            at = stack.pop()
            if at < 0:
                first, count = divmod(-at - 1, LEAF + 1)
                for row in range(first, first + count):
                    ax, ay, az, ux, uy, uz, vx, vy, vz = rows[row]
                    px, py, pz = dy * vz - dz * vy, dz * vx - dx * vz, dx * vy - dy * vx
                    det = ux * px + uy * py + uz * pz
                    if -SMALLEST < det < SMALLEST:
                        continue
                    sx, sy, sz = ox - ax, oy - ay, oz - az
                    u = (sx * px + sy * py + sz * pz) / det
                    if u < 0 or u > 1:
                        continue
                    qx, qy, qz = sy * uz - sz * uy, sz * ux - sx * uz, sx * uy - sy * ux
                    v = (dx * qx + dy * qy + dz * qz) / det
                    if v < 0 or u + v > 1:
                        continue
                    t = (vx * qx + vy * qy + vz * qz) / det
                    if 0 < t < best and not self._passes(row, u, v):
                        best, found = t, (t, self.number[row], u, v)
                        if any_hit:
                            return found
                continue
            x0, y0, z0, x1, y1, z1, a0, b0, c0, a1, b1, c1, left, right = nodes[at]
            n, f = (x0 - ox) * ix, (x1 - ox) * ix
            if n > f:
                n, f = f, n
            p, q = (y0 - oy) * iy, (y1 - oy) * iy
            if p > q:
                p, q = q, p
            n, f = p if p > n else n, q if q < f else f
            p, q = (z0 - oz) * iz, (z1 - oz) * iz
            if p > q:
                p, q = q, p
            n, f = p if p > n else n, q if q < f else f
            open_left = n <= f and f >= 0 and n < best
            m, g = (a0 - ox) * ix, (a1 - ox) * ix
            if m > g:
                m, g = g, m
            p, q = (b0 - oy) * iy, (b1 - oy) * iy
            if p > q:
                p, q = q, p
            m, g = p if p > m else m, q if q < g else g
            p, q = (c0 - oz) * iz, (c1 - oz) * iz
            if p > q:
                p, q = q, p
            m, g = p if p > m else m, q if q < g else g
            open_right = m <= g and g >= 0 and m < best
            if open_left and open_right:  # the nearer child goes last on the stack, so it is opened first
                stack += (int(right), int(left)) if n <= m else (int(left), int(right))
            elif open_left:
                stack.append(int(left))
            elif open_right:
                stack.append(int(right))
        return found
