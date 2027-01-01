An example repository for character, weapon, level, and scripting mods for [MoTech](https://github.com/MoAttic/MoTech) engine games, extracting packs locally from your own ROM and disc images.

> This repository contains code, schemas, and overlays only. No copyrighted game assets are included.

## Supported games

- [MonkeyWars](https://github.com/MoAttic/MonkeyWars)

## Supported images

Every release of a game makes the same pack, so one of them is enough. A cartridge may be a `.z64`, `.v64` or `.n64`, a disc a `.iso`, `.bin`,
`.cue` or `.chd`, and either may lie in a `.zip`. The digest is the SHA-256 of a cartridge in big endian order, or of the sectors of a disc.
[Editions](docs/Editions.md) says more.

| Pack | Release | Serial | SHA-256 |
| --- | --- | --- | --- |
| `turok1` | Europe Rev 1 | NUS-NTUP-EUR | `0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44` |
| `turok1` | Europe | NUS-NTUP-EUR | `9c9ea5dffe062ebc5038827a5b1d16100752561de6d904eec4186620bc351a0a` |
| `turok1` | Europe Rev 2 | NUS-NTUP-EUR | `4c12397d7a85896e488df15f1329f7fe66502323fcec589b7e0c726a1c93c969` |
| `turok1` | USA | NUS-NTUE-USA | `4111045ae8e05da883037906dc9f693d8e6f55ad6b3a0c43a9472c632486e082` |
| `turok1` | USA Rev 1 | NUS-NTUE-USA | `876dc5e9962962b3fdf6248b7611c62b0df117a855d987b39cf8ee1fb3257f96` |
| `turok1` | USA Rev 2 | NUS-NTUE-USA | `3f46508afd36173886f8a6ea65066663c431be9e1edb8d299356569d87e48bab` |
| `turok1` | Germany | NUS-NTUD-NOE | `5bf631a7a35a44ce8f5f29e30c6882bb533a7ec09074549e21d32f8163d1ecf0` |
| `turok1` | Germany Rev 1 | NUS-NTUD-NOE | `516cd32e66166cce82e49c4b6bb8054a677fb482141282b1cc682bff6dce1371` |
| `turok1` | Germany Rev 2 | NUS-NTUD-NOE | `f608a67ab6c3262683da4d207c029ff8d2a08e5aa6375e583935c094503b10b7` |
| `turok2` | Europe (En, Fr, Es, It) | NUS-NT2X-EUR | `9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b` |
| `turok2` | Europe | NUS-NT2P-EUR | `6c8ec2083adeb6eb7bc0aad865384f77a8f89a98ff21b74a630dd85e8256ebf8` |
| `turok2` | USA | NUS-NT2E-USA | `a182ff273697bd337c17be427041a1dee6dec0f90d7d62407843c5eabb7e6ef0` |
| `turok2` | USA Rev 1 | NUS-NT2E-USA | `cb62df8e8085fc1828b943723b2cd164aeabbe53b2940314189d4133233dfb86` |
| `turok2` | Germany | NUS-NT2D-NOE | `7545e13528bad67c540668777322ed82e69d7d76efdcd46e6bf46a48a1289f5d` |
| `turok3` | Europe | NUS-NTKP-EUR | `26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706` |
| `turok3` | USA | NUS-NTKE-USA | `9ac5a8049d6c0dce16fd0ac2898fb42fec42455ca8497d3244de215df1e6e096` |
| `gtasa` | USA v1.03 | SLUS-20946 | `0d6ed8e0a4ca46ba3f241a09045253bb676d96edaeec19ea5e68493c7d476a71` |
| `gtasa` | USA v3.00 | SLUS-20946 | `c94e9b16ffab9ab04dbf15109e8716a2bf0a853a246bd3d2641bf354a5068e6d` |

Every other retail revision of San Andreas for the PlayStation 2 is taken by its boot program, such as USA v1.00 (SLUS-20946), Europe
(SLES-52541, SLES-52927) and Japan (SLPM-65984, SLPM-66788, SLPM-55292). [Editions](docs/Editions.md#retail-releases-of-a-disc) says what such
a disc is held to.

## License

[GPL-3.0-or-later](LICENSE).
