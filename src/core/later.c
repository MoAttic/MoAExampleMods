#include "core/later.h"

FigureMove later_move(Bytes packed)
{
    BytesList parts = members(packed);
    N64Tracks positions, rotations;
    size_t frames = n64_cubic_tracks(plain(member(&parts, 5)), &positions, &rotations);
    Bytes rest = plain(member(&parts, 2));
    FigureMove out = {.frames = n64_poses(plain(member(&parts, 1)), rest, frames, &positions, &rotations)};
    out.rest = n64_rest(rest, &out.joints);
    return out;
}

FigureClip *later_clips(Bytes animations, const ClipRow *rows, size_t count)
{
    BytesList clips = members(animations);
    FigureClip *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        out[i] = (FigureClip){rows[i].name, rows[i].number, later_move(member(&clips, (size_t)rows[i].number)).frames};
    }
    return out;
}

Ints later_motions(const BytesList *parts)
{
    Ints out = {0};
    BytesList head = members(member(parts, 0)), motions = rows(member(&head, 1), 4);
    for (size_t i = 0; i < motions.count; i++) {
        PUSH(&out, be32s(motions.items[i], 0));
    }
    return out;
}

size_t later_moves(const Ints *figure, const Ints *other, const ClipRow *rows, size_t count)
{
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        NEED(rows[i].number >= 0 && (size_t)rows[i].number < figure->count, "%s is the clip %d of %zu", rows[i].name, rows[i].number,
             figure->count);
        out += ints_index(other, figure->items[rows[i].number]) >= 0;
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
