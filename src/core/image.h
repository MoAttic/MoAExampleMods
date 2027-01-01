/* The user's own source image. Its identity is its SHA-256 and never its file name. */
#ifndef CORE_IMAGE_H
#define CORE_IMAGE_H

#include "core/json.h"
#include "core/store.h"

/* Where a place of the reference image lies in another edition. */
typedef struct {
    size_t reference, here;
} Shift;

/* Members of a bank that an edition numbers otherwise: those from reference on are those from here on. */
typedef struct {
    int reference, here, count;
} Run;
typedef struct {
    const char *bank;
    const Run *runs;
    size_t count;
} Numbering;

/* Bits of one big endian word of an object that an edition rounds otherwise than the reference image. The path leads through its sets. */
typedef struct {
    int object;
    uint8_t path[4], depth;
    uint16_t at;
    uint32_t flip;
} Mend;

/* A sound key that an edition does not list, though it holds the recording: the number of that and two words of the row that it lacks. */
typedef struct {
    uint32_t key;
    uint16_t number, pitch;
} Line;

/* One release of a game: a region with its revision. The code of a converter names the places of one reference image, and an edition tells
 * where each of them lies in its own. */
typedef struct {
    const char *sha256; /* of the image, for a disc of its data track */
    const char *mark;   /* what a scan knows a disc by without reading all of it, or NULL for a cartridge, which it knows by sha256 */
    const char *serial; /* of the image, such as NUS-NTUP-EUR. Its second part is the one that a cartridge holds */
    int revision;
    const char *name;   /* for a person, such as Europe Rev 1 */
    const char *refusal; /* why no pack is made from it, in at most 63 bytes, or NULL */
    const char *apart;   /* how what the game reads of its pack differs from that of the reference image, or NULL when it is the same */
    const Shift *shifts;  /* NULL for the reference image, where every place lies as it is named */
    size_t shift_count;
    const Run *pictures; /* NULL when it numbers them as the reference image does */
    size_t picture_runs;
    int picture_count;   /* of the reference image. A picture that it lacks gets a number from here on */
    const Numbering *members; /* of the other banks, for the members that a converter names */
    size_t member_banks;
    const Mend *mends;
    size_t mend_count;
    const Line *lines;
    size_t line_count;
} Edition;

/* A disc is read in parts, a cartridge is in memory as a whole. */
typedef struct {
    Bytes data; /* of a cartridge in big endian order, empty for a disc */
    const char *sha256; /* of the reference image of its game, which layouts, catalogs and overlays name. identity holds that of this one */
    const Edition *edition; /* NULL for a made image, whose places lie as they are named */
    Json *identity;
    void *disc;
} Source;

/* Reads a file as a whole. */
[[nodiscard]] Bytes read_file(const char *path);
/* True for a file, or an archive with one file, that starts as a cartridge image does. */
[[nodiscard]] bool n64_is_in(Store *file);
/* A cartridge image, plain or as the one image in a ZIP archive, in any of the three dump orders. */
[[nodiscard]] Source load_n64(const char *path);
[[nodiscard]] Source n64_source(Bytes raw);
/* The cartridge image in big endian order. */
[[nodiscard]] Bytes to_z64(Bytes raw);

/* The place in an image of a place of the reference image. One that its edition does not tell is refused. */
[[nodiscard]] size_t source_place(const Source *source, size_t reference);
/* The number in an image of a member of a bank of the reference image. */
[[nodiscard]] size_t source_member(const Source *source, const char *bank, int reference);
/* The number of the reference image for a picture, as the batches of an image name it. It follows the edition that this thread converts. */
[[nodiscard]] int picture_number(int here);
void pictures_of(const Edition *edition);

typedef struct {
    const char *name;
    int64_t value;
} Where;

/* The provenance row of a byte range. where adds numbers of the source, such as its slot and index. */
[[nodiscard]] Json *source_span_of(const Source *source, size_t start, size_t end, const Where *where, size_t count);
#define SOURCE_SPAN(source, start, end, ...)                          \
    source_span_of((source), (start), (end), (const Where[]){__VA_ARGS__}, \
                   sizeof((const Where[]){__VA_ARGS__}) / sizeof(Where))

#endif
