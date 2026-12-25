"""Danielle of the third game: variant 0 of object 7 of the model bank.

The geometry holds two sets for each variant: the mesh, then its batches. A mesh is a vertex block in plain rows and,
as its fifth part, one node row of 112 bytes for each node, with the parent in byte 100. A clip holds the track numbers
in part 1, the rest places in part 2 and its cubic tracks in part 5.
"""

import struct
from typing import Any

from core import n64gfx, skin
from core.catalog import Fighter
from core.image import Source
from core.pack import Pack
from core.sets import members, plain, spans

OBJECTS, TEXTURES, OBJECT, VARIANT = 0x00DD5A0C, 0x0170486C, 7, 0
FLAG_WORD, COLOUR_WORD = 1, 3  # words of a batch header: the mirror flag, and the colour of a batch without a texture
JOINTS = (  # noqa: SIM905
    "pelvis thigh_r shin_r foot_r thigh_l shin_l foot_l chest clavicle_r upper_arm_r forearm_r hand_r clavicle_l "
    "upper_arm_l forearm_l hand_l head"
).split()
# Canonical name to source clip, chosen by eye and by the path of the planted foot. MISSING names the clips that none of
# the 19 was recognised as.
CLIPS = {"portrait": 0, "idle_breath": 0, "run": 2, "strafe_left": 6, "strafe_right": 5, "jump": 3, "pain": 10,
         "death": 11}
MISSING = ("run_back", "climb", "swim_idle", "swim_forward", "shoot")


def clip(member: bytes) -> list[list[n64gfx.Place]]:
    chunks = [plain(part) for part in members(member)]
    frames, moves, turns = n64gfx.cubic_tracks(chunks[5])
    return n64gfx.poses(chunks[1], chunks[2], frames, moves, turns)


def figure(source: Source) -> tuple[skin.Figure, list[dict[str, Any]]]:
    data = source.data
    start, end = spans(data, OBJECTS)[OBJECT]
    rows = [source.span(start, end, slot=0, index=OBJECT)]
    _, geometry, animations = members(data[start:end])[:3]
    parts = members(geometry)
    mesh = [plain(part) for part in members(parts[2 * VARIANT])]
    block = n64gfx.vertices(mesh[0], planes=False)
    batches = n64gfx.later_batches(block, members(parts[2 * VARIANT + 1]), FLAG_WORD, COLOUR_WORD)
    stride, count = struct.unpack_from(">II", mesh[4], 0)
    parents = [-1 if row == 0xFF else row for row in (mesh[4][8 + i * stride + 100] for i in range(count))]
    bank = spans(data, TEXTURES)
    textures = {}
    for number in sorted({b.texture for b in batches if b.texture is not None}):
        first, last = bank[number]
        textures[number] = n64gfx.texture(data[first:last])
        rows.append(source.span(first, last, slot=3, index=number))
    clips = members(animations)
    made = skin.Figure(
        "danielle", "Danielle", 1 / 64, JOINTS, parents, batches, textures,
        {name: (number, clip(clips[number])) for name, number in CLIPS.items()},
        hand="hand_r", head="head", chest="chest",
        upper=JOINTS[7:], lower=JOINTS[1:7], stray=("hand_r", "hand_l"),
        bodies=[
            skin.Body("pelvis", 10, swing=0, twist=0),
            skin.Body("chest", 18, swing=0.6, strength=0.8),
            skin.Body("head", 4.5, swing=0.7),
            *(body for s in "lr" for body in (
                skin.Body(f"upper_arm_{s}", 1.8, swing=1.4, twist=0.8),
                skin.Body(f"forearm_{s}", 1.2, hinge=True, swing=0, twist=1.3),
                skin.Body(f"hand_{s}", 0.5, swing=0.6),
                skin.Body(f"thigh_{s}", 7.5, swing=1.1),
                skin.Body(f"shin_{s}", 3.5, hinge=True, swing=0, twist=1.3),
                skin.Body(f"foot_{s}", 1, swing=0.5),
            )),
        ],
    )
    skin.keep_shoulder(made, "l")  # the right ring covers its own shoulder and stays on the arm
    return made, rows


def add(pack: Pack) -> Fighter:
    """Adds Danielle to the pack and returns the entry for its pack.json."""
    made, rows = figure(pack.source)
    return skin.write(pack, made, rows)
