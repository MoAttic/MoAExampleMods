/* The pack, its listing, the cue table and the overlays that the program holds. */
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/assets.h"
#include "core/catalog.h"
#include "core/cues.h"
#include "core/pack.h"
#include "core/schema.h"
#include "core/sha256.h"
#include "clean_gate.h"
#include "core/zip.h"
#include "games/games.h"
#include "games/turok3/turok3.h"
#include "install/install.h"
#include "test.h"

static const Converter *const CONVERTERS[] = {&turok1_converter, &turok2_converter, &turok3_converter, &gtasa_converter};

static Json *made_row(void) { return JSON_NEW({"overlay", json_text("overlays/demo/made")}); }

static void only_paths_that_the_game_reads_go_into_a_pack(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    pack_add_from(&pack, "textures/demo/0001.png", bytes_text("x"), made_row());
    static const char *const wrong[] = {"textures/other/a.png", "textures/demo.png", "textures/demo/../a.png", "textures/demo/A.png",
                                        "scripts/demo/a.lua", "textures/demo/a.glb", "textures/demo/.a.png", "textures/demos/a.png"};
    for (size_t i = 0; i < COUNT(wrong); i++) {
        REFUSED("", pack_add_from(&pack, wrong[i], bytes_text("x"), made_row()));
    }
    REFUSED("exists", pack_add_from(&pack, "textures/demo/0001.png", bytes_text("y"), made_row()));
    REFUSED("empty", pack_add_from(&pack, "textures/demo/0002.png", (Bytes){0}, made_row()));
    REFUSED("no source", pack_add(&pack, "textures/demo/0002.png", bytes_text("y"), json_list()));
    pack_share(&pack, "textures/demo/0001.png", bytes_text("x"), json_list());
    REFUSED("exists", pack_share(&pack, "textures/demo/0001.png", bytes_text("y"), json_list()));
}

/* An actor that nobody draws may flicker, which no placement can show. */
static void an_actor_of_turok_3_says_which_picture_shows(void)
{
    Bytes records[] = {made_actor(48, 22, 4), made_actor(48, 22, RUNS_THROUGH), made_actor(48, 22, -2)};
    Actors actors = {.records = {records, COUNT(records)}};
    CHECK(actor_variation(&actors, 0) == 4 && actor_variation(&actors, 1) == RUNS_THROUGH && !actor_at(&actors, 2).hidden);
    REFUSED("names the picture -2", (void)actor_variation(&actors, 2));
}

/* A program of the third game that holds its table of fighters alone. */
static Bytes made_program(void)
{
    enum { ROWS = 0x100150, STRIDE = 28, WORDS = 0x101000, MEMORY = 0x7FFFF400 };
    Buffer out = {.data = mem(0x102000, 1), .room = 0x102000};
    for (size_t i = 0; i < FIGHTER_COUNT; i++) {
        const uint32_t name = (uint32_t)((size_t)MEMORY + WORDS + 32 * i), number = (uint32_t)i;
        const uint32_t row[] = {number + 1, 0, 0, name, 0, number + 10, number + 100};
        out.size = ROWS + STRIDE * i;
        for (size_t k = 0; k < COUNT(row); k++) {
            put_be32(&out, row[k]);
        }
        out.size = WORDS + 32 * i;
        put_text(&out, TUROK3_FIGHTERS[i].title);
    }
    out.size = out.room;
    return bytes_of(&out);
}

/* A record of an actor with its id and a body for each team. */
static Bytes made_fighter(unsigned type, unsigned id, unsigned body, unsigned last_team)
{
    Buffer out = {0};
    put_be32(&out, type);
    while (out.size < 0x10) {
        put_u8(&out, 0);
    }
    put_be16(&out, id);
    for (int team = 0; team < 4; team++) {
        put_u8(&out, team == 3 ? last_team : body);
    }
    return bytes_of(&out);
}

static void the_table_of_turok_3_names_the_actor_and_the_model_of_each_fighter(void)
{
    Bytes program = made_program();
    for (size_t i = 0; i < FIGHTER_COUNT; i++) {
        FighterIds ids = turok3_fighter_ids(program, i);
        CHECK(ids.actor == i + 10 && ids.model == i + 100);
    }
    REFUSED("there is no fighter 17", (void)turok3_fighter_ids(program, FIGHTER_COUNT));
    uint8_t *other = mem(program.size, 1);
    memcpy(other, program.data, program.size);
    other[0x101000 + 32] = 'j';
    REFUSED("is not Joseph", (void)turok3_fighter_ids((Bytes){other, program.size}, 1));
}

/* The record at a place may have another id, as the one of the cartridge at place 26 has. */
static void a_fighter_of_turok_3_is_found_by_the_id_of_its_actor(void)
{
    Bytes records[] = {made_fighter(ACTOR_PLATFORM, 2, 0, 0), made_fighter(ACTOR_PLAYER, 2, 16, 16), made_fighter(ACTOR_PLAYER, 666, 4, 5),
                       made_fighter(ACTOR_PLAYER, 7, 0, 0), made_fighter(ACTOR_PLAYER, 7, 1, 1)};
    Actors actors = {.records = {records, COUNT(records)}};
    CHECK(turok3_fighter_actor(&actors, 2) == 1 && turok3_fighter_body(&actors, 1) == 16);
    REFUSED("no fighter has the actor id 3", (void)turok3_fighter_actor(&actors, 3));
    REFUSED("two fighters have the actor id 7", (void)turok3_fighter_actor(&actors, 7));
    REFUSED("another body for team 3", (void)turok3_fighter_body(&actors, 2));
}

/* Each fighter has the overlay of its clips, with every clip that its model lacks, and a catalog of its own sounds.
 * The cartridge holds no voice of the Magmite: it falls with the sound of its body and hurts in silence. */
static void every_fighter_of_turok_3_has_its_clips_and_its_sounds(void)
{
    static const char *const human[] = {"run_back", "shoot", "swing", "stab", "throw"},
                      *const raptor[] = {"shoot", "strafe_left", "strafe_right", "climb", "swing", "stab", "throw"};
    static const char *const heard[] = {"footstep", "land", "swim", "splash", "death", "pain"};
    for (size_t i = 0; i < FIGHTER_COUNT; i++) {
        const char *id = TUROK3_FIGHTERS[i].id;
        const Json *clips = json_get(asset_json(text("overlays/turok3/anims/%s.json", id)), "clips");
        const Json *catalog = asset_json(text("overlays/turok3/audio/%s.json", id)), *cues = json_get(catalog, "cues");
        const bool beast = !strcmp(id, "raptor");
        const char *const *made = beast ? raptor : human;
        const size_t count = beast ? COUNT(raptor) : COUNT(human);
        CHECK(!strcmp(json_get_text(json_get(catalog, "owner"), "id"), id) && clips->count == count);
        for (size_t k = 0; k < clips->count && k < count; k++) {
            CHECK(!strcmp(json_get_text(clips->items[k], "name"), made[k]));
        }
        for (size_t k = 0; k < COUNT(heard); k++) {
            bool found = false;
            for (size_t n = 0; n < cues->count; n++) {
                found = found || !strcmp(json_get_text(cues->items[n], "cue"), heard[k]);
            }
            CHECK(found == (strcmp(heard[k], "pain") != 0 || strcmp(id, "magmite") != 0));
        }
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(TUROK3_FIGHTERS[k].id, id) != 0);
        }
    }
}

static Bytes made_archive(bool turned)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    static const char *const paths[] = {"textures/demo/a.png", "textures/demo/b.png"};
    for (size_t i = 0; i < 2; i++) {
        pack_add_from(&pack, paths[turned ? 1 - i : i], bytes_text(paths[turned ? 1 - i : i]), made_row());
    }
    REFUSED("not finished", (void)pack_archive(&pack));
    pack_finish(&pack);
    REFUSED("finished", pack_add_from(&pack, "textures/demo/c.png", bytes_text("c"), made_row()));
    return pack_archive(&pack);
}

static void equal_input_gives_an_equal_pack(void)
{
    Bytes one = made_archive(false), other = made_archive(true);
    CHECK(same_bytes(one, other));
    ZipFiles files = zip_read(one);
    CHECK(files.count == 3 && !strcmp(files.items[0].name, "data/demo/extract-manifest.json"));
    const Json *manifest = json_read(files.items[0].data, "manifest");
    const Json *file = json_get(json_get(manifest, "files"), "textures/demo/b.png");
    CHECK(!strcmp(json_get_text(file, "sha256"), sha256_text(bytes_text("textures/demo/b.png"))));
    CHECK(!strcmp(json_get_text(json_get(manifest, "source"), "serial"), "NTST"));
    CHECK(!strcmp(json_get_text(json_get(manifest, "converter"), "build"), installer_build) && strlen(installer_build) == 64);
}

static Pack listed_pack(const Source *source, const char *second_id)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    pack_add_from(&pack, "levels/demo/one/level.bin", bytes_text("level"), made_row());
    Arenas arenas = {0};
    PUSH(&arenas, (Arena){.id = "one", .title = "One", .level = "levels/demo/one/level.bin"});
    PUSH(&arenas, (Arena){.id = second_id, .title = "Two", .level = "levels/demo/one/level.bin"});
    catalog_add(&pack, "rompack", "Demo", nullptr, 0, &arenas);
    return pack;
}

static void a_listing_names_each_entry_once_and_only_what_the_pack_holds(void)
{
    Source source = made_source();
    Pack pack = listed_pack(&source, "two");
    catalog_check(&pack);
    const Json *arenas = json_get(json_get(pack_json(&pack, "data/demo/pack.json"), "content"), "arenas");
    CHECK(arenas->count == 2 && json_get_int(arenas->items[1], "order") == 1 && !json_find(arenas->items[0], "music"));
    catalog_offer_flag(&pack, "levels/demo/one/level.bin");
    arenas = json_get(json_get(pack_json(&pack, "data/demo/pack.json"), "content"), "arenas");
    const Json *modes = json_get(arenas->items[0], "modes");
    CHECK(modes->count == 2 && !strcmp(modes->items[1]->text, "flag") && json_get(arenas->items[1], "modes")->count == 1);
    catalog_check(&pack);
    REFUSED("names no arena", catalog_offer_flag(&pack, "levels/demo/two/level.bin"));
    pack = listed_pack(&source, "one");
    REFUSED("share one id", catalog_check(&pack));
    pack = listed_pack(&source, "two");
    (void)pack_take(&pack, "levels/demo/one/level.bin");
    REFUSED("does not hold", catalog_check(&pack));
}

static CueSounds one_sound(Pack *pack, int64_t number)
{
    CueSounds out = {0};
    (void)pack;
    if (number) {
        static const double level[1] = {1000};
        Json *sources = json_list();
        json_push(sources, made_row());
        PUSH(&out, (CueSound){.name = text("%lld", (long long)number), .samples = level, .count = 1, .rate = 22050,
                              .sources = sources, .falloff = "square", .cents = -50});
    }
    return out;
}

static Overlay cue_overlay(const Source *source, const char *cues, const char *missing)
{
    const char *body = text("{\"schema\": \"modinstaller.cues/1\", \"owner\": {\"kind\": \"level\", \"id\": \"one\"}, \"source_sha256\": \"%s\", "
                            "\"cues\": [%s], \"missing\": [%s]}",
                            source->sha256, cues, missing);
    return (Overlay){.file = "audio/one.json", .to = "data/demo/cues.json", .base = "source", .data = bytes_text(body), .row = made_row()};
}

static void a_catalog_names_every_cue_of_its_owner(void)
{
    static const char door[] = "{\"cue\": \"door\", \"source\": {\"bank\": \"sfx\", \"key\": 7}, \"gain\": 1, \"pick\": \"random\"}";
    static const char silent[] = "{\"cue\": \"door\", \"source\": {\"bank\": \"sfx\", \"key\": 0}, \"gain\": 1, \"pick\": \"random\"}";
    static const char rest[] = "\"ambient\", \"water\", \"lift\", \"portal\", \"pickup\", \"hazard\"";
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Overlay good = cue_overlay(&source, door, rest);
    cues_apply(&pack, &good, one_sound);
    const Json *table = pack_json(&pack, good.to), *row = json_get(table, "cues")->items[0];
    CHECK(json_get_int(row, "falloff") == 1 && json_get_int(row, "cents") == -50 && !json_get(row, "loop")->truth);
    REFUSED("two catalogs", cues_apply(&pack, &good, one_sound));
    pack = pack_new("demo", &source, "demo", "1");
    Overlay wrong = cue_overlay(&source, door, "\"ambient\"");
    REFUSED("does not name the cue", cues_apply(&pack, &wrong, one_sound));
    wrong = cue_overlay(&source, silent, rest);
    REFUSED("plays nothing", cues_apply(&pack, &wrong, one_sound));
}

/* A catalog of a character with every cue but the quip missing. head stands before the cues. */
static Overlay speech_overlay(const Source *source, const char *head, const char *cues)
{
    const char *body = text("{\"schema\": \"modinstaller.cues/1\", \"owner\": {\"kind\": \"character\", \"id\": \"one\"}, \"source_sha256\": "
                            "\"%s\", %s\"cues\": [%s], \"missing\": [\"footstep\", \"jump\", \"land\", \"swim\", \"splash\", \"pain\", "
                            "\"death\", \"gib\", \"select\", \"attack\"]}",
                            source->sha256, head, cues);
    return (Overlay){.file = "audio/one.json", .to = "data/demo/cues.json", .base = "source", .data = bytes_text(body), .row = made_row()};
}

static void a_character_may_have_a_quip_with_its_chance(void)
{
    static const char line[] = "{\"cue\": \"quip\", \"source\": {\"bank\": \"sfx\", \"key\": 7}, \"gain\": 1, \"pick\": \"random\"}";
    static const char often[] = "\"quip\": {\"chance\": 0.5, \"cooldown\": 20}, ";
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Overlay speaks = speech_overlay(&source, often, line);
    cues_apply(&pack, &speaks, one_sound);
    const Json *table = pack_json(&pack, speaks.to), *owner = json_get(table, "owners")->items[0];
    CHECK(json_get_int(json_get(owner, "quip"), "cooldown") == 20 && json_get(table, "cues")->count == 1);
    pack = pack_new("demo", &source, "demo", "1");
    Overlay quiet = speech_overlay(&source, "", "");
    cues_apply(&pack, &quiet, one_sound);
    CHECK(!json_find(json_get(pack_json(&pack, quiet.to), "owners")->items[0], "quip"));
    pack = pack_new("demo", &source, "demo", "1");
    Overlay wrong = speech_overlay(&source, often, "");
    REFUSED("needs a quip with its lines", cues_apply(&pack, &wrong, one_sound));
    wrong = speech_overlay(&source, "", line);
    REFUSED("needs a quip with its lines", cues_apply(&pack, &wrong, one_sound));
}

static void a_character_may_speak_at_the_sight_of_an_enemy(void)
{
    static const char sight[] = "{\"cue\": \"enemy_spot\", \"source\": {\"bank\": \"sfx\", \"key\": 7}, \"gain\": 1, \"pick\": \"random\"}";
    static const char often[] = "\"quip\": {\"chance\": 0.5, \"cooldown\": 20}, ";
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Overlay spots = speech_overlay(&source, often, text("%s, %s", sight, sight));
    cues_apply(&pack, &spots, one_sound);
    const Json *table = pack_json(&pack, spots.to), *rows = json_get(table, "cues");
    schema_check(table, schema_load("motech.cues/1"), "the table");
    CHECK(rows->count == 2 && !strcmp(json_get_text(rows->items[1], "cue"), "enemy_spot"));
    CHECK(json_get_int(json_get(json_get(table, "owners")->items[0], "quip"), "cooldown") == 20);
    pack = pack_new("demo", &source, "demo", "1");
    Overlay wrong = speech_overlay(&source, "", sight);
    REFUSED("needs a quip with its lines", cues_apply(&pack, &wrong, one_sound));
    wrong = cue_overlay(&source, sight, "\"ambient\", \"water\", \"door\", \"lift\", \"portal\", \"pickup\", \"hazard\"");
    REFUSED("needs a quip with its lines", cues_apply(&pack, &wrong, one_sound));
}

/* Each catalog of San Andreas that goes into the program gives its fighter quips and lines at the sight of an enemy, each once per cue
 * and picked at random. Every one comes from a speech bank of that fighter. */
static void the_fighters_of_san_andreas_speak_at_the_sight_of_an_enemy(void)
{
    static const struct {
        const char *file;
        int64_t bank;
    } fighters[] = {{"overlays/gtasa/audio/cj.json", 698}, {"overlays/gtasa/audio/big_smoke.json", 670}};
    static const char *const spoken[] = {"quip", "enemy_spot"};
    for (size_t f = 0; f < COUNT(fighters); f++) {
        const Json *catalog = asset_json(fighters[f].file), *cues = json_get(catalog, "cues");
        schema_check(catalog, schema_load("modinstaller.cues/1"), fighters[f].file);
        CHECK(json_find(catalog, "quip"));
        for (size_t s = 0; s < COUNT(spoken); s++) {
            size_t lines = 0;
            for (size_t i = 0; i < cues->count; i++) {
                const Json *cue = cues->items[i];
                if (strcmp(json_get_text(cue, "cue"), spoken[s])) {
                    continue;
                }
                lines++;
                int64_t key = json_get_int(json_get(cue, "source"), "key");
                CHECK(key / 1000 == fighters[f].bank);
                CHECK(!strcmp(json_get_text(cue, "pick"), "random") && !strcmp(json_get_text(cue, "tag"), "tag_head"));
                for (size_t k = 0; k < i; k++) {
                    CHECK(strcmp(json_get_text(cues->items[k], "cue"), spoken[s]) ||
                          json_get_int(json_get(cues->items[k], "source"), "key") != key);
                }
            }
            CHECK(lines > 1);
        }
    }
}

/* Every fighter of every pack can be heard to die, and to be hurt. The Magmite alone has no pain, for the cartridge has none. */
static void every_fighter_has_a_pain_and_a_death(void)
{
    size_t fighters = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *name = assets()->items[i].name;
        if (strncmp(name, "overlays/", 9) || !strstr(name, "/audio/")) {
            continue;
        }
        const Json *catalog = asset_json(name), *owner = json_get(catalog, "owner"), *cues = json_get(catalog, "cues");
        if (strcmp(json_get_text(owner, "kind"), "character")) {
            continue;
        }
        bool pain = false, death = false;
        for (size_t k = 0; k < cues->count; k++) {
            pain = pain || !strcmp(json_get_text(cues->items[k], "cue"), "pain");
            death = death || !strcmp(json_get_text(cues->items[k], "cue"), "death");
        }
        CHECK(death && pain == (strcmp(json_get_text(owner, "id"), "magmite") != 0));
        fighters++;
    }
    CHECK(fighters == 33);
}

static void the_program_holds_every_overlay_that_its_packs_list(void)
{
    size_t held = 0, listed = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        held += !strncmp(assets()->items[i].name, "overlays/", 9) && !strstr(assets()->items[i].name, "/overlay.json");
    }
    for (size_t i = 0; i < COUNT(CONVERTERS); i++) {
        const char *id = CONVERTERS[i]->id;
        const Json *files = json_get(asset_json(text("overlays/%s/overlay.json", id)), "files");
        CHECK(converter_find(id) == CONVERTERS[i]);
        for (size_t k = 0; k < files->count; k++, listed++) {
            const char *path = text("overlays/%s/%s", id, json_get_text(files->items[k], "file"));
            if (strcmp(sha256_text(asset(path)), json_get_text(files->items[k], "sha256")) != 0) {
                printf("%s is not the file that its index lists\n", path);
                test_failures++;
            }
        }
    }
    CHECK(held == listed);
    REFUSED("no game offers", (void)converter_find("quake"));
}

/* The clips and the sounds of each fighter stay in every build. All else belongs to an arena. */
static void a_build_lays_the_overlays_of_the_arenas_only_with_maps(void)
{
    for (size_t i = 0; i < COUNT(CONVERTERS); i++) {
        const char *id = CONVERTERS[i]->id, *clips = text("overlays/%s/anims/", id), *audio = text("overlays/%s/audio/", id);
        size_t figures = 0;
        for (size_t k = 0; k < assets()->count; k++) {
            const char *name = assets()->items[k].name;
            figures += !strncmp(name, clips, strlen(clips));
            figures += !strncmp(name, audio, strlen(audio)) &&
                       !strcmp(json_get_text(json_get(asset_json(name), "owner"), "kind"), "character");
        }
        size_t all = json_get(asset_json(text("overlays/%s/overlay.json", id)), "files")->count;
        const Json *laid = pack_overlays(id);
        CHECK(figures && laid->count == (MODINSTALLER_MAPS ? all : figures));
        for (size_t k = 0; !MODINSTALLER_MAPS && k < laid->count; k++) {
            CHECK(!strncmp(json_get_text(laid->items[k], "to"), "data/", 5));
        }
    }
}

static void a_foreign_source_is_refused(void)
{
    char folder[] = "/tmp/modinstaller-test-XXXXXX";
    NEED(mkdtemp(folder), "no folder for the test");
    const char *image = text("%s/game.z64", folder);
    Bytes data = made_cartridge(0x100);
    FILE *file = fopen(image, "wb");
    NEED(file && fwrite(data.data, 1, data.size, file) == data.size && !fclose(file), "the test image cannot be written");
    REFUSED("has no proof for a source", (void)pack_build(&turok1_converter, image));
    REFUSED("has no proof for a source", (void)pack_ground(&turok1_converter, image));
    const char *target = pack_install(&turok1_converter, bytes_text("archive"), folder);
    CHECK(same_bytes(read_file(target), bytes_text("archive")) && !strcmp(target, text("%s/packs/turok1/turok1.rompack", folder)));
    CHECK(same_bytes(read_file(pack_install(&turok1_converter, bytes_text("newer"), folder)), bytes_text("newer")));
    REFUSED("is no folder", (void)pack_install(&turok1_converter, bytes_text("archive"), text("%s/none", folder)));
    (void)remove(target);
    (void)remove(image);
    rmdir(text("%s/packs/turok1", folder));
    rmdir(text("%s/packs", folder));
    rmdir(folder);
}

static void a_pack_of_a_cartridge_or_disc_is_a_rompack(void)
{
    for (size_t i = 0; i < COUNT(CONVERTERS); i++) {
        CHECK(!strcmp(CONVERTERS[i]->ending, "rompack"));
    }
}

static void a_folder_with_the_other_ending_is_refused(void)
{
    char folder[] = "/tmp/modinstaller-test-XXXXXX";
    NEED(mkdtemp(folder), "no folder for the test");
    const char *packs = text("%s/packs", folder), *own = text("%s/gtasa", packs), *old = text("%s/gtasa.modpak", own);
    NEED(!mkdir(packs, 0777) && !mkdir(own, 0777), "no folder for the pack");
    FILE *file = fopen(old, "wb");
    NEED(file && fputs("old", file) >= 0 && !fclose(file), "the old pack cannot be written");
    REFUSED("is in the way", (void)pack_install(&gtasa_converter, bytes_text("archive"), folder));
    CHECK(same_bytes(read_file(old), bytes_text("old")));
    (void)remove(old);
    CHECK(!rmdir(own)); /* empty, so the refused install wrote nothing */
    rmdir(packs);
    rmdir(folder);
}

static void the_gate_judges_bytes_and_not_names(void)
{
    CHECK(!gate_judge("README.md", bytes_text("plain text\n")) && !gate_judge("a.txt", (Bytes){0}));
    CHECK(!gate_judge("overlays/one/nav/two/navmesh.bin", (Bytes){(const uint8_t *)"MTNV\0\1", 6}));
    CHECK(gate_judge("overlays/one/nav/two/navmesh.bin", (Bytes){(const uint8_t *)"MTNW\0\1", 6}));
    CHECK(gate_judge("other/navmesh.bin", (Bytes){(const uint8_t *)"MTNV\0\1", 6}));
    CHECK(gate_judge("notes.txt", made_cartridge(0x100)) && gate_judge("notes.txt", bytes_text("RIFF")));
    CHECK(gate_judge("a.txt", (Bytes){(const uint8_t *)"a\0b", 3}) && gate_judge("a.txt", bytes_text("\xff\xfe text")));
    char *line = mem(2100, 1);
    memset(line, 'x', 2050);
    CHECK(gate_judge("a.json", bytes_text(line)));
    const Bytes png = {(const uint8_t *)"\x89PNG\r\n\x1a\n", 8};
    CHECK(!gate_judge("docs/assets/motech-example-mods-banner.png", png));
    CHECK(gate_judge("docs/assets/motech-example-mods-banner.png", bytes_text("plain text\n")));
    CHECK(gate_judge("docs/assets/other.png", png));
    CHECK(!gate_judge("examples/mods/Arcade/textures/arcade/first_win.png", png));
    CHECK(gate_judge("examples/mods/Arcade/textures/arcade/first_win.png", bytes_text("plain text\n")));
    CHECK(gate_judge("examples/mods/Arcade/textures/arcade/other.png", png));
}

TestList pack_tests(void)
{
    static const Test tests[] = {
        {"only_paths_that_the_game_reads_go_into_a_pack", only_paths_that_the_game_reads_go_into_a_pack},
        {"an_actor_of_turok_3_says_which_picture_shows", an_actor_of_turok_3_says_which_picture_shows},
        {"the_table_of_turok_3_names_the_actor_and_the_model_of_each_fighter",
         the_table_of_turok_3_names_the_actor_and_the_model_of_each_fighter},
        {"a_fighter_of_turok_3_is_found_by_the_id_of_its_actor", a_fighter_of_turok_3_is_found_by_the_id_of_its_actor},
        {"every_fighter_of_turok_3_has_its_clips_and_its_sounds", every_fighter_of_turok_3_has_its_clips_and_its_sounds},
        {"equal_input_gives_an_equal_pack", equal_input_gives_an_equal_pack},
        {"a_listing_names_each_entry_once_and_only_what_the_pack_holds", a_listing_names_each_entry_once_and_only_what_the_pack_holds},
        {"a_catalog_names_every_cue_of_its_owner", a_catalog_names_every_cue_of_its_owner},
        {"a_character_may_have_a_quip_with_its_chance", a_character_may_have_a_quip_with_its_chance},
        {"a_character_may_speak_at_the_sight_of_an_enemy", a_character_may_speak_at_the_sight_of_an_enemy},
        {"the_fighters_of_san_andreas_speak_at_the_sight_of_an_enemy", the_fighters_of_san_andreas_speak_at_the_sight_of_an_enemy},
        {"every_fighter_has_a_pain_and_a_death", every_fighter_has_a_pain_and_a_death},
        {"the_program_holds_every_overlay_that_its_packs_list", the_program_holds_every_overlay_that_its_packs_list},
        {"a_build_lays_the_overlays_of_the_arenas_only_with_maps", a_build_lays_the_overlays_of_the_arenas_only_with_maps},
        {"a_foreign_source_is_refused", a_foreign_source_is_refused},
        {"a_pack_of_a_cartridge_or_disc_is_a_rompack", a_pack_of_a_cartridge_or_disc_is_a_rompack},
        {"a_folder_with_the_other_ending_is_refused", a_folder_with_the_other_ending_is_refused},
        {"the_gate_judges_bytes_and_not_names", the_gate_judges_bytes_and_not_names},
    };
    return (TestList){tests, COUNT(tests)};
}
