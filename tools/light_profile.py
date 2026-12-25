"""Reads the light profiles that people author, one for each level, and places their lights in the level.

    python3 -m tools.light_profile <folder with manifest.json>

A profile keeps three things apart: the lights of the level, how fine the bake is, and the look that the level opens with.
manifest.json names each level and its file, and the folder holds exactly those files. Every field is needed and an unknown
one is refused. A lamp stands at an entry of a list of level.json, then a move in metres, so no place of the source is
tracked. The levels that MonkeyWars imports itself have no such lists, and their lamps stand from the origin of the level.
"""

import json
import math
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from core import SourceError
from core.light_scene import Vec
from core.schema import check, load
from tools.light_rig import place

END = ".bake-profile.json"
HOME = "ragewars"  # the pack that MonkeyWars imports itself
LAMPS, LIVE = 64, 8  # lamps of one level, and those of them that may light fighters and cast their shadows at once


@dataclass(frozen=True)
class Sun:
    color: Vec  # times the intensity
    direction: Vec  # the way the light travels
    angle: float  # degrees across


@dataclass(frozen=True)
class Light:
    """A lamp. One without a direction shines to all sides, and the cones of a spot are cosines."""

    name: str
    position: Vec
    color: Vec
    intensity: float
    radius: float
    range: float
    shadow: bool
    live: bool
    direction: Vec | None
    inner: float
    outer: float


@dataclass(frozen=True)
class Placed:
    """The lights of one level at their places. `sky` and the glow of a texture hold their colour times their intensity."""

    suns: list[Sun]
    lamps: list[Light]
    sky: Vec
    reach: float
    contact: float
    glows: dict[str, Vec]


def _unique(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    names = [name for name, _ in pairs]
    if twice := sorted({name for name in names if names.count(name) > 1}):
        raise SourceError(f"a field stands twice: {twice}")
    return dict(pairs)


def parse(data: bytes, form: str, at: str) -> Any:
    """A JSON document that keeps the schema `form`."""
    try:
        value = json.loads(data, object_pairs_hook=_unique)
    except ValueError as error:
        raise SourceError(f"{at}: {error}") from error
    check(value, load(form), at)
    return value


def path_of(level: str) -> str:
    """The one file name of a level, below the folder of the manifest."""
    pack, name = level.split(":")
    return f"{HOME}/{name}{END}" if pack == HOME else f"mod-levels/{pack}-{name}{END}"


def _unit(name: str, direction: list[float]) -> None:
    length = math.hypot(*direction)
    if not 0.999 < length < 1.001:
        raise SourceError(f"{name}: the direction has the length {length:.4f} and not 1")


def rules(profile: dict[str, Any]) -> None:
    """What the schema can not say."""
    scene, limits, home = profile["scene"], profile["look"]["key_to_fill"], profile["level"].startswith(f"{HOME}:")
    lamps = scene["points"] + scene["spots"]
    lights = scene["suns"] + lamps
    if len({light["name"] for light in lights}) != len(lights):
        raise SourceError("two lights have the same name")
    if len({glow["texture"] for glow in scene["glows"]}) != len(scene["glows"]):
        raise SourceError("a texture glows twice")
    if not lights and not scene["glows"]:
        raise SourceError("nothing gives light")
    if len(lamps) > LAMPS or sum(lamp["live"] for lamp in lamps) > LIVE:
        raise SourceError(f"a level has at most {LAMPS} lamps, and {LIVE} of them live")
    for light in scene["suns"] + scene["spots"]:
        _unit(light["name"], light["direction"])
    for light in [*lights, scene["sky"], *scene["glows"]]:
        if min(light["color"]) < 0 or not 0 < max(light["color"]) <= 1:
            raise SourceError(f"{light.get('name', light.get('texture', 'sky'))}: a colour lies from 0 to 1 and is not black")
    for lamp in lamps:
        if lamp["radius"] >= lamp["range"]:
            raise SourceError(f"{lamp['name']}: the radius is not below the range")
        origin = lamp["at"]["list"] == "level"
        if origin != home or (origin and lamp["at"]["number"]):
            raise SourceError(f"{lamp['name']}: {HOME} places lamps from level 0, "
                              "and every other pack from a list of its level")
    for spot in scene["spots"]:
        if spot["inner"] >= spot["outer"]:
            raise SourceError(f"{spot['name']}: the inner cone is not inside the outer one")
    if limits["least"] >= limits["most"]:
        raise SourceError("key_to_fill: least is not below most")


def read(folder: Path) -> dict[str, dict[str, Any]]:
    """Every profile of a folder by its level. The manifest and the folder name each other, both ways."""
    if not (folder / "manifest.json").is_file():
        raise SourceError(f"{folder.name}: there is no manifest.json")
    named = parse((folder / "manifest.json").read_bytes(), "light_manifest", "manifest.json")["profiles"]
    there = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()} - {"manifest.json"}
    if apart := sorted(there ^ set(named.values())):
        raise SourceError(f"the manifest and the folder do not agree on {apart}")
    profiles = {}
    for level, file in sorted(named.items()):
        if level.count(":") != 1 or file != path_of(level):
            raise SourceError(f"manifest.json: {level} does not belong in {file}")
        profile = parse((folder / file).read_bytes(), "light_profile", file)
        if profile["level"] != level:
            raise SourceError(f"{file} holds {profile['level']} and not {level}")
        try:
            rules(profile)
        except SourceError as error:
            raise SourceError(f"{file}: {error}") from error
        profiles[level] = profile
    return profiles


def _vec(values: list[float], scale: float = 1.0) -> Vec:
    x, y, z = (float(v) * scale for v in values)
    return x, y, z


def _lamp(lamp: dict[str, Any], level: dict[str, Any]) -> Light:
    at = lamp["at"]
    position = _vec(at["move"]) if at["list"] == "level" else place(level, at)
    spot = "direction" in lamp
    inner, outer = (math.cos(math.radians(lamp[k])) if spot else -1.0 for k in ("inner", "outer"))
    intensity, radius, reach = (float(lamp[k]) for k in ("intensity", "radius", "range"))
    return Light(lamp["name"], position, _vec(lamp["color"]), intensity, radius, reach, lamp["shadow"], lamp["live"],
                 _vec(lamp["direction"]) if spot else None, inner, outer)


def placed(profile: dict[str, Any], level: dict[str, Any], textures: set[str]) -> Placed:
    """The lights of a profile in its level. `level` is level.json, and `textures` are the images that the level draws."""
    scene = profile["scene"]
    glows = {glow["texture"]: _vec(glow["color"], glow["intensity"]) for glow in scene["glows"]}
    if absent := sorted(set(glows) - textures):
        raise SourceError(f"{profile['level']}: the level draws no {absent}")
    suns = [Sun(_vec(sun["color"], sun["intensity"]), _vec(sun["direction"]), float(sun["angle"])) for sun in scene["suns"]]
    lamps = [_lamp(lamp, level) for lamp in scene["points"] + scene["spots"]]
    sky = scene["sky"]
    return Placed(suns, lamps, _vec(sky["color"], sky["intensity"]), float(sky["reach"]), float(sky["contact"]), glows)


def main(arguments: list[str]) -> None:
    if len(arguments) != 1:
        raise SystemExit(__doc__)
    for level, profile in read(Path(arguments[0])).items():
        scene = profile["scene"]
        print(level, *(f"{len(scene[k])} {k}" for k in ("suns", "points", "spots", "glows")), profile["look"]["style"])


if __name__ == "__main__":
    main(sys.argv[1:])
