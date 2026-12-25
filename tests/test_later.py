"""The packs of the second and third game, from synthetic banks of the later layout."""

import json
import unittest
from unittest import mock

from core import skin
from core.pack import Pack
from games import turok1, turok2, turok3
from tests import figures
from tests.made import make_set

# Joint 0 takes one vertex into slot 0, joint 1 takes two into slots 1 and 2, then one triangle.
BODY = bytes.fromhex("400020014001202280220000")


def model(second: bool) -> bytes:
    """Two nodes, one batch over three vertices and one clip of one frame."""
    rows = [bytes(100) + bytes([parent]) + bytes(11) for parent in (0xFF, 0)]
    block = figures.vertex_block(figures.CORNERS, planes=second)
    batches = make_set([make_set([figures.head(), BODY])])
    if second:
        nodes = make_set([make_set([b"", row]) for row in rows])
        geometry = make_set([make_set([block]), b"", make_set([batches]), nodes])
    else:
        geometry = make_set([make_set([block, b"", b"", b"", figures.table(112, rows)]), batches])
    clip = make_set([b"", figures.pairs([(0, 0xFFFF), (0xFFFF, 0xFFFF)]), figures.rest([(0, 0, 40)] * 2), b"", b"",
                     figures.streams(1, [[0.0], [0.0], [50.0]], [])])
    return make_set([b"", geometry, make_set([clip])])


class Later(unittest.TestCase):
    def test_each_pack_lists_its_character(self) -> None:
        for game, second, name in ((turok2, True, "turok"), (turok3, False, "danielle")):
            figures.shrink(self, game.character, {"idle_breath": 0})
            pack = Pack("fixture", figures.cartridge(0x100, 0x2000, model(second)), "fixture", "1")
            with mock.patch.object(turok3.level, "convert", return_value=[]):  # this cartridge holds no level
                next(iter(game.PACKS.values())).convert(pack.source, pack)
            listing = json.loads(pack.files["data/fixture/pack.json"])
            self.assertEqual([name], [c["id"] for c in listing["characters"]])
            rig = json.loads(pack.files[f"data/fixture/{name}/rig.json"])
            self.assertAlmostEqual(50 * (1 / 128 if second else 1 / 64), rig["joints"][0]["position"][1])
            pack.finish()

    def test_every_canonical_clip_is_either_mapped_or_named_as_missing(self) -> None:
        for module in (turok1.character, turok2.character, turok3.character):
            self.assertEqual(set(skin.CLIPS), set(module.CLIPS) | set(module.MISSING), module.__name__)
            self.assertFalse(set(module.CLIPS) & set(module.MISSING), module.__name__)
