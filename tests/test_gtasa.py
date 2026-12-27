"""The readers and the figure of the third disc, on files built in code."""

import json
import struct
import unittest

from core import SourceError, clip_patch, skin
from core.catalog import Fighter, add_listing
from core.disc.iso9660 import Iso
from core.pack import Pack, read_overlays
from core.schema import check, load
from games import gtasa
from games.gtasa import audio, character, ifp, rw
from install import OVERLAYS
from tests.made_disc import BLOCK, folder, record

IDENTITY = {"kind": "ps2-chd", "serial": gtasa.SERIAL, "size": 1, "sha256": "0" * 64}
BONES = [0, 1, 2, 3, 4, 5]  # root, pelvis, spine, chest, neck, head: a chain, each one metre above the last


def chunk(kind: int, body: bytes) -> bytes:
    return struct.pack("<III", kind, len(body), 0x1803FFFF) + body


def inverse(height: float) -> bytes:
    """The bind matrix of an unturned bone at `height` on z."""
    return struct.pack("<16f", 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -height, 1)


def frame_list(name: bytes) -> bytes:
    rows = b"".join(struct.pack("<12fiI", *[0.0] * 12, i - 1, 0) for i in range(len(BONES)))
    info = chunk(rw.STRUCT, struct.pack("<I", len(BONES)) + rows)
    plugins = []
    for i, bone in enumerate(BONES):
        hanim = struct.pack("<III", 0x100, bone, 0 if i else len(BONES))
        if not i:
            hanim += bytes(8) + b"".join(struct.pack("<III", b, n, 0) for n, b in enumerate(BONES))
        plugins.append(chunk(rw.EXTENSION, chunk(rw.HANIM, hanim) + chunk(rw.NAME, name)))
    return chunk(rw.FRAMES, info + b"".join(plugins))


def skin_head(used: int) -> bytes:
    return struct.pack("<4B", len(BONES), used, 1, 0) + bytes(used)


def plain_clump(name: bytes) -> bytes:
    """A triangle on the pelvis, the chest and the head."""
    info = struct.pack("<IIII", rw.TEXTURED | rw.NORMALS, 1, 3, 1)
    info += struct.pack("<6f", 0, 0, 1, 0, 0, 1) + struct.pack("<4H", 1, 0, 0, 2) + bytes(24)
    info += struct.pack("<9f", 0, 0, 1, 1, 0, 3, 0, 1, 5) + struct.pack("<9f", *[1, 0, 0] * 3)
    body = skin_head(0) + bytes([1, 0, 0, 0, 3, 0, 0, 0, 5, 0, 0, 0]) + struct.pack("<12f", *[1, 0, 0, 0] * 3)
    body += b"".join(inverse(float(i)) for i in range(len(BONES)))
    geometry = chunk(rw.GEOMETRY, chunk(rw.STRUCT, info) + chunk(rw.EXTENSION, chunk(rw.SKIN, body)))
    return chunk(rw.CLUMP, frame_list(name) + chunk(rw.GEOMETRIES, geometry))


def unpack(command: int, address: int, rows: list[tuple[int, ...]], form: str) -> bytes:
    data = b"".join(struct.pack(f"<{len(row)}{form}", *row) for row in rows)
    return struct.pack("<I", command << 24 | len(rows) << 16 | 0x8000 | address) + data + bytes(-len(data) % 4)


def native_clump(last_flag: int = 0) -> bytes:
    """One strip of four vertices on the pelvis, the last one with `last_flag` as the fourth number of its place."""
    places = [(0, 0, 1024, 0), (1024, 0, 1024, 0), (0, 1024, 1024, 0), (1024, 1024, 1024, last_flag)]
    weight = struct.unpack("<I", struct.pack("<f", 1.0))[0] | 2 << 2  # bone 1
    stream = unpack(0x6D, 0, places, "h") + unpack(0x65, 1, [(2048, 4096)] * 4, "h")
    stream += unpack(0x6A, 2, [(127, 0, 0)] * 4, "b") + unpack(0x6C, 3, [(weight, 0, 0, 0)] * 4, "I")
    stream += bytes(-len(stream) % 16)
    chain = struct.pack("<IIII", 6 << 28 | len(stream) // 16, 0, 0, 0) + stream
    native = chunk(rw.STRUCT, struct.pack("<I", 4) + struct.pack("<II", len(chain), 0) + chain)
    matrices = b"".join(inverse(float(i)) for i in range(len(BONES)))
    body = chunk(rw.STRUCT, struct.pack("<I", 4) + skin_head(1) + matrices)
    info = struct.pack("<IIII", rw.NATIVE | rw.TEXTURED | rw.NORMALS, 2, 4, 1) + bytes(24)
    extension = chunk(rw.BIN_MESH, struct.pack("<III", 1, 1, 4)) + chunk(rw.NATIVE_DATA, native) + chunk(rw.SKIN, body)
    geometry = chunk(rw.GEOMETRY, chunk(rw.STRUCT, info) + chunk(rw.EXTENSION, extension))
    return chunk(rw.CLUMP, frame_list(b"Root") + chunk(rw.GEOMETRIES, geometry))


def animations(named: dict[str, dict[int, list[tuple[int, ...]]]]) -> bytes:
    """An ANP3 package. A key is (x, y, z, w, time) or, with a place, (x, y, z, w, time, a, b, c)."""
    body = b""
    for name, tracks in named.items():
        body += struct.pack("<24sIII", name.encode(), len(tracks), 0, 1)
        for bone, keys in tracks.items():
            moves = len(keys[0]) == 8
            body += struct.pack("<24sIIi", b"bone", ifp.MOVES if moves else ifp.TURNS, len(keys), bone)
            body += b"".join(struct.pack(f"<{len(key)}h", *key) for key in keys)
    return b"ANP3" + struct.pack("<I", len(body) + 28) + bytes(24) + struct.pack("<I", len(named)) + body


def standing() -> dict[int, list[tuple[int, ...]]]:
    return {0: [(0, 0, 0, 4096, 0, 0, 0, 0)]}


def made_iso(files: dict[str, bytes]) -> Iso:
    """A volume with the files, each folder path one level deep or two."""
    sectors: dict[int, bytes] = {}
    tree: dict[str, list[bytes]] = {"": []}
    at = 20
    places = {}
    for path in files:
        parts = path.split("/")
        for depth in range(1, len(parts)):
            places.setdefault("/".join(parts[:depth]), 0)
    for name in places:
        places[name], at = at, at + 1
        tree[name] = []
    for name, lba in places.items():
        above, _, last = name.rpartition("/")
        tree[above].append(record(last.encode(), lba, BLOCK, 2))
    for path, data in files.items():
        above, _, last = path.rpartition("/")
        tree[above].append(record(last.encode() + b";1", at, len(data)))
        for n in range(0, max(len(data), 1), BLOCK):
            sectors[at] = data[n : n + BLOCK].ljust(BLOCK, b"\0")
            at += 1
    for name, lba in places.items():
        sectors[lba] = folder(lba, b"".join(tree[name]))
    sectors[18] = folder(18, b"".join(tree[""]))
    volume = bytearray(BLOCK)
    volume[:7] = b"\x01CD001\x01"
    struct.pack_into("<H", volume, 128, BLOCK)
    struct.pack_into("<I", volume, 158, 18)
    struct.pack_into("<I", volume, 166, BLOCK)
    sectors[16] = bytes(volume)
    return Iso(sectors.__getitem__)


def archive(entries: dict[str, bytes]) -> bytes:
    table, data, at = b"", b"", 1
    for name, body in entries.items():
        size = (len(body) + BLOCK - 1) // BLOCK
        table += struct.pack("<IHH24s", at, size, 0, name.encode())
        data += body.ljust(size * BLOCK, b"\0")
        at += size
    return (b"VER2" + struct.pack("<I", len(entries)) + table).ljust(BLOCK, b"\0") + data


def bank_disc() -> Iso:
    """One pak with one bank of two sounds: a silent one and one of 28 samples."""
    end = bytes([0, 1]) + bytes(14)
    sounds = bytes([0, 7]) + bytes(14) + end
    head = struct.pack("<HH", 2, 0) + struct.pack("<IIHH", 0, 0, 12000, 0) + struct.pack("<IIHH", 16, 0, 8000, 0)
    return made_iso({
        gtasa.SERIAL: b"elf",
        "AUDIO/CONFIG/PAKFILES.DAT": b"SPC".ljust(audio.NAME, b"\0"),
        "AUDIO/CONFIG/BANKLKUP.DAT": struct.pack("<B3xII", 0, 0, len(sounds)),
        "AUDIO/SFX/SPC01.PAK": head.ljust(audio.HEADER, b"\0") + sounds,
    })


class Meshes(unittest.TestCase):
    def test_plain_clump_of_the_wanted_build(self) -> None:
        data = plain_clump(b"Fat") + plain_clump(b"Normal")
        mesh = rw.mesh(data, "Normal")
        self.assertEqual((mesh.name, mesh.faces, mesh.joints), ("Normal", [(0, 1, 2)], [1, 3, 5]))
        self.assertEqual([b.parent for b in mesh.bones], [-1, 0, 1, 2, 3, 4])
        with self.assertRaisesRegex(SourceError, "2 clumps"):
            rw.mesh(data)
        with self.assertRaisesRegex(SourceError, "0 clumps"):
            rw.mesh(data, "Ripped")

    def test_native_strip_and_the_flag_that_ends_no_triangle(self) -> None:
        mesh = rw.mesh(native_clump())
        self.assertEqual((len(mesh.positions), mesh.faces), (4, [(0, 1, 2), (2, 1, 3)]))
        self.assertEqual((mesh.positions[3], mesh.uvs[0], mesh.normals[0]), ((1, 1, 1), (0.5, 1), (1, 0, 0)))
        self.assertEqual(mesh.joints, [1] * 4)
        self.assertEqual(rw.mesh(native_clump(-32768)).faces, [(0, 1, 2)])

    def test_clothing_covers_skin_by_its_alpha(self) -> None:
        under = (2, 1, bytes([10, 10, 10, 255] * 2))
        over = (2, 1, bytes([200, 100, 50, 255, 200, 100, 50, 0]))
        self.assertEqual(character.cover(under, over)[2], bytes([200, 100, 50, 255, 10, 10, 10, 255]))
        with self.assertRaises(SourceError):
            character.cover((1, 1, bytes(4)), over)

    def test_archive(self) -> None:
        iso = made_iso({"MODELS/A.IMG": archive({"One.DFF": b"abc", "two.txd": b"d" * 3000})})
        found = rw.archive(iso, "MODELS/A.IMG")
        self.assertEqual(found, {"one.dff": (BLOCK, 2 * BLOCK), "two.txd": (2 * BLOCK, 4 * BLOCK)})


class Figures(unittest.TestCase):
    def test_tracks_are_sampled_between_their_keys(self) -> None:
        (name, tracks), = ifp.package(animations({"walk": {1: [(0, 0, 0, 4096, 0, 0, 0, 0), (0, 0, 0, 4096, 60, 1024, 0, 0)]}}))
        self.assertEqual((name, len(ifp.times(tracks, 30))), ("walk", 31))
        self.assertEqual(ifp.sample(tracks[1], 30)[1], (0.5, 0, 0))
        self.assertEqual(ifp.sample(tracks[1], 90)[1], (1, 0, 0))
        with self.assertRaises(SourceError):
            ifp.package(b"ANPK" + bytes(40))

    def test_a_figure_stands_on_its_feet_and_a_loop_runs_on_the_spot(self) -> None:
        walk = {0: [(0, 0, 0, 4096, 0, 0, 0, 0), (0, 0, 0, 4096, 4, 0, 1024, 0)]}
        package = dict(ifp.package(animations({"stand": standing(), "walk": walk})))
        clips = {"idle_breath": character.Motion(0, package["stand"]), "run": character.Motion(1, package["walk"])}
        mesh = rw.mesh(plain_clump(b"Normal"))
        made = character.figure("fix", "Fix", [(mesh, 0)], {0: (1, 1, bytes(4))}, clips)
        assert made.rest is not None
        parts = skin.posed(made, skin.world(made.parents, [skin.converted(p, 1.0) for p in made.rest]))
        self.assertAlmostEqual(min(p[1] for part in parts for p in part.positions), 0.0)
        self.assertEqual(parts[0].uvs, [(0, 0), (1, 0), (0, 1)])
        self.assertEqual(len(made.clips["run"][1]), 3)
        self.assertEqual([round(frame[0][0][1], 6) for frame in made.clips["run"][1]], [0.0] * 3)

    def test_every_canonical_clip_is_either_mapped_or_named_as_missing(self) -> None:
        self.assertEqual(set(skin.CLIPS), set(gtasa.CLIPS) | set(gtasa.MISSING))
        self.assertFalse(set(gtasa.CLIPS) & set(gtasa.MISSING))


class Portraits(unittest.TestCase):
    def test_both_fighters_breathe_in_a_loop_with_the_chest_turned_to_the_viewer(self) -> None:
        overlays = {entry["file"]: json.loads(data) for entry, data in read_overlays(OVERLAYS / gtasa.PACK_ID)}
        self.assertIn("portrait", skin.LOOPS)
        for name in gtasa.PREVIEWS:
            spec = overlays[f"anims/{name}.json"]
            timing, = (row for row in spec["timing"] if row["clip"] == "portrait")
            breath, = (row for row in spec["adjust"] if row["clip"] == "portrait")
            still = [[((0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]]
            self.assertEqual(60, len(clip_patch.timed(still, timing, True)))
            chest, head = breath["joints"]["chest"], breath["joints"]["head"]
            self.assertEqual({-row[2] for row in chest}, {row[2] for row in head})
            self.assertGreater(min(row[2] for row in chest), 0)
            self.assertEqual(chest[0][1:], chest[-1][1:])  # the breath ends where it began
            self.assertNotEqual(chest[0][1], chest[4][1])

    def test_the_listing_gives_each_fighter_its_preview(self) -> None:
        pack = Pack(gtasa.PACK_ID, gtasa.disc(bank_disc(), IDENTITY), "gtasa", "1")
        fighters = []
        for ident, preview in gtasa.PREVIEWS.items():
            model = f"models/gtasa/{ident}.glb"
            pack.add(model, b"model", [{"file": "fixture"}])
            fighters.append(Fighter(ident, ident, model, ("portrait",), preview=preview))
        add_listing(pack, "modpak", "Fixture", fighters, [])
        listing = json.loads(pack.files["data/gtasa/pack.json"])
        check(listing, load("pack"))
        self.assertEqual([{"yaw": -4, "zoom": 1.12, "right": 0.04, "up": -0.044},
                          {"yaw": -4, "zoom": 0.96, "right": -0.025, "up": -0.044}],
                         [row["preview"] for row in listing["characters"]])


class Pak(unittest.TestCase):
    def test_sounds_by_number(self) -> None:
        banks = audio.Banks(bank_disc())
        self.assertTrue(banks.empty(0))
        sound = banks.sound(1)
        self.assertEqual((sound.entry, sound.rate, sound.length, sound.loop), ("bank0/1", 8000, 16, None))
        self.assertEqual(banks.wav(sound)[:4], b"RIFF")
        for absent in (2, 1000):
            with self.assertRaises(SourceError):
                banks.sound(absent)

    def test_a_catalog_row_names_the_range_on_the_disc(self) -> None:
        source = gtasa.disc(bank_disc(), IDENTITY)
        pack = Pack(gtasa.PACK_ID, source, "gtasa", "1")
        catalog = {
            "schema": "modinstaller.cues/1", "owner": {"kind": "character", "id": "cj"}, "source_sha256": "0" * 64,
            "cues": [{"cue": "idle", "source": {"bank": "sfx", "key": 1}, "gain": 1, "falloff": "plain", "pick": "random"}],
            "missing": ["footstep", "jump", "land", "shoot", "pain", "death", "gib", "select", "swim", "splash"],
        }
        entry = {"file": "audio/cj.json", "to": "data/gtasa/cue-table.json"}
        gtasa.HANDLERS["cues"](pack, entry, json.dumps(catalog).encode())
        row = pack.sources["audio/gtasa/0001.wav"][0]
        self.assertEqual((row["file"], row["entry"], row["end"]), ("AUDIO/SFX/SPC01.PAK", "bank0/1", "0x000012e4"))
        with self.assertRaises(SourceError):
            source.span(0, 16, index=1)

    def test_the_catalogs_are_listed_and_made_for_the_proved_disc(self) -> None:
        for entry, data in read_overlays(OVERLAYS / gtasa.PACK_ID):
            if entry["kind"] != "cues":
                continue
            self.assertIn(entry["base"]["sha256"], gtasa.SOURCES)
            self.assertIn(json.loads(data)["source_sha256"], gtasa.SOURCES)
