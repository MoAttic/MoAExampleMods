/* navbake <pack file> <arena> <seeds.json> <navmesh.bin>
 *
 * Bakes the navmesh of one arena of a pack that the installer made, on the machine of the author. The navmesh is written only when every
 * check of the seeds passes. */
#include <math.h>
#include <stdio.h>

#include "bake.h"
#include "core/assets.h"
#include "core/image.h"
#include "core/light_rig.h"
#include "core/number.h"
#include "core/seeds.h"
#include "core/sha256.h"
#include "core/zip.h"
#include "recast.h"
#include "shimmy/paths.h"

static BakeSettings read_settings(void)
{
    const Json *values = nav_settings();
    BakeSettings out = {.cell = json_get_number(values, "cell"), .cell_height = json_get_number(values, "cell_height"),
                        .radius = json_get_number(values, "radius"), .reach = json_get_number(values, "reach"), .ledge = json_get_number(values, "ledge"),
                        .height = json_get_number(values, "height"),
                        .climb = json_get_number(values, "climb"), .slope = json_get_number(values, "slope"),
                        .jump = json_get_number(values, "jump"), .drop = json_get_number(values, "drop")};
    out.swim_depth = rounded(0.9 * out.climb, 4);
    return out;
}

static void keep_tile(const unsigned char *tile, size_t size, void *context)
{
    Buffer *out = context;
    put(out, tile, size);
}

/* One Detour tile from the triangles, their areas and the off mesh links. */
static Bytes bake_tile(const Triangles *areas, const NavLinks *links, const BakeSettings *s)
{
    Soup soup = collision_read(collision_write_triangles(areas));
    float *points = mem(3 * soup.point_count, sizeof *points), *ends = mem(6 * links->count, sizeof *ends);
    int *triangles = mem(3 * soup.face_count, sizeof *triangles);
    unsigned char *kinds = mem(soup.face_count, 1), *link_kinds = mem(links->count, 1), *both = mem(links->count, 1);
    for (size_t i = 0; i < 3 * soup.point_count; i++) {
        points[i] = (float)soup.points[i / 3].v[i % 3];
    }
    for (size_t i = 0; i < 3 * soup.face_count; i++) {
        triangles[i] = soup.faces[i / 3].corner[i % 3];
        kinds[i / 3] = (unsigned char)soup.surfaces[i / 3];
    }
    for (size_t i = 0; i < links->count; i++) {
        for (size_t k = 0; k < 6; k++) {
            ends[6 * i + k] = (float)(k < 3 ? links->items[i].start.v[k] : links->items[i].end.v[k - 3]);
        }
        link_kinds[i] = (unsigned char)links->items[i].kind;
        both[i] = links->items[i].kind != NAV_DROP;
        NEED(links->items[i].both == both[i] || links->items[i].kind == NAV_LIFT, "a link of the kind %d goes one way, and the game refuses it",
             links->items[i].kind);
    }
    RecastInput input = {.cell = (float)s->cell, .cell_height = (float)s->cell_height, .height = (float)s->height,
                         .climb = (float)s->climb, .radius = (float)s->radius, .reach = (float)s->reach, .ledge = (float)s->ledge, .points = points, .triangles = triangles,
                         .areas = kinds, .point_count = (int)soup.point_count, .triangle_count = (int)soup.face_count,
                         .link_ends = ends, .link_kinds = link_kinds, .link_both = both, .link_count = (int)links->count};
    Buffer out = {0};
    const char *failed = recast_tile(&input, keep_tile, &out);
    NEED(!failed, "Recast makes no %s", failed);
    return bytes_of(&out);
}

static void put_hex(Buffer *out, const char *digits)
{
    for (; *digits; digits += 2) {
        unsigned byte;
        NEED(sscanf(digits, "%2x", &byte) == 1, "%s is no digest", digits);
        put_u8(out, byte);
    }
}

static Bytes own_program(void)
{
    char path[SHIMMY_PATHS_MAX];
    NEED(shimmy_paths_binary_path(path, sizeof path), "the bake program does not find itself");
    return read_file(path);
}

static Bytes navmesh_file(Bytes tile, Bytes collision, const BakeSettings *s)
{
    Buffer out = {0};
    put_text(&out, "MTNV");
    put_le32(&out, 1);
    put_le32(&out, 136);
    put_hex(&out, sha256_text(collision));
    put_hex(&out, RECAST_COMMIT);
    put_hex(&out, sha256_text(own_program()));
    const double values[] = {s->cell, s->cell_height, s->radius, s->height, s->climb, s->slope, s->jump, s->drop, s->swim_depth};
    for (size_t i = 0; i < COUNT(values); i++) {
        put_f32(&out, values[i]);
    }
    put_le32(&out, 1);
    put_le32(&out, (uint32_t)tile.size);
    put_bytes(&out, tile);
    return bytes_of(&out);
}

static Bytes file_in(const ZipFiles *pack, const char *path)
{
    for (size_t i = 0; i < pack->count; i++) {
        if (!strcmp(pack->items[i].name, path)) {
            return pack->items[i].data;
        }
    }
    fail("the pack holds no %s", path);
}

static BakeLift *read_lifts(const ZipFiles *pack, const Json *level, size_t *count)
{
    const Json *rows = json_find(level, "lifts");
    *count = rows ? rows->count : 0;
    BakeLift *out = mem(*count, sizeof *out);
    for (size_t i = 0; i < *count; i++) {
        const Json *stops = json_get(rows->items[i], "stops");
        Soup deck = collision_read(file_in(pack, json_get_text(rows->items[i], "collision")));
        out[i].deck = soup_triangles(&deck);
        json_numbers(stops->items[0], out[i].stops[0].v, 3);
        json_numbers(stops->items[1], out[i].stops[1].v, 3);
        out[i].ridden = !strcmp(json_get(rows->items[i], "leaves")->items[0]->text, "ridden");
    }
    return out;
}

static void print_counts(const NavMesh *mesh, const SeededLevel *seeded, size_t covered)
{
    size_t swim = 0, kinds[NAV_KINDS] = {0};
    for (size_t i = 0; i < mesh->poly_count; i++) {
        swim += mesh->polys[i].area == NAV_SWIM;
    }
    for (size_t i = 0; i < mesh->link_count; i++) {
        NEED(mesh->links[i].kind > 0 && mesh->links[i].kind < NAV_KINDS, "a link has the kind %d", mesh->links[i].kind);
        kinds[mesh->links[i].kind]++;
    }
    printf("polygons %zu, swim %zu, links jump %zu drop %zu shore %zu lift %zu dive %zu ladder %zu teleporter %zu spring %zu\n", mesh->poly_count, swim, kinds[NAV_JUMP],
           kinds[NAV_DROP], kinds[NAV_SHORE], kinds[NAV_LIFT], kinds[NAV_DIVE], kinds[NAV_LADDER], kinds[NAV_TELEPORTER],
           kinds[NAV_SPRING]);
    printf("starts %zu, items %zu, waypoints %zu, kill boxes %zu, falls that end in them %zu\n",
           json_get(seeded->spawns, "starts")->count, json_get(seeded->spawns, "items")->count,
           json_get(seeded->waypoints, "points")->count, json_get(seeded->spawns, "kill")->count, covered);
}

static Bytes bake(const ZipFiles *pack, const char *arena, const Json *seeds)
{
    const char *base = nullptr;
    for (size_t i = 0; i < pack->count; i++) {
        const char *name = pack->items[i].name, *tail = text("/%s/level.json", arena);
        if (!strncmp(name, "levels/", 7) && strstr(name, tail)) {
            base = text("%.*s", (int)(strlen(name) - strlen("/level.json")), name);
        }
    }
    NEED(base, "the pack holds no arena %s", arena);
    const Json *level = json_read(file_in(pack, text("%s/level.json", base)), "level.json"), *surfaces = json_get(level, "surfaces");
    const Json *seed = json_find(seeds, "island");
    Bytes collision = file_in(pack, text("%s/collision.bin", base));
    Soup soup = collision_read(collision);
    BakeSettings settings = read_settings();
    const uint8_t *island = seed ? soup_island(&soup, nullptr, seed_place(level, seed)) : nullptr;
    Triangles areas = bake_areas(&soup, island, surfaces, &settings), all = bake_areas(&soup, nullptr, surfaces, &settings);
    Triangles walls = bake_walls(&areas);
    size_t lift_count;
    const BakeLift *lifts = read_lifts(pack, level, &lift_count);
    NavMesh plain = nav_read_tile(bake_tile(&areas, &(NavLinks){0}, &settings));
    NavLinks found = bake_links(&plain, &areas, &settings);
    NavLinks safe = bake_safe_links(&found, seeds_kill_boxes(level, &soup, json_get(seeds, "kill")), &settings), links = {0}, shaft = {0};
    for (size_t i = 0; i < safe.count; i++) {
        if (bake_in_shaft(&safe.items[i], lifts, lift_count, &settings)) {
            PUSH(&shaft, safe.items[i]);
        } else {
            PUSH(&links, safe.items[i]);
        }
    }
    for (size_t i = 0; i < lift_count; i++) {
        const NavLinks rides = bake_lift_links(&plain, &lifts[i], &walls, &settings);
        for (size_t k = 0; k < rides.count; k++) {
            PUSH(&links, rides.items[k]);
        }
    }
    NavMesh open = nav_read_tile(bake_tile(&areas, &links, &settings));
    level_ways(&open, level);
    const Json *kill = seeds_kill_boxes(level, &soup, json_get(seeds, "kill"));
    const NavLinks perch = bake_perch_drops(&open, &areas, &settings), off = bake_safe_links(&perch, kill, &settings);
    const size_t shafts = shaft.count;
    for (size_t i = 0; i < off.count; i++) {
        PUSH(&shaft, off.items[i]);
    }
    const NavLinks needed = bake_needed_links(&open, &shaft);
    for (size_t i = 0; i < needed.count; i++) {
        PUSH(&links, needed.items[i]);
    }
    printf("drops into lift shafts %zu, from the exits of pads %zu, kept %zu\n", shafts, off.count, needed.count);
    Bytes out = navmesh_file(bake_tile(&areas, &links, &settings), collision, &settings);
    NavMesh mesh = nav_read(out, collision);
    level_ways(&mesh, level);
    SeededLevel seeded = seeds_place(level, &mesh, &soup, seeds);
    size_t covered = bake_check_falls(&mesh, &all, lifts, lift_count, seeded.spawns, seeded.waypoints, &settings);
    print_counts(&mesh, &seeded, covered);
    return out;
}

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "navbake: %s\n", fail_message);
        return 1;
    }
    NEED(count == 5, "usage: navbake <pack file> <arena> <seeds.json> <navmesh.bin>");
    ZipFiles pack = zip_read(read_file(arguments[1]));
    Bytes made = bake(&pack, arguments[2], seeds_read(read_file(arguments[3])));
    FILE *file = fopen(arguments[4], "wb");
    NEED(file, "%s cannot be written", arguments[4]);
    bool whole = fwrite(made.data, 1, made.size, file) == made.size;
    NEED(!fclose(file) && whole, "%s cannot be written", arguments[4]);
    printf("%s: %zu bytes, sha256 %s\n", arguments[4], made.size, sha256_text(made));
    mem_free_all();
    return 0;
}
