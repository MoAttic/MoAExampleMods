/* A disc that the user owns, whatever holds its sectors, and the ISO 9660 files on it.
 *
 * A DiscFormat is one way to keep sectors: disc.c lists them all, and a further one needs nothing but its row there. Every format gives the
 * same sectors of 2048 bytes for the same disc, so one release has one digest in all of them. */
#ifndef DISC_DISC_H
#define DISC_DISC_H

#include "core/common.h"
#include "core/store.h"

enum { DISC_SECTOR = 2048 };

typedef struct {
    const char *path; /* exact, with / and without the version */
    uint32_t sector, size;
} DiscFile;

typedef struct Disc Disc;

typedef struct {
    bool (*fits)(Store *store);
    /* Reads the head of the store. It sets state, sectors and each of the disc. */
    void (*open)(Disc *disc);
    /* Reads one block of sectors. */
    void (*block)(Disc *disc, size_t number, uint8_t *out);
    /* Gives every block in order and checks what the format holds to prove itself. */
    void (*prove)(Disc *disc, void (*take)(void *context, Bytes sectors), void *context);
} DiscFormat;
extern const DiscFormat disc_chd, disc_raw;

struct Disc {
    Store *store;
    const DiscFormat *format;
    void *state;       /* of the format */
    size_t sectors;    /* that the format holds, and then those of the volume */
    size_t each;       /* sectors of a block */
    const char *volume; /* the name of the volume */
    Bytes label;       /* the sector that describes the volume */
    struct {
        struct {
            size_t block; /* plus one */
            uint8_t *data;
        } *items;
        size_t next;
    } cache;
    struct {
        DiscFile *items;
        size_t count, room;
    } files;
};

/* True for a file, or an archive with one file, that holds a disc. */
[[nodiscard]] bool disc_is_in(Store *file);
/* Opens an image: a CHD of version 5, a plain image of 2048 or 2352 byte sectors, the CUE sheet of one, or a ZIP archive with one of them. */
[[nodiscard]] Disc *disc_open(const char *path);
[[nodiscard]] Disc *disc_open_store(Store *file);
/* The SHA-256 of the description of the volume and of the name, place and size of each file. It tells releases apart and reads few sectors. */
[[nodiscard]] const char *disc_mark(const Disc *disc);
/* Reads the whole image, checks what it holds to prove itself and answers the SHA-256 of the sectors of the volume. */
[[nodiscard]] const char *disc_prove(Disc *disc);

/* The boot program of a PlayStation 2 disc, such as SLUS_209.46, or NULL. */
[[nodiscard]] const char *disc_boot(const Disc *disc);

/* The file at a path, or NULL. */
[[nodiscard]] const DiscFile *disc_find(const Disc *disc, const char *path);
/* A range of a file. */
[[nodiscard]] Bytes disc_read(Disc *disc, const char *path, size_t start, size_t end);
[[nodiscard]] Bytes disc_read_file(Disc *disc, const char *path);

/* The check of the hunks and of the map. */
[[nodiscard]] unsigned disc_crc(Bytes data);

#endif
