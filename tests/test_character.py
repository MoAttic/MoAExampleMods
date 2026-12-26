"""The vertex, texture and track readers, the figure writer and the character of the first game."""

import json
import struct
import unittest
from pathlib import Path
from unittest import mock

from core import SourceError, clip_patch, n64gfx, skin
from core.catalog import Fighter
from core.files import glb_parts
from core.n64gfx import Batch, Corner
from core.pack import Pack
from games.turok1 import character as first
from tests import figures
from tests.made import make_set


class Readers(unittest.TestCase):
    def test_a_large_batch_refills_the_ring_after_each_marked_word(self) -> None:
        word, later = 0 << 10 | 1 << 5 | 2, 16 << 10 | 17 << 5 | 18
        faces = n64gfx.ring_faces([word, word | 0x8000, word, word | 0x8000, later | 0x8000], 56)
        self.assertEqual([(0, 1, 2), (0, 1, 2), (32, 33, 34), (32, 33, 34), (48, 49, 50)], faces)
        with self.assertRaises(SourceError):
            n64gfx.ring_faces([word | 0x8000], 64)

    def test_commands_give_joints_and_new_coordinates_that_are_not_scaled_again(self) -> None:
        body = bytes.fromhex("4001 2003 8022 60 0040 0020 8022 0000".replace(" ", ""))
        block = n64gfx.vertices(figures.vertex_block(figures.CORNERS, planes=False), planes=False)
        head = struct.pack(">6I", 0, 0x800, 0, 0, 0, 0x40004000)
        with self.assertRaises(SourceError):
            n64gfx.later_batches(block, [make_set([head, body[:-6]])] * 2, 1)
        window = n64gfx.Window(3)
        self.assertEqual([(0, 1, 2), (3, 1, 2)], window.faces(body))
        self.assertEqual(([(0, 64, 32)], {0: 1, 1: 1, 2: 1}), (window.copies, window.joints))
        batch = n64gfx.later_batches(block, [make_set([head, body])], 1)[0]
        self.assertTrue(batch.mirror)
        self.assertEqual([(0.0, 0.0), (0.25, 0.0), (0.0, 0.25), (2.0, 1.0)], [c.uv for c in batch.corners])

    def test_planes_and_rows_give_the_same_vertices_and_a_texture_has_its_palette(self) -> None:
        plain, planes = (n64gfx.vertices(figures.vertex_block(figures.CORNERS, p), p) for p in (False, True))
        self.assertEqual(plain, planes)
        self.assertEqual((0, -127, 0), plain[0].normal)
        width, height, frames = n64gfx.texture(figures.texture())
        self.assertEqual((2, 2, bytes([255, 0, 0, 255]) * 4), (width, height, frames[0]))

    def test_tracks_of_the_later_layout(self) -> None:
        with self.assertRaises(SourceError):  # one rotation track and no sync word
            n64gfx.cubic_tracks(make_set([struct.pack(">iiifii8x", 0, 1, 0, 0.0, 1, 0), b"", bytes(16)]))
        frames, moves, turns = n64gfx.cubic_tracks(figures.streams(2, [[1.0, 2.0], [0.0, 0.0], [0.0, 0.0]], []))
        self.assertEqual((2, [(1.0, 0.0, 0.0), (2.0, 0.0, 0.0)], []), (frames, moves[0], turns))

    def test_a_delta_stream_holds_the_first_value_times_256(self) -> None:
        data = struct.pack(">H", 2) + bytes([0, 1, 0])  # header of shift 0, first value 4, two steps of 0
        self.assertEqual([1], [len(c) for c in [first.stream(data, 1)]])
        self.assertEqual(2, len(first.stream(data, 1)[0]))
        raw = struct.pack(">i4f6f", 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6)
        self.assertEqual([(1.0, 2.0, 3.0), (4.0, 5.0, 6.0)], first.positions(raw, 2))


def first_model() -> bytes:
    """Two nodes, one batch each, and one clip of two frames that moves the root."""
    nodes = []
    for children in ((1,), ()):
        links = struct.pack(f">II{len(children)}I", 4, len(children), *children)
        words = figures.table(2, [struct.pack(">H", 0x8000 | 2 << 5 | 1)])  # clockwise around the normals, as stored
        batch = make_set([figures.head(), words, figures.vertex_block(figures.CORNERS, planes=True)])
        nodes.append(make_set([links, b"", make_set([make_set([batch])])]))
    moving = struct.pack(">i4f6f", 0, 0, 0, 0, 1, 0, 0, 40, 0, 40, 50)  # two frames of x, y, z
    chunks = [figures.table(2, [bytes(2)] * 2), figures.pairs([(0, 0xFFFF), (0xFFFF, 0xFFFF)]),
              figures.rest([(0, 0, 40), (0, 0, 40)]), figures.table(len(moving), [moving]), figures.table(8, [])]
    return make_set([b"", make_set([b"", make_set(nodes)]), make_set([make_set(chunks)])])


class FirstCharacter(unittest.TestCase):
    def setUp(self) -> None:
        figures.shrink(self, first, {"idle_breath": 0, "run": 0})
        self.pack = Pack("fixture", figures.cartridge(0x100, 0x2000, first_model()), "fixture", "1")

    def test_add_writes_every_file_of_the_character(self) -> None:
        entry = first.add(self.pack)
        self.assertEqual(Fighter("turok", "Turok", "models/fixture/turok.glb", ("idle_breath", "run"),
                                 "images/fixture/turok.png"), entry)
        base = "data/fixture/turok"
        rig, ragdoll, clips = (json.loads(self.pack.files[f"{base}/{n}.json"]) for n in ("rig", "ragdoll", "clips"))
        self.assertEqual([-1, 0], [j["parent"] for j in rig["joints"]])
        for at, want in zip(rig["joints"][0]["position"], (0, 40 / 240, 0), strict=True):
            self.assertAlmostEqual(want, at)  # z up in the source is y up in the pack
        self.assertEqual(5, len(rig["tags"]))
        self.assertEqual([-1, 0], [j["parent"] for j in ragdoll["joints"]])
        data = self.pack.files[f"{base}/clips.bin"]
        self.assertEqual((b"MTCL", 1, 2, 2), struct.unpack_from("<4sIII", data))
        self.assertEqual(16 + 2 * 2 * 2 * 28, len(data))
        self.assertEqual([("idle_breath", 16, True), ("run", 128, True)],
                         [(c["name"], c["offset"], c["loop"]) for c in clips["clips"]])
        last = struct.unpack_from("<7f", data, 16 + 2 * 28)  # the root in frame 1: x 0, y 40, z 50 of the source
        self.assertAlmostEqual(50 / 240, last[1])
        self.assertAlmostEqual(-40 / 240, last[2])
        glb = self.pack.files["models/fixture/turok.glb"]
        document = json.loads(glb[20 : 20 + struct.unpack_from("<I", glb, 12)[0]])
        self.assertEqual(2, len(document["skins"][0]["joints"]))
        self.assertEqual([{"uri": "textures/fixture/0000.png"}], document["images"])
        self.assertIn("textures/fixture/0000.png", self.pack.files)
        self.pack.finish()

    def test_every_triangle_winds_around_its_outward_normals(self) -> None:
        first.add(self.pack)
        glb = self.pack.files["models/fixture/turok.glb"]
        document, blob = glb_parts(glb)

        def rows(index: int) -> list[tuple[float, ...]]:
            accessor = document["accessors"][index]
            view = document["bufferViews"][accessor["bufferView"]]
            code, width = {5126: ("f", 3), 5123: ("H", 1)}[accessor["componentType"]]
            raw = blob[view["byteOffset"] : view["byteOffset"] + view["byteLength"]]
            return list(struct.iter_unpack(f"<{width}{code}", raw))

        primitives = document["meshes"][0]["primitives"]
        self.assertEqual(2, len(primitives))
        for primitive in primitives:
            points, normals = (rows(primitive["attributes"][name]) for name in ("POSITION", "NORMAL"))
            indices = [i for (i,) in rows(primitive["indices"])]
            a, b, c = (points[i] for i in indices)
            (ux, uy, uz), (vx, vy, vz) = ([q[k] - a[k] for k in range(3)] for q in (b, c))
            face = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
            for i in indices:
                self.assertEqual((0.0, 0.0, 1.0), normals[i])  # the side the fixture faces, away from its source -y
                self.assertGreater(sum(f * n for f, n in zip(face, normals[i], strict=True)), 0)

    def test_run_stays_in_place_and_other_clips_keep_their_root(self) -> None:
        made, _ = first.figure(self.pack.source)
        self.assertEqual((0.0, 0.0, 50.0), made.clips["run"][1][1][0][0])  # the height stays, the walk goes
        self.assertEqual((0.0, 40.0, 50.0), made.clips["idle_breath"][1][1][0][0])

    def test_a_figure_without_an_idle_clip_or_with_an_unknown_name_is_refused(self) -> None:
        for clips in ({"run": 0}, {"idle_breath": 0, "dance": 0}):
            with mock.patch.object(first, "CLIPS", clips), self.assertRaises(SourceError):
                first.add(Pack("fixture", self.pack.source, "fixture", "1"))


class RunInPlace(unittest.TestCase):
    def test_run_and_run_back_keep_the_pelvis_bounded_after_the_overlay_timing(self) -> None:
        still = (0.0, 0.0, 0.0, 1.0)
        sway, gait = (0, 2, 3, 2, 0, -2, -3, -2, 0), (0, 5, -5, 0, 0, 4, -4, 0, 0)
        walked = [[((sway[i], -160.0 * i + gait[i], 250.0 + sway[i]), still), ((0.0, 0.0, 40.0), still)] for i in range(9)]
        run = first.in_place(walked, [-1, 0])
        self.assertEqual([p[1] for p in walked], [p[1] for p in run])  # a child keeps its place under its parent
        self.assertEqual([(p[0][0][0], p[0][0][2]) for p in walked], [(p[0][0][0], p[0][0][2]) for p in run])
        spec = json.loads((Path(__file__).parents[1] / "overlays/turok1/anims/turok.json").read_text())
        timing = next(t for t in spec["timing"] if t["clip"] == "run")
        back = next(c for c in spec["clips"] if c["name"] == "run_back")
        forward = clip_patch.timed(run, timing, True)
        for frames in (forward, clip_patch.patched([-1, 0], ["pelvis", "chest"], forward, back)):
            along = [pose[0][0][1] for pose in frames]
            self.assertLess(max(along) - min(along), 15)
            self.assertLess(max(abs(b - a) for a, b in zip(along, along[1:] + along[:1], strict=True)), 8)  # the loop too

    def test_a_clip_of_one_frame_is_refused(self) -> None:
        with self.assertRaises(SourceError):
            first.in_place([[((0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]], [-1])


class Shoulder(unittest.TestCase):
    def test_the_ring_behind_the_pivot_of_the_named_arm_goes_to_the_chest(self) -> None:
        still = (0.0, 0.0, 0.0, 1.0)
        places = [((0.0, 10.0, 0.0), still), ((5.0, 0.0, 0.0), still), ((8.0, 0.0, 0.0), still),
                  ((-5.0, 0.0, 0.0), still), ((-8.0, 0.0, 0.0), still)]
        corners = [Corner(joint, (x, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0)) for joint, x in ((1, -1.0), (1, 4.0), (3, 1.0))]
        figure = skin.Figure(
            "fixture", "Fixture", 1.0, ["chest", "upper_arm_l", "forearm_l", "upper_arm_r", "forearm_r"],
            [-1, 0, 1, 0, 3], [Batch(None, (255, 255, 255, 255), False, corners, [])], {},
            {"idle_breath": (0, [places])}, hand="chest", head="chest", chest="chest", upper=[], lower=[], bodies=[])
        skin.keep_shoulder(figure, "l")
        ring, elbow, other = figure.batches[0].corners
        self.assertEqual((0, (4.0, 0.0, 0.0)), (ring.joint, ring.position))  # where it was, now told from the chest
        self.assertEqual([1, 3], [elbow.joint, other.joint])
