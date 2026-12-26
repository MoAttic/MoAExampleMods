"""How baked light shows: its hue, its dark floor, its ceiling and its share of key light. It names no game and no level.

Light is linear. The game decodes a texel from sRGB, multiplies it with the light, scales that by the exposure of the level,
bends it under the ceiling and encodes it to sRGB again. The bend is the one of MoTech: it changes nothing up to six tenths
of the ceiling. So the dark floor shows exactly as asked, and bright light nears the ceiling and never passes it.
"""

import math
from collections.abc import Sequence

from core import SourceError
from core.light_scene import Vec

LUMA = (0.2126, 0.7152, 0.0722)
GREY = 0.04  # added to a colour before its hue is taken, so a near black one fades to white and gives no odd tint
KNEE = 0.6  # the share of the ceiling below which light shows as it is


def hue(shade: Sequence[float]) -> Vec:
    """The hue of the light that a source game stored in a vertex. Its largest part is 1."""
    peak = max(shade) + GREY
    r, g, b = ((part + GREY) / peak for part in shade)
    return r, g, b


def luma(rgb: Sequence[float]) -> float:
    return sum(part * value for part, value in zip(LUMA, rgb, strict=True))


def decoded(value: float) -> float:
    """The linear light of a stored sRGB value."""
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def encoded(light: float) -> float:
    """The sRGB value that stores a linear light."""
    return light * 12.92 if light <= 0.0031308 else 1.055 * light ** (1 / 2.4) - 0.055


def bend(color: Sequence[float], ceiling: float) -> Vec:
    """Bright light under the ceiling, with its hue kept."""
    r, g, b = color
    peak, knee = max(r, g, b), KNEE * ceiling
    if peak <= knee:
        return r, g, b
    room = ceiling - knee
    share = (knee + room * (1 - math.exp((knee - peak) / room))) / peak
    return r * share, g * share, b * share


def shown(light: Sequence[float], exposure: float, ceiling: float) -> Vec:
    """What a white texel shows in a light, as stored values. The ceiling is linear."""
    r, g, b = (encoded(v) for v in bend([exposure * v for v in light], ceiling))
    return r, g, b


def floor_of(values: Sequence[float], weights: Sequence[float], percentile: float) -> float:
    """The value that the darkest `percentile` percent of the surface stays at or below. A weight is the surface of a value."""
    if not values or len(values) != len(weights) or min(weights) < 0 or not sum(weights):
        raise SourceError("the dark floor needs a weight for each value and a surface")
    if not 0 < percentile <= 100:
        raise SourceError(f"{percentile} is no percentile")
    rows, reached = sorted(zip(values, weights, strict=True)), 0.0
    wanted = sum(weights) * percentile / 100
    for value, weight in rows:
        reached += weight
        if reached >= wanted:
            return value
    return rows[-1][0]


def expose(lights: Sequence[Sequence[float]], weights: Sequence[float], percentile: float, target: float,
           ceiling: float) -> float:
    """The exposure at which the dark floor of the level shows as bright as `target`, a stored value."""
    wanted = decoded(target)
    if not 0 < wanted <= KNEE * ceiling:
        raise SourceError(f"a dark floor of {target:.4f} does not lie between black and the bend of bright light")
    floor = floor_of([luma(light) for light in lights], weights, percentile)
    if floor <= 0:
        raise SourceError(f"the darkest {percentile} percent of the level get no light, so no exposure shows them")
    return wanted / floor


def key_to_fill(key: Sequence[Sequence[float]], fill: Sequence[Sequence[float]], weights: Sequence[float]) -> float:
    """The light of suns and lamps over the light of sky and bounce, as means over the surface that suns and lamps reach."""
    reached = [(luma(k), luma(f), w) for k, f, w in zip(key, fill, weights, strict=True) if any(k)]
    behind = sum(f * w for _, f, w in reached)
    if not behind:
        raise SourceError("suns and lamps reach no surface that also has light of sky or bounce")
    return sum(k * w for k, _, w in reached) / behind


def beam(cosine: float, inner: float, outer: float) -> float:
    """The share of a spot lamp that leaves it, for the cosine to the middle of its beam. The cones are cosines too."""
    if cosine >= inner:
        return 1.0
    if cosine <= outer:
        return 0.0
    part = (cosine - outer) / (inner - outer)
    return part * part * (3 - 2 * part)


def sky(open_part: float, contact: float) -> float:
    """The share of the weak light from all sides that a place gets. `open_part` is how open it is."""
    return 1 - contact * (1 - open_part)
