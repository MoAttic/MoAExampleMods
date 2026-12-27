/* Writers of glTF binary, PNG and WAV. Equal input gives equal bytes on every machine. png_write stores its pixels without
 * compression, because two packers may pack the same pixels differently. */
#ifndef CORE_FILES_H
#define CORE_FILES_H

#include "core/json.h"

enum { GL_VERTICES = 34962, GL_INDICES = 34963 };

typedef enum { FORM_F32, FORM_U32, FORM_U16, FORM_U8 } Form;

/* One glTF 2.0 file under construction. */
typedef struct {
    Buffer blob;
    Json *views, *accessors;
} Glb;

[[nodiscard]] Glb glb_new(void);
/* Appends flat numbers, such as x, y, z, x, y, z for VEC3. Answers the number of the new accessor. */
[[nodiscard]] Json *glb_add(Glb *glb, const Doubles *values, const char *width, Form form, int target);
/* The file. document holds scenes, nodes, meshes, skins, materials and so on. */
[[nodiscard]] Bytes glb_finish(Glb *glb, Json *document);
/* The two chunks of a glTF binary file. blob is padded to four bytes already. */
[[nodiscard]] Bytes glb_file(const Json *document, Bytes blob);
/* The document and the binary chunk of a file that glb_file wrote. */
[[nodiscard]] Json *glb_parts(Bytes file, Bytes *blob);
/* The numbers of an accessor of a file. */
[[nodiscard]] Doubles glb_numbers(const Json *document, Bytes blob, int64_t accessor, size_t *offset);

typedef struct {
    size_t width, height;
    const uint8_t *rgba; /* rows from the top */
} Picture;

[[nodiscard]] Bytes png_write(size_t width, size_t height, const uint8_t *rgba);
/* The same image with its pixels compressed, for a pack that is made and read on one machine and that no digest of ours names. */
[[nodiscard]] Bytes png_write_small(size_t width, size_t height, const uint8_t *rgba);
/* The pixels of an 8 bit RGBA image whose rows are not filtered, as this program and the importer of the game write them. */
[[nodiscard]] Picture png_read(Bytes file);
/* A 16 bit mono WAV file. */
[[nodiscard]] Bytes wav_write(const int16_t *samples, size_t count, uint32_t rate);

#endif
