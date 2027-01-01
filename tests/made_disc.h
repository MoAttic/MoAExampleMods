/* A small disc made in code, in every form of its image that a player may have. */
#ifndef TESTS_MADE_DISC_H
#define TESTS_MADE_DISC_H

#include "core/common.h"

/* The sectors of 2048 bytes of a volume that holds DATA/HELLO.TXT, whose text it is, and a large file of noise. */
enum { MADE_SECTORS = 600, MADE_NOISE = 500 };
[[nodiscard]] Bytes made_iso(const char *volume, const char *hello);
/* A volume with a file at each path, such as MODELS/GENERIC/VEHICLE.TXD, that holds its own path. A folder lies before what is in it. */
[[nodiscard]] Bytes made_tree(const char *volume, const char *const *paths, size_t count);
/* The same with the head and the tail that the sectors have on a disc. skip is 16 or 24, by the mode of the track. */
[[nodiscard]] Bytes made_bin(Bytes iso, size_t skip);
/* A CHD of a DVD, whose hunks are stored, packed with zlib, packed with the Huffman codec and repeated. */
[[nodiscard]] Bytes made_chd(Bytes iso);
/* An archive that packs its files, as the program of a player does. far writes the sizes as an archive above four gigabytes does. */
typedef struct {
    const char *name;
    Bytes data;
} MadeFile;
[[nodiscard]] Bytes made_zip(const MadeFile *files, size_t count, bool far);

#endif
