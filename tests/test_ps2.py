import random
import struct
import unittest

from core import SourceError
from core.ps2.adpcm import decode
from core.ps2.gs import _column, palette, unswizzle
from core.ps2.vif import unpack_stream


def code(command: int, num: int = 0, immediate: int = 0) -> bytes:
    return struct.pack("<HBB", immediate, num, command)


class Vif(unittest.TestCase):
    def test_formats_and_skipped_commands(self) -> None:
        stream = code(0x01, 0, 0x0102) + code(0x50, 0, 1) + bytes(16)
        stream += code(0x68, 2, 0x8005) + struct.pack("<6I", 1, 2, 3, 4, 5, 6)  # V3-32 with TOPS
        stream += code(0x65, 3, 0x4009) + struct.pack("<6H", 0xFFFF, 1, 2, 3, 4, 5)  # V2-16 unsigned
        stream += code(0x62, 3) + b"\xff\x02\x03\x00"  # S-8 signed
        stream += code(0x6F, 1) + struct.pack("<HH", 0b1_00011_00010_00001, 0) + code(0x97)
        got = unpack_stream(stream)
        self.assertEqual((got[0].address, got[0].add_tops, got[0].cycle, got[0].write), (5, True, 2, 1))
        self.assertEqual(got[0].rows, [(1, 2, 3, 0), (4, 5, 6, 0)])
        self.assertEqual(got[1].rows, [(65535, 1, 0, 0), (2, 3, 0, 0), (4, 5, 0, 0)])
        self.assertEqual(got[2].rows, [(-1,) * 4, (2,) * 4, (3,) * 4])
        self.assertEqual(got[3].rows, [(8, 16, 24, 128)])

    def test_mask_and_row_modes(self) -> None:
        stream = code(0x30) + struct.pack("<4I", 10, 20, 30, 40) + code(0x31) + struct.pack("<4I", 7, 0, 0, 0)
        stream += code(0x20) + struct.pack("<I", 0b11_10_01_00) + code(0x05, 0, 2)
        stream += code(0x7E, 1) + b"\x01\x02\x03\x04"  # V4-8 masked: data, row, column, held
        stream += code(0x6E, 2) + b"\x01\x01\x01\x01" * 2  # V4-8 unmasked, row mode 2 adds up
        got = unpack_stream(stream)
        self.assertEqual(got[0].rows, [(11, 20, 7, None)])
        self.assertEqual(got[1].rows, [(12, 21, 31, 41), (13, 22, 32, 42)])

    def test_refusals(self) -> None:
        for stream in (code(0x08), code(0x63, 1), code(0x6C, 1), code(0x01, 0, 0x0201) + code(0x6C, 1) + bytes(16)):
            with self.assertRaises(SourceError):
                unpack_stream(stream)


def formula_t8(sent: bytes, width: int, height: int) -> bytes:
    """The closed form that texture tools use for whole pages. It is a second source for the memory model."""
    out = bytearray()
    for y in range(height):
        for x in range(width):
            swap = (((y + 2) >> 2) & 1) * 4
            row = (((y & ~3) >> 1) + (y & 1)) & 7
            at = (y & ~15) * width + (x & ~15) * 2 + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2)
            out.append(sent[at])
    return bytes(out)


class Gs(unittest.TestCase):
    def test_psmt8_page_matches_the_closed_form(self) -> None:
        sent = random.Random(1).randbytes(128 * 64)
        self.assertEqual(unswizzle(sent, 128, 64, 8, 64, 32), formula_t8(sent, 128, 64))

    def test_psmt4_page_takes_every_nibble_once(self) -> None:
        sent = bytes(range(256)) * 32
        out = unswizzle(sent, 128, 128, 4, 64, 32)
        self.assertTrue(sorted(out) == sorted([b & 15 for b in sent] + [b >> 4 for b in sent]), "nibbles differ")
        places = {_column(x, y, 4) for x in range(32) for y in range(16)}
        self.assertTrue(places == set(range(512)), "a block of PSMT4 is not filled once")

    def test_column_tables_of_the_hardware(self) -> None:
        self.assertEqual([_column(x, 0, 4) for x in range(9)], [0, 8, 32, 40, 64, 72, 96, 104, 2])
        self.assertEqual([_column(x, 2, 4) for x in range(5)], [65, 73, 97, 105, 1])
        self.assertEqual([_column(x, 4, 4) for x in range(5)], [192, 200, 224, 232, 128])
        self.assertEqual([_column(x, 4, 8) for x in range(5)], [96, 100, 112, 116, 64])

    def test_palette_order_and_alpha(self) -> None:
        clut = b"".join(bytes((n, 0, 0, 128 if n else 64)) for n in range(256))
        got = palette(clut, 256)
        self.assertEqual([got[n][0] for n in (0, 7, 8, 16, 24, 255)], [0, 7, 16, 8, 24, 255])
        self.assertEqual((got[0][3], got[1][3]), (128, 255))

    def test_refusals(self) -> None:
        for bad in ((bytes(16), 4, 4, 8, 4, 2), (bytes(32), 64, 64, 8, 4, 2), (bytes(32), 4, 4, 16, 4, 2)):
            with self.assertRaises(SourceError):
                unswizzle(*bad)
        with self.assertRaises(SourceError):
            palette(bytes(64), 256)


def samples(pcm: bytes) -> tuple[int, ...]:
    return struct.unpack(f"<{len(pcm) // 2}h", pcm)


class Adpcm(unittest.TestCase):
    def test_nibbles_filters_and_loop(self) -> None:
        plain = bytes((0x0C, 4)) + b"\xf1" + bytes(13)  # shift 12, so a nibble is its own value
        second = bytes((0x1C, 3, 0x00)) + bytes(13)  # filter 1 decays from the last sample
        sound = decode(plain + second + b"rest of a bank  ")
        got = samples(sound.pcm)
        self.assertEqual((len(got), got[:3], sound.loop_start), (56, (1, -1, 0), 0))
        tone = samples(decode(bytes((0x00, 1)) + b"\x07" + bytes(13)).pcm)
        self.assertEqual(tone[:2], (28672, 0))
        faded = samples(decode(bytes((0x0C, 0)) + bytes(13) + b"\x70" + bytes((0x1C, 1)) + bytes(14)).pcm)
        self.assertEqual(faded[27:31], (7, 7, 7, 7))

    def test_end_mark_and_refusals(self) -> None:
        self.assertEqual(decode(bytes((0, 7)) + bytes(14)).pcm, b"")
        for bad in (b"", bytes(15), bytes((0x50, 0)) + bytes(14), bytes((0x0D, 0)) + bytes(14)):
            with self.assertRaises(SourceError):
                decode(bad)


if __name__ == "__main__":
    unittest.main()
