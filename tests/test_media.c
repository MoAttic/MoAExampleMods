/* The Nintendo 64 readers: triangles, textures, sound and music. */
#include <math.h>

#include "core/n64audio.h"
#include "core/n64gfx.h"
#include "core/n64music.h"
#include "games/turok2/turok2.h"
#include "test.h"

static bool same_face(const Face *face, int a, int b, int c)
{
    return face->corner[0] == a && face->corner[1] == b && face->corner[2] == c;
}

static void a_full_ring_is_refilled_from_its_oldest_slots(void)
{
    /* corners 0 1 2, then the word that closes the group, then slots 0 1 31 which now hold 32, 33 and 31 */
    const uint16_t words[] = {0 << 10 | 1 << 5 | 2, 0x8000 | 3 << 10 | 3 << 5 | 3, 0 << 10 | 1 << 5 | 31};
    Faces faces = n64_ring_faces(words, 3, 34);
    CHECK(faces.count == 2 && same_face(&faces.items[0], 0, 1, 2) && same_face(&faces.items[1], 32, 33, 31));
    REFUSED("load 32 of 34", (void)n64_ring_faces(words, 1, 34));
    REFUSED("empty slot", (void)n64_ring_faces(words, 1, 2));
}

static Bytes vertex_block(size_t count)
{
    Buffer out = {0};
    put_be32(&out, 16);
    put_be32(&out, (uint32_t)count);
    for (size_t i = 0; i < count; i++) {
        put_be16(&out, (unsigned)i);
        put_zeros(&out, 6);
        put_be16(&out, 32 * (unsigned)i);
        put_be16(&out, 64);
        put(&out, "\0\0\x7f\0", 4);
    }
    return bytes_of(&out);
}

static Bytes batch_of(uint32_t texture, uint32_t flags, Bytes body)
{
    Buffer head = {0};
    const uint32_t words[] = {texture, 0, flags, 0x11223344, 0x55667788, 0x80004000};
    for (size_t i = 0; i < COUNT(words); i++) {
        put_be32(&head, words[i]);
    }
    return SET(bytes_of(&head), body);
}

static void a_batch_runs_its_commands_over_one_ring(void)
{
    /* joint 5, load three vertices to slot 0, new coordinates for slot 1, a triangle */
    static const uint8_t body[] = {0x40, 5, 0x20, 3, 0x61, 0, 64, 0, 96, 0x80, 0x22, 0, 0};
    N64Vertices block = n64_vertices(vertex_block(3), false);
    Bytes sets[] = {batch_of(7, FLAG_DOUBLE | FLAG_MIRROR, (Bytes){body, sizeof body})};
    BytesList commands = {sets, 1};
    int grey[] = {7};
    Batches made = n64_batches(&block, &commands, 2, 3, &(Ints){grey, 1, 1});
    CHECK(made.count == 1);
    const Batch *batch = &made.items[0];
    CHECK(batch->corner_count == 3 && batch->faces.count == 1 && batch->mirror && batch->double_sided && !batch->blend);
    CHECK(batch->skin.tinted && batch->skin.tint.light == 0x11223344 && batch->skin.tint.dark == 0x55667788);
    /* the copied vertex is numbered after the block, so it is the last corner */
    CHECK(batch->corners[2].position.v[0] == 1 && batch->corners[2].uv[0] == 2 && batch->corners[2].uv[1] == 3);
    CHECK(batch->corners[1].position.v[0] == 2 && batch->corners[1].uv[0] == 1 && batch->corners[1].uv[1] == 0.5);
    CHECK(batch->corners[0].joint == 5 && same_face(&batch->faces.items[0], 0, 2, 1));
    CHECK(batch->corners[0].flags == 0 && batch->corners[0].stored[2] == 0x7F);
    block = n64_vertices(vertex_block(4), false);
    REFUSED("load 3 of 4", (void)n64_batches(&block, &commands, 2, 3, nullptr));
}

/* A texture of 2 by 2 pixels whose pictures show for three game frames each. */
static Bytes texture_set(unsigned kind, Bytes texels, Bytes palettes)
{
    uint8_t *head = mem(4, 1);
    head[0] = (uint8_t)kind;
    head[1] = 3;
    head[2] = head[3] = 1;
    return SET({head, 4}, texels, palettes);
}

static void textures_read_through_their_palettes(void)
{
    static const uint8_t picks[] = {0x01, 0x10}, colours[] = {0xF8, 0x01, 0x00, 0x3E}, greys[] = {0x00, 0x40, 0xFF, 0x80};
    Texture four = n64_texture(texture_set(1, SET({picks, 2}), SET({colours, 4})), nullptr);
    CHECK(four.width == 2 && four.height == 2 && four.count == 1);
    static const uint8_t want[] = {255, 0, 0, 255, 0, 0, 255, 0, 0, 0, 255, 0, 255, 0, 0, 255};
    CHECK(!memcmp(four.frames[0], want, sizeof want) && has_holes(four.frames[0], 4));
    Bytes grey = texture_set(3, SET({picks, 2}), SET({greys, 4}));
    Tint tint = {0xC8640000, 0x00006400};
    Texture tinted = n64_texture(grey, &tint);
    static const uint8_t mixed[] = {0, 0, 100, 64, 200, 100, 0, 128};
    CHECK(n64_is_grey(grey) && !memcmp(tinted.frames[0], mixed, sizeof mixed));
    REFUSED("without tints", (void)n64_texture(grey, nullptr));
    REFUSED("past its palette", (void)n64_texture(texture_set(1, SET({picks, 2}), SET({colours, 2})), nullptr));
}

static void each_picture_of_a_level_takes_its_own_palette(void)
{
    static const uint8_t picks[] = {0x00, 0x00}, red[] = {0xF8, 0x01}, blue[] = {0x00, 0x3F};
    Texture one = n64_paired_texture(texture_set(1, SET({picks, 2}), SET({red, 2}, {blue, 2})), nullptr);
    CHECK(one.count == 2 && one.ticks == 3 && one.frames[0][0] == 255 && one.frames[1][2] == 255);
    Texture both = n64_paired_texture(texture_set(1, SET({picks, 2}, {picks, 2}), SET({red, 2}, {blue, 2})), nullptr);
    CHECK(both.count == 2 && both.frames[0][0] == 255 && both.frames[1][0] == 0 && both.frames[1][2] == 255);
    Texture shared = n64_paired_texture(texture_set(1, SET({picks, 2}, {picks, 2}), SET({red, 2})), nullptr);
    CHECK(shared.count == 2 && shared.frames[1][0] == 255);
    REFUSED("3 palettes for 2 frames",
            (void)n64_paired_texture(texture_set(1, SET({picks, 2}, {picks, 2}), SET({red, 2}, {blue, 2}, {red, 2})), nullptr));
    static const uint8_t timeless[] = {1, 0, 1, 1};
    REFUSED("no time", (void)n64_paired_texture(SET({timeless, 4}, SET({picks, 2}), SET({red, 2})), nullptr));
}

static void an_actor_of_turok_2_says_which_picture_shows(void)
{
    Bytes records[] = {made_actor(40, 18, 0), made_actor(40, 18, RUNS_THROUGH), made_actor(40, 18, -2)};
    Cart cart = {.actors = {records, COUNT(records)}};
    CHECK(cart_variation(&cart, 0) == 0 && cart_variation(&cart, 1) == RUNS_THROUGH);
    REFUSED("names the picture -2", (void)cart_variation(&cart, 2));
}

static void bits_come_low_bit_first(void)
{
    Bits bits = {.data = {(const uint8_t *)"\xB5\x02\xFF\xFF\xFF\xFF", 6}};
    CHECK(bits_take(&bits, 3) == 5 && bits_take(&bits, 7) == 0x56 && bits_take(&bits, 6) == 0 && bits_take(&bits, 32) == UINT32_MAX);
    REFUSED("ends early", (void)bits_take(&bits, 1));
}

static void samples_follow_their_predictor(void)
{
    static const int book[16] = {0}; /* a book of zeros plays the steps as they are */
    static const uint8_t frame[9] = {0x20, 0x17, 0x8F};
    const int16_t *made = vadpcm((Bytes){frame, 9}, book, 1);
    CHECK(made[0] == 4 && made[1] == 28 && made[2] == -32 && made[3] == -4 && made[4] == 0);
    static const int held[16] = {0, 0, 0, 0, 0, 0, 0, 0, 2048, 2048, 2048, 2048, 2048, 2048, 2048, 2048}; /* keeps the last sample */
    made = vadpcm((Bytes){frame, 9}, held, 1);
    CHECK(made[0] == 4 && made[1] == 32 && made[2] == 0 && made[3] == -4 && made[15] == -4);
    REFUSED("predictor", (void)vadpcm((Bytes){(const uint8_t *)"\x01\0\0\0\0\0\0\0\0", 9}, book, 1));
}

/* A compact sequence of tracks. */
static Bytes song_of(const Bytes *tracks, size_t count)
{
    Buffer out = {0};
    size_t at = 68;
    for (size_t i = 0; i < 16; i++) {
        put_be32(&out, i < count ? (uint32_t)at : 0);
        at += i < count ? tracks[i].size : 0;
    }
    put_be32(&out, 96);
    for (size_t i = 0; i < count; i++) {
        put_bytes(&out, tracks[i]);
    }
    return bytes_of(&out);
}
#define RAW(value) ((Bytes){(const uint8_t *)(value), sizeof(value) - 1})

static void a_note_ends_after_its_length(void)
{
    Bytes track = RAW("\x00\xc0\x01\x00\x90\x3c\x64\x60\x00\xff\x2f"), song = song_of(&track, 1);
    static const char want[] = "MThd\0\0\0\6\0\1\0\1\0\x60MTrk\0\0\0\x0f\0\xc0\1\0\x90\x3c\x64\x60\x80\x3c\x40\0\xff\x2f\0";
    CHECK(same_bytes(midi_of(song), RAW(want)));
    Bytes broken = RAW("\x00\x3c\x64");
    REFUSED("no kind", (void)midi_of(song_of(&broken, 1)));
    broken = RAW("\x00\x90\x3c");
    REFUSED("ends inside", (void)midi_of(song_of(&broken, 1)));
}

static void a_copied_run_reads_as_the_earlier_bytes(void)
{
    /* the second note repeats the five bytes that lie 5 back */
    Bytes track = RAW("\x00\x90\x3c\x64\x60\xfe\x00\x05\x05\x00\xff\x2f"), plain = RAW("\x00\x90\x3c\x64\x60\x00\x90\x3c\x64\x60\x00\xff\x2f");
    CHECK(same_bytes(midi_of(song_of(&track, 1)), midi_of(song_of(&plain, 1))));
    Bytes wrong = RAW("\x00\x90\x3c\x64\x60\xfe\x00\x40\x05\x00\xff\x2f");
    REFUSED("does not have", (void)midi_of(song_of(&wrong, 1)));
}

static void a_loop_names_the_tick_that_it_goes_back_to(void)
{
    /* a loop start, a note at tick 1, and a loop end that goes back over 14 bytes to that note */
    Bytes track = RAW("\x00\xff\x2e\x00\xff\x01\x90\x3c\x64\x02\x02\xff\x2d\xff\xff\x00\x00\x00\x0e\x00\xff\x2f");
    Bytes made = midi_of(song_of(&track, 1));
    static const char mark[] = "\xff\x7f\x0cMWSQ\x2d\xff\xff\0\0\0\1\0";
    bool found = false;
    for (size_t at = 0; at + sizeof mark - 1 <= made.size; at++) {
        found = found || !memcmp(made.data + at, mark, sizeof mark - 1);
    }
    CHECK(found);
    /* the loop counts 255 and so holds for ever, and the second end behind it is filler that nobody plays */
    Bytes filled = RAW("\x00\xff\x2e\x00\xff\x01\x90\x3c\x64\x02\x02\xff\x2d\xff\xff\x00\x00\x00\x0e\x00\xff\x2d\xff\xff\x00\xff\xff"
                       "\xff\x00\xff\x2f");
    CHECK(same_bytes(midi_of(song_of(&filled, 1)), made));
}

static void a_loop_over_its_own_rest_goes_back_to_an_event_in_front_of_it(void)
{
    /* a loop start, then a loop end after 5 ticks that goes back over its own 9 bytes */
    Bytes track = RAW("\x00\xff\x2e\x00\xff\x05\xff\x2d\xff\xff\x00\x00\x00\x09\x00\xff\x2f");
    static const char want[] = "MThd\0\0\0\6\0\1\0\1\0\x60MTrk\0\0\0\x28"
                               "\0\xff\x7f\x06MWSQ\x2e\0"
                               "\5\xff\x7f\x06MWSQ\x2e\0"
                               "\0\xff\x7f\x0cMWSQ\x2d\xff\xff\0\0\0\5\0"
                               "\0\xff\x2f\0";
    CHECK(same_bytes(midi_of(song_of(&track, 1)), RAW(want)));
}

TestList media_tests(void)
{
    static const Test tests[] = {
        {"a_full_ring_is_refilled_from_its_oldest_slots", a_full_ring_is_refilled_from_its_oldest_slots},
        {"a_batch_runs_its_commands_over_one_ring", a_batch_runs_its_commands_over_one_ring},
        {"textures_read_through_their_palettes", textures_read_through_their_palettes},
        {"each_picture_of_a_level_takes_its_own_palette", each_picture_of_a_level_takes_its_own_palette},
        {"an_actor_of_turok_2_says_which_picture_shows", an_actor_of_turok_2_says_which_picture_shows},
        {"bits_come_low_bit_first", bits_come_low_bit_first},
        {"samples_follow_their_predictor", samples_follow_their_predictor},
        {"a_note_ends_after_its_length", a_note_ends_after_its_length},
        {"a_copied_run_reads_as_the_earlier_bytes", a_copied_run_reads_as_the_earlier_bytes},
        {"a_loop_names_the_tick_that_it_goes_back_to", a_loop_names_the_tick_that_it_goes_back_to},
        {"a_loop_over_its_own_rest_goes_back_to_an_event_in_front_of_it", a_loop_over_its_own_rest_goes_back_to_an_event_in_front_of_it},
    };
    return (TestList){tests, COUNT(tests)};
}
