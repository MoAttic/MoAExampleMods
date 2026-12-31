/* The figures of the third game. The bodies 0 to 16 of the human model, object 7, are whole characters and 17 to 30 the weapons in their
 * right hand. */
#include "games/turok3/turok3.h"

enum { NODES = 4, PARENT_AT = 100, NO_PARENT = 0xFF, CAST_OBJECT = 7, RIGHT_HAND = 11 };

int *turok3_parents(Bytes nodes, size_t *count)
{
    const size_t stride = be32(nodes, 0), joints = be32(nodes, 4);
    int *out = mem(joints, sizeof *out);
    for (size_t i = 0; i < joints; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + PARENT_AT);
        out[i] = parent == NO_PARENT ? -1 : (int)parent;
    }
    *count = joints;
    return out;
}

/* The nodes of the first variant, which all variants share. */
static size_t joints_of(Bytes object, const int **parents)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return 0;
    }
    BytesList geometry = members(member(&parts, 1));
    if (!geometry.count || shapes_blank(geometry.items[0])) {
        return 0;
    }
    BytesList mesh = members(geometry.items[0]);
    if (mesh.count <= NODES || shapes_blank(mesh.items[NODES])) {
        return 0;
    }
    size_t count;
    *parents = turok3_parents(plain(mesh.items[NODES]), &count);
    return count;
}

static const FigureCast CAST = {CAST_OBJECT, 17, 14, RIGHT_HAND};

const FigureReader TUROK3_FIGURES = {joints_of, later_move, &TUROK3_SHAPES, &CAST};
