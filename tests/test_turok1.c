/* The authored files of the fighters of the first game: every fighter has its clips and its cues. */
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
                          .sources = sources});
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

TestList turok1_tests(void)
{
    static const Test tests[] = {
        {"each_fighter_of_turok_1_has_all_clips", each_fighter_of_turok_1_has_all_clips},
        {"each_fighter_of_turok_1_names_every_cue", each_fighter_of_turok_1_names_every_cue},
    };
    return (TestList){tests, COUNT(tests)};
}
