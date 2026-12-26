"""The light tool on a pack and a profile built in code: from the pieces of a level to the files that the game reads."""

import copy
import json
import struct
import tempfile
import unittest
from pathlib import Path
from typing import Any

from core import SourceError
from core.light_files import Piece
from core.light_look import decoded, encoded
from games.ragewars.join import level_glb
from tests.test_light_profile import HOME, profile
from tests.test_ragewars_level import files, free, light, packed, sector, thing
from tools import light_profile
from tools.ragewars_light import light as bake_level
from tools.ragewars_light import pieces_of, source_floor


class Light(unittest.TestCase):
    def folder(self, top: Path, **more: bytes) -> tuple[Path, Path]:
        """A pack folder with level 0 and a folder with its profile."""
        level = [sector([packed(0, 0)], [free((0, 0, 200))], [light((0, 100, 0), 2000, (100, 100, 100))])]
        for name, data in files(level, **more).items():
            path = top / "pack" / name.replace("levels/0003", "levels/0000")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        value: dict[str, Any] = copy.deepcopy(profile(HOME))
        value["scene"]["glows"] = []
        value["scene"]["points"][0]["at"]["move"] = [0.5, 1.0, 0.5]
        value["look"]["key_to_fill"] = {"least": 1, "most": 1000}
        file = top / "profiles" / light_profile.path_of(HOME)
        file.parent.mkdir(parents=True)
        file.write_text(json.dumps(value))
        index = {"schema": "motech.light-manifest/1", "profiles": {HOME: light_profile.path_of(HOME)}}
        (top / "profiles/manifest.json").write_text(json.dumps(index))
        return top / "pack", top / "profiles"

    def test_a_level_becomes_the_files_of_the_pack(self) -> None:
        with tempfile.TemporaryDirectory() as name:
            pack, profiles = self.folder(Path(name))
            made, measured = bake_level(pack, profiles, 0, 1)
            again = bake_level(pack, profiles, 0, 1)[0]
            written = (profiles / light_profile.path_of(HOME)).read_bytes()
        self.assertEqual(made, again)
        document = json.loads(made["levels/ragewars-light/0000/baked_light.json"])
        self.assertEqual(written, made["levels/ragewars-light/0000/light_profile.json"])
        self.assertEqual({"door": "r", "key": "g"}, measured["channels"])
        self.assertIn("levels/0000/scene_index.bin", document["source"])
        self.assertIn("models/0007.glb", document["source"])
        self.assertEqual((2, 6), struct.unpack_from("<2I", made["levels/ragewars-light/0000/baked_light.bin"], 8))
        self.assertGreater(measured["source_floor"], 0.1)
        self.assertGreater(measured["exposure"], 0)

    def test_paint_and_a_missing_profile_are_refused(self) -> None:
        with tempfile.TemporaryDirectory() as name:
            pack, profiles = self.folder(Path(name), **{"models/0007.glb": thing(0.0)})
            with self.assertRaisesRegex(SourceError, "stored colour"):
                bake_level(pack, profiles, 0, 1)
            with self.assertRaisesRegex(SourceError, "no profile"):
                bake_level(pack, profiles, 1, 1)

    def test_the_floor_of_the_source_is_measured_by_surface(self) -> None:
        glb = level_glb(files([sector([packed(0, 0)], [], [])], sun=(0, -127, 0)).__getitem__, 3)[0]
        # no volume and a sun from below: every vertex shows its baked colour and the ambient share of the sun
        shown = [min(255, int(v + 0.2196078598 * 255)) / 255 for v in (10, 20, 30)]
        luma = sum(w * decoded(v) for w, v in zip((0.2126, 0.7152, 0.0722), shown, strict=True))
        self.assertAlmostEqual(encoded(luma), source_floor(glb, 5), places=6)
        self.assertEqual([Piece(0, 0, 7, 0, 3, True)], pieces_of(glb))


if __name__ == "__main__":
    unittest.main()
