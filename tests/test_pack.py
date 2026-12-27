"""The pack, its manifest, the overlays, the installer and the two gates."""

import io
import json
import struct
import tempfile
import unittest
import zipfile
from pathlib import Path
from types import SimpleNamespace
from typing import Any
from unittest import mock

from core import SourceError, files, schema
from core.catalog import Arena, add_listing
from core.files import json_bytes
from core.image import Source, load_n64
from core.pack import Converter, Pack, apply_overlays, sha256
from install import build, install
from tests import made
from tools import clean_gate, name_scan

KEYS = [{"seconds": s, "position": [0.0, 1.0, 2.0], "target": [0.0, 1.0, 2.0]} for s in (0, 2)]
TOUR = {"schema": "motech.camera-tour/1", "loop": True, "keys": KEYS}


def convert(source: Source, pack: Pack) -> None:
    pack.add("levels/fixture/arena/collision.bin", source.data[:64], [source.span(0, 64, slot=1)])


def write_overlay(root: Path, base: str = "", **change: Any) -> Path:
    folder = root / "fixture"
    (folder / "camera").mkdir(parents=True)
    data = json_bytes(TOUR)
    (folder / "camera/tour.json").write_bytes(data)
    entry = {"file": "camera/tour.json", "sha256": sha256(data), "kind": "place", "to": "levels/fixture/arena/camera_tour.json",
             "base": {"path": "levels/fixture/arena/collision.bin", "sha256": base or sha256(made.source().data[:64])}} | change
    (folder / "overlay.json").write_bytes(json_bytes({"schema": "modinstaller.overlay/1", "pack": "fixture", "files": [entry]}))
    return folder


class Temporary(unittest.TestCase):
    def setUp(self) -> None:
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name)


class FakeGit:
    """Answers the questions of the two gates about a folder in which git tracks every file. Any other question is an error."""

    def __init__(self, root: Path) -> None:
        self.root, self.branch, self.messages = root, "main", list[str]()

    def run(self, command: list[str], check: bool, capture_output: bool) -> SimpleNamespace:
        if command[:3] != ["git", "-C", str(self.root)] or not (check and capture_output):
            raise AssertionError(command)
        match command[3:]:
            case ["ls-files", "-z"] | ["ls-files", "-z", "--cached", "--others", "--exclude-standard"]:
                names = [p.relative_to(self.root).as_posix() for p in self.root.rglob("*") if p.is_file()]
                said = "".join(f"{name}\0" for name in names)
            case ["branch", "--show-current"]:
                said = f"{self.branch}\n"
            case ["rev-list", "HEAD"]:
                said = "".join(f"{number:040d}\n" for number in reversed(range(len(self.messages))))
            case ["show", "-s", "--format=%B", commit]:
                said = f"{self.messages[int(commit)]}\n\n"
            case other:
                raise AssertionError(other)
        return SimpleNamespace(stdout=said.encode())


class Packs(Temporary):
    def test_paths_and_files_that_the_game_would_refuse(self) -> None:
        pack, rows = Pack("fixture", made.source(), "fixture", "1"), [{"slot": 0}]
        bad = "maps/fixture/a.glb models/fixture/A.glb models/fixture/../a.glb models/other/a.glb models/a.glb pack.json"
        for path in f"{bad} textures/fixture/a.jpg data/fixture/unknown.json models/fixture/b./a.glb".split():
            with self.assertRaises(SourceError, msg=path):
                pack.add(path, b"{}", rows)
        for data, sources in ((b"", rows), (b"x", [])):
            with self.assertRaises(SourceError):
                pack.add("models/fixture/a.glb", data, sources)
        pack.add("models/fixture/a.glb", b"x", rows)
        with self.assertRaisesRegex(SourceError, "exists"):
            pack.add("models/fixture/a.glb", b"x", rows)

    def test_every_schema_is_readable_and_closed(self) -> None:
        for path in schema.FOLDER.glob("*.json"):
            loaded = schema.load(path.stem)
            for rule in loaded.values() if path.stem == "defs" else [loaded]:
                if rule["type"] == "object":
                    self.assertIs(rule["additionalProperties"], False, path.stem)
                self.assertLessEqual(set(rule), schema.KNOWN, path.stem)

    def test_the_checker_names_the_place_of_a_break(self) -> None:
        breaks: list[tuple[dict[str, Any], str]] = [
            ({"loop": 1}, r"\$\.loop"), ({"keys": []}, r"\$\.keys"), ({"extra": 1}, "extra is not a known"),
            ({"keys": [TOUR["keys"], TOUR["keys"]]}, r"keys\[0\]"), ({"schema": "motech.camera-tour/2"}, r"\$\.schema"),
        ]
        schema.check(TOUR, schema.load("camera_tour"))
        for change, place in breaks:
            with self.assertRaisesRegex(SourceError, place):
                schema.check(TOUR | change, schema.load("camera_tour"))
        with self.assertRaisesRegex(SourceError, "does not know"):
            schema.check(1, {"oneOf": []})

    def test_an_overlay_goes_on_its_own_base_only(self) -> None:
        good = write_overlay(self.root / "good")
        pack = Pack("fixture", made.source(), "fixture", "1")
        convert(pack.source, pack)
        apply_overlays(pack, good, {})
        manifest = pack.finish()
        self.assertEqual(manifest["overlays"][0]["path"], "overlays/fixture/camera/tour.json")
        self.assertEqual(json.loads(pack.files["levels/fixture/arena/camera_tour.json"]), TOUR)
        for name, change in (("base", {"base": "0" * 64}), ("digest", {"sha256": "0" * 64}), ("kind", {"kind": "cues"})):
            other = Pack("fixture", made.source(), "fixture", "1")
            convert(other.source, other)
            with self.assertRaises(SourceError, msg=name):
                apply_overlays(other, write_overlay(self.root / name, **change), {})
        (good / "camera/stray.json").write_text("{}")
        with self.assertRaisesRegex(SourceError, "stray"):
            apply_overlays(pack, good, {})

    def test_a_file_that_an_overlay_breaks_stops_the_pack(self) -> None:
        def broken(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
            pack.files[entry["to"]] = json_bytes(json.loads(data) | {"loop": 1})

        pack = Pack("fixture", made.source(), "fixture", "1")
        convert(pack.source, pack)
        pack.add("levels/fixture/arena/camera_tour.json", json_bytes(TOUR), [{"slot": 0}])
        apply_overlays(pack, write_overlay(self.root, kind="clip-patch"), {"clip-patch": broken})
        with self.assertRaisesRegex(SourceError, r"camera_tour\.json\.loop"):
            pack.finish()

    def test_build_and_install_give_one_archive_and_touch_nothing_else(self) -> None:
        rom, user = self.root / "rom.z64", self.root / "user"
        rom.write_bytes(made.cartridge())
        (user / "mods/fixture").mkdir(parents=True)
        (user / "mods/fixture/save.bin").write_bytes(b"mine")

        def listed(source: Source, pack: Pack) -> None:
            convert(source, pack)
            add_listing(pack, "rompack", "Fixture", [], [Arena("arena", "Arena", "levels/fixture/arena/collision.bin")])

        converter = Converter("fixture", "1", "rompack", frozenset({made.source().identity["sha256"]}), load_n64, listed)
        write_overlay(self.root / "overlays")
        first, second = (build("fixture", converter, rom, self.root / "overlays") for _ in range(2))
        self.assertEqual(first, second)
        target = install("fixture", first, converter.ending, user)
        install("fixture", second, converter.ending, user)
        self.assertEqual(sorted(p.name for p in target.parent.iterdir()), ["fixture.rompack", "save.bin"])
        self.assertEqual(target.stat().st_mode & 0o777, 0o644)
        with zipfile.ZipFile(io.BytesIO(first)) as archive:
            self.assertTrue(all(i.compress_type == zipfile.ZIP_STORED for i in archive.infolist()))
            self.assertTrue(all(name.split("/")[1] == "fixture" for name in archive.namelist()))
            manifest = json.loads(archive.read("data/fixture/extract-manifest.json"))
        row = manifest["files"]["levels/fixture/arena/collision.bin"]["sources"][0]
        self.assertEqual((row["start"], row["end"], row["slot"]), ("0x00000000", "0x00000040", 1))
        rom.write_bytes(made.cartridge(0x200))
        with self.assertRaisesRegex(SourceError, "no proof"):
            build("fixture", converter, rom, self.root / "overlays")
        with self.assertRaisesRegex(SourceError, "no folder"):
            install("fixture", first, "rompack", self.root / "absent")


class Gates(Temporary):
    def setUp(self) -> None:
        super().setUp()
        self.git = FakeGit(self.root)
        patched = mock.patch("subprocess.run", self.git.run)
        patched.start()
        self.addCleanup(patched.stop)

    def test_planted_content_is_refused_under_a_harmless_name(self) -> None:
        (self.root / "notes.md").write_text("clean\n")
        write_overlay(self.root / "overlays")
        self.assertEqual(clean_gate.findings(self.root), [])
        glb = files.Glb()
        glb.add([0.0], "SCALAR")
        planted = {
            "PNG": files.png(1, 1, b"\0\0\0\xff"), "WAV": b"RIFF" + struct.pack("<I", 36) + b"WAVEfmt ",
            "glTF": glb.finish(), "CHD": b"MComprHD" + bytes(16),
            "cartridge image": made.cartridge(), "packed cartridge": made.block(2, b"a", b"\0a"),
            "binary": made.cartridge()[128:], "disc image": b" " * 0x8001 + b"CD001", "1 MiB": b"a\n" * (1 << 20),
            "hide content": b"ab" * 2000, "archive": b"PK\3\4",
        }
        for what, data in planted.items():
            (self.root / "notes.md").write_bytes(data)
            with self.subTest(what):
                self.assertRegex("\n".join(clean_gate.findings(self.root)), f"notes.md: .*{what}")

    def test_an_overlay_without_a_true_base_or_listing_is_refused(self) -> None:
        folder = write_overlay(self.root / "overlays")
        (folder / "nav" / "arena").mkdir(parents=True)
        mesh, good, bad = "nav/arena/navmesh.bin", b"MTNV\xff\0", b"\xff\0"
        cases = ((mesh, good, True), (mesh, bad, False), ("nav/arena/other.bin", good, False), ("nav/navmesh.bin", good, False))
        for name, data, allowed in cases:
            (folder / name).write_bytes(data)
            self.assertRegex(clean_gate.findings(self.root)[-1], "does not list exactly")
            self.assertEqual(clean_gate.judge(f"overlays/fixture/{name}", data) is None, allowed)
            (folder / name).unlink()
        (folder / "overlay.json").unlink()
        self.assertEqual(len(clean_gate.findings(self.root)), 1)

    def test_the_name_scan_reads_text_paths_branch_and_commits(self) -> None:
        own = self.root / "code/game/src/DATA/NATIVE/gameplay_constants.c"
        own.parent.mkdir(parents=True)
        own.write_text('static char name[] = "TUROK 2"; /* Turok: Rage Wars, an afterlife */\n')
        self.git.messages.append("feat(pack): add the fixture pack")
        self.assertEqual(name_scan.scan(self.root, "HEAD"), [])
        own.write_text('static char name[] = "TUROK 2"; /* like Turok 3 */\n')
        (self.root / "half_life.txt").write_text("plain\n")
        self.git.messages.append("feat(pack): add San Andreas")
        self.git.branch = "turok1-pack"
        found = "\n".join(name_scan.scan(self.root, "HEAD"))
        for place in ("constants.c:1: Turok 3", "half_life.txt: half_life in the path", "branch:1: turok1", "San Andreas"):
            self.assertIn(place, found)


if __name__ == "__main__":
    unittest.main()
