"""Turok of the first game: object 482 of the model bank.

A node of the geometry is a child list, a matrix leaf and its levels. A vertex is local to its node. A clip is seven
chunks: the root yaw of each frame, the track numbers of each node, the rest places, the position sets, the rotation sets,
the transitions and the events. A set is one delta coded stream.
"""

import struct
from typing import Any

from core import SourceError, n64gfx, skin
from core.catalog import Fighter
from core.image import Source
from core.n64gfx import Batch, Corner
from core.pack import Pack
from core.sets import members, plain, spans

OBJECTS, TEXTURES, OBJECT = 0x00001F38, 0x0023DDA0, 482
# Factors of the delta decoder, as the engine holds them.
NEWER, OLDER = (0, 61440, 124928, 117760), (0, 0, -61440, -53248)
JOINTS = (  # noqa: SIM905
    "pelvis thigh_l shin_l foot_l toe_l thigh_r shin_r foot_r toe_r flap_r_a flap_r_b flap_l_a flap_l_b chest "
    "clavicle_l upper_arm_l forearm_l hand_l clavicle_r upper_arm_r forearm_r hand_r neck head crest crest_l crest_r "
    "crest_top crest_end braid_r_a braid_r_b braid_r_c braid_r_d braid_r_e braid_l_a braid_l_b braid_l_c braid_l_d braid_l_e"
).split()
# Canonical name to source clip, chosen by eye from drawings of all 16. MISSING names the clips this object does not have.
CLIPS = {"portrait": 12, "idle_breath": 12, "run": 14, "jump": 13, "pain": 11, "death": 1}
MISSING = ("run_back", "strafe_left", "strafe_right", "climb", "swim_idle", "swim_forward", "shoot")


def stream(data: bytes, channels: int) -> list[list[int]]:
    """One delta stream: a sample count, a 6 bit header for each block of 4 samples, then the steps of each channel."""
    count = struct.unpack_from(">H", data, 0)[0]
    steps = n64gfx.Bits(data, 16 + 6 * ((count + 3) // 4))
    out = []
    for _ in range(channels):
        headers = n64gfx.Bits(data, 16)
        value = steps.read(8)
        total, older, newer, code = (value - 256 if value >= 128 else value) * 256, 0, 0, 0
        samples = []
        for i in range(count):
            if not i % 4:
                code = headers.read(6)
            step = steps.read(3)
            predicted = (NEWER[code >> 4] * newer + OLDER[code >> 4] * older + 2**31) % 2**32 - 2**31 >> 16
            older, newer = newer, ((step - 8 if step >= 4 else step) << (code & 15)) + predicted
            total += newer
            samples.append(total if total >> 15 in (0, -1) else 32767 if total >> 16 == 0 else -32768)
        out.append(samples)
    return out


def _records(table: bytes) -> list[bytes]:
    stride, count = struct.unpack_from(">II", table, 0)
    if len(table) < 8 + stride * count:
        raise SourceError("a track table is shorter than its rows")
    return [table[8 + i * stride : 8 + (i + 1) * stride] for i in range(count)]


def positions(record: bytes, frames: int) -> list[tuple[float, ...]]:
    """A flag, an offset and a scale, then a stream of three channels, or raw floats when the flag is 0."""
    packed, x, y, z, scale = struct.unpack_from(">i4f", record, 0)
    if not packed:
        flat = struct.unpack_from(f">{3 * frames}f", record, 20)
        channels = [list(flat[k::3]) for k in range(3)]
    else:
        channels = [[v * scale / 32767 + o for v in c] for c, o in zip(stream(record[20:], 3), (x, y, z), strict=True)]
    return list(zip(*channels, strict=True))


def clip(member: bytes) -> list[list[n64gfx.Place]]:
    chunks = [plain(part) for part in members(member)]
    frames = struct.unpack_from(">I", chunks[0], 4)[0]
    if any(chunks[0][8 : 8 + 2 * frames]):
        raise SourceError("a clip turns its root, which this reader does not apply")
    moves = [positions(r, frames) for r in _records(chunks[3])]
    turns = [list(zip(*stream(r, 4), strict=True)) for r in _records(chunks[4])]
    if any(len(track) != frames for track in (*moves, *turns)):
        raise SourceError("a track does not hold one sample for each frame")
    return n64gfx.poses(chunks[1], chunks[2], frames, moves, turns)


def in_place(frames: list[list[n64gfx.Place]], parents: list[int]) -> list[list[n64gfx.Place]]:
    """A looping clip without the walk of its roots. The last frame stands one stride ahead of the first, and the game
    moves the player itself, so each root loses that straight line along the ground. Sway and height stay."""
    if len(frames) < 2:
        raise SourceError("a clip of one frame has no stride")
    stride = [skin.minus(last[0], first[0]) for first, last in zip(frames[0], frames[-1], strict=True)]
    out = []
    for number, pose in enumerate(frames):
        part = number / (len(frames) - 1)
        out.append([
            ((at[0] - stride[j][0] * part, at[1] - stride[j][1] * part, at[2]), turn) if parents[j] < 0 else (at, turn)
            for j, (at, turn) in enumerate(pose)
        ])
    return out


def figure(source: Source) -> tuple[skin.Figure, list[dict[str, Any]]]:
    data = source.data
    start, end = spans(data, OBJECTS)[OBJECT]
    rows = [source.span(start, end, slot=0, index=OBJECT)]
    _, geometry, animations = members(data[start:end])[:3]
    nodes = members(members(geometry)[1])
    parents, batches, used = [-1] * len(nodes), [], set()
    for number, node in enumerate(nodes):
        links, _, levels = (plain(part) for part in members(node))
        for child in struct.unpack_from(f">{struct.unpack_from('>I', links, 4)[0]}I", links, 8):
            parents[child] = number
        level = members(levels)
        for batch in members(level[0]) if level else []:
            head, words, block = (plain(part) for part in members(batch))
            header = struct.unpack(">6I", head)
            points = n64gfx.vertices(block, planes=True)
            count = struct.unpack_from(">I", words, 4)[0]
            # The words wind clockwise seen from the side of the normals, and a model file winds the other way.
            stored = n64gfx.ring_faces(list(struct.unpack_from(f">{count}H", words, 8)), len(points))
            faces = [(a, c, b) for a, b, c in stored]
            texture = None if header[0] == n64gfx.NO_TEXTURE else header[0]
            colour = n64gfx.WHITE if texture is not None else tuple(header[2].to_bytes(4, "big"))
            used |= {texture} - {None}
            corners = [Corner(number, p.position, p.normal, n64gfx.texels(p.st, header[4])) for p in points]
            batches.append(Batch(texture, (colour[0], colour[1], colour[2], colour[3]), False, corners, faces))
    bank = spans(data, TEXTURES)
    textures = {}
    for number in sorted(n for n in used if n is not None):
        first, last = bank[number]
        textures[number] = n64gfx.texture(data[first:last])
        rows.append(source.span(first, last, slot=3, index=number))
    clips = members(animations)
    moves = {name: (number, clip(clips[number])) for name, number in CLIPS.items()}
    if "run" in moves:
        moves["run"] = (moves["run"][0], in_place(moves["run"][1], parents))
    return skin.Figure(
        "turok", "Turok", 1 / 240, JOINTS, parents, batches, textures,
        moves,
        hand="hand_r", head="head", chest="chest",
        upper=JOINTS[13:], lower=JOINTS[1:13],
        bodies=[
            skin.Body("pelvis", 12, swing=0, twist=0),
            skin.Body("chest", 24, swing=0.6, strength=0.8),
            skin.Body("head", 5, swing=0.7),
            *(body for s in "lr" for body in (
                skin.Body(f"upper_arm_{s}", 2.5, swing=1.4, twist=0.8),
                skin.Body(f"forearm_{s}", 1.5, hinge=True, swing=0, twist=1.3),
                skin.Body(f"hand_{s}", 0.6, swing=0.6),
                skin.Body(f"thigh_{s}", 9, swing=1.1),
                skin.Body(f"shin_{s}", 4, hinge=True, swing=0, twist=1.3),
                skin.Body(f"foot_{s}", 1.2, swing=0.5),
            )),
        ],
    ), rows


def add(pack: Pack) -> Fighter:
    """Adds Turok to the pack and returns the entry for its pack.json."""
    made, rows = figure(pack.source)
    return skin.write(pack, made, rows)
