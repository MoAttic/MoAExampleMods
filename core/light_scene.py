"""The light scene of a level: its indexed triangles, its materials and the lamps that light them. It names no game.

One scene feeds both ways to light a level. The bake of `core.raybake` reads it while a pack is built, and a renderer that
traces rays on the graphics card reads the same two files. So nothing in it belongs to the bake alone.

`light_scene.bin` is little endian and holds, after a header of the magic `MTLS`, the version 1 and six counts:

1. positions, three floats for each vertex, in the units of the mesh
2. normals, three floats for each vertex
3. texture coordinates, two floats for each vertex
4. indices, three u32 for each triangle, counted from the first vertex of the mesh
5. the material of each triangle, one u32
6. meshes, four u32: first vertex, vertices, first triangle, triangles. One mesh is one bottom level structure
7. instances, a matrix of three rows of four floats to metres, then the mesh and the flags. One is one entry of the top level

The matrix has the layout of VkTransformMatrixKHR. The flag MOVING marks a part that the game moves, so it casts no baked
shadow. `light_scene.json` holds the materials in their order and the lamps.
"""

import json
import struct
from array import array
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import read_png

MAGIC, VERSION = b"MTLS", 1
HEADER = struct.Struct("<4sI6I")
INSTANCE = struct.Struct("<12f2I")
MOVING = 1
Vec = tuple[float, float, float]


@dataclass(frozen=True)
class Material:
    """`albedo` is the mean share of light that the surface gives back, for each colour, as linear light."""

    name: str
    image: str | None
    albedo: Vec
    metallic: float
    roughness: float
    cutout: bool
    mirror: bool


@dataclass(frozen=True)
class Lamp:
    """A small ball that shines. At `d` metres a surface that faces it gets intensity / (d * d + radius * radius)."""

    position: Vec
    color: Vec
    intensity: float
    radius: float
    range: float


@dataclass(frozen=True)
class Mesh:
    first_vertex: int
    vertices: int
    first_triangle: int
    triangles: int


@dataclass(frozen=True)
class Instance:
    matrix: tuple[float, ...]
    mesh: int
    flags: int


@dataclass(frozen=True)
class Scene:
    positions: Sequence[float]
    normals: Sequence[float]
    coordinates: Sequence[float]
    indices: Sequence[int]
    material_of: Sequence[int]
    meshes: list[Mesh]
    instances: list[Instance]
    materials: list[Material]
    lamps: list[Lamp]


def _mean(data: bytes) -> tuple[Vec, bool]:
    """The mean linear colour of the solid pixels of a PNG, and whether some pixel is no solid one. A stored value is
    taken as the square root of its light, which needs no power function, so every machine gets the same bits."""
    _, _, rgba = read_png(data)
    sums, solid = [0, 0, 0], 0
    for at in range(0, len(rgba), 4):
        if rgba[at + 3] >= 128:
            solid += 1
            for k in range(3):
                sums[k] += rgba[at + k] * rgba[at + k]
    if not solid:
        return (0.0, 0.0, 0.0), True
    red, green, blue = (value / (solid * 65025) for value in sums)
    return (red, green, blue), 4 * solid < len(rgba)


def from_glb(glb: bytes, files: dict[str, bytes], lamps: list[Lamp]) -> Scene:
    """The scene of a `level.glb`. `files` holds the images that its materials name. A named node with a mesh moves."""
    if glb[:4] != b"glTF":
        raise SourceError("this is no glb file")
    size = struct.unpack_from("<I", glb, 12)[0]
    document, body = json.loads(glb[20 : 20 + size]), glb[28 + size :]

    def read(number: int, kind: str, width: int, code: int, form: str) -> tuple[Any, ...]:
        accessor = document["accessors"][number]
        if accessor["type"] != kind or accessor["componentType"] != code:
            raise SourceError(f"accessor {number} holds no {kind} of {form}")
        view = document["bufferViews"][accessor["bufferView"]]
        return struct.unpack_from(f"<{accessor['count'] * width}{form}", body, view["byteOffset"])

    materials = []
    for row in document["materials"]:
        surface, extras = row["pbrMetallicRoughness"], row.get("extras", {})
        image = extras.get("image")
        if image is None:
            red, green, blue = (value * value for value in surface["baseColorFactor"][:3])
            albedo, holes = (red, green, blue), False
        else:
            albedo, holes = _mean(files[image])
        if holes and row.get("alphaMode") != "MASK":
            raise SourceError(f"the material {row['name']} has holes and no mask")
        materials.append(Material(row["name"], image, albedo, float(surface["metallicFactor"]),
                                  float(surface["roughnessFactor"]), holes, bool(extras.get("mirror_s", False))))

    positions, normals, coordinates = array("f"), array("f"), array("f")
    indices, material_of = array("I"), array("I")
    meshes = []
    for mesh in document["meshes"]:
        first, start = len(positions) // 3, len(material_of)
        for part in mesh["primitives"]:
            base, have = len(positions) // 3 - first, part["attributes"]
            positions.extend(read(have["POSITION"], "VEC3", 3, 5126, "f"))
            normals.extend(read(have["NORMAL"], "VEC3", 3, 5126, "f"))
            coordinates.extend(read(have["TEXCOORD_0"], "VEC2", 2, 5126, "f"))
            faces = read(part["indices"], "SCALAR", 1, 5125, "I")
            indices.extend(base + i for i in faces)
            material_of.extend([part["material"]] * (len(faces) // 3))
        meshes.append(Mesh(first, len(positions) // 3 - first, start, len(material_of) - start))
    if not len(positions) == len(normals) == 3 * len(coordinates) // 2:
        raise SourceError("a vertex of the level lacks its normal or its texture coordinate")

    instances = []
    for node in document["nodes"]:
        if {"translation", "rotation", "scale"} & set(node):
            raise SourceError("a level node is placed without a matrix")
        if "mesh" in node:
            m = node["matrix"]
            matrix = tuple(m[4 * column + row] for row in range(3) for column in range(4))
            instances.append(Instance(matrix, node["mesh"], MOVING if "name" in node else 0))
    return Scene(positions, normals, coordinates, indices, material_of, meshes, instances, materials, lamps)


def encode(scene: Scene) -> bytes:
    """`light_scene.bin`."""
    triangles = len(scene.material_of)
    out = bytearray(HEADER.pack(MAGIC, VERSION, len(scene.positions) // 3, triangles, len(scene.meshes),
                                len(scene.instances), len(scene.materials), 0))
    for form, values in (("f", scene.positions), ("f", scene.normals), ("f", scene.coordinates), ("I", scene.indices),
                         ("I", scene.material_of)):
        out += struct.pack(f"<{len(values)}{form}", *values)
    for mesh in scene.meshes:
        out += struct.pack("<4I", mesh.first_vertex, mesh.vertices, mesh.first_triangle, mesh.triangles)
    for instance in scene.instances:
        out += INSTANCE.pack(*instance.matrix, instance.mesh, instance.flags)
    return bytes(out)


def materials_json(scene: Scene) -> list[dict[str, Any]]:
    return [{"name": m.name, "image": m.image, "albedo": [round(v, 6) for v in m.albedo], "metallic": m.metallic,
             "roughness": m.roughness, "cutout": m.cutout, "mirror_s": m.mirror} for m in scene.materials]


def lamps_json(scene: Scene) -> list[dict[str, Any]]:
    return [{"position": list(lamp.position), "color": list(lamp.color), "intensity": lamp.intensity,
             "radius": lamp.radius, "range": lamp.range} for lamp in scene.lamps]


def decode(data: bytes, document: dict[str, Any]) -> Scene:
    """The scene of the two files, checked, so a reader never leaves its buffers."""
    if len(data) < HEADER.size:
        raise SourceError("the light scene is cut short")
    magic, version, vertices, triangles, meshes, instances, materials, spare = HEADER.unpack_from(data)
    if magic != MAGIC or version != VERSION or spare:
        raise SourceError("this is no light scene of version 1")
    size = HEADER.size + 32 * vertices + 16 * triangles + 16 * meshes + INSTANCE.size * instances
    if len(data) != size or materials != len(document["materials"]):
        raise SourceError("the counts of the light scene do not match its files")
    at = HEADER.size
    parts: list[tuple[Any, ...]] = []
    for form, count in (("f", 3 * vertices), ("f", 3 * vertices), ("f", 2 * vertices), ("I", 3 * triangles), ("I", triangles)):
        parts.append(struct.unpack_from(f"<{count}{form}", data, at))
        at += 4 * count
    rows = [Mesh(*struct.unpack_from("<4I", data, at + 16 * i)) for i in range(meshes)]
    at += 16 * meshes
    places = []
    for i in range(instances):
        *matrix, mesh, flags = INSTANCE.unpack_from(data, at + INSTANCE.size * i)
        if mesh >= meshes or flags & ~MOVING:
            raise SourceError(f"instance {i} of the light scene names no mesh or an unknown flag")
        places.append(Instance(tuple(matrix), mesh, flags))
    for row in rows:
        if row.first_vertex + row.vertices > vertices or row.first_triangle + row.triangles > triangles or not row.triangles:
            raise SourceError("a mesh of the light scene leaves its buffers")
        if max(parts[3][3 * row.first_triangle : 3 * (row.first_triangle + row.triangles)]) >= row.vertices:
            raise SourceError("a triangle of the light scene names no vertex of its mesh")
    if triangles and max(parts[4]) >= materials:
        raise SourceError("a triangle of the light scene names no material")

    def vec(values: list[float]) -> Vec:
        x, y, z = values
        return x, y, z

    surfaces = [Material(m["name"], m["image"], vec(m["albedo"]), m["metallic"], m["roughness"], m["cutout"], m["mirror_s"])
                for m in document["materials"]]
    lamps = [Lamp(vec(r["position"]), vec(r["color"]), r["intensity"], r["radius"], r["range"]) for r in document["lamps"]]
    positions, normals, coordinates, indices, material_of = parts
    return Scene(positions, normals, coordinates, indices, material_of, rows, places, surfaces, lamps)
