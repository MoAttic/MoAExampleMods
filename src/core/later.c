#include "core/later.h"

FigureClip *later_clips(Bytes animations, const ClipRow *rows, size_t count)
{
    BytesList clips = members(animations);
    FigureClip *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        BytesList parts = members(member(&clips, (size_t)rows[i].number));
        N64Tracks positions, rotations;
        size_t frames = n64_cubic_tracks(plain(member(&parts, 5)), &positions, &rotations);
        out[i] = (FigureClip){rows[i].name, rows[i].number,
                              n64_poses(plain(member(&parts, 1)), plain(member(&parts, 2)), frames, &positions, &rotations)};
    }
    return out;
}

FigureTexture *later_textures(const Source *source, const Spans *bank, const Batches *batches, size_t *count, Json *rows)
{
    Ints used = {0};
    for (size_t i = 0; i < batches->count; i++) {
        if (batches->items[i].skin.texture != NO_TEXTURE) {
            PUSH(&used, batches->items[i].skin.texture);
        }
    }
    ints_unique(&used);
    FigureTexture *out = mem(used.count, sizeof *out);
    for (size_t i = 0; i < used.count; i++) {
        Span at = span_at(bank, (size_t)used.items[i], "texture");
        out[i] = (FigureTexture){used.items[i], n64_texture(cut(source->data, at.start, at.end), nullptr)};
        json_push(rows, SOURCE_SPAN(source, at.start, at.end, {"slot", 3}, {"index", used.items[i]}));
    }
    *count = used.count;
    return out;
}
