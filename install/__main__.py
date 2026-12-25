"""python3 -m install --pack <id> --source <your ROM or disc> --user <the MonkeyWars user folder>"""

import argparse
import sys
from pathlib import Path

from core import SourceError
from install import build, converters, install


def main() -> int:
    offered = converters()
    parser = argparse.ArgumentParser(prog="python3 -m install", description="Make a pack from your own ROM or disc.")
    parser.add_argument("--pack", required=True, help=f"one of: {', '.join(sorted(offered)) or 'none yet'}")
    parser.add_argument("--source", required=True, type=Path, help="your own ROM or disc image")
    parser.add_argument("--user", required=True, type=Path, help="the MonkeyWars user folder")
    args = parser.parse_args()
    try:
        if args.pack not in offered:
            raise SourceError(f"no game offers the pack {args.pack}")
        converter = offered[args.pack]
        target = install(args.pack, build(args.pack, converter, args.source), converter.ending, args.user)
    except (SourceError, OSError) as error:
        print(f"install: {error}", file=sys.stderr)
        return 1
    print(f"install: {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
