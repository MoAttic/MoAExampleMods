#include "core/figures/figures.h"

#include "core/files.h"

enum { PLACE_FLOATS = 7 };

/* What the list says of one move. */
typedef struct {
    bool empty, turns;
    size_t frames, joints, offset, turn_offset;
} Row;

/* The moves of all objects. The unread ones hold bytes and belong to an object without joints, which is no figure. */
typedef struct {
    int64_t written, empty, unread;
} MoveCount;

/* The moves of an object: the members of its third part. */
static BytesList moves_of(Bytes object)
{
    BytesList parts = members(object);
    if (parts.count < 3 || shapes_blank(parts.items[2])) {
        return (BytesList){0};
    }
    return members(parts.items[2]);
}

static void put_place(Buffer *out, const Place *place)
{
    for (int k = 0; k < 3; k++) {
        put_f32(out, place->at.v[k]);
    }
    for (int k = 0; k < 4; k++) {
        put_f32(out, place->turn.v[k]);
    }
}

static void check_place(Bytes file, size_t at, const Place *place, size_t object, size_t move)
{
    for (int k = 0; k < PLACE_FLOATS; k++) {
        double value = k < 3 ? place->at.v[k] : place->turn.v[k - 3];
        NEED(le_float(file, at + 4 * (size_t)k) == (double)(float)value,
             "move %zu of figure %zu reads back another number than the cartridge holds", move, object);
    }
}

/* Appends one move and compares what was written with what was decoded. */
static Row put_move(Buffer *out, const FigureMove *move, size_t object, size_t number)
{
    Row row = {.turns = move->turns != nullptr, .frames = move->frames.count, .joints = move->joints, .offset = out->size};
    for (size_t j = 0; j < move->joints; j++) {
        put_place(out, &move->rest[j]);
    }
    for (size_t f = 0; f < move->frames.count; f++) {
        for (size_t j = 0; j < move->joints; j++) {
            put_place(out, &move->frames.items[f][j]);
        }
    }
    row.turn_offset = out->size;
    for (size_t f = 0; row.turns && f < move->frames.count; f++) {
        put_f32(out, move->turns[f]);
    }
    const Bytes file = bytes_of(out);
    const size_t place = 4 * PLACE_FLOATS;
    for (size_t j = 0; j < move->joints; j++) {
        check_place(file, row.offset + place * j, &move->rest[j], object, number);
    }
    for (size_t f = 0; f < move->frames.count; f++) {
        for (size_t j = 0; j < move->joints; j++) {
            check_place(file, row.offset + place * (move->joints * (f + 1) + j), &move->frames.items[f][j], object, number);
        }
    }
    for (size_t f = 0; row.turns && f < move->frames.count; f++) {
        NEED(le_float(file, row.turn_offset + 4 * f) == (double)move->turns[f],
             "move %zu of figure %zu reads back another root turn than the cartridge holds", number, object);
    }
    return row;
}

static Json *move_list(const Row *moves, size_t count)
{
    Json *out = json_list();
    for (size_t i = 0; i < count; i++) {
        const Row *move = &moves[i];
        Json *row = JSON_NEW({"move", json_int((int64_t)i)});
        if (move->empty) {
            json_set(row, "empty", json_bool(true));
        } else {
            json_set(row, "frames", json_int((int64_t)move->frames));
            json_set(row, "joints", json_int((int64_t)move->joints));
            json_set(row, "offset", json_int((int64_t)move->offset));
            if (move->turns) {
                json_set(row, "turn_offset", json_int((int64_t)move->turn_offset));
            }
        }
        json_push(out, row);
    }
    return out;
}

/* Refuses a weapon of a cast that draws nothing or hangs on another joint than the hand. */
static void check_weapon(const FigureReader *reader, Bytes object, size_t variant)
{
    MemMark mark = mem_mark();
    const Ints grey = {0};
    Batches batches = reader->shapes->read(object, variant, &grey);
    size_t corners = 0;
    for (size_t b = 0; b < batches.count; b++) {
        for (size_t i = 0; i < batches.items[b].corner_count; i++) {
            int joint = batches.items[b].corners[i].joint;
            NEED(joint == reader->cast->hand, "the weapon variant %zu hangs on joint %d and not on the hand %d", variant, joint,
                 reader->cast->hand);
            corners++;
        }
    }
    NEED(corners, "the weapon variant %zu draws nothing", variant);
    mem_free_since(mark);
}

static bool is_cast(const Pack *pack, const FigureReader *reader, size_t number)
{
    return reader->cast && source_member(pack->source, "objects", reader->cast->object) == number;
}

static Json *variant_list(const Pack *pack, const FigureReader *reader, Bytes object, size_t number)
{
    size_t count = reader->shapes->variants(object);
    const FigureCast *cast = is_cast(pack, reader, number) ? reader->cast : nullptr;
    NEED(!cast || count == cast->characters + cast->weapons, "the cast object %zu holds %zu variants and not %zu characters and %zu weapons",
         number, count, cast ? cast->characters : 0, cast ? cast->weapons : 0);
    Json *out = json_list();
    for (size_t i = 0; i < count; i++) {
        Json *row = JSON_NEW({"variant", json_int((int64_t)i)});
        const char *path = text("models/%s/shapes/%04zu_%02zu.glb", pack->id, number, i);
        if (pack_find(pack, path)) {
            json_set(row, "shape", json_text(path));
        }
        if (cast && i < cast->characters) {
            json_set(row, "kind", json_text("character"));
        } else if (cast) {
            check_weapon(reader, object, i);
            json_set(row, "kind", json_text("weapon"));
            json_set(row, "joint", json_int(cast->hand));
        }
        json_push(out, row);
    }
    return out;
}

/* The parents of an object with joints, kept alone of all that reading them took. */
static size_t skeleton_of(const FigureReader *reader, Bytes object, const int **parents)
{
    MemMark mark = mem_mark();
    const int *found = nullptr;
    size_t joints = reader->joints(object, &found);
    Bytes kept = mem_free_but(mark, (Bytes){(const uint8_t *)found, joints * sizeof *found});
    *parents = (const int *)(const void *)kept.data;
    return joints;
}

/* Adds the bin of one object and answers its row, or NULL for an object that is no figure. */
static Json *add_figure(Pack *pack, const Layout *layout, const FigureReader *reader, Span span, size_t number, MoveCount *count)
{
    Bytes object = cut(pack->source->data, span.start, span.end);
    if (shapes_blank(object)) {
        return nullptr;
    }
    BytesList moves = moves_of(object);
    const int *parents = nullptr;
    size_t joints = moves.count ? skeleton_of(reader, object, &parents) : 0;
    int64_t empty = 0;
    for (size_t i = 0; i < moves.count; i++) {
        empty += shapes_blank(moves.items[i]);
    }
    const int64_t held = (int64_t)moves.count - empty;
    count->empty += empty;
    if (!joints) {
        count->unread += held;
        return nullptr;
    }
    Row *rows = mem(moves.count, sizeof *rows);
    MemMark mark = mem_mark();
    Buffer out = {0};
    for (size_t i = 0; i < moves.count; i++) {
        if (shapes_blank(moves.items[i])) {
            rows[i].empty = true;
            continue;
        }
        FigureMove move = reader->move(moves.items[i]);
        rows[i] = put_move(&out, &move, number, i);
    }
    if (!out.size) {
        mem_free_since(mark);
        return nullptr;
    }
    Bytes file = mem_free_but(mark, bytes_of(&out));
    const char *path = text("data/%s/figures/%04zu.bin", pack->id, number);
    pack_add_from(pack, path, file,
                  SOURCE_SPAN(pack->source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, "objects")},
                              {"index", (int64_t)number}));
    count->written += held;
    Json *up = json_list();
    for (size_t j = 0; j < joints; j++) {
        json_push(up, json_int(parents[j]));
    }
    return JSON_NEW({"object", json_int((int64_t)number)}, {"joints", json_int((int64_t)joints)}, {"parents", up},
                    {"file", json_text(path)}, {"moves", move_list(rows, moves.count)},
                    {"variants", variant_list(pack, reader, object, number)});
}

void figures_export(Pack *pack, const Layout *layout, const FigureReader *reader)
{
    NEED(pack_find(pack, text("data/%s/shapes.json", pack->id)), "the figures need the shapes of the pack before them");
    Spans bank = layout_bank(layout, pack->source, "objects");
    Json *rows = json_list();
    int64_t figures = 0;
    MoveCount moves = {0};
    bool cast_found = false;
    for (size_t object = 0; object < bank.count; object++) {
        Json *row = add_figure(pack, layout, reader, bank.items[object], object, &moves);
        if (row) {
            json_push(rows, row);
            figures++;
            cast_found = cast_found || is_cast(pack, reader, object);
        }
    }
    NEED(!reader->cast || cast_found, "the cast object %d is no figure", reader->cast ? reader->cast->object : 0);
    Span span = layout_span(layout, pack->source, "objects");
    Json *report = JSON_NEW({"schema", json_text("modinstaller.figures/1")}, {"objects", json_int((int64_t)bank.count)},
                            {"figures", json_int(figures)}, {"moves", json_int(moves.written)}, {"empty", json_int(moves.empty)},
                            {"unread", json_int(moves.unread)}, {"rows", rows});
    pack_add_from(pack, text("data/%s/figures.json", pack->id), json_write(report, false),
                  SOURCE_SPAN(pack->source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, "objects")}));
}
