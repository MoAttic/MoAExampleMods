"""How baked light shows: its hue, its dark floor, its ceiling and its share of key light. It names no game and no level.

Light is linear. What shows is the value that a pixel of a texture is multiplied by, the square root of the light. Dark
light shows as it is, and bright light bends softly towards the ceiling and never passes it.
"""

from collections.abc import Sequence

from core import SourceError
from core.light_scene import Vec

LUMA = (0.2126, 0.7152, 0.0722)
GREY = 0.04  # added to a colour before its hue is taken, so a near black one fades to white and gives no odd tint
ROUNDS = 40  # halvings of the search for the exposure
MOST = 1e9  # an exposure above this means that the light reaches too little of the level


def hue(shade: Sequence[float]) -> Vec:
    """The hue of the light that a source game stored in a vertex. Its largest part is 1."""
    peak = max(shade) + GREY
    r, g, b = ((part + GREY) / peak for part in shade)
    return r, g, b


def luma(rgb: Sequence[float]) -> float:
    return sum(part * value for part, value in zip(LUMA, rgb, strict=True))


def shown(light: Sequence[float], exposure: float, ceiling: float) -> Vec:
    """What a light shows as, each part below the ceiling."""
    most = ceiling * ceiling
    r, g, b = ((exposure * v * most / (most + exposure * v)) ** 0.5 for v in light)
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
    """The exposure at which the dark floor of the level shows as bright as `target`."""
    if not 0 < target < ceiling:
        raise SourceError(f"a dark floor of {target:.4f} does not lie between black and the ceiling {ceiling}")

    def floor(exposure: float) -> float:
        return floor_of([luma(shown(light, exposure, ceiling)) for light in lights], weights, percentile)

    low, high = 0.0, 1.0
    while floor(high) < target:
        low, high = high, 2 * high
        if high > MOST:
            raise SourceError("no light reaches the dark floor of the level, so no exposure can match it")
    for _ in range(ROUNDS):
        middle = (low + high) / 2
        low, high = (middle, high) if floor(middle) < target else (low, middle)
    return high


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
