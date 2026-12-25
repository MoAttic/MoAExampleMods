"""The packs of the second and third game, from synthetic banks of the later layout."""

import json
import struct
import unittest
from unittest import mock

from core import skin
from core.pack import Pack
from games import turok1, turok2, turok3
from tests import figures
from tests.made import make_set

# Joint 0 takes one vertex into slot 0, joint 1 takes two into slots 1 and 2, then one triangle.
BODY = bytes.fromhex("400020014001202280220000")


def model(second: bool, head: bytes | None = None) -> bytes:
    """Two nodes, one batch over three vertices and one clip of one frame."""
    rows = [bytes(100) + bytes([parent]) + bytes(11) for parent in (0xFF, 0)]
    block = figures.vertex_block(figures.CORNERS, planes=second)
    batches = make_set([make_set([head or figures.head(), BODY])])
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

    def test_a_batch_without_a_texture_takes_the_colour_of_its_header(self) -> None:
        bare = struct.pack(">6I", 0xFFFFFFFF, 0, 0, 0xFF3D0FFF, 0xFFFFFF00, 0)
        for game, second in ((turok2, True), (turok3, False)):
            figures.shrink(self, game.character, {"idle_breath": 0})
            source = figures.cartridge(0x100, 0x2000, model(second, bare))
            figure, _ = game.character.figure(source)
            self.assertEqual([(None, (255, 61, 15, 255))], [(b.texture, b.colour) for b in figure.batches])
            self.assertEqual({}, figure.textures)
            pack = Pack("fixture", source, "fixture", "1")
            game.character.add(pack)
            pack.finish()

    def test_every_canonical_clip_is_either_mapped_or_named_as_missing(self) -> None:
        for module in (turok1.character, turok2.character, turok3.character):
            self.assertEqual(set(skin.CLIPS), set(module.CLIPS) | set(module.MISSING), module.__name__)
            self.assertFalse(set(module.CLIPS) & set(module.MISSING), module.__name__)
