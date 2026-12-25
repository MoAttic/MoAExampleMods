"""Finds names of other games in a public checkout: python3 -m tools.name_scan <checkout> [first..last]

It reads the tracked text, the branch name and, with a range, the messages of the commits. The names live here, because a
list of them inside the public repository would itself name the games.
"""

import re
import subprocess
import sys
from pathlib import Path

NAMES = re.compile(
    r"turok[ _-]?[123]\b|dinosaur[ _-]?hunter|seeds[ _-]?of[ _-]?evil|shadow[ _-]?of[ _-]?oblivion|half[ _-]?life|goldsrc"
    r"|san[ _-]?andreas|\bgta\b|\bgordon[ _-]?freeman|big[ _-]?smoke|monkeywarsmodinstaller|(halflife|sanandreas)ps2",
    re.IGNORECASE,
)
# Text that the cartridge of the public game itself holds, by file and exact words.
OWN = {
    ("code/game/include/COMMON/PAK_SAVE_TEXT.H", '"TUROK 2"'),
    ("code/game/src/DATA/AMMO/AMMO/SETUP_UPDATENAMECURSOR_DATA.c", '"TUROK 2\\0"'),
    ("code/game/src/DATA/FRONTEND/H/CONSTANTS/GAME_TITLE_TEXT.c", '"RAGE WARS\\000\\000\\000TUROK 2"'),
    ("code/game/src/DATA/NATIVE/gameplay_constants.c", '"TUROK 2"'),
}


def scan_text(name: str, text: str) -> list[str]:
    out = []
    for number, line in enumerate(text.split("\n"), 1):
        rest = line
        for path, words in OWN:
            if path == name:
                rest = rest.replace(words, "")
        if match := NAMES.search(rest):
            out.append(f"{name}:{number}: {match.group()}")
    return out


def scan(root: Path, commits: str | None = None) -> list[str]:
    def git(*command: str) -> str:
        done = subprocess.run(["git", "-C", str(root), *command], check=True, capture_output=True)
        return done.stdout.decode("utf-8", "replace")

    out = scan_text("branch", git("branch", "--show-current"))
    for name in filter(None, git("ls-files", "-z").split("\0")):
        out += [f"{name}: {m.group()} in the path" for m in [NAMES.search(name)] if m]
        data = (root / name).read_bytes() if (root / name).is_file() else b""
        if b"\0" not in data:
            out += scan_text(name, data.decode("utf-8", "replace"))
    if commits:
        for commit in git("rev-list", commits).split():
            out += scan_text(f"commit {commit[:12]}", git("show", "-s", "--format=%B", commit))
    return out


if __name__ == "__main__":
    found = scan(Path(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else None)
    print("\n".join(found) or "name_scan: clean")
    sys.exit(bool(found))
