"""The one handler of the overlay kind `seeded`: the file that an overlay writes says which worker applies it."""

from typing import Any

from core import SourceError
from core.pack import Handler, Pack


def by_target(workers: dict[str, Handler]) -> Handler:
    """A handler that picks a worker by the file name of the target and refuses any other name."""

    def apply(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
        name = entry["to"].rsplit("/", 1)[-1]
        if name not in workers:
            raise SourceError(f"{entry['file']}: no seeded overlay writes {name}")
        workers[name](pack, entry, data)

    return apply
