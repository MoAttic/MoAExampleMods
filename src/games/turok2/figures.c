/* The figures of the second game. The variants of object 83 are the ten players and then the ten weapons in their right hand. */
#include "games/turok2/turok2.h"

enum { NODES = 3, PARENT_AT = 100, NO_PARENT = 0xFF, CAST_OBJECT = 83, RIGHT_HAND = 18 };

int *turok2_parents(const BytesList *nodes)
{
    int *out = mem(nodes->count, sizeof *out);
    for (size_t i = 0; i < nodes->count; i++) {
        BytesList node = members(nodes->items[i]);
        unsigned parent = u8(plain(member(&node, 1)), PARENT_AT);
        out[i] = parent == NO_PARENT ? -1 : (int)parent;
    }
    return out;
}

static size_t joints_of(Bytes object, const int **parents)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return 0;
    }
    BytesList geometry = members(member(&parts, 1));
    if (geometry.count <= NODES || shapes_blank(geometry.items[NODES])) {
        return 0;
    }
    BytesList nodes = members(geometry.items[NODES]);
    *parents = turok2_parents(&nodes);
    return nodes.count;
}

static const FigureCast CAST = {CAST_OBJECT, 10, 10, RIGHT_HAND};

const FigureReader TUROK2_FIGURES = {joints_of, later_move, &TUROK2_SHAPES, &CAST};
