/* The figures of the first game: the nodes of an object are its joints. */
#include "games/turok1/turok1.h"

static size_t joints_of(Bytes object, const int **parents)
{
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return 0;
    }
    BytesList geometry = members(member(&parts, 1));
    if (geometry.count < 2 || shapes_blank(geometry.items[1])) {
        return 0;
    }
    BytesList nodes = members(geometry.items[1]);
    int *out = mem(nodes.count, sizeof *out);
    memset(out, -1, nodes.count * sizeof *out);
    Ints used = {0};
    (void)turok1_nodes(nullptr, &nodes, out, &used);
    *parents = out;
    return nodes.count;
}

const FigureReader TUROK1_FIGURES = {joints_of, turok1_move, &TUROK1_SHAPES, nullptr};
