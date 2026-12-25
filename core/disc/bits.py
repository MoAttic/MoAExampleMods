"""A bit reader, high bit first, and the canonical Huffman code of the CHD map."""

from core import SourceError


class Bits:
    def __init__(self, data: bytes, at: int = 0) -> None:
        self.data, self.next = data, at
        self.word, self.held = 0, 0

    def _fill(self, count: int) -> None:
        while self.held < count:
            if self.next >= len(self.data):
                raise SourceError("the bit stream ends early")
            self.word = (self.word << 8 | self.data[self.next]) & (1 << self.held + 8) - 1
            self.held += 8
            self.next += 1

    def read(self, count: int) -> int:
        self._fill(count)
        self.held -= count
        return self.word >> self.held & (1 << count) - 1

    def signed(self, count: int) -> int:
        value = self.read(count)
        return value - (1 << count) if count and value >> count - 1 else value

    def align(self) -> int:
        """Drops the rest of the current byte and returns the place of the next one."""
        self.next -= self.held // 8
        self.word, self.held = 0, 0
        return self.next


class Huffman:
    def __init__(self, lengths: list[int]) -> None:
        longest = max(lengths)
        start, starts = 0, [0] * (longest + 1)
        for length in range(longest, 0, -1):
            starts[length] = start
            total = start + lengths.count(length)
            if length > 1 and total & 1:
                raise SourceError("the Huffman lengths make no code")
            start = total >> 1
        self.codes: dict[tuple[int, int], int] = {}
        for symbol, length in enumerate(lengths):
            if length:
                self.codes[length, starts[length]] = symbol
                starts[length] += 1
        self.longest = longest

    @classmethod
    def read(cls, bits: Bits, codes: int, longest: int) -> "Huffman":
        """The run length coded list of code lengths that leads the map."""
        width = 5 if longest >= 16 else 4 if longest >= 8 else 3
        lengths: list[int] = []
        while len(lengths) < codes:
            length, count = bits.read(width), 1
            if length == 1:
                length = bits.read(width)
                if length != 1:
                    count = bits.read(width) + 3
            lengths += [length] * count
        if len(lengths) != codes or max(lengths) > longest:
            raise SourceError("the Huffman table is damaged")
        return cls(lengths)

    def decode(self, bits: Bits) -> int:
        code = 0
        for length in range(1, self.longest + 1):
            code = code << 1 | bits.read(1)
            if (length, code) in self.codes:
                return self.codes[length, code]
        raise SourceError("the bits match no Huffman code")
