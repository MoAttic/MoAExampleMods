"""Readers and writers."""

import json
import struct
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path

from core import SourceError, files, rnc, sets
from core.image import load_n64, to_z64
from tests import made


class Image(unittest.TestCase):
    def test_all_three_dump_orders_give_one_image(self) -> None:
        z64 = made.cartridge()
        v64 = b"".join(z64[i : i + 2][::-1] for i in range(0, len(z64), 2))
        n64 = b"".join(z64[i : i + 4][::-1] for i in range(0, len(z64), 4))
        self.assertEqual([to_z64(v64), to_z64(n64)], [z64, z64])

    def test_a_zip_with_one_image_reads_as_the_image_and_two_files_are_refused(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "misleading name (USA).zip"
            for count in (1, 2):
                with zipfile.ZipFile(path, "w") as archive:
                    for i in range(count):
                        archive.writestr(f"{i}.z64", made.cartridge())
                if count == 1:
                    self.assertEqual(load_n64(path).identity, made.source().identity)
            with self.assertRaisesRegex(SourceError, "2 files"):
                load_n64(path)

    def test_other_files_and_spans_outside_the_image_are_refused(self) -> None:
        with self.assertRaises(SourceError):
            to_z64(b"\0" * 256)
        for span in ((0, 257), (8, 8), (-1, 4)):
            with self.assertRaises(SourceError):
                made.source().span(*span)


class Rnc(unittest.TestCase):
    def method2(self) -> tuple[bytes, bytes]:
        out = made.Writer(2)
        out.bits("00 0")
        out.data += b"A"
        out.bits("0")
        out.data += b"B"
        out.bits("110")  # two bytes from 2 back
        out.data += b"\1"
        out.bits("1111")  # eleven bytes from 1 back
        out.data += b"\3"
        out.bits("0")
        out.data += b"\0"
        out.bits("10111 0000")  # a raw run of twelve
        out.data += b"twelve bytes"
        out.bits("1111")
        out.data += b"\0"
        out.bits("0")
        return b"ABAB" + b"B" * 11 + b"twelve bytes", bytes(out.data)

    def method1(self) -> tuple[bytes, bytes]:
        out = made.Writer(1)
        out.bits("00")
        for widths in ([0, 0, 1, 1], [0, 1], [1]):  # runs 2 and 3, distance 1, length 0
            out.number(len(widths), 5)
            for width in widths:
                out.number(width, 4)
        out.number(2, 16)
        out.bits("0 0")  # a run of 2, its extra bit clear
        out.data += b"xy"
        out.bits("0 0")  # back 2, length 2
        out.bits("1 00")  # a run of 4
        out.data += b"last"
        return b"xyxylast", bytes(out.data)

    def test_both_methods_unpack(self) -> None:
        for method, (plain, stream) in ((1, self.method1()), (2, self.method2())):
            self.assertEqual(rnc.unpack(made.block(method, plain, stream)), plain)

    def test_every_damaged_byte_is_refused(self) -> None:
        for method, (plain, stream) in ((1, self.method1()), (2, self.method2())):
            good = made.block(method, plain, stream)
            for at in [*range(16), *range(18, len(good))]:
                bad = bytearray(good)
                bad[at] ^= 0x41
                with self.assertRaises(SourceError, msg=f"method {method} byte {at}"):
                    rnc.unpack(bytes(bad))


class Sets(unittest.TestCase):
    def test_members_and_the_empty_set(self) -> None:
        self.assertEqual(sets.members(made.make_set([b"one", b"", b"three"])), [b"one", b"", b"three"])
        self.assertEqual(sets.members(made.make_set([])), [])

    def test_offsets_that_fall_or_leave_the_bytes_are_refused(self) -> None:
        good = made.make_set([b"abcd", b"efgh"])
        for at, value in ((4, 4), (8, 12), (12, 99), (0, 1 << 20)):
            bad = bytearray(good)
            struct.pack_into(">I", bad, at, value)
            with self.assertRaises(SourceError):
                sets.members(bytes(bad))

    def test_a_table_reads_in_the_form_that_the_caller_names(self) -> None:
        head = struct.pack(">II", 2, 3)
        self.assertEqual(sets.table(head + b"abcABC", 2, planes=True), [b"aA", b"bB", b"cC"])
        self.assertEqual(sets.table(head + b"aAbBcC\0\0", 2, planes=False), [b"aA", b"bB", b"cC"])
        self.assertEqual(len(sets.table(head + b"aAbBcCtail", 2, planes=False, tail=4)), 3)
        for bad, stride in ((head + b"aAbBcCtail", 2), (head + b"aAbBc", 2), (head + b"aAbBcC", 4)):
            with self.assertRaises(SourceError):
                sets.table(bad, stride, planes=False)


class Files(unittest.TestCase):
    def test_a_glb_holds_what_was_added(self) -> None:
        glb = files.Glb()
        place = glb.add([0, 1, 2, 3, -4, 5], "VEC3")
        glb.add([0, 1, 1], "SCALAR", "u16", files.INDICES)
        data = glb.finish(meshes=[{"primitives": [{"attributes": {"POSITION": place}}]}])
        magic, version, size, text = struct.unpack_from("<4sIII", data)
        self.assertEqual((magic, version, size), (b"glTF", 2, len(data)))
        document = json.loads(data[20 : 20 + text])
        blob = data[28 + text :]
        self.assertEqual(struct.unpack_from("<6f", blob), (0, 1, 2, 3, -4, 5))
        self.assertEqual(document["accessors"][0]["min"], [0, -4, 2])
        self.assertEqual(struct.unpack_from("<3H", blob, document["bufferViews"][1]["byteOffset"]), (0, 1, 1))
        self.assertEqual(document["buffers"][0]["byteLength"], len(blob))

    def test_numbers_that_do_not_fit_are_refused(self) -> None:
        for values, width, form in (([1, 2], "VEC3", "f32"), ([float("nan")], "SCALAR", "f32"), ([70000], "SCALAR", "u16")):
            with self.assertRaises(SourceError):
                files.Glb().add(values, width, form)

    def test_a_png_holds_its_pixels(self) -> None:
        pixels = bytes(i * 7 % 256 for i in range(4 * 200 * 100))  # more than one stored block
        data = files.png(200, 100, pixels)
        self.assertEqual(struct.unpack_from(">II", data, 16), (200, 100))
        size = struct.unpack_from(">I", data, 33)[0]
        rows = zlib.decompress(data[41 : 41 + size])
        self.assertEqual(b"".join(rows[y * 801 + 1 : (y + 1) * 801] for y in range(100)), pixels)
        self.assertEqual(struct.unpack_from(">I", data, 41 + size)[0], zlib.crc32(data[37 : 41 + size]))


if __name__ == "__main__":
    unittest.main()
