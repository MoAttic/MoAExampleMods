"""The weapon hold and authored clips over a figure built in code, and the overlays of this repository."""

import json
import math
import struct
import unittest
from pathlib import Path
from typing import Any

from core import SourceError, clip_patch, skin
from core.files import Glb, glb_parts, json_bytes
from core.hold import held, palms, seat
from core.n64gfx import Batch, Corner
from core.pack import Pack, read_overlays
from core.schema import check
from core.skin import inverse, rotate, world
from tests import figures

STILL = (0.0, 0.0, 0.0, 1.0)
# A chest with both arms held out to the sides, and one leg.
NAMES = ["pelvis", "chest", "upper_arm_r", "forearm_r", "hand_r", "upper_arm_l", "forearm_l", "hand_l", "foot_l", "head"]
PARENTS = [-1, 0, 1, 2, 3, 1, 5, 6, 0, 1]
PLACES = [(0, 1, 0), (0, 0.4, 0), (-0.2, 0, 0), (-0.3, 0, 0), (-0.3, 0, 0), (0.2, 0, 0), (0.3, 0, 0), (0.3, 0, 0),
          (0, -1, 0), (0, 0.2, 0)]
REST = [(tuple(map(float, p)), STILL) for p in PLACES]
HOLD = {"keep": ["death"], "grip": [0, -0.5, 0.5], "foregrip": [0.2, 0, 0.2], "bend": [1, -1, 0],
        "fingers": [[0, 0, 1], [-1, 0, 0]], "blade": 0, "carried": "hand"}
ON_FOREARM = HOLD | {"carried": "forearm"}
# The palms of a figure whose forearm mesh ends in its hand, 30 cm from the elbow.
TIPS = [(-0.3, 0.0, 0.0), (0.3, 0.0, 0.0)]
# The palms of the fixture lie 5 cm beyond each wrist, as the hands of its model do.
GRASP = [(-0.05, 0.0, 0.0), (0.05, 0.0, 0.0)]
ENTRY = {"file": "anims/a.json", "to": "data/fixture/a/clips.bin", "base": {"path": "data/fixture/a/clips.bin"}}


def skinned(vertices: list[tuple[int, tuple[float, float, float]]]) -> bytes:
    """A model file that holds only the places of its vertices and the joint of each."""
    glb = Glb()
    attributes = {
        "POSITION": glb.add([v for _, at in vertices for v in at], "VEC3"),
        "JOINTS_0": glb.add([v for joint, _ in vertices for v in (joint, 0, 0, 0)], "VEC4", "u16"),
    }
    return glb.finish(meshes=[{"primitives": [{"attributes": attributes}]}])


# The hand of each side as a box from its wrist, 10 cm along the arm.
HANDS = [(4, (-0.8, 1.4, 0.0)), (4, (-0.9, 1.4, 0.0)), (7, (0.8, 1.4, 0.0)), (7, (0.9, 1.4, 0.0))]


def mesh_of(joint: int) -> list[tuple[float, float, float]]:
    """The vertices of one joint of the whole fixture model, in the space of the joint. Those of a hand are a box whose
    middle is its palm in GRASP."""
    if joint in (4, 7):
        side = -1 if joint == 4 else 1
        return [(0.0, -0.01, -0.01), (0.1 * side, 0.01, 0.01), (0.05 * side, 0.01, -0.01)]
    return [(0.1 * k, 0.02 * joint, -0.05 * k) for k in range(3)]


def palm(places: list[Any], wrist: int) -> tuple[float, ...]:
    at, turn = places[wrist]
    return tuple(a + b for a, b in zip(at, rotate(turn, GRASP[0 if wrist == 4 else 1]), strict=True))


def clip(**changed: Any) -> dict[str, Any]:
    return {"name": "climb", "over": "idle_breath", "frames": 3, "plant": [], "joints": {"pelvis": [[0, -90, 0, 0]]},
            **changed}


def patch(clips: list[dict[str, Any]] | None = None, **hold: Any) -> bytes:
    return json.dumps({"timing": [], "hold": HOLD | hold, "clips": clips or [clip()], "adjust": []}).encode()


def packed(pose: list[Any]) -> bytes:
    return b"".join(struct.pack("<7f", *p, *r) for p, r in pose)


def pack() -> Pack:
    """idle_breath of one frame, run of two frames with the pelvis at 1 and at 2, and death."""
    out = Pack("fixture", figures.cartridge(0x100, 0x2000, b"x"), "fixture", "1")
    far = [((0.0, 2.0, 0.0), STILL), *REST[1:]]
    body, rows = bytearray(), []
    for name, poses in (("idle_breath", [REST]), ("run", [REST, far]), ("death", [REST])):
        rows.append({"name": name, "source_clip": 0, "frames": len(poses), "rate": 30, "loop": name != "death",
                     "offset": 16 + len(body)})
        for pose in poses:
            body += packed(pose)
    data = struct.pack("<4sIII", b"MTCL", 1, len(NAMES), len(rows)) + bytes(body)
    listing = {"schema": "motech.clips/1", "tracks": "data/fixture/a/clips.bin", "joints": len(NAMES), "clips": rows}
    joints = [{"name": n, "parent": p, "position": list(at), "rotation": list(turn)}
              for n, p, (at, turn) in zip(NAMES, PARENTS, REST, strict=True)]
    tags = [{"tag": t, "joint": j, "position": [0, 0, 0], "rotation": list(STILL)}
            for t, j in (("tag_weapon", "hand_r"), ("tag_muzzle", "hand_r"), ("tag_chest", "chest"))]
    fighter = {"id": "a", "title": "A", "order": 0, "model": "models/fixture/a.glb", "moves": ["idle_breath", "run", "death"]}
    out.files["data/fixture/pack.json"] = json.dumps({"characters": [fighter], "arenas": []}).encode()
    # A corner is written in the axes of the cartridge: x, then back, then up.
    corners = [Corner(j, (x, -z, y), (0, -1, 0), (0, 0)) for j in range(len(NAMES)) for x, y, z in mesh_of(j)]
    faces = [(3 * j, 3 * j + 1, 3 * j + 2) for j in range(len(NAMES))]
    bodies = [skin.Body(n, 1) for n in ("pelvis", "chest", "upper_arm_r", "forearm_r", "hand_r", "hand_l")]
    figure = skin.Figure(
        "a", "A", 1.0, NAMES, PARENTS, [Batch(None, (255, 255, 255, 255), False, corners, faces)], {}, {},
        hand="hand_r", head="chest", chest="chest", upper=[], lower=[], bodies=bodies)
    bind = world(PARENTS, REST)
    parts = skin.posed(figure, bind)
    for name, content in (("clips.bin", data), ("clips.json", json.dumps(listing).encode()),
                          ("rig.json", json.dumps({"joints": joints, "tags": tags}).encode()),
                          ("ragdoll.json", json_bytes(skin.ragdoll(figure, parts)))):
        out.files[f"data/fixture/a/{name}"] = content
        out.sources[f"data/fixture/a/{name}"] = []
    out.files["models/fixture/a.glb"] = skin.model(figure, parts, bind, REST, {})
    out.sources["models/fixture/a.glb"] = []
    return out


def frames(made: Pack, name: str) -> list[list[Any]]:
    listing = json.loads(made.files["data/fixture/a/clips.json"])
    row = next(r for r in listing["clips"] if r["name"] == name)
    values = [struct.unpack_from("<7f", made.files["data/fixture/a/clips.bin"], row["offset"] + 28 * i)
              for i in range(row["frames"] * len(NAMES))]
    return [[(v[:3], v[3:]) for v in values[f : f + len(NAMES)]] for f in range(0, len(values), len(NAMES))]


class Close(unittest.TestCase):
    def assert_near(self, want: tuple[float, ...], got: tuple[float, ...], places: int = 5) -> None:
        for a, b in zip(want, got, strict=True):
            self.assertAlmostEqual(a, b, places)


class Hold(Close):
    def test_the_right_palm_goes_to_the_grip_and_the_left_to_the_foregrip(self) -> None:
        places = world(PARENTS, held(PARENTS, NAMES, REST, REST, GRASP, HOLD))
        self.assert_near((-0.2, 1.1, 0.3), palm(places, 4))  # half an arm of 0.6 down and ahead of the shoulder
        self.assert_near((-0.08, 1.1, 0.42), palm(places, 7))
        self.assert_near((-0.2, 1.1, 0.25), places[4][0])  # the wrist stands back, its palm pointing ahead
        for a, b in ((2, 3), (3, 4), (5, 6), (6, 7)):
            self.assertAlmostEqual(0.3, math.dist(places[a][0], places[b][0]))
        self.assertLess(places[3][0][1], places[2][0][1])  # the elbows lean down
        self.assertLess(places[6][0][1], places[5][0][1])

    def test_a_grip_past_the_arm_is_reached_for_with_a_straight_arm(self) -> None:
        places = world(PARENTS, held(PARENTS, NAMES, REST, REST, GRASP, HOLD | {"grip": [0, 0, 3]}))
        self.assert_near((-0.2, 1.4, 0.5999), places[4][0], 3)

    def test_no_lean_and_no_turn_takes_the_weapon_off_the_line_of_fire(self) -> None:
        for degrees in ([40, 0, 0], [0, 90, 0], [0, -70, 0], [0, 0, 25]):
            pose = list(REST)
            pose[1] = (pose[1][0], clip_patch.turn(degrees))
            places = world(PARENTS, held(PARENTS, NAMES, REST, pose, GRASP, HOLD))
            offset = tuple(a - b for a, b in zip(places[4][0], places[2][0], strict=True))
            self.assert_near((0.0, -0.3, 0.25), offset)
            self.assert_near((0.0, 0.0, 0.05), rotate(places[4][1], GRASP[0]))

    def test_the_chest_keeps_a_small_sway_of_a_far_twist(self) -> None:
        for twist in (5, 60, -60, 150):
            pose = list(REST)
            pose[1] = (pose[1][0], clip_patch.turn([0, twist, 0]))
            ahead = rotate(world(PARENTS, held(PARENTS, NAMES, REST, pose, GRASP, HOLD))[1][1], (0.0, 0.0, 1.0))
            sway = math.degrees(math.atan2(ahead[0], ahead[2]))
            self.assertLessEqual(abs(sway), 12.001)
            self.assertGreater(sway * twist, 0)  # to the side of the twist

    def test_the_blade_leads_with_the_support_shoulder_and_keeps_the_head(self) -> None:
        places = world(PARENTS, held(PARENTS, NAMES, REST, REST, GRASP, HOLD | {"blade": 30}))
        self.assertAlmostEqual(0.1, places[5][0][2])
        self.assertAlmostEqual(-0.1, places[2][0][2])
        self.assert_near(STILL, places[9][1])

    def test_the_palms_are_the_middles_of_the_hands(self) -> None:
        for got, want in zip(palms(skinned(HANDS), PARENTS, NAMES, REST, "hand"), GRASP, strict=True):
            self.assert_near(want, got)

    def test_a_palm_on_the_forearm_is_at_its_far_end(self) -> None:
        model = skinned([(3, (-0.5, 1.4, 0.0)), (3, (-0.77, 1.4, 0.0)), (3, (-0.83, 1.4, 0.0)),
                         (6, (0.5, 1.4, 0.0)), (6, (0.77, 1.4, 0.0)), (6, (0.83, 1.4, 0.0))])
        for got, want in zip(palms(model, PARENTS, NAMES, REST, "forearm"), TIPS, strict=True):
            self.assert_near(want, got)

    def test_a_forearm_that_carries_the_palm_reaches_with_it_and_keeps_the_support_wrist(self) -> None:
        rolled = list(REST)
        rolled[7] = (rolled[7][0], clip_patch.turn([0, 40, 0]))
        posed = held(PARENTS, NAMES, REST, rolled, TIPS, ON_FOREARM)
        places = world(PARENTS, posed)
        for elbow, want in ((3, (-0.2, 1.1, 0.3)), (6, (-0.08, 1.1, 0.42))):
            at, turn = places[elbow]
            tip = TIPS[0 if elbow == 3 else 1]
            self.assert_near(want, tuple(a + b for a, b in zip(at, rotate(turn, tip), strict=True)))
        self.assert_near(STILL, posed[7][1])
        at, turn = places[4]
        back = seat(PARENTS, NAMES, posed, TIPS, ON_FOREARM)
        self.assert_near((-0.2, 1.1, 0.3), tuple(a + b for a, b in zip(at, rotate(turn, back), strict=True)))

    def test_a_model_without_a_hand_is_refused(self) -> None:
        with self.assertRaisesRegex(SourceError, "hand_r"):
            palms(skinned(HANDS[2:]), PARENTS, NAMES, REST, "hand")

    def test_the_roll_of_the_source_arm_does_not_roll_the_weapon(self) -> None:
        rolled = list(REST)
        rolled[2] = (rolled[2][0], clip_patch.turn([70, 0, 0]))  # about the arm itself
        rolled[4] = (rolled[4][0], clip_patch.turn([0, 0, 50]))
        plain = world(PARENTS, held(PARENTS, NAMES, REST, REST, GRASP, HOLD))
        turned = world(PARENTS, held(PARENTS, NAMES, REST, rolled, GRASP, HOLD))
        for hand in (4, 7):
            self.assert_near(plain[hand][1], turned[hand][1])

    def test_a_figure_without_arms_is_refused(self) -> None:
        with self.assertRaisesRegex(SourceError, "upper_arm_r"):
            held([-1, 0], ["pelvis", "chest"], REST[:2], REST[:2], GRASP, HOLD)


class Patch(Close):
    def test_a_turn_bends_the_limb_about_the_axis_of_the_model(self) -> None:
        pose = clip_patch.patched([-1, 0], ["thigh", "foot"], [[REST[0], REST[8]]], clip(joints={"thigh": [[0, -90, 0, 0]]}))
        self.assert_near((0, 1, 1), world([-1, 0], pose[0])[1][0])  # minus 90 about x swings a leg forward

    def test_a_planted_foot_keeps_its_height(self) -> None:
        pose = clip_patch.patched(PARENTS, NAMES, [REST], clip(plant=["foot_l"]))[0]
        self.assertAlmostEqual(0, world(PARENTS, pose)[8][0][1])

    def test_keys_are_linear_and_hold_at_the_ends(self) -> None:
        keys = [[1, 0, 0, 0], [3, 10, 0, 0]]
        self.assertEqual([0, 5, 10, 10], [clip_patch.angles(keys, f)[0] for f in (0, 2, 3, 9)])
        self.assertAlmostEqual(math.sin(math.radians(45)), clip_patch.turn([90, 0, 0])[0])

    def test_apply_holds_the_converted_clips_but_the_kept_ones_and_appends_the_authored(self) -> None:
        made = pack()
        backward = clip(name="run_back", over="run", frames=2, backward=True, joints={})
        clip_patch.apply(made, ENTRY, patch([clip(), backward]))
        data = made.files["data/fixture/a/clips.bin"]
        self.assertEqual(5, struct.unpack_from("<I", data, 12)[0])
        for name in ("idle_breath", "run", "climb", "run_back"):
            places = world(PARENTS, frames(made, name)[0])
            self.assertAlmostEqual(0.6 * math.hypot(0.2, 0.2), math.dist(palm(places, 4), palm(places, 7)), 5, name)
        self.assert_near(REST[3][0], frames(made, "death")[0][3][0])
        self.assert_near(STILL, frames(made, "death")[0][2][1])
        self.assertEqual([2.0, 1.0], [round(f[0][0][1], 5) for f in frames(made, "run_back")])
        self.assertEqual({"overlay": "overlays/fixture/anims/a.json"}, made.sources["data/fixture/a/rig.json"][0])

    def test_every_step_starts_where_the_left_foot_is_highest(self) -> None:
        names, parents = ["pelvis", "foot_l", "foot_r"], [-1, 0, 0]

        def walk(late: int) -> list[list[Any]]:
            high = [0.1 * math.cos(2 * math.pi * (i - late) / 12) for i in range(12)]
            return [[((0.0, 1.0, 0.0), STILL), ((0.1, y, 0.0), STILL), ((-0.1, -y, 0.0), STILL)] for y in high]

        for late in (0, 3, 7, 11):
            self.assertEqual(walk(late)[late:] + walk(late)[:late], clip_patch.in_stride(parents, names, walk(late)))
        self.assertEqual(walk(3), clip_patch.in_stride(parents, ["pelvis", "a", "b"], walk(3)))

    def test_a_still_clip_repeats_only_the_first_frame_and_ends_where_it_began(self) -> None:
        moving = [REST, [((0.0, 2.0, 0.0), STILL), *REST[1:]]]
        keys = {"chest": [[0, 0, 0, 0], [1, -9, 0, 0], [3, 0, 0, 0]]}
        made = clip_patch.patched(PARENTS, NAMES, moving, clip(frames=4, still=True, joints=keys))
        self.assertEqual([1.0] * 4, [pose[0][0][1] for pose in made])
        for (at, turned), (first, start) in zip(made[3], made[0], strict=True):
            self.assert_near(first, at)
            self.assert_near(start, turned)
        self.assert_near(clip_patch.turn([-9, 0, 0]), made[1][1][1])

    def test_an_adjust_adds_its_keys_to_the_held_clip_and_not_to_an_authored_one(self) -> None:
        made = pack()
        spec = json.loads(patch([clip(joints={})]))
        spec["adjust"] = [{"clip": "idle_breath", "joints": {"chest": [[0, -10, 0, 0]]}}]
        clip_patch.apply(made, ENTRY, json.dumps(spec).encode())
        leaned = tuple(clip_patch.turn([-10, 0, 0]))
        self.assert_near(leaned, tuple(frames(made, "idle_breath")[0][1][1]))
        self.assert_near(STILL, frames(made, "climb")[0][1][1])

    def test_the_weapon_stays_level_through_added_motion(self) -> None:
        made = pack()
        spec = json.loads(patch([clip(joints={})]))
        spec["adjust"] = [{"clip": "idle_breath", "joints": {"chest": [[0, -15, 0, 0]]}}]
        clip_patch.apply(made, ENTRY, json.dumps(spec).encode())
        adjusted, authored = (world(PARENTS, frames(made, name)[0]) for name in ("idle_breath", "climb"))
        self.assert_near(tuple(authored[4][1]), tuple(adjusted[4][1]))

    def test_the_weapon_tags_sit_in_the_right_palm_with_the_axes_of_the_model(self) -> None:
        made = pack()
        clip_patch.apply(made, ENTRY, patch())
        hand = world(PARENTS, frames(made, "idle_breath")[0])[4][1]
        weapon, muzzle, _ = json.loads(made.files["data/fixture/a/rig.json"])["tags"]
        self.assert_near(tuple(inverse(hand)), tuple(weapon["rotation"]))
        self.assert_near(GRASP[0], tuple(weapon["position"]))
        ahead = tuple(a - b for a, b in zip(muzzle["position"], weapon["position"], strict=True))
        self.assert_near((0, 0, clip_patch.MUZZLE), rotate(hand, ahead))

    def test_every_tag_has_the_axes_of_the_model_in_the_pose_the_game_binds(self) -> None:
        made = pack()
        clip_patch.apply(made, ENTRY, patch(blade=40))
        rig = json.loads(made.files["data/fixture/a/rig.json"])
        bind = world(PARENTS, frames(made, "idle_breath")[0])
        self.assertGreater(abs(bind[1][1][1]), 0.3)  # the stance turns the chest
        for tag in rig["tags"]:
            turned = bind[NAMES.index(tag["joint"])][1]
            for axis in ((1.0, 0.0, 0.0), (0.0, 0.0, 1.0)):
                self.assert_near(axis, rotate(turned, rotate(tuple(tag["rotation"]), axis)))

    def test_a_pack_without_the_model_cannot_be_held(self) -> None:
        made = pack()
        del made.files["models/fixture/a.glb"]
        with self.assertRaisesRegex(SourceError, "a.glb"):
            clip_patch.apply(made, ENTRY, patch())

    def test_the_model_and_the_rig_are_bound_to_the_held_idle_pose(self) -> None:
        made = pack()
        clip_patch.apply(made, ENTRY, patch())
        idle = frames(made, "idle_breath")[0]
        bind = world(PARENTS, idle)
        rig = json.loads(made.files["data/fixture/a/rig.json"])
        for joint, (position, rotation) in zip(rig["joints"], idle, strict=True):
            self.assert_near(tuple(position), tuple(joint["position"]))
            self.assert_near(tuple(rotation), tuple(joint["rotation"]))
        document, blob = glb_parts(made.files["models/fixture/a.glb"])
        attributes = document["meshes"][0]["primitives"][0]["attributes"]
        view = document["bufferViews"][document["accessors"][attributes["POSITION"]]["bufferView"]]
        points = struct.unpack_from(f"<{view['byteLength'] // 4}f", blob, view["byteOffset"])
        hand = NAMES.index("hand_l")
        mine = [points[3 * i : 3 * i + 3] for i in range(3 * hand, 3 * hand + 3)]
        # A vertex keeps its place in the space of its joint, wherever the hold took the joint.
        for point, want in zip(mine, mesh_of(hand), strict=True):
            local = rotate(inverse(bind[hand][1]), tuple(a - b for a, b in zip(point, bind[hand][0], strict=True)))
            self.assert_near(want, local, 4)

    def test_refusals(self) -> None:
        bad = (
            patch([clip(name="idle_breath")]), patch([clip(over="jump")]), patch([clip(joints={"tail": [[0, 1, 1, 1]]})]),
            patch([clip(joints={"pelvis": [[3, 1, 1, 1]]})]), patch([clip(name="dance")]),
            patch(keep=["jump"]), json.dumps({"clips": [clip()]}).encode(),
        )
        for data in bad:
            with self.assertRaises(SourceError):
                clip_patch.apply(pack(), ENTRY, data)
        with self.assertRaises(SourceError):
            clip_patch.apply(pack(), {**ENTRY, "base": {"path": "source"}}, patch())

    def test_the_listing_names_the_authored_clip_too(self) -> None:
        made = pack()
        clip_patch.apply(made, ENTRY, patch())
        listing = json.loads(made.files["data/fixture/pack.json"])
        names = [row["name"] for row in json.loads(made.files["data/fixture/a/clips.json"])["clips"]]
        self.assertEqual((4, names), (len(names), listing["characters"][0]["moves"]))


def heights(clip_frames: list[list[Any]]) -> list[float]:
    return [round(pose[0][0][1], 5) for pose in clip_frames]


def line(*high: float) -> list[list[Any]]:
    """Frames of one joint at these heights."""
    return [[((0.0, y, 0.0), STILL)] for y in high]


def timing(**changed: Any) -> dict[str, Any]:
    return {"clip": "run", "trim": [0, 1], "speed": 1, "close": 0, **changed}


class Timing(Close):
    def test_half_speed_lasts_twice_as_long_and_keeps_every_source_pose(self) -> None:
        slow = clip_patch.timed(line(0, 1, 2, 1), timing(trim=[0, 3], speed=0.5), True)
        self.assertEqual(8, len(slow))
        self.assertEqual([0, 1, 2, 1], heights(slow)[::2])
        self.assertEqual(heights(slow)[1], heights(slow)[7])  # the way from the last pose to the first is a step like any

    def test_a_clip_that_plays_once_keeps_both_ends(self) -> None:
        slow = heights(clip_patch.timed(line(0, 1, 2, 3), timing(trim=[0, 3], speed=0.5), False))
        self.assertEqual((7, [0, 1, 2, 3]), (len(slow), slow[::2]))
        self.assertEqual(1.5, slow[3])
        self.assertEqual(sorted(slow), slow)

    def test_double_speed_drops_every_other_pose(self) -> None:
        self.assertEqual([0, 2, 4], heights(clip_patch.timed(line(0, 1, 2, 3, 4), timing(trim=[0, 4], speed=2), False)))

    def test_a_trim_leaves_out_what_lies_before_and_after(self) -> None:
        self.assertEqual([1, 2], heights(clip_patch.timed(line(9, 1, 2, 9), timing(trim=[1, 2]), False)))

    def test_a_close_eases_back_to_the_first_pose(self) -> None:
        self.assertEqual([0, 4, 2, 0], heights(clip_patch.timed(line(0, 4), timing(close=2), False)))
        # A loop plays its first frame next, so it stops one short of it.
        self.assertEqual([0, 4, 2], heights(clip_patch.timed(line(0, 4), timing(close=1), True)))

    def test_a_rotation_goes_the_short_way_and_stays_of_unit_length(self) -> None:
        turned = tuple(-v for v in clip_patch.turn([0, 60, 0]))  # the same rotation, written with the other sign
        poses = [[((0.0, 0.0, 0.0), STILL)], [((0.0, 0.0, 0.0), turned)]]
        middle = clip_patch.timed(poses, timing(speed=0.5), False)[1][0][1]
        self.assert_near(clip_patch.turn([0, 30, 0]), middle)

    def test_one_frame_can_be_held(self) -> None:
        self.assertEqual([3, 3], heights(clip_patch.timed(line(3), timing(trim=[0, 0], speed=0.5), True)))
        self.assertEqual([3], heights(clip_patch.timed(line(3), timing(trim=[0, 0], speed=0.5), False)))

    def test_apply_times_a_clip_before_the_hold_and_the_authored_clips(self) -> None:
        made = pack()
        spec = json.loads(patch([clip(name="run_back", over="run", frames=4, backward=True, joints={})]))
        spec["timing"] = [timing(speed=0.5)]
        clip_patch.apply(made, ENTRY, json.dumps(spec).encode())
        run = heights(frames(made, "run"))
        self.assertEqual([1, 2], run[::2])
        self.assertEqual(run[::-1], heights(frames(made, "run_back")))
        places = world(PARENTS, frames(made, "run")[1])
        self.assertAlmostEqual(0.6 * math.hypot(0.2, 0.2), math.dist(palm(places, 4), palm(places, 7)), 5)
        rows = json.loads(made.files["data/fixture/a/clips.json"])["clips"]
        self.assertEqual({"idle_breath": 1, "run": 4, "death": 1, "run_back": 4}, {r["name"]: r["frames"] for r in rows})
        at = 16
        for row in rows:
            self.assertEqual(at, row["offset"])
            at += 28 * len(NAMES) * row["frames"]
        self.assertEqual(at, len(made.files["data/fixture/a/clips.bin"]))

    def test_an_adjust_counts_the_frames_of_the_timed_clip(self) -> None:
        made = pack()
        spec = json.loads(patch())
        spec["timing"] = [timing(speed=0.5)]
        spec["adjust"] = [{"clip": "run", "joints": {"chest": [[0, 0, 0, 0], [3, -9, 0, 0]]}}]
        clip_patch.apply(made, ENTRY, json.dumps(spec).encode())
        self.assert_near(clip_patch.turn([-9, 0, 0]), tuple(frames(made, "run")[3][1][1]))

    def test_refusals(self) -> None:
        for bad in ([timing(trim=[0, 2])], [timing(trim=[1, 0])], [timing(speed=0)], [timing(speed=9)], [timing(clip="jump")],
                    [timing(), timing()], [timing(close=-1)], [{"clip": "run", "speed": 1}], None):
            spec = json.loads(patch())
            spec["timing"] = bad
            if bad is None:
                del spec["timing"]
            with self.assertRaises(SourceError, msg=str(bad)):
                clip_patch.apply(pack(), ENTRY, json.dumps(spec).encode())

    def test_every_fighter_keeps_the_time_of_the_clips_of_the_game(self) -> None:
        """Seconds of each clip against those of the player clips of the game, which holds 15 frames a second."""
        game = {"run": 9, "run_back": 8, "strafe_left": 8, "strafe_right": 8, "jump": 6, "shoot": 7, "pain": 12, "death": 21}
        overlays = Path(__file__).resolve().parent.parent / "overlays"
        found = [path for path in sorted(overlays.glob("*/anims/*.json"))]
        self.assertEqual(["big_smoke", "cj", "turok", "turok", "danielle"], [path.stem for path in found])
        for path in found:
            spec = json.loads(path.read_text(encoding="utf-8"))
            seconds = {c["name"]: c["frames"] / skin.RATE for c in spec["clips"]}
            for change in spec["timing"]:
                source = line(*range(change["trim"][1] + 1))
                seconds[change["clip"]] = len(clip_patch.timed(source, change, change["clip"] in skin.LOOPS)) / skin.RATE
            for name, length in game.items():
                where = f"{path.parent.parent.name} {path.stem} {name}"
                self.assertAlmostEqual(length / 15, seconds[name], delta=0.07, msg=where)
            breaths = 2 if path.parent.parent.name == "gtasa" else 1  # the idle of CJ and Big Smoke breathes twice
            self.assertAlmostEqual(breaths, seconds["idle_breath"], msg=str(path))


    def test_every_fighter_has_the_same_hold(self) -> None:
        """The hold counts in lengths of an arm, so one fits every figure. Only the joint that carries a palm differs."""
        overlays = Path(__file__).resolve().parent.parent / "overlays"
        holds = [json.loads(path.read_text(encoding="utf-8"))["hold"] for path in sorted(overlays.glob("*/anims/*.json"))]
        for hold in holds:
            self.assertEqual(holds[0] | {"carried": hold["carried"]}, hold)


class Stray(Close):
    def test_a_stray_pivot_moves_to_the_mirror_of_its_twin_and_the_mesh_stays(self) -> None:
        idle = [((0.0, 0.0, 0.0), STILL), ((-8.0, 1.0, 2.0), STILL), ((3.0, 0.0, 0.0), STILL)]
        batch = Batch(None, (255, 255, 255, 255), False, [Corner(1, (5.0, 0.0, 0.0), (0, 0, 1), (0, 0))], [])
        made = skin.Figure(
            "a", "A", 1.0, ["chest", "hand_r", "hand_l"], [-1, 0, 0], [batch], {}, {"idle_breath": (0, [idle])},
            hand="hand_r", head="chest", chest="chest", upper=[], lower=[], bodies=[])
        skin.repivot(made, "hand_r", "hand_l")
        place = made.clips["idle_breath"][1][0][1][0]
        self.assert_near((-3, 0, 0), place)
        self.assert_near((-3, 1, 2), tuple(a + b for a, b in zip(place, batch.corners[0].position, strict=True)))
        made.parents[2] = 1
        with self.assertRaises(SourceError):
            skin.repivot(made, "hand_r", "hand_l")


class Dolls(unittest.TestCase):
    def test_a_body_with_no_vertex_and_nothing_below_it_is_left_out(self) -> None:
        rest = [((0.0, 1.0, 0.0), STILL), ((0.0, 0.5, 0.0), STILL), ((0.3, 0.0, 0.0), STILL), ((-0.3, 0.0, 0.0), STILL)]
        # Only hand_l has a vertex: chest is kept for the body below it, hand_r has no length.
        batch = Batch(None, (255, 255, 255, 255), False, [Corner(3, (-0.1, 0.0, 0.0), (0, 0, 1), (0, 0))], [])
        made = skin.Figure(
            "a", "A", 1.0, ["pelvis", "chest", "hand_r", "hand_l"], [-1, 0, 1, 1], [batch], {}, {}, hand="hand_r",
            head="chest", chest="chest", upper=[], lower=[],
            bodies=[skin.Body(n, 1) for n in ("pelvis", "chest", "hand_r", "hand_l")])
        bind = world(made.parents, rest)
        bodies = skin.ragdoll(made, skin.posed(made, bind))["joints"]
        self.assertEqual([("pelvis", -1), ("chest", 0), ("hand_l", 1)], [(b["bone"], b["parent"]) for b in bodies])


class Overlays(unittest.TestCase):
    def test_every_listed_overlay_is_unchanged_and_well_formed(self) -> None:
        for pack_id in ("turok1", "turok2", "turok3", "gtasa"):
            found = [(e, d) for e, d in read_overlays(Path(__file__).resolve().parent.parent / "overlays" / pack_id)
                     if e["kind"] == "clip-patch"]
            self.assertTrue(found, pack_id)
            for entry, data in found:
                check(json.loads(data), clip_patch.SCHEMA, entry["file"])
