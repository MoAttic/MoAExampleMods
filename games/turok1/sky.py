"""The clouds over a Turok 1 arena: `sky.json` and its texture.

All of it was read from the sky routine of the game's own code and holds for Turok 1 only. The sixth part of a level
archive is one texture. The bit 0x100000 in the word at byte 52 of a region info turns the clouds on while the camera is
in that region. They are two flat layers, the lower one drawn last, over a screen of the fog colour and under the level.
A layer lies 33.4 steps of 10.24 units over zero plus half the height of the camera, and the second one 13 steps lower.
The texture slides back by half the way of the camera and drifts. A layer has its opacity over the camera and fades out
when the camera comes near its height.

Three things differ from the game on purpose. The game fades a layer in a straight line towards the corners of the view,
which leaves a hard edge over the horizon, so here the opacity falls with the square of what is left of `reach`. The game
also draws a layer under a camera that is higher than it, where no player stands, so a layer is drawn from below only.
Under water the game moves the layers to the surface, and that is left out.
"""

from typing import Any

from core.files import json_bytes
from core.pack import Pack
from games.turok1.level.model import decode_texture
from games.turok1.level.scene import METRES

CLOUDS = 0x100000
STEP = 10.24
TILE = 4 * 65536 / 384  # units: the game scales a texture of any size to repeat after this way
CLOCK = 15  # the game counts time in fifteenths of a second


def clouds(info: bytes) -> bool:
    return bool(int.from_bytes(info[52:56], "big") & CLOUDS)


def _metres(units: float) -> float:
    return round(units * METRES, 4)


def document(texture: str, reach: float) -> dict[str, Any]:
    """`height` is over zero, `rise` and `slide` are parts of the camera's way, `drift` is in metres each second along
    x and z, and `fade` holds the distances under a layer at which it starts to show and shows in full. At the level
    distance d from the camera a layer shows its opacity times the square of 1 - d / `reach`, and nothing beyond it."""
    return {
        "schema": "motech.sky/1", "texture": texture, "rise": 0.5, "slide": 0.5,
        "drift": [_metres(0.768 * CLOCK), _metres(1.536 * CLOCK)], "fade": [_metres(15.36), _metres(61.44)],
        "reach": reach,
        "layers": [{"height": _metres(33.4 * STEP), "tile": _metres(TILE), "opacity": round(200 / 255, 4)},
                   {"height": _metres(20.4 * STEP), "tile": _metres(2 * TILE), "opacity": round(127 / 255, 4)}],
    }


def add(pack: Pack, base: str, part: bytes, reach: float, row: dict[str, Any], sources: list[dict[str, Any]]) -> None:
    """Writes `sky.json` and the texture, the sixth part of the archive of `row`, which the arenas of one archive share."""
    path = f"textures/{pack.id}/sky_{row['index']:04d}.png"
    if path not in pack.files:
        pack.add(path, decode_texture(part, row, "of the sky").images[0], [row])
    pack.add(f"{base}/sky.json", json_bytes(document(path, reach)), sources)
