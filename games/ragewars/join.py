"""Joins the still pieces of a Rage Wars level to one glTF file with the vertex light that the game gives them.

The native importer writes each object once and never the whole level. A bake needs the level, so this step places every
piece as the game does. The file is y up, in metres, in the axes of the game world. A piece keeps its own vertices, because
two pieces of one object stand in different light. `COLOR_0` holds the value that a texel is multiplied with.

The models miss the grid of the level by up to 0.19 units, so two neighbours would leave a gap that light leaks through.
The renderer of the game puts each corner near the grid exactly on it, and this step does the same.
"""

import json
import struct
from collections.abc import Callable, Sequence
from dataclasses import dataclass, replace
from typing import Any

from core import SourceError
from core.files import INDICES, Glb, read_png
from core.light_scene import Vec
from games.ragewars import placed, shade

METRES = 0.02
STEP, REACH = 5.12, 0.3  # units of the level grid, and how far from it a corner still moves onto it
MIRROR = 33648  # the glTF code of a texture that repeats mirrored
FORMS = {5126: "f", 5123: "H", 5121: "B", 5125: "I"}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
STILL = [float(n % 5 == 0) for n in range(16)]  # the matrix that moves nothing
Read = Callable[[str], bytes]
CREASE = 0.5  # the cosine between two faces under which the game keeps the edge between them hard
PLANE = 0.9999  # above it two faces lie in one plane, and share their vertices


@dataclass(frozen=True)
class Part:
    """One material of an object, z up as the importer writes it, with only the vertices that its triangles use."""

    material: int
    places: list[Vec]
    normals: list[Vec]
    coordinates: list[tuple[float, float]]
    colours: list[tuple[int, int, int]]
    baked: list[tuple[float, ...]]  # red, green and blue in bytes, then 1 for a vertex that the game lights
    faces: list[tuple[int, int, int]]


@dataclass(frozen=True)
class Model:
    parts: list[Part]
    materials: list[dict[str, Any]]


def across(a: Vec, b: Vec, c: Vec) -> Vec:
    """The normal of a face whose corners turn counter clockwise. Its length is twice the area."""
    u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
    return u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]


def _three(row: Sequence[float]) -> Vec:
    return row[0], row[1], row[2]


def _dot(a: Sequence[float], b: Sequence[float]) -> float:
    return sum(x * y for x, y in zip(a, b, strict=True))


def read_model(data: bytes) -> Model:
    """The parts of one object file of the native importer."""
    if data[:4] != b"glTF":
        raise SourceError("an object file is no glb")
    size = struct.unpack_from("<I", data, 12)[0]
    document, body = json.loads(data[20 : 20 + size]), data[28 + size :]
    held: dict[int, list[tuple[Any, ...]]] = {}

    def read(number: int) -> list[tuple[Any, ...]]:
        if number not in held:
            accessor = document["accessors"][number]
            width, form = WIDTHS[accessor["type"]], FORMS[accessor["componentType"]]
            start = document["bufferViews"][accessor["bufferView"]]["byteOffset"] + accessor.get("byteOffset", 0)
            values = struct.unpack_from(f"<{accessor['count'] * width}{form}", body, start)
            held[number] = [values[n : n + width] for n in range(0, len(values), width)]
        return held[number]

    parts = []
    for part in (p for mesh in document["meshes"] for p in mesh["primitives"]):
        have = part["attributes"]
        whole = [read(have[name]) for name in ("POSITION", "NORMAL", "TEXCOORD_0", "COLOR_0", "_BAKED_LIGHT")]
        corners = [row[0] for row in read(part["indices"])]
        used = sorted(set(corners))
        number = {old: new for new, old in enumerate(used)}
        places, normals, coordinates, colours, baked = ([rows[n] for n in used] for rows in whole)
        faces = [(number[corners[n]], number[corners[n + 1]], number[corners[n + 2]]) for n in range(0, len(corners), 3)]
        parts.append(Part(part["material"], places, normals, coordinates, [(r, g, b) for r, g, b, _ in colours], baked, faces))
    materials, samplers = document["materials"], document["samplers"]  # the importer writes one sampler for each material
    return Model(parts, [row | {"sampler": sampler} for row, sampler in zip(materials, samplers, strict=True)])


def agreement(model: Model) -> tuple[float, float]:
    """The surface whose stored normals look out of its front, and the surface that has stored normals."""
    good = whole = 0.0
    for part in model.parts:
        for a, b, c in part.faces:
            facing = across(part.places[a], part.places[b], part.places[c])
            normal = [sum(part.normals[n][k] for n in (a, b, c)) for k in range(3)]
            size = _dot(facing, facing) ** 0.5
            if size and any(normal):
                whole += size
                good += size if _dot(facing, normal) > 0 else 0
    return good, whole


def _on_grid(at: float) -> float:
    line = round(at / STEP) * STEP
    return line if abs(line - at) <= REACH else at


def weld(matrix: placed.Matrix, point: Vec) -> Vec:
    """A corner in the world, first put on the grid in the scaled frame of its piece and then on the level."""
    total = [0.0, 0.0, 0.0]
    for axis in range(3):
        column = [matrix[r][axis] for r in range(3)]
        scale = _dot(column, column) ** 0.5
        if scale:
            local = _on_grid(point[axis] * scale)
            total = [t + c / scale * local for t, c in zip(total, column, strict=True)]
    x, y, z = (_on_grid(t + matrix[r][3]) for r, t in enumerate(total))
    return x, y, z


def unit_normals(part: Part, matrix: placed.Matrix) -> tuple[list[float], bool]:
    """The normals in the world, and whether the piece is mirrored. A vertex without one takes that of its first face."""
    a, b, c = (_three(row) for row in matrix)
    # the rows of cofactors turn a normal as the matrix turns the surface, for every scale
    turn = [across((0, 0, 0), u, v) for u, v in ((b, c), (c, a), (a, b))]
    mirrored = _dot(a, turn[0]) < 0
    side = -1.0 if mirrored else 1.0
    faces: dict[int, Vec] = {}
    for face in part.faces:
        facing = across(*(part.places[n] for n in face))
        if any(facing):
            for n in face:
                faces.setdefault(n, facing)
    out: list[float] = []
    for n, stored in enumerate(part.normals):
        local = stored if any(stored) else faces.get(n, (0.0, 0.0, 1.0))
        world = [side * _dot(row, local) for row in turn]
        length = _dot(world, world) ** 0.5
        if not length:
            raise SourceError("a piece is flat, so a surface of it has no side")
        out += [v / length for v in world]
    return out, mirrored


def creased(part: Part) -> Part:
    """A part that the game lights itself, with the normals that its lamps meet. Each vertex takes the flat normal of its face,
    and one that faces of several planes share is split. Then the vertices of one place take the sum of the normals that
    stand less than 60 degrees from their own. The stored normals only serve the light of the cartridge."""
    split: list[tuple[int, Vec]] = []
    of: dict[int, list[int]] = {}
    faces: list[tuple[int, int, int]] = []
    for face in part.faces:
        normal = across(*(part.places[n] for n in face))
        length = _dot(normal, normal) ** 0.5
        if length:
            normal = normal[0] / length, normal[1] / length, normal[2] / length
        corners = []
        for n in face:
            at = next((k for k in of.get(n, []) if split[k][1] == normal or _dot(split[k][1], normal) > PLANE), None)
            if at is None:
                at = len(split)
                split.append((n, normal))
                of.setdefault(n, []).append(at)
            corners.append(at)
        faces.append((corners[0], corners[1], corners[2]))
    together: dict[Vec, list[Vec]] = {}
    for n, normal in split:
        together.setdefault(part.places[n], []).append(normal)
    normals = []
    for n, own in split:
        near = [other for other in together[part.places[n]] if _dot(own, other) > CREASE]
        normals.append((sum(v[0] for v in near), sum(v[1] for v in near), sum(v[2] for v in near)) if near else own)
    used = [n for n, _ in split]
    return Part(part.material, [part.places[n] for n in used], normals, [part.coordinates[n] for n in used],
                [part.colours[n] for n in used], [part.baked[n] for n in used], faces)


class Library:
    """The objects and pictures that the pieces of a level share. Each is read once."""

    def __init__(self, read: Read) -> None:
        self.read = read
        self.models: dict[tuple[int, int], Model] = {}
        self.holes: dict[str, bool] = {}

    def model(self, number: int, variant: int) -> Model:
        key = number, variant
        if key not in self.models:
            self.models[key] = read_model(self.read(f"models/{number:04d}" + (f"_{variant:02d}" if variant else "") + ".glb"))
        return self.models[key]

    def has_holes(self, picture: str) -> bool:
        if picture not in self.holes:
            _, _, rgba = read_png(self.read(picture))
            self.holes[picture] = any(alpha < 128 for alpha in rgba[3::4])
        return self.holes[picture]


def _material(library: Library, row: dict[str, Any], variation: int) -> dict[str, Any]:
    """The material of a level mesh. A picture with holes is cut out, because no light passes the rest of it."""
    extras = row.get("extras", {})
    pictures = extras.get("variations", [])
    surface: dict[str, Any] = {"metallicFactor": 0, "roughnessFactor": 1}
    entry: dict[str, Any] = {"name": "plain", "pbrMetallicRoughness": surface, "doubleSided": bool(row.get("doubleSided"))}
    if not pictures:
        surface["baseColorFactor"] = [round(v / 255, 4) for v in extras.get("prim", [255] * 4)]
        return entry
    picture = pictures[variation % len(pictures)]
    entry["name"] = picture.rsplit("/", 1)[-1].removesuffix(".png")
    entry["extras"] = {"image": picture, "frames": pictures, "mirror_s": row["sampler"]["wrapS"] == MIRROR}
    if row.get("alphaMode") == "BLEND":
        entry["extras"]["see_through"] = True
    if library.has_holes(picture):
        entry |= {"alphaMode": "MASK", "alphaCutoff": 0.5}
    return entry


def level_glb(read: Read, level: int) -> tuple[bytes, dict[str, Any]]:
    """The mesh of a level and what it holds. `read` gives a file of the unpacked pack by its path."""
    base = f"levels/{level:04d}"
    info = read(f"{base}/level_info.bin")
    sectors = placed.sectors(info, read(f"{base}/scene_index.bin"))
    actors = placed.directory(read("data/world/scene_geometry.bin"))
    day = None if any(s.volumes for s in sectors) else shade.sun(info)
    library, glb = Library(read), Glb()
    meshes: list[dict[str, Any]] = []
    materials: list[dict[str, Any]] = []
    nodes: list[dict[str, Any]] = []
    known: dict[str, int] = {}
    count = {"pieces": 0, "hidden": 0, "undrawn": 0, "volumes": sum(len(s.volumes) for s in sectors), "triangles": 0,
             "painted": 0}
    good = whole = 0.0

    def material(model: Model, number: int, variation: int) -> int:
        entry = _material(library, model.materials[number], variation)
        key = json.dumps(entry, sort_keys=True)
        if key not in known:
            known[key] = len(materials)
            materials.append(entry)
        return known[key]

    def shape(part: Part, matrix: placed.Matrix) -> tuple[dict[str, int], int, bool]:
        """The attributes and the faces of one part in the world. The swap of y and z is a mirror, which turns faces over."""
        normals, mirrored = unit_normals(part, matrix)
        return {
            "POSITION": glb.add([v * METRES for p in part.places for v in weld(matrix, p)], "VEC3"),
            "NORMAL": glb.add(normals, "VEC3"),
            "TEXCOORD_0": glb.add([v for uv in part.coordinates for v in uv], "VEC2"),
        }, glb.add([n for a, b, c in part.faces for n in ((a, c, b) if mirrored else (a, b, c))], "SCALAR", "u32",
                   INDICES), mirrored

    for place, sector in enumerate(sectors):
        for number, piece in enumerate(sector.pieces):
            variant, variation = (-1, 0) if piece.hidden else placed.look(actors, piece)
            count["hidden"] += piece.hidden
            if variant < 0:
                count["undrawn"] += not piece.hidden
                continue
            model = library.model(piece.object, variant)
            if not model.parts:
                count["undrawn"] += 1
                continue
            primitives, turned = [], False
            for part in model.parts:
                lit = [n for n, light in enumerate(part.baked) if light[3] > 0]
                corners = [(part.places[n], part.normals[n], part.baked[n]) for n in lit]
                colours = list(part.colours)
                count["painted"] += sum(
                    not light[3] and c != (255, 255, 255) for c, light in zip(colours, part.baked, strict=True))
                for n, colour in zip(lit, shade.lights(sector, number, piece, corners, day), strict=True):
                    colours[n] = colour
                part = replace(part, colours=colours)
                if lit:
                    part = creased(part)
                attributes, faces, turned = shape(part, piece.matrix)
                attributes["COLOR_0"] = glb.add([v for c in part.colours for v in (*c, 255)], "VEC4", "u8")
                glb.accessors[attributes["COLOR_0"]]["normalized"] = True
                primitives.append({"attributes": attributes, "indices": faces,
                                   "material": material(model, part.material, variation)})
                count["triangles"] += len(part.faces)
            nodes.append({"mesh": len(meshes), "matrix": STILL, "extras": {
                "sector": place, "prop": number, "object": piece.object, "variant": variant, "turned": turned,
                "corners": 3 * sum(len(part.faces) for part in model.parts)}})
            meshes.append({"name": f"object{piece.object:04d}", "primitives": primitives})
            count["pieces"] += 1
            a, b = agreement(model)
            good, whole = good + a, whole + b
    if not nodes:
        raise SourceError(f"level {level} draws no still piece")
    share = round(good / whole, 4) if whole else 1.0
    if share < 0.5:
        raise SourceError(f"only {share} of level {level} shows its front where its normals point")
    nodes.append({"name": "level", "children": list(range(len(nodes)))})
    data = glb.finish(scene=0, scenes=[{"nodes": [len(nodes) - 1]}], nodes=nodes, meshes=meshes, materials=materials)
    return data, {**count, "front": share, "sun": day is not None}
