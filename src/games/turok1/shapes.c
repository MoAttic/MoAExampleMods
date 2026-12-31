/* The shapes of the first game: one for each object, the batches of all its nodes. */
#include "games/turok1/turok1.h"

static size_t one_variant(Bytes object)
{
    (void)object;
    return 1;
}

static Batches read_shape(Bytes object, size_t variant, const Ints *grey)
{
    (void)variant;
    BytesList parts = members(object);
    if (shapes_blank(member(&parts, 1))) {
        return (Batches){0};
    }
    BytesList geometry = members(member(&parts, 1)), nodes = members(member(&geometry, 1));
    int *parents = mem(nodes.count, sizeof *parents);
    memset(parents, -1, nodes.count * sizeof *parents);
    Ints used = {0};
    Batches out = turok1_nodes(nullptr, &nodes, parents, &used);
    /* The batches come in the order of the nodes. Their flags say what the figures of this game do not ask for. */
    size_t at = 0;
    for (size_t n = 0; n < nodes.count; n++) {
        BytesList node = members(nodes.items[n]), details = members(member(&node, 2));
        BytesList batches = details.count ? members(details.items[0]) : (BytesList){0};
        for (size_t b = 0; b < batches.count; b++) {
            BytesList raw = members(batches.items[b]);
            uint32_t flags = be32(plain(member(&raw, 0)), 4);
            Batch *batch = &out.items[at++];
            batch->double_sided = flags & FLAG_DOUBLE;
            batch->mirror = flags & FLAG_MIRROR;
            batch->skin.tinted = batch->skin.texture != NO_TEXTURE && ints_index(grey, batch->skin.texture) >= 0;
            for (size_t i = 0; i < batch->corner_count; i++) {
                for (int k = 0; k < 3; k++) {
                    batch->corners[i].stored[k] = (uint8_t)(int)batch->corners[i].normal.v[k];
                }
            }
        }
    }
    return out;
}

const ShapeReader TUROK1_SHAPES = {one_variant, read_shape};
