"""The drawn level: one mesh for each source object, one node for each placement, nodes grouped into spatial clusters.

The turn direction, the y up object space and the 0.02 metres of a unit were measured on Turok 1 only.
"""

from typing import Any

from core.files import INDICES, Glb
from games.turok1.level.model import NO_TEXTURE, Batch, Texture, Tint, is_grey, read_object, read_texture
from games.turok1.level.rom import Cart, Placement

Skin = tuple[int, Tint | None]  # a texture, and the tints of a grey one
METRES = 0.02
LARGEST_CLUSTER = 65536  # vertices, the most that the game loads as one model
QUARTERS = ((0, 1), (1, 0), (0, -1), (-1, 0))  # sine and cosine of 0 to 3 quarter turns about +y


def rotation(place: Placement) -> list[list[float]]:
    """Rows of the turn. Right handed: a quarter turn takes +z to +x."""
    if place.turns is not None:
        s, c = QUARTERS[place.turns]
        return [[c, 0, s], [0, 1, 0], [-s, 0, c]]
    return quaternion(place.quat)


def quaternion(quat: tuple[float, ...]) -> list[list[float]]:
    """Rows of the turn of (x, y, z, w) of any length."""
    x, y, z, w = quat
    n = 2 / (x * x + y * y + z * z + w * w)
    return [
        [1 - n * (y * y + z * z), n * (x * y - z * w), n * (x * z + y * w)],
        [n * (x * y + z * w), 1 - n * (x * x + z * z), n * (y * z - x * w)],
        [n * (x * z - y * w), n * (y * z + x * w), 1 - n * (x * x + y * y)],
    ]


def matrix(place: Placement) -> list[float]:
    """The column major glTF matrix from object units to metres."""
    turn = rotation(place)
    columns = [[turn[r][c] * place.scale[c] * METRES for r in range(3)] + [0.0] for c in range(3)]
    columns.append([v * METRES for v in place.position] + [1.0])
    return [round(float(v), 7) + 0.0 for column in columns for v in column]


def clusters(items: list[tuple[float, float, int]], limit: int = LARGEST_CLUSTER) -> list[list[int]]:
    """Splits (x, z, vertices) items at the middle of their longer side until each group is within the limit."""

    def split(group: list[int]) -> list[list[int]]:
        if len(group) < 2 or sum(items[i][2] for i in group) <= limit:
            return [group]
        spread = [max(items[i][a] for i in group) - min(items[i][a] for i in group) for a in (0, 1)]
        axis = int(spread[1] > spread[0])
        ordered = sorted(group, key=lambda i: (items[i][axis], items[i][1 - axis], i))
        return split(ordered[: len(ordered) // 2]) + split(ordered[len(ordered) // 2 :])

    return split(list(range(len(items)))) if items else []


class Library:
    """The objects and textures that levels of one pack share. Each is read once."""

    def __init__(self, cart: Cart, pack_id: str) -> None:
        self.cart, self.pack_id = cart, pack_id
        self.objects: dict[int, tuple[list[Batch], dict[str, Any]]] = {}
        self.textures: dict[tuple[int, Tint | None], Texture] = {}

    def object(self, index: int) -> tuple[list[Batch], dict[str, Any]]:
        if index not in self.objects:
            self.objects[index] = read_object(self.cart, index)
        return self.objects[index]

    def skin(self, batch: Batch) -> Skin:
        """The texture of a batch, and its tints when the texture is grey."""
        return batch.texture, batch.tint if is_grey(self.cart, batch.texture) else None

    def texture(self, skin: Skin) -> Texture:
        if skin not in self.textures:
            self.textures[skin] = read_texture(self.cart, *skin)
        return self.textures[skin]

    def frame_paths(self, skin: Skin) -> list[str]:
        index, tint = skin
        name = f"{index:04d}" + (f"_{tint[0]:08x}_{tint[1]:08x}" if tint else "")
        return [f"textures/{self.pack_id}/{name}_{f:02d}.png" for f in range(len(self.texture(skin).images))]


def level_glb(library: Library, placements: list[Placement]) -> tuple[bytes, list[int], list[Skin]]:
    """The glTF file, the objects it draws and the texture sets it names."""
    glb = Glb()
    meshes: list[dict[str, Any]] = []
    materials: list[dict[str, Any]] = []
    mesh_of: dict[int, int] = {}
    material_of: dict[tuple[Skin | None, int], int] = {}

    def material(batch: Batch) -> int:
        skin = None if batch.texture == NO_TEXTURE else library.skin(batch)
        key = (skin, batch.flags)
        if key not in material_of:
            extras: dict[str, Any] = {"source_flags": batch.flags}
            surface = {"metallicFactor": 0, "roughnessFactor": 1}
            entry: dict[str, Any] = {"name": "plain", "pbrMetallicRoughness": surface, "extras": extras}
            if skin:
                entry["name"] = f"tex{batch.texture:04d}"
                paths = library.frame_paths(skin)
                extras |= {"image": paths[0], library.texture(skin).kind: paths}
                if library.texture(skin).cutout:
                    entry |= {"alphaMode": "MASK", "alphaCutoff": 0.5}
            material_of[key] = len(materials)
            materials.append(entry)
        return material_of[key]

    def mesh(obj: int) -> int:
        if obj not in mesh_of:
            primitives = []
            for batch in library.object(obj)[0]:
                texture = None if batch.texture == NO_TEXTURE else library.texture(library.skin(batch))
                width, height = (1, 1) if texture is None else (texture.width, texture.height)
                sx, sy = batch.scale[0] / width, batch.scale[1] / height
                attributes = {
                    "POSITION": glb.add([v for p in batch.positions for v in p], "VEC3"),
                    "NORMAL": glb.add([v for n in batch.normals for v in n], "VEC3"),
                    "TEXCOORD_0": glb.add([v for s, t in batch.texcoords for v in (s * sx, t * sy)], "VEC2"),
                }
                indices = glb.add([i for f in batch.faces for i in f], "SCALAR", "u32", INDICES)
                primitives.append({"attributes": attributes, "indices": indices, "material": material(batch)})
            mesh_of[obj] = len(meshes)
            meshes.append({"name": f"object{obj:04d}", "primitives": primitives})
        return mesh_of[obj]

    drawn = [p for p in placements if library.object(p.obj)[0]]
    nodes = [{"mesh": mesh(p.obj), "matrix": matrix(p), "extras": {"variation": p.variation}} for p in drawn]
    weights = [(p.position[0], p.position[2], sum(len(b.positions) for b in library.object(p.obj)[0])) for p in drawn]
    roots = []
    for number, group in enumerate(clusters(weights)):
        roots.append(len(nodes))
        nodes.append({"name": f"cluster{number:03d}", "children": sorted(group)})
    data = glb.finish(scene=0, scenes=[{"nodes": roots}], nodes=nodes, meshes=meshes, materials=materials)
    return data, sorted(mesh_of), sorted({s for s, _ in material_of if s}, key=lambda s: (s[0], s[1] or (0, 0)))
