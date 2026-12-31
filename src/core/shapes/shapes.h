/* The export of every picture and every shape of a cartridge as it is stored. It names no game.
 *
 * A picture is a member of the picture bank. Each frame and palette of it becomes textures/<pack>/pictures/<picture>_<frame>.png, a grey
 * one as grey with alpha. A shape is one variant of an object of the object bank. It becomes models/<pack>/shapes/<object>_<variant>.glb
 * with the stored coordinates in source units: no scale and no pose, and each vertex names its joint in _JOINT. The numbers are those of
 * the cartridge. Each file is read back against what was decoded, and data/<pack>/pictures.json and shapes.json list every number, as
 * a file or as empty. One that does not read refuses the pack. */
#ifndef CORE_SHAPES_H
#define CORE_SHAPES_H

#include "core/catalog.h"
#include "core/n64gfx.h"

/* How a game keeps an object. */
typedef struct {
    /* The variants of an object that holds bytes: 1 or more. */
    size_t (*variants)(Bytes object);
    /* The batches of one variant, without a face when it draws nothing. grey holds the numbers of the grey pictures. */
    Batches (*read)(Bytes object, size_t variant, const Ints *grey);
} ShapeReader;

/* Whether a member holds nothing: no bytes, or the eight zero bytes of an empty set or table. */
[[nodiscard]] bool shapes_blank(Bytes data);

/* Adds every picture and every shape of the banks "pictures" and "objects" of a layout. */
void shapes_export(Pack *pack, const Layout *layout, const ShapeReader *reader);

#endif
