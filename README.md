# MoAExampleMods

Brings the characters of your own ROM or disc into [MonkeyWars](https://github.com/MoAttic/MonkeyWars) 1.1. The program `modinstaller` runs on
Linux and Windows and makes each pack on your machine. This repository holds code, schemas and authored overlays, and no game content.

## Install

1. Take the archive of your system from the [releases](https://github.com/MoAttic/MoAExampleMods/releases): `linux-x86_64.tar.gz` or
   `windows-x64.zip`. `SHA256SUMS` holds the digests of both.
2. Unpack it into any folder.
3. Start MonkeyWars once, so that it makes its user folder.
4. Start `modinstaller`, or `modinstaller.exe` on Windows.

The Linux program needs glibc 2.38 or a newer one, and the libraries of Wayland, xkbcommon, FreeType and Fontconfig.

## The wizard

1. **Choose ROMs.** Add cartridge images (`z64`, `n64`, `v64`, or one in a `zip`) and the disc image (`chd`). A recognized file turns green
   and lists its characters.
2. **Choose Destination.** Pick a MonkeyWars from the list, or take `Browse` for the folder of another one.
3. **Install.** Each recognized ROM becomes one pack. A ROM that fails leaves the others in place.

One release of each game is recognized, by its SHA-256 and never by its name. For a cartridge it is the digest of the `z64` image.

- **`turok1`**, Turok: Dinosaur Hunter: `0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44`
- **`turok2`**, Turok 2: `9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b`
- **`turok3`**, Turok 3: `26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706`
- **`gtasa`**, San Andreas for PlayStation 2: `3327c6ac90120448e3514f00f54234dfa0232a557b147a79be602d87076784b7`

## The command line

```sh
modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]
```

Without `--user` the program takes the one MonkeyWars of the machine, and refuses when there are more. The user folder is:

- **Linux:** `$XDG_DATA_HOME/monkeywars`, or `~/.local/share/monkeywars`
- **Windows:** `%APPDATA%\monkeywars`
- **With `portable.txt` beside the game:** `user/` beside the game

The pack goes to `packs/<id>/<id>.rompack` in that folder. The install is refused while `<id>.modpak` is there. The exit code is 0 for an
installed pack, 1 for a refusal and 2 for a wrong argument. `--help` and `--version` need nothing else.

## Build

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

[Building](docs/Building.md) names the packages, the Windows build and the release. [Layout](docs/Layout.md) explains the folders.

- [Fighters](docs/Fighters.md), [Items](docs/Items.md) and [Arenas](docs/Arenas.md) say what a pack holds.
- [Baking](docs/Baking.md) covers light, navmeshes and the check against a cartridge.

## License

[GPL-3.0-or-later](LICENSE). Each release archive also holds the license of the library in it.
