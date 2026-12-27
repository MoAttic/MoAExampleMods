"""The contract of an as is export: what a cartridge holds, how a part of it becomes files, and what the game reads.

`fill` walks the parts of one source. A part is a reader, a writer and a check for one kind of asset. The reader yields an
`Asset` for each thing it understands and a `Gap` for each thing it does not, so nothing is dropped in silence. The writer
adds the files of one asset with the stored numbers. The check reads those files back and names the first number that
differs from the source, which stops the pack.

`add_listing` writes pack.json, the one file that both sides of the contract share. It names every fighter and every arena
in menu order. A pack is open as a whole unless it brings `Unlock` steps, and a step names entries of its own pack only, so
no pack can close anything of the base game or of another pack.
"""

import json
from collections.abc import Callable, Iterable, Iterator, Mapping, Sequence
from dataclasses import asdict, dataclass, field
from itertools import chain
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.image import Source
from core.pack import Pack
from core.sets import spans

KINDS = ("shape", "figure", "held", "picture", "move", "level", "sound")


@dataclass(frozen=True)
class Layout:
    """One data row for a cartridge. Its banks are the slots of one root set, so a bank is a slot number."""

    pack: str
    title: str
    sha256: str
    root: int  # offset of the root set
    slots: Mapping[str, int]  # name of a bank to its slot
    planes: bool  # the vertex rows lie in one plane for each byte
    words: Mapping[str, int]  # words of a batch header, by what they hold

    def slot(self, source: Source, name: str) -> tuple[int, int]:
        """The byte range of a bank."""
        if source.identity["sha256"] != self.sha256:
            raise SourceError(f"the layout of {self.pack} is made for another cartridge")
        if name not in self.slots:
            raise SourceError(f"the layout of {self.pack} names no bank {name}")
        found = spans(source.data, self.root)
        if self.slots[name] >= len(found):
            raise SourceError(f"the root set of {self.pack} has no slot {self.slots[name]}")
        return found[self.slots[name]]

    def bank(self, source: Source, name: str) -> list[tuple[int, int]]:
        """The byte ranges of the members of a bank that is not packed as a whole."""
        return spans(source.data, self.slot(source, name)[0])


def _key(kind: str, number: int, variant: int | None) -> str:
    if kind not in KINDS or number < 0 or (variant is not None and variant < 0):
        raise SourceError(f"{kind} {number} {variant} names no asset")
    return f"{kind}-{number:04d}" + ("" if variant is None else f"-{variant:02d}")


@dataclass(frozen=True)
class Asset:
    """One thing that a reader understood. `content` is private to the part that reads and writes the kind."""

    kind: str
    number: int  # in its bank
    variant: int | None  # of an object that holds several
    sources: tuple[dict[str, Any], ...]  # rows of Source.span
    content: Any = field(repr=False)

    @property
    def key(self) -> str:
        """The stem of its files and the id of its entry, such as figure-0007-03."""
        return _key(self.kind, self.number, self.variant)


@dataclass(frozen=True)
class Gap:
    """One thing that a reader left out, with the reason. An empty one holds no data in the source."""

    kind: str
    number: int
    variant: int | None
    why: str
    empty: bool = False

    @property
    def key(self) -> str:
        return _key(self.kind, self.number, self.variant)


@dataclass(frozen=True)
class Preview:
    """How the bay of character select shows a fighter, beside the crop that the game takes itself."""

    yaw: float  # degrees, more turns the face to the right of the picture
    zoom: float  # 1 for the crop of the game, more comes closer. The top of the figure stays where it is
    right: float  # a move in shares of the width of the bay
    up: float  # a move in shares of the height of the bay


@dataclass(frozen=True)
class Fighter:
    """A character entry of pack.json. The game holds the first move for each one that the fighter lacks."""

    id: str
    title: str
    model: str
    moves: tuple[str, ...]  # in the order of its clips.json
    portrait: str | None = None  # None lets the menu draw the model
    preview: Preview | None = None  # None leaves the crop of the game as it is


@dataclass(frozen=True)
class Track:
    """One music track of an arena. It plays on the instruments of its pack, data/<pack>/music.bin."""

    path: str
    gain: float  # 0 to 1
    fade_ms: int  # how long it fades out when another one follows


@dataclass(frozen=True)
class Arena:
    id: str
    title: str
    level: str
    modes: tuple[str, ...] = ("frag",)
    portrait: str | None = None
    music: tuple[Track, ...] = ()  # a match plays one of them, picked at random. None leaves the music to the game


@dataclass(frozen=True)
class Weapon:
    id: str
    title: str
    model: str
    portrait: str | None = None


@dataclass(frozen=True)
class Unlock:
    """One step of the progress that a pack may offer. Its entries stay closed until the count is reached.

    The count runs in matches with a fighter or an arena of the pack, and starts when the step `after` is done. The steps
    wait behind the setting Unlock All at Once, which starts on for a pack and off for the base game. While it is on, every
    entry is open.
    """

    id: str
    title: str
    of: str  # wins, frags or matches
    count: int
    opens: tuple[tuple[str, str], ...]  # the list in pack.json and the id in it
    after: str | None = None


@dataclass(frozen=True)
class Written:
    """What a writer added for one asset, with the entry that it gives to pack.json."""

    paths: tuple[str, ...]
    entry: Fighter | Arena | Weapon | None = None


@dataclass(frozen=True)
class Difference:
    """The first number of a written file that is not the number of the source."""

    path: str
    at: str
    stored: Any
    wrote: Any


Reader = Callable[[Source, Layout], Iterable[Asset | Gap]]
Writer = Callable[[Pack, Asset], Written]
Check = Callable[[Pack, Asset, Written], Difference | None]


@dataclass(frozen=True)
class Part:
    kind: str
    read: Reader
    write: Writer
    check: Check


@dataclass
class Tally:
    """How much of one kind a source holds and how much of it was written."""

    read: int = 0
    empty: int = 0
    unread: dict[str, int] = field(default_factory=dict)  # reason to count


@dataclass(frozen=True)
class Filled:
    tallies: dict[str, Tally]
    fighters: list[Fighter]
    arenas: list[Arena]
    weapons: list[Weapon]


def fill(pack: Pack, layout: Layout, parts: Sequence[Part]) -> Filled:
    """Reads, writes and checks every asset of every part. A written file that differs from the source stops the pack."""
    done = Filled({}, [], [], [])
    for part in parts:
        if part.kind not in KINDS or part.kind in done.tallies:
            raise SourceError(f"{part.kind} is no kind of asset, or two parts take it")
        tally = done.tallies[part.kind] = Tally()
        seen: set[str] = set()
        for found in part.read(pack.source, layout):
            if found.kind != part.kind or found.key in seen:
                raise SourceError(f"the reader of {part.kind} gave {found.key} twice or gave another kind")
            seen.add(found.key)
            if isinstance(found, Gap):
                if found.empty:
                    tally.empty += 1
                else:
                    tally.unread[found.why] = tally.unread.get(found.why, 0) + 1
                continue
            written = part.write(pack, found)
            if not written.paths or not set(written.paths) <= set(pack.files):
                raise SourceError(f"the writer of {found.key} names no file, or one that is not in the pack")
            if wrong := part.check(pack, found, written):
                raise SourceError(f"{wrong.path}: {wrong.at} is {wrong.wrote} and the source holds {wrong.stored}")
            tally.read += 1
            if isinstance(written.entry, Fighter):
                done.fighters.append(written.entry)
            elif isinstance(written.entry, Arena):
                done.arenas.append(written.entry)
            elif written.entry is not None:
                done.weapons.append(written.entry)
    return done


def fallen(now: Mapping[str, Tally], before: Mapping[str, int]) -> list[str]:
    """The kinds of which fewer assets were read than `before` says. A gate fails on any."""
    return [f"{kind}: {now[kind].read if kind in now else 0} read, {count} before"
            for kind, count in before.items() if kind not in now or now[kind].read < count]


def _rows(entries: Sequence[Fighter | Arena | Weapon]) -> Iterator[dict[str, Any]]:
    for order, entry in enumerate(entries):
        row: dict[str, Any] = {"id": entry.id, "title": entry.title, "order": order}
        if isinstance(entry, Fighter):
            row |= {"model": entry.model, "moves": list(entry.moves)}
            if entry.preview is not None:
                row["preview"] = asdict(entry.preview)
        elif isinstance(entry, Arena):
            row |= {"level": entry.level, "modes": list(entry.modes)}
            if entry.music:
                row["music"] = [asdict(track) for track in entry.music]
        else:
            row["model"] = entry.model
        yield row if entry.portrait is None else {**row, "portrait": entry.portrait}


def _step(unlock: Unlock) -> dict[str, Any]:
    needs: dict[str, Any] = {"of": unlock.of, "count": unlock.count}
    if unlock.after is not None:
        needs["after"] = unlock.after
    return {"id": unlock.id, "title": unlock.title, "needs": needs,
            "opens": [{"list": name, "id": entry} for name, entry in unlock.opens]}


def add_listing(pack: Pack, kind: str, title: str, fighters: Sequence[Fighter], arenas: Sequence[Arena],
                weapons: Sequence[Weapon] = (), unlocks: Sequence[Unlock] = ()) -> None:
    """Adds pack.json. The entries stand in menu order, so a caller puts the ones that a person looked at first."""
    listing = {"schema": "motech.pack/2", "id": pack.id, "kind": kind, "title": title, "characters": list(_rows(fighters)),
               "arenas": list(_rows(arenas)), "weapons": list(_rows(weapons))}
    if unlocks:
        listing["unlocks"] = [_step(unlock) for unlock in unlocks]
    mains = [entry.model for entry in fighters] + [entry.level for entry in arenas] + [entry.model for entry in weapons]
    if absent := set(mains) - set(pack.files):
        raise SourceError(f"pack.json names {sorted(absent)}, which the pack does not hold")
    rows = list(chain.from_iterable(pack.sources[path] for path in mains))
    pack.add(f"data/{pack.id}/pack.json", json_bytes(listing), [r for n, r in enumerate(rows) if r not in rows[:n]])


def refresh_moves(pack: Pack, fighter: str) -> None:
    """Writes the names of clips.json into the entry of a fighter, for an overlay that adds clips after the listing."""
    path = f"data/{pack.id}/pack.json"
    listing = json.loads(pack.files[path])
    for entry in listing["characters"]:
        if entry["id"] == fighter:
            entry["moves"] = _moves(pack, fighter)
            pack.files[path] = json_bytes(listing)
            return
    raise SourceError(f"{path} names no fighter {fighter}")


def _moves(pack: Pack, fighter: str) -> list[str]:
    path = f"data/{pack.id}/{fighter}/clips.json"
    if path not in pack.files:
        raise SourceError(f"the fighter {fighter} has no {path}")
    return [row["name"] for row in json.loads(pack.files[path])["clips"]]


def require_listing(pack: Pack) -> None:
    """The rules of pack.json that its schema cannot say. Call it on a pack whose overlays are applied."""
    path = f"data/{pack.id}/pack.json"
    if path not in pack.files:
        raise SourceError(f"the pack has no {path}")
    listing = json.loads(pack.files[path])
    for name, main in (("characters", "model"), ("arenas", "level"), ("weapons", "model")):
        entries = listing[name]
        for unique in ("id", "order"):
            values = [entry[unique] for entry in entries]
            if len(set(values)) != len(values):
                raise SourceError(f"{path}: two {name} share one {unique}")
        for entry in entries:
            if absent := {entry[key] for key in (main, "portrait") if key in entry} - set(pack.files):
                raise SourceError(f"{path}: {entry['id']} names {sorted(absent)}, which the pack does not hold")
            tracks = {track["path"] for track in entry.get("music", [])}
            if absent := (tracks | {f"data/{pack.id}/music.bin"} if tracks else set()) - set(pack.files):
                raise SourceError(f"{path}: the music of {entry['id']} needs {sorted(absent)}, which the pack does not hold")
            if name == "characters" and (entry["moves"] != _moves(pack, entry["id"])
                                         or len(set(entry["moves"])) != len(entry["moves"])):
                raise SourceError(f"{path}: the moves of {entry['id']} are not the names of its clips.json, each once")
    _require_steps(path, listing)


def _require_steps(path: str, listing: dict[str, Any]) -> None:
    """A step follows an earlier one, opens entries of this pack that no other step opens, and leaves each list a start."""
    closed: set[tuple[str, str]] = set()
    done: set[str] = set()
    for step in listing.get("unlocks", []):
        if step["id"] in done or step["needs"].get("after", step["id"]) not in done | {step["id"]}:
            raise SourceError(f"{path}: the step {step['id']} stands twice, or it follows no earlier step")
        done.add(step["id"])
        for opened in step["opens"]:
            key = (opened["list"], opened["id"])
            if key in closed or all(entry["id"] != key[1] for entry in listing[key[0]]):
                raise SourceError(f"{path}: the step {step['id']} opens {key[1]}, which is open already or not in {key[0]}")
            closed.add(key)
    for name in ("characters", "arenas", "weapons"):
        if listing[name] and all((name, entry["id"]) in closed for entry in listing[name]):
            raise SourceError(f"{path}: every entry of {name} is closed at the start")
