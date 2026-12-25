"""Synthetic discs for the tests, built in code."""

import binascii
import hashlib
import lzma
import struct
import zlib

from core.disc.chd import FRAME, SECTOR, SUBCODE

BLOCK = 2048


def both(value: int) -> bytes:
    return struct.pack("<I", value) + struct.pack(">I", value)


def record(name: bytes, lba: int, size: int, flags: int = 0) -> bytes:
    length = 33 + len(name) + (len(name) + 1) % 2
    body = bytes([length, 0]) + both(lba) + both(size) + bytes(7) + bytes([flags, 0, 0, 1, 0, 0, 1, len(name)]) + name
    return body.ljust(length, b"\0")


def folder(lba: int, entries: bytes) -> bytes:
    return (record(b"\0", lba, BLOCK, 2) + record(b"\1", lba, BLOCK, 2) + entries).ljust(BLOCK, b"\0")


def iso_sectors() -> list[bytes]:
    """A volume with SYSTEM.CNF and DATA/BIG.BIN of 5000 bytes."""
    volume = bytearray(BLOCK)
    volume[:7] = b"\x01CD001\x01"
    volume[40:72] = b"FIXTURE".ljust(32)
    volume[128:132] = struct.pack("<H", BLOCK) + struct.pack(">H", BLOCK)
    volume[156:190] = record(b"\0", 18, BLOCK, 2)
    root = folder(18, record(b"DATA", 19, BLOCK, 2) + record(b"SYSTEM.CNF;1", 20, 10))
    data = folder(19, record(b"BIG.BIN;1", 21, 5000))
    big = bytes(n % 251 for n in range(5000)).ljust(3 * BLOCK, b"\0")
    cnf = b"BOOT2 = x\n".ljust(BLOCK, b"\0")
    return [bytes(BLOCK)] * 16 + [bytes(volume), bytes(BLOCK), root, data, cnf] + [big[n : n + BLOCK] for n in (0, 2048, 4096)]


class Out:
    def __init__(self) -> None:
        self.text = ""

    def add(self, value: int, width: int) -> None:
        self.text += format(value, f"0{width}b") if width else ""

    def data(self) -> bytes:
        text = self.text + "0" * (-len(self.text) % 8)
        return bytes(int(text[n : n + 8], 2) for n in range(0, len(text), 8))


def deflate(data: bytes) -> bytes:
    packer = zlib.compressobj(9, zlib.DEFLATED, -15)
    return packer.compress(data) + packer.flush()


def pack_hunk(kind: int, units: bytes) -> bytes:
    """One hunk for cdlz (0) or cdzl (1), with no sector marked for parity."""
    frames = len(units) // FRAME
    sectors = b"".join(units[n * FRAME : n * FRAME + SECTOR] for n in range(frames))
    subcode = b"".join(units[n * FRAME + SECTOR : (n + 1) * FRAME] for n in range(frames))
    assert len(subcode) == frames * SUBCODE
    filters = [{"id": lzma.FILTER_LZMA1, "dict_size": 1 << 16, "lc": 3, "lp": 0, "pb": 2}]
    base = lzma.compress(sectors, format=lzma.FORMAT_RAW, filters=filters) if kind == 0 else deflate(sectors)
    return bytes((frames + 7) // 8) + len(base).to_bytes(2, "big") + base + deflate(subcode)


def make_chd(sectors: list[bytes], track: str = "MODE1") -> bytes:
    """A CHD of 4 frames a hunk. Hunks take LZMA, deflate, raw and a copy of the first hunk in turn."""
    units = b"".join(s.ljust(FRAME, b"\0") for s in sectors)
    size = 4 * FRAME
    logical = len(units)
    units = units.ljust((len(units) + size - 1) // size * size, b"\0")
    hunks = [units[n : n + size] for n in range(0, len(units), size)]
    meta = f"TRACK:1 TYPE:{track} SUBTYPE:NONE FRAMES:{len(sectors)} PREGAP:0".encode() + b"\0"
    head_size = 124
    body = struct.pack(">4sIQ", b"CHT2", 0x01000000 | len(meta), 0) + meta
    kinds, fields, raw_map = [], [], bytearray()
    first = head_size + len(body)
    for number, hunk in enumerate(hunks):
        copy = hunks.index(hunk)
        kind = 5 if copy < number else (0, 1, 4)[number % 3]
        data = b"" if kind == 5 else hunk if kind == 4 else pack_hunk(kind, hunk)
        offset = copy if kind == 5 else head_size + len(body)
        crc = 0 if kind == 5 else binascii.crc_hqx(hunk, 0xFFFF)
        kinds.append(kind)
        fields.append((kind, len(data), crc, copy))
        raw_map += bytes([kind]) + len(data).to_bytes(3, "big") + offset.to_bytes(6, "big") + crc.to_bytes(2, "big")
        body += data
    bits = Out()
    for _ in range(16):
        bits.add(4, 4)  # 16 codes of 4 bits each, so a symbol is its own code
    for kind in kinds:
        bits.add(kind, 4)
    for kind, length, crc, copy in fields:
        if kind == 5:
            bits.add(copy, 24)
            continue
        if kind != 4:
            bits.add(length, 24)
        bits.add(crc, 16)
    packed = bits.data()
    header = struct.pack(">I", len(packed)) + first.to_bytes(6, "big")
    header += struct.pack(">HBBBB", binascii.crc_hqx(bytes(raw_map), 0xFFFF), 24, 24, 0, 0)
    head = b"MComprHD" + struct.pack(">II", head_size, 5) + b"cdlzcdzlcdfl\0\0\0\0"
    head += struct.pack(">QQQII", logical, head_size + len(body), head_size, size, FRAME)
    head += hashlib.sha1(units[:logical]).digest() + bytes(40)
    return head + body + header + packed
