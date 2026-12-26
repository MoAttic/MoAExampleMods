"""The ragdoll of a figure: bones, limits and nothing that the game works out from the skin."""

import json
import unittest

from core import SourceError, clip_patch, skin
from core.n64gfx import Batch, Corner
from core.schema import check, load
from core.skin import world
from tests.test_clip_patch import ENTRY, pack, patch

STILL = (0.0, 0.0, 0.0, 1.0)
DOLL = "data/fixture/a/ragdoll.json"


def leg(corners: list[Corner]) -> dict[str, object]:
    """The ragdoll of a pelvis, a foot and a toe, where only pelvis and foot are bodies."""
    rest = [((0.0, 1.0, 0.0), STILL), ((0.0, -0.9, 0.0), STILL), ((0.0, -0.05, 0.15), STILL)]
    figure = skin.Figure(
        "a", "A", 1.0, ["pelvis", "foot_l", "toe_l"], [-1, 0, 1], [Batch(None, (255, 255, 255, 255), False, corners, [])],
        {}, {}, hand="pelvis", head="pelvis", chest="pelvis", upper=[], lower=[],
        bodies=[skin.Body("pelvis", 10), skin.Body("foot_l", 1, hinge=True, swing=0.5)])
    return skin.ragdoll(figure, skin.posed(figure, world(figure.parents, rest)))


def corner(joint: int) -> Corner:
    return Corner(joint, (0.0, 0.0, 0.0), (0, 0, 1), (0, 0))


class Ragdolls(unittest.TestCase):
    def test_a_body_holds_its_limits_and_no_size(self) -> None:
        doll = leg([corner(0), corner(1), corner(2)])
        self.assertEqual("motech.ragdoll/2", doll["schema"])
        check(doll, load("ragdoll"))
        bodies = doll["joints"]
        assert isinstance(bodies, list)
        self.assertEqual([("pelvis", -1, "ball"), ("foot_l", 0, "hinge")],
                         [(b["bone"], b["parent"], b["kind"]) for b in bodies])
        self.assertEqual({"bone", "parent", "kind", "mass", "swing", "twist_min", "twist_max", "strength"}, set(bodies[1]))

    def test_the_schema_refuses_the_version_before_and_its_sizes(self) -> None:
        doll = leg([corner(0), corner(1)])
        with self.assertRaises(SourceError):
            check(doll | {"schema": "motech.ragdoll/1"}, load("ragdoll"))
        sized = json.loads(json.dumps(doll))
        sized["joints"][0] |= {"radius": 0.1, "half_length": 0.1}
        with self.assertRaises(SourceError):
            check(sized, load("ragdoll"))

    def test_a_weapon_hold_leaves_the_ragdoll_as_it_is(self) -> None:
        made = pack()
        before = made.files[DOLL]
        clip_patch.apply(made, ENTRY, patch())
        self.assertEqual(before, made.files[DOLL])


if __name__ == "__main__":
    unittest.main()
