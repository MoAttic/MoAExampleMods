"""Reads indexed textures back out of GS memory.

A game sends an 8 or 4 bit texture as a 32 bit image, so its bytes lie in the block order of PSMCT32. Here that image is
written into a model of GS memory and read in the block order of PSMT8 or PSMT4. Every page is 8 KiB of 32 blocks.
"""

from core import SourceError

PAGE, BLOCK = 8192, 256


def _morton(x: int, y: int, first_y: bool) -> int:
    """Interleaves the bits of a block place. PSMT4 starts with a bit of y, the others with a bit of x."""
    out, shift = 0, 0
    pair = (y, x) if first_y else (x, y)
    low, high = pair
    while low or high:
        out |= (low & 1) << shift | (high & 1) << shift + 1
        low, high, shift = low >> 1, high >> 1, shift + 2
    return out


def _ct32(x: int, y: int, pages: int) -> int:
    """The byte of pixel x, y of a PSMCT32 image that is `pages` pages wide. A page is 64 by 32, a block 8 by 8."""
    block = _morton(x % 64 // 8, y % 32 // 8, False)
    u, v = x % 8, y % 8
    word = (v // 2) * 16 + (u // 2) * 4 + (v % 2) * 2 + u % 2
    return (y // 32 * pages + x // 64) * PAGE + block * BLOCK + word * 4


def _column(x: int, y: int, bits: int) -> int:
    """The place of a pixel in its block, in pixels of `bits` bits. A block has 4 columns of 4 rows."""
    column, row = y // 4, y % 4
    half = 4 if bits == 8 else 8  # pixels of one run
    if row >= 2:
        x_in = x ^ half if column % 2 == 0 else x
        base = 1
    else:
        x_in = x if column % 2 == 0 else x ^ half
        base = 0
    if bits == 8:
        place = (x_in % 8 // 2) * 16 + x_in % 2 * 4 + x_in // 8 * 2
    else:
        place = x_in % 8 * 8 + x_in // 8 * 2
    return column * (64 if bits == 8 else 128) + place + base + row % 2 * (8 if bits == 8 else 16)


def _indexed(x: int, y: int, pages: int, bits: int) -> int:
    """The address of pixel x, y of PSMT8 or PSMT4, counted in pixels."""
    page_height, block_width = (64, 16) if bits == 8 else (128, 32)
    block = _morton(x % 128 // block_width, y % page_height // 16, bits == 4)
    page = y // page_height * pages + x // 128
    return (page * PAGE + block * BLOCK) * (8 // bits) + _column(x % block_width, y % 16, bits)


def unswizzle(data: bytes, width: int, height: int, bits: int, sent_width: int, sent_height: int) -> bytes:
    """One index byte for each pixel of a PSMT8 (`bits` 8) or PSMT4 (`bits` 4) texture.

    `data` is the image as it was sent: PSMCT32 pixels of `sent_width` by `sent_height`, from a page start.
    """
    if bits not in (4, 8) or min(width, height, sent_width, sent_height) < 1:
        raise SourceError(f"no indexed texture of {width} by {height} at {bits} bits")
    if len(data) != 4 * sent_width * sent_height or width * height * bits > 8 * len(data):
        raise SourceError(f"{len(data)} bytes do not fit {sent_width} by {sent_height} and {width} by {height}")
    memory: dict[int, int] = {}
    pages = (sent_width + 63) // 64
    for y in range(sent_height):
        for x in range(sent_width):
            at, source = _ct32(x, y, pages), 4 * (y * sent_width + x)
            for n in range(4):
                memory[at + n] = data[source + n]
    out = bytearray()
    pages = (width + 127) // 128
    try:
        for y in range(height):
            for x in range(width):
                at = _indexed(x, y, pages, bits)
                out.append(memory[at] if bits == 8 else memory[at // 2] >> at % 2 * 4 & 15)
    except KeyError:
        raise SourceError("the texture reads memory that the sent image did not fill") from None
    return bytes(out)


def palette(clut: bytes, colors: int) -> list[bytes]:
    """RGBA8 entries of a PSMCT32 CLUT in the CSM1 order. The GS alpha of 0 to 128 becomes 0 to 255."""
    if colors not in (16, 256) or len(clut) != 4 * colors:
        raise SourceError(f"{len(clut)} bytes are no CLUT of {colors} colours")
    out = []
    for index in range(colors):
        at = 4 * (index & 0xE7 | (index & 0x08) << 1 | (index & 0x10) >> 1)  # swaps bits 3 and 4
        red, green, blue, alpha = clut[at : at + 4]
        out.append(bytes((red, green, blue, min(255, (alpha * 255 + 64) // 128))))
    return out
