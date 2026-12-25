import hashlib
import struct
import tempfile
import unittest
from pathlib import Path

from core import SourceError
from core.disc.chd import FRAME, Chd, decode_cd
from core.disc.ecc import SYNC, restore
from core.disc.flac import decode_frames
from core.disc.iso9660 import Iso
from tests.made_disc import Out, deflate, iso_sectors, make_chd


def times(a: int, b: int) -> int:
    out = 0
    while b:
        out ^= a if b & 1 else 0
        a, b = (a << 1) ^ (0x11D if a & 0x80 else 0), b >> 1
    return out


def syndromes(codeword: list[int]) -> tuple[int, int]:
    """Both are zero for a good Reed Solomon word of the CD parity."""
    weighted = 0
    for value in codeword:
        weighted = times(weighted, 2) ^ value
    plain = 0
    for value in codeword:
        plain ^= value
    return plain, weighted


class Parity(unittest.TestCase):
    def test_both_parities_are_reed_solomon_words(self) -> None:
        for mode in (1, 2):
            sector = bytearray((n * 7 + n // 91) % 256 for n in range(2352))
            sector[15] = mode
            sector[2076:] = bytes(276)
            restore(sector)
            self.assertEqual(bytes(sector[:12]), SYNC)
            area = bytearray(sector[12:])
            if mode == 2:
                area[:4] = bytes(4)
            for column in range(86):
                word = [area[column + 86 * row] for row in range(24)] + [area[2064 + column], area[2150 + column]]
                self.assertEqual(syndromes(word), (0, 0))
            for major in range(52):
                start = (major >> 1) * 86 + (major & 1)
                word = [area[(start + 88 * n) % 2236] for n in range(43)] + [area[2236 + major], area[2288 + major]]
                self.assertEqual(syndromes(word), (0, 0))


def frame(channels: int, subframes: list[str]) -> bytes:
    out = Out()
    out.add(0x3FFE, 14)
    out.add(0, 2)
    out.add(6, 4)  # the block size follows in 8 bits
    out.add(9, 4)
    out.add(channels, 4)
    out.add(4, 3)
    out.add(0, 1)
    out.add(0, 8)  # frame 0
    out.add(3, 8)  # 4 samples
    out.add(0, 8)
    out.text += "".join(subframes)
    out.text += "0" * (-len(out.text) % 8)
    out.add(0, 16)
    return out.data()


def signed(value: int, width: int) -> str:
    return format(value & (1 << width) - 1, f"0{width}b")


class Flac(unittest.TestCase):
    def test_verbatim_fixed_and_side_channels(self) -> None:
        verbatim = "0" + "000001" + "0" + "".join(signed(v, 16) for v in (100, -100, 5, 7))
        # fixed order 1 from 10, then three differences of 1 in one Rice partition of parameter 1
        rise = "0" + "001001" + "0" + signed(10, 17) + "00" + "0000" + "0001" + "010" * 3
        data = frame(8, [verbatim, rise])  # left and side, so right is left minus side
        out, used = decode_frames(data + b"tail", 4)
        self.assertEqual(struct.unpack(">8h", out), (100, 90, -100, -111, 5, -7, 7, -6))
        self.assertEqual(used, len(data))

    def test_cdfl_hunk(self) -> None:
        constant = "0" + "000000" + "0" + signed(258, 16)
        data = frame(1, [constant, constant]) * 147 + deflate(bytes(96))
        self.assertEqual(decode_cd(b"cdfl", data, 1), b"\x01\x02" * 1176 + bytes(96))

    def test_damage_is_an_error(self) -> None:
        with self.assertRaises(SourceError):
            decode_frames(bytes(64), 4)


class Disc(unittest.TestCase):
    def open(self, data: bytes) -> Chd:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = Path(folder.name) / "disc"
        path.write_bytes(data)
        disc = Chd(path)
        self.addCleanup(disc.close)
        return disc

    def test_chd_and_iso(self) -> None:
        sectors = iso_sectors() + [bytes(2048)] * 8
        disc = self.open(make_chd(sectors))
        self.assertEqual({h.kind for h in disc.map}, {0, 1, 4, 5})
        self.assertEqual(disc.verify(), hashlib.sha256(b"".join(sectors)).hexdigest())
        iso = Iso(disc.sector)
        self.assertEqual((iso.volume, sorted(iso.files)), ("FIXTURE", ["DATA/BIG.BIN", "SYSTEM.CNF"]))
        self.assertEqual(iso.read("DATA/BIG.BIN"), bytes(n % 251 for n in range(5000)))
        self.assertEqual(iso.read("DATA/BIG.BIN", 2040, 2060), bytes(n % 251 for n in range(2040, 2060)))
        self.assertEqual(iso.read("SYSTEM.CNF"), b"BOOT2 = x\n")
        for bad in (("data/big.bin",), ("SYSTEM.CNF", 0, 11)):
            with self.assertRaises(SourceError):
                iso.read(*bad)

    def test_raw_mode_2_user_data(self) -> None:
        raw = bytes(15) + b"\x02" + bytes(8) + b"u" * 2048 + bytes(280)
        disc = self.open(make_chd([raw], "MODE2_RAW"))
        self.assertEqual((disc.sector(0), len(disc.unit(0))), (b"u" * 2048, 2352))
        with self.assertRaises(SourceError):
            disc.sector(1)

    def test_refusals(self) -> None:
        good = make_chd(iso_sectors())
        hunk = bytearray(good)
        disc = self.open(good)
        raw = next(h for h in disc.map if h.kind == 4)
        hunk[raw.offset] ^= 1
        with self.assertRaisesRegex(SourceError, "CRC"):
            self.open(bytes(hunk)).verify()
        other = bytearray(good)
        other[64] ^= 1
        with self.assertRaisesRegex(SourceError, "SHA-1"):
            self.open(bytes(other)).verify()
        for data in (b"nothing", good[:-1], make_chd(iso_sectors(), "AUDIO")):
            with self.assertRaises(SourceError):
                self.open(data)
        with self.assertRaises(SourceError):
            decode_cd(b"zzzz", b"", 1)
        self.assertEqual(FRAME, 2448)


if __name__ == "__main__":
    unittest.main()
