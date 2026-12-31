/* The authored files of the fighters of the first game, where every fighter has its clips and its cues, and the reader of the place of
 * a first person model. */
#include <math.h>
#include <string.h>

#include "core/assets.h"
#include "core/cues.h"
#include "core/schema.h"
#include "core/skin.h"
#include "games/turok1/turok1.h"
#include "test.h"

static const char *const FIGHTERS[TUROK1_FIGHTERS] = {"turok", "campaigner", "longhunter", "soldier"};

static CueSounds any_sound(Pack *pack, int64_t number)
{
    static const double level[1] = {1000};
    Json *sources = json_list();
    json_push(sources, SOURCE_SPAN(pack->source, 0, 1, {"slot", 5}));
    CueSounds out = {0};
    PUSH(&out, (CueSound){.name = text("%lld", (long long)number), .samples = level, .count = 1, .rate = 22050,
                          .sources = sources, .falloff = "plain"});
    return out;
}

static void each_fighter_of_turok_1_has_all_clips(void)
{
    for (size_t i = 0; i < COUNT(FIGHTERS); i++) {
        const Json *patch = asset_json(text("overlays/turok1/anims/%s.json", FIGHTERS[i]));
        schema_check(patch, schema_load("modinstaller.clip-patch/1"), FIGHTERS[i]);
        const Json *timing = json_get(patch, "timing"), *authored = json_get(patch, "clips");
        for (size_t c = 0; c < COUNT(CLIP_NAMES); c++) {
            size_t made = 0;
            for (size_t k = 0; k < timing->count; k++) {
                made += !strcmp(json_get_text(timing->items[k], "clip"), CLIP_NAMES[c]);
            }
            for (size_t k = 0; k < authored->count; k++) {
                made += !strcmp(json_get_text(authored->items[k], "name"), CLIP_NAMES[c]);
            }
            CHECK(made == 1);
        }
    }
}

static void each_fighter_of_turok_1_names_every_cue(void)
{
    Source source = made_source();
    source.sha256 = TUROK1.sha256;
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    for (size_t i = 0; i < COUNT(FIGHTERS); i++) {
        const char *path = text("overlays/turok1/audio/%s.json", FIGHTERS[i]);
        Overlay overlay = {.file = path, .to = "data/turok1/cues.json", .base = "source", .data = asset(path),
                           .row = json_list()};
        cues_apply(&pack, &overlay, any_sound);
        CHECK(!strcmp(json_get_text(json_get(asset_json(path), "owner"), "id"), FIGHTERS[i]));
    }
    CHECK(json_get(pack_json(&pack, "data/turok1/cues.json"), "owners")->count == TUROK1_FIGHTERS);
}

/* A made program at the addresses that the reader knows: the jump table, the three numbers and two cases. */
enum : uint32_t { MADE_BASE = 0x80001300, MADE_CASES = 0x800F3584, MADE_VALUES = 0x800F35C0, MADE_NEAR = 0x80058A80 }; /* five words before the meeting point */
enum : size_t { MADE_SIZE = 0x800F3650 + 8 - MADE_BASE };

static void made_word(uint8_t *program, uint32_t address, uint32_t word)
{
    for (int i = 0; i < 4; i++) {
        program[address - MADE_BASE + (size_t)i] = (uint8_t)(word >> (24 - 8 * i));
    }
}

static void made_double(uint8_t *program, uint32_t address, double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    made_word(program, address, (uint32_t)(bits >> 32));
    made_word(program, address + 4, (uint32_t)bits);
}

/* The case of weapon 100 branches to the meeting point and loads z in the delay slot, as most cases do. The case of weapon 101 runs
 * into the meeting point and copies one register, as the last one does. */
static uint8_t *made_program(void)
{
    static const uint32_t branching[] = {0x3C013F00, 0x44817000, 0x3C01800F, 0xC42C35C0, 0x3C01800F, 0x10000001, 0xC43035C4};
    static const uint32_t falling[] = {0x3C01800F, 0xC42E35C0, 0x46007306, 0x3C013F00, 0x44818000};
    uint8_t *program = mem(MADE_SIZE, 1);
    for (size_t i = 0; i < COUNT(branching); i++) {
        made_word(program, 0x80058900 + 4 * (uint32_t)i, branching[i]);
    }
    for (size_t i = 0; i < COUNT(falling); i++) {
        made_word(program, MADE_NEAR + 4 * (uint32_t)i, falling[i]);
    }
    made_word(program, MADE_CASES, 0x80058900);
    made_word(program, MADE_CASES + 4, MADE_NEAR);
    made_word(program, MADE_VALUES, 0x3F400000);     /* 0.75 */
    made_word(program, MADE_VALUES + 4, 0xBF000000); /* -0.5 */
    made_double(program, 0x800F3648, 12);
    made_double(program, 0x800F3650, 0.05);
    made_double(program, 0x800F1388, 24);
    return program;
}

static void the_place_of_a_view_model_is_read_from_the_program(void)
{
    uint8_t *made = made_program();
    Bytes program = {made, MADE_SIZE};
    /* x 0.5, y 0.75, z -0.5, each 240 units of the model, which are a metre */
    Vec eye = turok1_view_eye(program, 100);
    CHECK(fabs(eye.v[0] + 0.5) < 1e-9 && fabs(eye.v[1] - (180 - 24) / 240.0) < 1e-9 && fabs(eye.v[2] + 0.5) < 1e-9);
    /* x and y 0.75 from the copy, z 0.5 */
    eye = turok1_view_eye(program, 101);
    CHECK(fabs(eye.v[0] + 0.75) < 1e-9 && fabs(eye.v[1] - (180 - 24) / 240.0) < 1e-9 && fabs(eye.v[2] - 0.5) < 1e-9);
    REFUSED("no first person model", (void)turok1_view_eye(program, 99));
    REFUSED("no first person model", (void)turok1_view_eye(program, 115));
    made_word(made, 0x80058904, 0); /* a nop is not an instruction of a case */
    REFUSED("which is not read", (void)turok1_view_eye(program, 100));
    made_word(made, 0x80058904, 0x3C013F00); /* so x is never set */
    REFUSED("unset", (void)turok1_view_eye(program, 100));
}

TestList turok1_tests(void)
{
    static const Test tests[] = {
        {"each_fighter_of_turok_1_has_all_clips", each_fighter_of_turok_1_has_all_clips},
        {"each_fighter_of_turok_1_names_every_cue", each_fighter_of_turok_1_names_every_cue},
        {"the_place_of_a_view_model_is_read_from_the_program", the_place_of_a_view_model_is_read_from_the_program},
    };
    return (TestList){tests, COUNT(tests)};
}
