"""The `seeded` light and camera overlays of the Turok 1 arenas.

The authentic values are read from the user's cartridge, so none is tracked. All of it was read from the game's own code
and holds for Turok 1 only. A 72 byte region info holds the fog colour at byte 0, the colour under water at byte 4, the
depth at which fog starts at byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte 24.
Fog ends at depth 1000 of the screen and never starts after 995. The near plane is 16 units. The screen is cleared with
the fog colour. Bytes 13 to 15 of a level header are the grey of the ambient light. One white light shines from
(-42, 30, -36). The caustic light that moves under water has no place in the schema and is left out.
"""

import json
import struct
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.pack import Pack
from games.turok1.level import ARCHIVE
from games.turok1.level.rom import LEVELS, Cart, kids, read_level
from games.turok1.level.scene import METRES
from tools import light_rig

TOWARDS_LIGHT = (-42, 30, -36)
NEAR, LAST_START = 16.0, 995


def distance(depth: float, far: float) -> float:
    """Metres from the camera to the screen depth, on the scale 0 to 1000, of a view from NEAR to `far`."""
    return round(far * NEAR / (far - depth / 1000 * (far - NEAR)) * METRES, 3)


def colour(raw: bytes) -> list[float]:
    """The game keeps five bits of each channel."""
    return [round((v & 0xF8) / 255, 4) for v in raw[:3]]


def fog(info: bytes, under: bool) -> dict[str, Any]:
    start = min(struct.unpack_from(">I", info, 12 if under else 8)[0], LAST_START)
    far = struct.unpack_from(">f", info, 24 if under else 16)[0]
    if far <= NEAR:
        raise SourceError(f"a region info has the far plane {far}")
    return {"color": colour(info[4:] if under else info), "near": distance(start, far), "far": distance(1000, far)}


def authentic(info: bytes, header: bytes) -> tuple[dict[str, Any], dict[str, Any]]:
    """The rig and the atmosphere of one region, as the cartridge draws it."""
    travel = [-v for v in TOWARDS_LIGHT]
    length = sum(v * v for v in travel) ** 0.5
    rig = {"ambient": [round(v / 255, 4) for v in header[13:16]], "lights": [{
        "type": "directional", "color": [1, 1, 1], "intensity": 1, "shadow": False,
        "direction": [round(v / length, 5) for v in travel]}]}
    above = fog(info, False)
    air = {"fog": above, "underwater": fog(info, True), "sampling": "three-point",
           "sky": {"top": above["color"], "horizon": above["color"]}}
    return rig, air


def _level_files(pack: Pack, to: str) -> tuple[str, dict[str, Any], bytes]:
    base = to.rsplit("/", 1)[0]
    return base, json.loads(pack.files[f"{base}/level.json"]), pack.files[f"{base}/collision.bin"]


def lights(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """Writes lights.json and atmosphere.json. The overlay names a region info and authors the dynamic rig."""
    spec = json.loads(data)
    if set(spec) != {"region_info", "focus", "dynamic"}:
        raise SourceError(f"{entry['file']}: needs region_info, focus and dynamic, and holds {sorted(spec)}")
    cart = Cart(pack.source)
    infos = read_level(cart, ARCHIVE).infos
    number = spec["region_info"]
    if not isinstance(number, int) or not 0 <= number < len(infos):
        raise SourceError(f"{entry['file']}: there is no region info {number!r}")
    archive, row = cart.member(LEVELS, ARCHIVE)
    rig, air = authentic(infos[number], kids(archive)[0])
    base, level, collision = _level_files(pack, entry["to"])
    mood = {"focus": spec["focus"], "dynamic": spec["dynamic"], "authentic": rig, "atmosphere": air}
    rigs, atmosphere = light_rig.propose(level, collision, mood)
    sources = [{"overlay": f"overlays/{pack.id}/{entry['file']}"}, row]
    pack.add(f"{base}/lights.json", json_bytes(rigs), sources)
    pack.add(f"{base}/atmosphere.json", json_bytes(atmosphere), sources)


def camera(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    base, level, collision = _level_files(pack, entry["to"])
    document = light_rig.tour(level, collision, json.loads(data))
    pack.add(f"{base}/camera_tour.json", json_bytes(document), [{"overlay": f"overlays/{pack.id}/{entry['file']}"}])
