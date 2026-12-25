"""The contract of an as is export, on a synthetic cartridge with a root set of two banks."""

import dataclasses
import json
import unittest
from collections.abc import Iterator
from typing import Any

from core import SourceError, catalog
from core.catalog import Arena, Asset, Difference, Fighter, Gap, Layout, Part, Unlock, Weapon, Written
from core.image import Source
from core.pack import Pack, sha256
from core.schema import check, load
from games import turok1, turok2, turok3
from games.turok1.layout import LAYOUT as FIRST
from games.turok2.layout import LAYOUT as SECOND
from games.turok3.layout import LAYOUT as THIRD
from tests.made import make_set

ROOT = 0x40


def cartridge() -> Source:
    data = bytes(ROOT) + make_set([make_set([b"one.", b"two."]), make_set([b"pic."])])
    return Source(data, {"kind": "n64-z64", "size": len(data), "sha256": sha256(data), "serial": "NTST", "revision": 0})


SOURCE = cartridge()
LAYOUT = Layout("fixture", "Fixture", SOURCE.identity["sha256"], ROOT, {"objects": 0, "pictures": 1, "levels": 7}, True, {})


def read(source: Source, layout: Layout) -> Iterator[Asset | Gap]:
    for number, (start, end) in enumerate(layout.bank(source, "objects")):
        yield Asset("figure", number, 3, (source.span(start, end),), source.data[start:end])
    yield Gap("figure", 2, None, "nothing is stored", empty=True)
    yield Gap("figure", 3, None, "command 7 is not known")
    yield Gap("figure", 4, None, "command 7 is not known")


def write(pack: Pack, asset: Asset) -> Written:
    path = f"models/{pack.id}/{asset.key}.glb"
    pack.add(path, asset.content, list(asset.sources))
    clips = json.dumps({"schema": "motech.clips/1", "tracks": "data/fixture/a/clips.bin", "joints": 1, "clips": [
        {"name": "move-0004", "source_clip": 4, "frames": 1, "rate": 30, "loop": False, "offset": 0}]}).encode()
    pack.add(f"data/{pack.id}/{asset.key}/clips.json", clips, list(asset.sources))
    return Written((path,), Fighter(asset.key, f"Figure {asset.number}", path, ("move-0004",)))


def same(pack: Pack, asset: Asset, written: Written) -> Difference | None:
    return None if pack.files[written.paths[0]] == asset.content else Difference(written.paths[0], "byte 0", 1, 2)


PART = Part("figure", read, write, same)


def filled() -> tuple[Pack, catalog.Filled]:
    pack = Pack("fixture", SOURCE, "fixture", "1")
    return pack, catalog.fill(pack, LAYOUT, [PART])


class Fill(unittest.TestCase):
    def test_every_asset_is_written_and_every_gap_is_counted_with_its_reason(self) -> None:
        pack, done = filled()
        tally = done.tallies["figure"]
        self.assertEqual((2, 1, {"command 7 is not known": 2}), (tally.read, tally.empty, tally.unread))
        self.assertEqual(["figure-0000-03", "figure-0001-03"], [f.id for f in done.fighters])
        self.assertEqual(b"two.", pack.files["models/fixture/figure-0001-03.glb"])

    def test_a_number_that_differs_from_the_source_stops_the_pack(self) -> None:
        wrong = dataclasses.replace(PART, check=lambda pack, asset, written: Difference("a.glb", "vertex 5", 7, 8))
        with self.assertRaisesRegex(SourceError, "a.glb: vertex 5 is 8 and the source holds 7"):
            catalog.fill(Pack("fixture", SOURCE, "f", "1"), LAYOUT, [wrong])

    def test_a_part_that_breaks_its_word_is_refused(self) -> None:
        def twice(source: Source, layout: Layout) -> Iterator[Asset | Gap]:
            yield Gap("figure", 1, None, "a")
            yield Gap("figure", 1, None, "a")

        bad = (
            [PART, PART], [dataclasses.replace(PART, kind="maps")], [dataclasses.replace(PART, kind="shape")],
            [dataclasses.replace(PART, read=twice)], [dataclasses.replace(PART, write=lambda pack, asset: Written(()))],
            [dataclasses.replace(PART, write=lambda pack, asset: Written(("models/fixture/none.glb",)))],
        )
        for parts in bad:
            with self.assertRaises(SourceError):
                catalog.fill(Pack("fixture", SOURCE, "f", "1"), LAYOUT, parts)

    def test_a_count_that_falls_is_named(self) -> None:
        _, done = filled()
        self.assertEqual([], catalog.fallen(done.tallies, {"figure": 2}))
        self.assertEqual(["figure: 2 read, 3 before", "level: 0 read, 1 before"],
                         catalog.fallen(done.tallies, {"figure": 3, "level": 1}))


class Rows(unittest.TestCase):
    def test_a_bank_is_a_slot_of_the_root_set_of_the_right_cartridge(self) -> None:
        self.assertEqual([b"one.", b"two."], [SOURCE.data[a:b] for a, b in LAYOUT.bank(SOURCE, "objects")])
        other = dataclasses.replace(LAYOUT, sha256="0" * 64)
        for layout, name in ((LAYOUT, "sounds"), (LAYOUT, "levels"), (other, "objects")):
            with self.assertRaises(SourceError):
                layout.bank(SOURCE, name)

    def test_each_game_has_one_row_and_its_pack_takes_that_cartridge_alone(self) -> None:
        for game, layout in ((turok1, FIRST), (turok2, SECOND), (turok3, THIRD)):
            self.assertEqual([layout.pack], list(game.PACKS))
            self.assertEqual(frozenset({layout.sha256}), game.PACKS[layout.pack].sources)
            self.assertLessEqual({"objects", "pictures", "levels"}, set(layout.slots))
            self.assertLessEqual({"texture", "colour", "scale"}, set(layout.words))


class Listing(unittest.TestCase):
    def listing(self, *unlocks: Unlock) -> tuple[Pack, dict[str, Any]]:
        pack, done = filled()
        pack.add("levels/fixture/level-0001/level.json", json.dumps(LEVEL).encode(), [SOURCE.span(0, 4)])
        catalog.add_listing(pack, "rompack", "Fixture", done.fighters[::-1],
                            [Arena("level-0001", "Level 1", "levels/fixture/level-0001/level.json")],
                            [Weapon("held-0001", "Bow", "models/fixture/figure-0000-03.glb")], unlocks)
        return pack, json.loads(pack.files["data/fixture/pack.json"])

    def test_the_entries_keep_the_order_of_the_caller_and_leave_out_an_absent_portrait(self) -> None:
        pack, listing = self.listing()
        catalog.require_listing(pack)
        self.assertEqual("motech.pack/2", listing["schema"])
        self.assertEqual({"id": "figure-0001-03", "title": "Figure 1", "order": 0, "moves": ["move-0004"],
                          "model": "models/fixture/figure-0001-03.glb"}, listing["characters"][0])
        self.assertEqual({"id": "level-0001", "title": "Level 1", "order": 0, "modes": ["frag"],
                          "level": "levels/fixture/level-0001/level.json"}, listing["arenas"][0])

    def test_a_pack_is_open_unless_it_brings_steps_for_its_own_entries(self) -> None:
        self.assertNotIn("unlocks", self.listing()[1])
        first = Unlock("one", "Win twice", "wins", 2, (("characters", "figure-0000-03"),))
        pack, listing = self.listing(first)
        catalog.require_listing(pack)
        check(listing, load("pack"))
        self.assertEqual([{"id": "one", "title": "Win twice", "needs": {"of": "wins", "count": 2},
                           "opens": [{"list": "characters", "id": "figure-0000-03"}]}], listing["unlocks"])
        bad = (
            [dataclasses.replace(first, opens=(("characters", "nobody"),))], [first, first],
            [first, dataclasses.replace(first, id="two")], [dataclasses.replace(first, after="later")],
            [dataclasses.replace(first, opens=(("arenas", "level-0001"),))],
        )
        for steps in bad:
            with self.assertRaises(SourceError):
                catalog.require_listing(self.listing(*steps)[0])
        for change in ({"needs": {"of": "luck", "count": 1}}, {"needs": {"of": "wins", "count": 0}}, {"pack": "ragewars"}):
            with self.assertRaises(SourceError):
                check({**listing, "unlocks": [{**listing["unlocks"][0], **change}]}, load("pack"))

    def test_an_entry_itself_holds_no_lock_and_every_field_has_its_form(self) -> None:
        _, good = self.listing()
        schema = load("pack")
        check(good, schema)
        for name in ("characters", "arenas", "weapons"):
            for change in ({"locked": True}, {"unlock": "trial 3"}, {"order": -1}, {"order": 1.5}, {"id": "Up"},
                           {"icon": "images/a/b.png"}):
                with self.assertRaises(SourceError):
                    check({**good, name: [{**good[name][0], **change}]}, schema)
        for moves in ([], ["fly"], ["move-7"], ["runs"]):
            with self.assertRaises(SourceError):
                check({**good, "characters": [{**good["characters"][0], "moves": moves}]}, schema)
        with self.assertRaises(SourceError):
            check({**good, "schema": "motech.pack/1"}, schema)

    def test_the_rules_that_the_schema_cannot_say(self) -> None:
        def second(listing: dict[str, Any], **change: Any) -> None:
            listing["characters"][1] |= change

        first = "figure-0001-03"
        changes: tuple[dict[str, Any], ...] = ({"order": 0}, {"id": first}, {"model": "models/fixture/none.glb"},
                                               {"portrait": "images/fixture/none.png"}, {"moves": ["run"]})
        for change in changes:
            pack, listing = self.listing()
            second(listing, **change)
            pack.files["data/fixture/pack.json"] = json.dumps(listing).encode()
            with self.assertRaises(SourceError, msg=str(change)):
                catalog.require_listing(pack)
        with self.assertRaises(SourceError):
            catalog.require_listing(Pack("fixture", SOURCE, "f", "1"))
        with self.assertRaises(SourceError):
            absent = Fighter("a", "A", "models/a", ("run",))
            catalog.add_listing(Pack("fixture", SOURCE, "f", "1"), "rompack", "F", [absent], [])
        pack, _ = self.listing()
        with self.assertRaises(SourceError):
            catalog.refresh_moves(pack, "nobody")


LEVEL: dict[str, Any] = {
    "schema": "motech.level/1", "name": "level-0001", "geometry": "levels/fixture/level-0001/level.glb",
    "collision": "levels/fixture/level-0001/collision.bin", "surfaces": [{"solid": True}],
    "starts": [], "instances": [], "pickups": [],
}


if __name__ == "__main__":
    unittest.main()
