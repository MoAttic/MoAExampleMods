"""Turok 3 Chapter 2, archives 18 and 19 joined in their shared frame: the Frag arena `c2` with its lift.

`convert` adds the level, lift and texture files to a pack of id `turok3` and returns the arena entries of its pack.json.
Scenery, instances and pickups that both archives hold at the same place stand in the arena once. A platform is a lift
only when the scenery has a floor beside it at both stops. Any other stands still, solid, where it rests. Scenery that the
game hides is solid and not drawn.
"""

from typing import Any

from core import SourceError
from core.files import json_bytes, png
from core.image import Source
from core.pack import Pack
from games.turok3.level import rom, scene

ARCHIVES = (18, 19)
ARENA, TITLE = "c2", "Main Access and Silo 1"
FITTING = 0.9  # of the scenery rows, at least this share fills its stored bounds, else the rows are misread
# Each archive ends the corridor that both hold with a slab of its own. In the joined arena that end is no end, so these
# two scenery rows are left out. Each is named by its archive, its object and its place in metres.
SEAM = ((18, 808, (170.3424, 2.9184, -39.3728)), (19, 13, (170.0502, 2.4576, -39.4945)))


def joined(rows: list[list[Any]]) -> list[Any]:
    """The rows of all archives in order, each distinct row once."""
    return list(dict.fromkeys(row for one in rows for row in one))


def seam_rows(archives: list[rom.Archive]) -> set[rom.Static]:
    """The rows that SEAM names. Each must stand exactly once in its archive."""
    out = set()
    for number, thing, place in SEAM:
        found = [s for s in archives[ARCHIVES.index(number)].statics
                 if s.object == thing and tuple(scene.rounded(scene.metres(s.position))) == place]
        if len(found) != 1:
            raise SourceError(f"the seam names object {thing} of archive {number} at {place}, found {len(found)} times")
        out.add(found[0])
    return out


def nav_graph(archives: list[rom.Archive]) -> dict[str, Any]:
    """The source points of all archives with their links. A link to a point that does not exist is left out."""
    points: list[list[float]] = []
    links = []
    for archive in archives:
        base, count = len(points), len(archive.points)
        points += [scene.rounded(scene.metres(p)) for p in archive.points]
        links += [[base + a, base + b, kind] for a, b, kind in archive.links if a < count and b < count]
    return {"points": points, "links": links}


def add_textures(pack: Pack, batches: list[Any]) -> dict[int, scene.Picture]:
    out = {}
    for number in sorted({b.texture for b in batches if b.texture is not None}):
        (width, height, frames), row = rom.read_texture(pack.source, number)
        names = [f"{number:04d}"] if len(frames) == 1 else [f"{number:04d}_{f:02d}" for f in range(len(frames))]
        paths = [f"textures/{pack.id}/{name}.png" for name in names]
        for path, frame in zip(paths, frames, strict=True):
            data = png(width, height, frame)
            if pack.files.get(path) != data:  # a character of the pack may hold the texture already
                pack.add(path, data, [row])
        out[number] = scene.Picture(paths, width, height, any(0 in frame[3::4] for frame in frames))
    return out


def convert(source: Source, pack: Pack) -> list[dict[str, Any]]:
    archives = [rom.read_archive(source, number) for number in ARCHIVES]
    sealed = seam_rows(archives)
    statics = [s for s in joined([a.statics for a in archives]) if s not in sealed]
    instances = joined([a.instances for a in archives])
    pickups = joined([a.pickups for a in archives])
    actors = rom.Actors(source)
    models = {n: rom.read_model(source, n) for n in sorted({s.object for s in statics})}
    fitting = sum(scene.fits(s, models[s.object].batches) for s in statics)
    if fitting < FITTING * len(statics):
        raise SourceError(f"only {fitting} of {len(statics)} scenery rows fill their bounds")

    base = f"levels/{pack.id}/{ARENA}"
    placed, walls, starts = [], [], []
    lifts: list[dict[str, Any]] = []
    for thing in statics:
        matrix = scene.placement(thing)
        model = models[thing.object]
        if model.batches and not actors.hidden(thing.actor):
            placed.append(scene.Placed(thing.object, matrix, model.batches))
        for triangle, surface in model.solid:
            a, b, c = (scene.apply(matrix, p) for p in triangle)
            walls.append(((a, b, c), surface))
    floors = [triangle for triangle, _ in walls if scene.faces_up(triangle)]  # of the scenery, before any platform
    for number, instance in enumerate(instances):
        actor = actors.read(instance.actor)
        if actor.type == rom.PLAYER:
            position = scene.rounded(scene.metres(instance.position))
            starts.append({"source": number, "position": position, "yaw": scene.heading(instance.yaw)})
        if actor.type != rom.PLATFORM or not (actor.rise or actor.slide):
            continue
        if actor.slide or actor.seconds <= 0:
            raise SourceError(f"instance {number} is a platform that does not only rise or sink in a known time")
        model = models.setdefault(instance.object, rom.read_model(source, instance.object))
        matrix = scene.placement(instance)
        triangles = []
        for batch in model.batches:
            for face in batch.faces:
                a, b, c = (scene.apply(matrix, batch.corners[i].position) for i in face)
                triangles.append((a, b, c))
        x, y, z = scene.deck(triangles)
        travel = actor.rise * scene.METRES
        if not all(scene.floor_beside(floors, triangles, height) for height in (y, y + travel)):
            # A fighter who rides it has nowhere to get off, so it stays at its place of rest as scenery.
            print(f"{pack.id}: platform object {instance.object} stands still, a stop of it has no floor beside it")
            placed.append(scene.Placed(instance.object, matrix, model.batches))
            walls += [(triangle, 0) for triangle in triangles]
            continue
        name = f"lift{instance.object}"
        if any(lift["node"] == name for lift in lifts):
            raise SourceError(f"two lifts draw object {instance.object} and would share a name")
        placed.append(scene.Placed(instance.object, matrix, model.batches, name))
        collision = f"{base}/{name}.bin"
        pack.add(collision, scene.mtlm([(t, 0) for t in triangles]), [model.source])
        lifts.append({
            "object": instance.object, "actor": instance.actor, "instance": number, "node": name, "collision": collision,
            "stops": [scene.rounded((x, y, z)), scene.rounded((x, y + travel, z))],
            "speed": round(abs(travel) / actor.seconds, 4), "rest": [round(d, 4) for d in actor.delays],
        })

    pictures = add_textures(pack, [b for item in placed for b in item.batches])
    drawn = [a.source for a in archives] + [models[n].source for n in sorted(models)]
    surfaces = [{"solid": True} for _ in range(1 + max((s for _, s in walls), default=0))]
    document = {
        "schema": "motech.level/1", "name": ARENA, "geometry": f"{base}/level.glb", "collision": f"{base}/collision.bin",
        "surfaces": surfaces, "starts": starts,
        "instances": [
            {"object": i.object, "actor": i.actor, "position": scene.rounded(scene.metres(i.position)),
             "scale": [round(v, 5) for v in i.scale]}
            for i in instances
        ],
        "pickups": [
            {"object": p.object, "actor": p.actor, "position": scene.rounded(scene.metres(p.position)),
             "radius": round(p.radius * scene.METRES, 4)}
            for p in pickups
        ],
        "lifts": lifts, "nav": nav_graph(archives),
    }
    pack.add(f"{base}/level.glb", scene.level_glb(placed, pictures), drawn)
    pack.add(f"{base}/collision.bin", scene.mtlm(walls), drawn)
    pack.add(f"{base}/level.json", json_bytes(document), [*drawn, actors.source])
    return [{"id": ARENA, "title": TITLE, "level": f"{base}/level.json", "modes": ["frag"]}]
