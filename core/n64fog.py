"""Fog and colour as a Nintendo 64 game hands them to the chip, in the units of a level."""

from typing import Any

from core import SourceError

LAST_START = 995  # the chip cannot start the fog later on its screen depth of 0 to 1000


def colour(raw: bytes) -> list[float]:
    """Five bits of each channel are kept."""
    return [round((v & 0xF8) / 255, 4) for v in raw[:3]]


def distance(depth: float, near: float, far: float, metres: float) -> float:
    """Metres from the camera to the screen depth, on the scale 0 to 1000, of a view from `near` to `far` units."""
    return round(far * near / (far - depth / 1000 * (far - near)) * metres, 3)


def fog(raw: bytes, start: int, near: float, far: float, metres: float) -> dict[str, Any]:
    """The fog that starts at the screen depth `start` and ends at the far plane."""
    if far <= near:
        raise SourceError(f"a fog record has the far plane {far}")
    return {"color": colour(raw), "near": distance(min(start, LAST_START), near, far, metres),
            "far": distance(1000, near, far, metres)}
