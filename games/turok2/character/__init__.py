"""Turok of the second game: variant 0 of object 83 of the model bank.

The geometry holds a vertex block for each variant in byte planes, a set of batches for each variant and one node row of
112 bytes for each node, with the parent in byte 100. A vertex is local to the node that a batch command selects. A clip
holds the track numbers in part 1, the rest places in part 2 and its cubic tracks in part 5.
"""

from typing import Any

from core import n64gfx, skin
from core.catalog import Fighter
from core.image import Source
from core.pack import Pack
from core.sets import members, plain, spans

OBJECTS, TEXTURES, OBJECT, VARIANT = 0x00FCC014, 0x01720DBC, 83, 0
FLAG_WORD, COLOUR_WORD = 2, 3  # words of a batch header: the mirror flag, and the colour of a batch without a texture
JOINTS = (  # noqa: SIM905
    "root pelvis thigh_r shin_r foot_r toe_r thigh_l shin_l foot_l toe_l spine chest neck head head_end clavicle_r "
    "upper_arm_r forearm_r hand_r clavicle_l upper_arm_l forearm_l hand_l hand_l_end"
).split()
# Canonical name to source clip, chosen by eye and by the path of the planted foot. MISSING names the clips that none of
# the 29 was recognised as.
CLIPS = {"portrait": 0, "idle_breath": 0, "run": 2, "strafe_left": 6, "strafe_right": 7, "jump": 4, "pain": 17,
         "death": 18}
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
    block = n64gfx.vertices(plain(members(parts[0])[VARIANT]), planes=True)
    batches = n64gfx.later_batches(block, members(members(parts[2])[VARIANT]), FLAG_WORD, COLOUR_WORD)
    parents = [-1 if row == 0xFF else row for row in (plain(members(node)[1])[100] for node in members(parts[3]))]
    bank = spans(data, TEXTURES)
    textures = {}
    for number in sorted({b.texture for b in batches if b.texture is not None}):
        first, last = bank[number]
        textures[number] = n64gfx.texture(data[first:last])
        rows.append(source.span(first, last, slot=3, index=number))
    clips = members(animations)
    return skin.Figure(
        "turok", "Turok", 1 / 128, JOINTS, parents, batches, textures,
        {name: (number, clip(clips[number])) for name, number in CLIPS.items()},
        hand="hand_r", head="head", chest="chest",
        upper=JOINTS[10:], lower=JOINTS[2:10], stray=("hand_r", "hand_l"),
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
