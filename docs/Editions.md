# Editions

A player has one release of a game: a region, a revision and a form of its file. Each release that the table of a game names makes the same
pack, so one image of a game is enough and a second one adds nothing.

## Images

| Pack | Releases |
| --- | --- |
| `turok1` | Europe, Europe Rev 1, Europe Rev 2, USA, USA Rev 1, USA Rev 2, Germany, Germany Rev 1, Germany Rev 2 |
| `turok2` | Europe (En, Fr, Es, It), Europe, USA, USA Rev 1, Germany |
| `turok3` | Europe, USA |
| `gtasa` | USA v1.03, USA v3.00, and every other retail revision of the USA, Europe and Japan |

- A cartridge lies in the file in any of its three byte orders: `.z64`, `.v64` or `.n64`.
- A disc is a CHD of version 5 (as a CD or as a DVD), a plain image with sectors of 2048 or 2352 bytes (`.iso`, `.bin`), or the `.cue`
  sheet of one.
- A ZIP archive may hold the image, also one above four gigabytes. It holds one image, and a text beside it does no harm.
- The ending of a name decides nothing but for a sheet.

The kiosk demos of Turok 2 and the betas of Turok 3 are refused with the reason. So is a release that no table names, and an image that calls
itself a release and is no good dump of it.

## Retail releases of a disc

A disc that no row of the table lists is a release of the game when it boots the program of a retail serial: `SLUS_209.46`, `SLES_525.41`,
`SLES_529.27`, `SLPM_659.84`, `SLPM_667.88` or `SLPM_552.92`. It has to hold every file that the converter reads, or it is refused as damaged.
A demo boots a program of another name and is refused.

No digest of such a disc is known. A CHD proves its own hunks, and a plain image that is cut short is refused, but a changed byte in a plain
image is only found where the conversion or the audit reads it. A listed disc stays held to its digest. An overlay made for other data than the
disc holds is refused, so such a release makes the pack of the reference image or none.

## What is the same

`canonical_sha256` in the manifest of a pack is the digest of all that a game reads. It is one and the same for

- Turok 1 of Europe and of the USA, every revision
- Turok 2 of Europe, both releases, and USA Rev 1
- Turok 3 of Europe and of the USA
- San Andreas v1.03 and v3.00, in every form of the image

The others hold the same fighters, moves and sounds under the same names and are not equal byte for byte. Each row says so in `apart`:

- **Turok 2, USA:** its models have the same triangles in another order, and a few corners are rounded otherwise.
- **Turok 2, Germany:** its banks have another order too, and it has other recordings for the cries of pain and death and for what Turok says
  as he is picked.
- **Turok 1, Germany:** the Soldier and the Longhunter are robots on this cartridge, and the men of the other regions are nowhere on it. Their
  moves are the same.

The pictures, shapes, sounds and figures that a pack lists by the number of the cartridge are those of the one image, and no game reads them.

## The contract

`Edition` in `src/core/image.h` is the whole difference between two releases. The code of a converter names the places and numbers of the
reference image, which is the first row of its table, and asks:

- `source_place` for the place of a bank or a table. One that the row does not tell is refused.
- `source_member` for the number of an object, an actor or a clip.
- `picture_number` for the number of a picture that a batch names.
- `object_parts` for an object in the rounding of the reference image.

A build with items or maps reads the program of a cartridge, whose places only the reference image tells.

`DiscFormat` in `src/disc/disc.h` is one way to keep the sectors of a disc, and `Store` in `src/core/store.h` the bytes of a file or of a
file in an archive. A scan knows a disc by its mark, which reads few sectors. The install reads all of it and holds it to its digest.

## Another release

1. `build/modinstaller --look <image>` prints the digest, the mark and the id.
2. Add its row to the table of the game.
3. `build/editions <folder>` makes the pack of every image in a folder and compares each with that of the reference image, which has to be in
   it. `-DMODINSTALLER_IMAGES=<folder>` makes it a test of the build.
