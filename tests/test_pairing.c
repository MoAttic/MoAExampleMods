/* The choice of a body and of its clips. The bodies are made in code. */
#include "core/pairing.h"

#include "core/catalog.h"
#include "core/later.h"
#include "test.h"

static const char *const JOINTS[] = {"pelvis", "head", "forearm_r", "forearm_l", "shin_r", "foot_l"};
enum { JOINT_COUNT = COUNT(JOINTS), CLIP_COUNT = 11 };

/* A body with a corner on each of the first joints and a number of faces. */
static Batches body_of(size_t joints, size_t faces)
{
    Batch batch = {.corners = mem(JOINT_COUNT, sizeof(Corner)), .corner_count = joints};
    for (size_t i = 0; i < joints; i++) {
        batch.corners[i].joint = (int)i;
    }
    for (size_t i = 0; i < faces; i++) {
        PUSH(&batch.faces, (Face){0});
    }
    Batches out = {0};
    PUSH(&out, batch);
    return out;
}

static Figure figure_of(size_t faces)
{
    return (Figure){.id = "hero", .title = "Hero", .joints = JOINTS, .joint_count = JOINT_COUNT, .batches = body_of(JOINT_COUNT, faces),
                    .clip_count = CLIP_COUNT};
}

static Costume look_of(const char *id, size_t joints, size_t faces, size_t moves)
{
    return (Costume){.id = id, .title = id, .batches = body_of(joints, faces), .moves = moves};
}

static void the_richest_whole_body_plays_the_fullest_set_of_clips(void)
{
    static const PairingBody scene[] = {{248, 11, true}, {1494, 2, true}, {1711, 0, true}, {4000, 0, false}};
    const Pairing far = pairing_of(scene, COUNT(scene));
    CHECK(far.body == 2 && far.clips == 0); /* a bust has more triangles and is no body */
    static const PairingBody own[] = {{248, 11, true}, {1711, 16, true}};
    const Pairing near = pairing_of(own, COUNT(own));
    CHECK(near.body == 1 && near.clips == 1);
    static const PairingBody even[] = {{500, 11, true}, {500, 11, true}};
    const Pairing first = pairing_of(even, COUNT(even));
    CHECK(first.body == 0 && first.clips == 0);
    static const PairingBody busts[] = {{500, 11, false}}, still[] = {{500, 0, true}};
    REFUSED("none of 1 bodies is whole", (void)pairing_of(busts, 1));
    REFUSED("none of 1 bodies brings a move", (void)pairing_of(still, 1));
    REFUSED("none of 0 bodies is whole", (void)pairing_of(still, 0));
}

static void a_whole_body_has_a_head_a_trunk_and_four_limbs(void)
{
    const Batches whole = body_of(JOINT_COUNT, 7), legless = body_of(JOINT_COUNT - 1, 7);
    CHECK(pairing_whole(&whole, JOINTS, JOINT_COUNT) && !pairing_whole(&legless, JOINTS, JOINT_COUNT));
    CHECK(pairing_triangles(&whole) == 7);
    REFUSED("follows the joint 5 of 5", (void)pairing_whole(&whole, JOINTS, JOINT_COUNT - 1));
}

static void a_figure_wears_the_best_look_and_keeps_its_clips(void)
{
    Figure hero = figure_of(248);
    const Costume looks[] = {look_of("civilian", JOINT_COUNT, 1494, 2), look_of("story", JOINT_COUNT, 1711, 0),
                             look_of("bust", 2, 4000, 0)};
    pairing_wear(&hero, looks, COUNT(looks));
    CHECK(pairing_triangles(&hero.batches) == 1711 && hero.clip_count == CLIP_COUNT);
    CHECK(hero.costume_count == 3 && !strcmp(hero.costumes[0].id, "civilian") && !strcmp(hero.costumes[1].id, "bust"));
    CHECK(!strcmp(hero.costumes[2].id, "classic") && pairing_triangles(&hero.costumes[2].batches) == 248);
    REFUSED("before its bodies are compared", pairing_wear(&hero, looks, 1));
}

static void a_figure_that_is_the_best_body_stays_as_it_is(void)
{
    Figure hero = figure_of(900), lone = figure_of(248);
    const Costume poor = look_of("story", JOINT_COUNT, 500, 0);
    pairing_wear(&hero, &poor, 1);
    CHECK(pairing_triangles(&hero.batches) == 900 && hero.costume_count == 1 && !strcmp(hero.costumes[0].id, "story"));
    pairing_wear(&lone, nullptr, 0);
    CHECK(pairing_triangles(&lone.batches) == 248 && !lone.costume_count);
}

static void a_look_with_more_moves_than_the_figure_is_refused(void)
{
    Figure hero = figure_of(248);
    const Costume moving = look_of("story", JOINT_COUNT, 1711, CLIP_COUNT + 1);
    REFUSED("the look story brings 12 moves of its own and the figure plays 11", pairing_wear(&hero, &moving, 1));
}

static void the_moves_of_an_object_are_counted_by_the_numbers_of_its_clips(void)
{
    static const ClipRow rows[] = {{"portrait", 0}, {"idle_breath", 0}, {"run", 2}, {"climb", 1}};
    Ints match = {0}, story = {0}, none = {0};
    PUSH(&match, 1);
    PUSH(&match, 2630);
    PUSH(&match, 2010);
    PUSH(&story, 9000);
    PUSH(&story, 1);
    PUSH(&story, 2010);
    CHECK(later_moves(&match, &match, rows, COUNT(rows)) == 4);
    CHECK(later_moves(&match, &story, rows, COUNT(rows)) == 3 && later_moves(&match, &none, rows, COUNT(rows)) == 0);
    REFUSED("portrait is the clip 0 of 0", (void)later_moves(&none, &story, rows, COUNT(rows)));
}

/* A clips document of one clip. */
#define CLIPS_OF(tracks) \
    "{\"schema\": \"motech.clips/1\", \"tracks\": \"data/demo/hero/" tracks ".bin\", \"joints\": 1, \"clips\": [{\"name\": \"portrait\"," \
    " \"source_clip\": 0, \"frames\": 1, \"rate\": 30, \"loop\": true, \"offset\": 16}]}"

/* A pack with one fighter, whose listing names the files of its preview. */
static Pack shown_pack(const Source *source, const char *model, const char *clips)
{
    static const char *const files[][2] = {{"models/demo/hero.glb", "glb"}, {"models/demo/hero_high.glb", "glb"},
                                           {"data/demo/hero/preview_clips.json", CLIPS_OF("preview_clips")},
                                           {"data/demo/hero/clips.json", CLIPS_OF("clips")}};
    Pack pack = pack_new("demo", source, "demo", "1");
    for (size_t i = 0; i < COUNT(files); i++) {
        pack_add_from(&pack, files[i][0], bytes_text(files[i][1]), source_span_of(source, 0, 4, nullptr, 0));
    }
    Fighter hero = {.id = "hero", .title = "Hero", .model = "models/demo/hero.glb", .preview_model = model, .preview_clips = clips};
    PUSH(&hero.moves, "portrait");
    catalog_add(&pack, "rompack", "Demo", &hero, 1, &(Arenas){0});
    return pack;
}

static const Json *shown_entry(const Pack *pack)
{
    return json_get(json_get(pack_json(pack, "data/demo/pack.json"), "content"), "characters")->items[0];
}

static void a_listing_names_the_preview_model_only_where_there_is_one(void)
{
    const Source source = made_source();
    const Pack plain_pack = shown_pack(&source, nullptr, nullptr);
    const Pack high = shown_pack(&source, "models/demo/hero_high.glb", "data/demo/hero/preview_clips.json");
    const Json *single = shown_entry(&plain_pack), *both = shown_entry(&high);
    CHECK(!json_find(single, "preview_model") && !json_find(single, "preview_clips"));
    CHECK(!strcmp(json_get_text(both, "preview_model"), "models/demo/hero_high.glb"));
    CHECK(!strcmp(json_get_text(both, "preview_clips"), "data/demo/hero/preview_clips.json"));
    catalog_check(&plain_pack);
    catalog_check(&high);
    const Pack lost = shown_pack(&source, "models/demo/absent.glb", nullptr);
    REFUSED("absent.glb, which the pack does not hold", catalog_check(&lost));
    const Pack bare = shown_pack(&source, nullptr, "data/demo/hero/preview_clips.json");
    REFUSED("hero has preview_clips and no preview_model", catalog_check(&bare));
}

TestList pairing_tests(void)
{
    static const Test tests[] = {
        {"the_richest_whole_body_plays_the_fullest_set_of_clips", the_richest_whole_body_plays_the_fullest_set_of_clips},
        {"a_whole_body_has_a_head_a_trunk_and_four_limbs", a_whole_body_has_a_head_a_trunk_and_four_limbs},
        {"a_figure_wears_the_best_look_and_keeps_its_clips", a_figure_wears_the_best_look_and_keeps_its_clips},
        {"a_figure_that_is_the_best_body_stays_as_it_is", a_figure_that_is_the_best_body_stays_as_it_is},
        {"a_look_with_more_moves_than_the_figure_is_refused", a_look_with_more_moves_than_the_figure_is_refused},
        {"the_moves_of_an_object_are_counted_by_the_numbers_of_its_clips", the_moves_of_an_object_are_counted_by_the_numbers_of_its_clips},
        {"a_listing_names_the_preview_model_only_where_there_is_one", a_listing_names_the_preview_model_only_where_there_is_one},
    };
    return (TestList){tests, COUNT(tests)};
}
