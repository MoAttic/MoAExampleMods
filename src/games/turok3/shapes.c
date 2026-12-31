/* The shapes of the third game. The geometry of an object holds two sets for each variant: its mesh, whose first member is the vertex
 * block, and its batches. */
#include "games/turok3/turok3.h"

static BytesList sets_of(Bytes object)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return (BytesList){0};
    }
    BytesList sets = members(member(&parts, 1));
    NEED(sets.count % 2 == 0, "a geometry holds %zu sets and not two for each variant", sets.count);
    return sets;
}

static size_t variant_count(Bytes object)
{
    size_t variants = sets_of(object).count / 2;
    return variants ? variants : 1;
}

static Batches read_shape(Bytes object, size_t variant, const Ints *grey)
{
    BytesList sets = sets_of(object);
    if (!sets.count) {
        return (Batches){0};
    }
    BytesList mesh = members(member(&sets, 2 * variant));
    if (!mesh.count || shapes_blank(mesh.items[0])) {
        return (Batches){0};
    }
    N64Vertices block = n64_vertices(plain(mesh.items[0]), TUROK3.planes);
    BytesList commands = members(member(&sets, 2 * variant + 1));
    return n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, grey);
}

const ShapeReader TUROK3_SHAPES = {variant_count, read_shape};
