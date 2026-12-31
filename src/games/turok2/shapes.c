/* The shapes of the second game. The geometry of an object holds its vertex blocks, the colours that the first block adds to its light,
 * the batches of each block and the nodes. A variant is one block with its batches. */
#include "games/turok2/turok2.h"

static size_t block_count(Bytes object)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return 1;
    }
    BytesList geometry = members(member(&parts, 1));
    size_t blocks = members(member(&geometry, 0)).count;
    return blocks ? blocks : 1;
}

static Batches read_shape(Bytes object, size_t variant, const Ints *grey)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return (Batches){0};
    }
    BytesList geometry = members(member(&parts, 1)), blocks = members(member(&geometry, 0));
    if (!blocks.count || shapes_blank(member(&blocks, variant))) {
        return (Batches){0};
    }
    N64Vertices block = n64_vertices(plain(member(&blocks, variant)), TUROK2.planes);
    if (!variant) {
        turok2_own_colours(&block, plain(member(&geometry, 1)), blocks.count);
    }
    BytesList variants = members(member(&geometry, 2)), commands = members(member(&variants, variant));
    Batches out = n64_batches(&block, &commands, TUROK2.flag_word, TUROK2.colour_word, grey);
    for (size_t b = 0; b < out.count; b++) {
        for (size_t i = 0; i < out.items[b].corner_count; i++) {
            Corner *corner = &out.items[b].corners[i];
            if (corner->flags & VERTEX_KEEPS_COLOUR) {
                corner->normal = (Vec){0}; /* its bytes are a colour, so the faces give its normal */
            }
        }
    }
    return out;
}

const ShapeReader TUROK2_SHAPES = {block_count, read_shape};
