"""The `seeded` light and camera overlays of the Turok 3 arena.

The authentic values are read from the user's cartridge, so none is tracked. All of it was read from the game's own code
and holds for Turok 3 only. A 136 byte region record holds the fog colour at byte 0, the colour under water at byte 4,
the depth at which fog starts at byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte
24. The words at bytes 20 and 28 are the field of view. Fog ends at depth 1000 of the screen and never starts after 995.
The near plane is 16 units. The screen is cleared with the fog colour. A static light block of the program holds the
grey ambient colour, the colour of one directional light and the direction towards that light. The program animates the
block for an effect only, so the stored values are the normal light. The level turns z over, and the light with it.
"""

import json
import struct
from typing import Any

from core import SourceError, n64fog
from core.files import json_bytes
from core.pack import Pack
from games.turok3.level import ARCHIVES, rom
from games.turok3.level.scene import METRES
from tools import light_bake, light_rig

NEAR = 16.0


def fog(region: bytes, under: bool) -> dict[str, Any]:
    start = struct.unpack_from(">I", region, 12 if under else 8)[0]
    far = struct.unpack_from(">f", region, 24 if under else 16)[0]
    return n64fog.fog(region[4:] if under else region, start, NEAR, far, METRES)


def authentic(region: bytes, block: bytes) -> tuple[dict[str, Any], dict[str, Any]]:
    """The rig and the atmosphere of one region, as the cartridge draws it. `block` is the light block: the ambient
    colour twice, then the colour of the light twice and its direction, each in four bytes."""
    x, y, z = struct.unpack_from(">3b", block, 16)
    length = (x * x + y * y + z * z) ** 0.5
    if not length:
        raise SourceError("the light block has no direction")
    travel = (-x, -y, z)  # the light travels away from where it stands, and z turns over
    rig = {"ambient": [round(v / 255, 4) for v in block[:3]], "lights": [{
        "type": "directional", "color": [round(v / 255, 4) for v in block[8:11]], "intensity": 1, "shadow": False,
        "direction": [round(v / length, 5) for v in travel]}]}
    above = fog(region, False)
    air = {"fog": above, "sampling": "three-point", "sky": {"top": above["color"], "horizon": above["color"]}}
    return rig, air


def _level_files(pack: Pack, to: str) -> tuple[str, dict[str, Any], bytes]:
    base = to.rsplit("/", 1)[0]
    return base, json.loads(pack.files[f"{base}/level.json"]), pack.files[f"{base}/collision.bin"]


def lights(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """Writes lights.json and atmosphere.json, then the light scene with its bake. The overlay names a region record and
    authors the lamps."""
    spec = json.loads(data)
    if set(spec) != {"archive", "region", "dynamic", "bake"}:
        raise SourceError(f"{entry['file']}: needs archive, region, dynamic and bake, and holds {sorted(spec)}")
    archive, number = spec["archive"], spec["region"]
    if archive not in ARCHIVES:
        raise SourceError(f"{entry['file']}: the arena holds the archives {ARCHIVES} and not {archive!r}")
    regions, row = rom.read_regions(pack.source, archive)
    if not isinstance(number, int) or not 0 <= number < len(regions):
        raise SourceError(f"{entry['file']}: archive {archive} has no region {number!r}")
    block = pack.source.data[rom.WORLD_LIGHT[0] : rom.WORLD_LIGHT[1]]
    rig, air = authentic(regions[number], block)
    base, level, collision = _level_files(pack, entry["to"])
    mood = {"dynamic": spec["dynamic"], "authentic": rig, "atmosphere": air}
    rigs, atmosphere = light_rig.propose(level, collision, mood)
    sources = [{"overlay": f"overlays/{pack.id}/{entry['file']}"}, row, pack.source.span(*rom.WORLD_LIGHT, slot=2)]
    pack.add(f"{base}/lights.json", json_bytes(rigs), sources)
    pack.add(f"{base}/atmosphere.json", json_bytes(atmosphere), sources)
    light_bake.add(pack, base, spec["bake"], rigs, sources)


def camera(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    base, level, collision = _level_files(pack, entry["to"])
    document = light_rig.tour(level, collision, pack.files[f"{base}/level.glb"], json.loads(data))
    pack.add(f"{base}/camera_tour.json", json_bytes(document), [{"overlay": f"overlays/{pack.id}/{entry['file']}"}])
