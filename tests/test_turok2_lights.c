/* The light volumes of Turok 2 arenas, made in code: their table, the colour that they give a corner, and the paint in the level file. */
#include <math.h>

#include "core/files.h"
#include "core/light_scene.h"
#include "games/turok2/turok2.h"
#include "test.h"

enum { VOLUME = 72, SCENERY = 28 };

/* The bytes of a row for a whole number of steps. */
static void put_steps(uint8_t *at, double steps)
{
    uint32_t word = (uint32_t)(int32_t)steps;
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(word >> (24 - 8 * i));
    }
}

/* A volume as the test names it. */
typedef struct {
    int shape;
    bool dark;
    Vec at, size, turn, colour;
    double edge, flat;
} Made;

static uint8_t *row_of(const Made *made)
{
    static const double length = 2.384185791015625e-05, angle = 9.313225746154785e-09, share = 9.313225746154785e-10;
    uint8_t *row = mem(VOLUME, 1);
    for (int k = 0; k < 3; k++) {
        put_steps(row + 4 * k, round(made->at.v[k] / length));
        put_steps(row + 0x0C + 4 * k, round(made->turn.v[k] / angle));
        put_steps(row + 0x18 + 4 * k, round(made->size.v[k] / length));
        /* The game cuts a colour to a whole number, so a step too few would make 199 of 200. */
        put_steps(row + 0x3C + 4 * k, ceil(made->colour.v[k] / 2.3748725652694702e-06));
    }
    put_steps(row + 0x24, round(made->edge / share));
    put_steps(row + 0x28, round(made->flat / share));
    row[0x2F] = (uint8_t)made->shape;
    row[0x37] = made->dark;
    return row;
}

static LightVolume volume_of(Made made) { return turok2_light_volume((Bytes){row_of(&made), VOLUME}); }

/* A table with one plane for each byte of its rows, or the marker of one without a row. */
static Bytes planes_of(uint8_t *const *rows, size_t count, size_t stride)
{
    Buffer out = {0};
    if (!count) {
        put_zeros(&out, 8);
        return bytes_of(&out);
    }
    put_be32(&out, (uint32_t)stride);
    put_be32(&out, (uint32_t)count);
    for (size_t i = 0; i < stride * count; i++) {
        put_u8(&out, rows[i % count][i / count]);
    }
    return bytes_of(&out);
}

static Bytes cell_of(uint8_t *const *volumes, size_t count)
{
    uint8_t *scenery[] = {mem(SCENERY, 1)};
    Bytes none = planes_of(nullptr, 0, 0);
    return SET(planes_of(scenery, 1, SCENERY), none, none, planes_of(volumes, count, VOLUME));
}

static const Made BALL = {.shape = LIGHT_BALL, .at = {{100, 200, 300}}, .size = {{100, 100, 100}}, .colour = {{200, 100, 50}}, .edge = 0.9999};

static bool is_colour(const LightVolumes *lights, Vec at, Vec normal, double red, double green, double blue)
{
    Vec found = lights_colour(lights, at, normal);
    return found.v[0] == red && found.v[1] == green && found.v[2] == blue;
}

static void the_fourth_table_of_a_cell_holds_its_light(void)
{
    Made made = {.shape = LIGHT_CONE, .dark = true, .at = {{-1600, 518, 36}}, .size = {{718, 100, 50}}, .turn = {{0.5, -0.25, 3}},
                 .colour = {{538, 739, 764}}, .edge = 0.596, .flat = 0.298};
    uint8_t *rows[] = {row_of(&made), row_of(&BALL)};
    Archive level = {0};
    (void)turok2_cell(&level, cell_of(rows, COUNT(rows)));
    CHECK(level.lights.count == 2 && level.scenery.count == 1 && level.scenery.items[0].lights->count == 2);
    const LightVolume *read = &level.lights.items[0];
    CHECK(read->shape == LIGHT_CONE && read->dark && fabs(read->edge - 0.596) < 1e-6 && fabs(read->flat - 0.298) < 1e-6);
    CHECK(vec_apart(read->at, made.at) < 1e-3 && vec_apart(read->size, made.size) < 1e-3 && vec_apart(read->turn, made.turn) < 1e-6);
    CHECK(vec_apart(read->colour, made.colour) < 1e-3 && level.lights.items[1].shape == LIGHT_BALL && !level.lights.items[1].dark);
}

static void a_volume_of_two_cells_counts_once_and_a_cell_lights_its_own_scenery(void)
{
    Made other = BALL;
    other.colour.v[2]++;
    uint8_t *first[] = {row_of(&BALL)}, *second[] = {row_of(&other), row_of(&BALL)};
    Archive level = {0};
    (void)turok2_cell(&level, cell_of(first, 1));
    (void)turok2_cell(&level, cell_of(second, 2));
    (void)turok2_cell(&level, cell_of(nullptr, 0));
    CHECK(level.lights.count == 2 && level.scenery.count == 3);
    CHECK(level.scenery.items[0].lights->count == 1 && level.scenery.items[1].lights->count == 2 && !level.scenery.items[2].lights->count);
}

static void a_volume_of_an_unknown_kind_is_refused(void)
{
    uint8_t *row = row_of(&BALL);
    row[0x2F] = LIGHT_SHAPES;
    REFUSED("unknown shape 3", (void)turok2_light_volume((Bytes){row, VOLUME}));
    Made box = BALL;
    box.shape = LIGHT_BOX;
    box.size.v[0] = -100;
    row = row_of(&box);
    REFUSED("no ball has a negative size", (void)turok2_light_volume((Bytes){row, VOLUME}));
}

static void a_ball_with_a_side_below_zero_lights_as_one_above(void)
{
    Made below = BALL;
    below.size.v[0] = -below.size.v[0];
    LightVolumes one = {0}, other = {0};
    PUSH(&one, volume_of(BALL));
    PUSH(&other, volume_of(below));
    Vec at = {{150, 220, 310}}, normal = {{-100, -40, 20}};
    CHECK(vec_apart(lights_colour(&one, at, normal), lights_colour(&other, at, normal)) == 0);
    WholeLight first = lights_whole(&one, at), second = lights_whole(&other, at);
    CHECK(vec_apart(first.ambient, second.ambient) == 0 && vec_apart(first.towards, second.towards) < 1e-9);
}

static Archive made_level(void);
static PlacedObject made_placed(double x);
static void paint_made(PlacedObject *placed, const Archive *level, const Thing *thing);

static void an_object_adds_its_own_colour_to_the_light(void)
{
    static const uint8_t table_bytes[] = {0, 0, 0, 4, 0, 0, 0, 2, 0, 10, 20, 30, 0, 40, 50, 246};
    N64Vertices block = {.items = mem(2, sizeof(N64Vertex)), .count = 2};
    turok2_own_colours(&block, SET((Bytes){table_bytes, sizeof table_bytes}), 1);
    /* Each color is a signed byte of half its value. */
    CHECK(block.items[0].added[2] == 60 && block.items[1].added[0] == 80 && block.items[1].added[2] == -20);
    block.count = 3;
    REFUSED("2 colours for 3 vertices", turok2_own_colours(&block, SET((Bytes){table_bytes, sizeof table_bytes}), 1));
    Archive level = made_level();
    PlacedObject lit = made_placed(1);
    memcpy(lit.batches.items[0].corners[0].added, (int[]){10, 200, -20}, sizeof(int[3]));
    paint_made(&lit, &level, &(Thing){0});
    const Vec *paint = lit.batches.items[0].paint;
    CHECK(fabs(paint[0].v[0] * 255 - 210) <= 1 && fabs(paint[0].v[1] * 255 - 255) < 0.01 && fabs(paint[0].v[2] * 255 - 30) <= 1);
    /* An instance takes none of them. */
    PlacedObject platform = made_placed(1), plain_platform = made_placed(1);
    memcpy(platform.batches.items[0].corners[0].added, (int[]){100, 100, 100}, sizeof(int[3]));
    paint_made(&platform, &level, &(Thing){.whole = true});
    paint_made(&plain_platform, &level, &(Thing){.whole = true});
    CHECK(vec_apart(platform.batches.items[0].paint[0], plain_platform.batches.items[0].paint[0]) == 0);
}

static void a_flickering_volume_has_the_colour_that_it_rests_on(void)
{
    uint8_t *row = row_of(&BALL);
    row[0x3B] = 1;
    LightVolume read = turok2_light_volume((Bytes){row, VOLUME});
    CHECK(read.flickers && vec_apart(read.colour, BALL.colour) < 1e-3 && !volume_of(BALL).flickers);
}

static void a_volume_with_a_side_of_no_length_lights_nothing(void)
{
    uint8_t *flat = row_of(&BALL);
    memset(flat + 0x18, 0, 4);
    uint8_t *rows[] = {flat, row_of(&BALL)};
    Archive level = {0};
    (void)turok2_cell(&level, cell_of(rows, COUNT(rows)));
    (void)turok2_cell(&level, cell_of(rows, 1));
    CHECK(level.lights.count == 1 && level.flat.count == 1);
    CHECK(level.scenery.items[0].lights->count == 1 && !level.scenery.items[1].lights->count);
}

static void a_ball_falls_off_with_the_root_of_the_way(void)
{
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(BALL));
    /* Half way out the root is 0.7071, so 0.2929 is left. */
    CHECK(is_colour(&lights, (Vec){{150, 200, 300}}, (Vec){{-127, 0, 0}}, 58, 29, 14));
    CHECK(is_colour(&lights, (Vec){{150, 200, 300}}, (Vec){{127, 0, 0}}, 5, 5, 5)); /* it looks away */
    CHECK(is_colour(&lights, (Vec){{150, 200, 300}}, (Vec){0}, 5, 5, 5));
    CHECK(is_colour(&lights, (Vec){{190, 290, 300}}, (Vec){{-127, -127, 0}}, 5, 5, 5)); /* in a corner of the box and out of the ball */
    lights.items[0].flat = 1;
    CHECK(is_colour(&lights, (Vec){{150, 200, 300}}, (Vec){{127, 0, 0}}, 58, 29, 14));
    lights.items[0].edge = 0.25; /* only the last quarter of the way fades */
    CHECK(is_colour(&lights, (Vec){{150, 200, 300}}, (Vec){{127, 0, 0}}, 200, 100, 50));
}

static void a_box_shines_one_way_and_turns_with_its_row(void)
{
    Made made = {.shape = LIGHT_BOX, .size = {{100, 100, 100}}, .colour = {{200, 200, 200}}, .edge = 0.5};
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(made));
    CHECK(is_colour(&lights, (Vec){{10, 20, 30}}, (Vec){{0, 127, 0}}, 200, 200, 200)); /* it shines down */
    CHECK(is_colour(&lights, (Vec){{10, -75, 30}}, (Vec){{0, 127, 0}}, 100, 100, 100));
    CHECK(is_colour(&lights, (Vec){{10, 20, 30}}, (Vec){{-127, 0, 0}}, 5, 5, 5));
    lights.items[0].turn = (Vec){{M_PI / 2, 0, 1}};
    CHECK(is_colour(&lights, (Vec){{10, 20, 30}}, (Vec){{-127, 0, 0}}, 200, 200, 200)); /* along x now */
    lights.items[0].turn = (Vec){{M_PI / 2, M_PI / 2, 0}};
    CHECK(is_colour(&lights, (Vec){{10, 20, 30}}, (Vec){{0, 0, 127}}, 200, 200, 200)); /* against z */
    CHECK(is_colour(&lights, (Vec){{100, 20, 30}}, (Vec){{-127, 0, 0}}, 5, 5, 5));
}

static void a_cone_shines_along_its_axis(void)
{
    Made made = {.shape = LIGHT_CONE, .size = {{100, 100, 100}}, .colour = {{200, 200, 200}}, .edge = 0.9999, .flat = 1};
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(made));
    CHECK(is_colour(&lights, (Vec){{80, 0, 0}}, (Vec){0}, 200, 200, 200));
    CHECK(is_colour(&lights, (Vec){{80, 50, 0}}, (Vec){0}, 75, 75, 75));
    CHECK(is_colour(&lights, (Vec){{-80, 0, 0}}, (Vec){0}, 5, 5, 5) && is_colour(&lights, (Vec){{40, 50, 0}}, (Vec){0}, 5, 5, 5));
    lights.items[0].turn = (Vec){{0, 0, M_PI / 2}};
    CHECK(is_colour(&lights, (Vec){{0, 80, 0}}, (Vec){0}, 200, 200, 200) && is_colour(&lights, (Vec){{80, 0, 0}}, (Vec){0}, 5, 5, 5));
}

static void volumes_add_up_and_a_dark_one_takes_away(void)
{
    Made bright = {.shape = LIGHT_BALL, .size = {{100, 100, 100}}, .colour = {{538, 200, 100}}, .flat = 1}, dark = bright;
    dark.dark = true;
    dark.colour = (Vec){{300, 50, 300}};
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(bright));
    CHECK(is_colour(&lights, (Vec){{1, 2, 3}}, (Vec){0}, 255, 200, 100));
    PUSH(&lights, volume_of(dark));
    Vec found = lights_colour(&lights, (Vec){{1, 2, 3}}, (Vec){0});
    /* The sum is cut after the last volume and not before. */
    CHECK(fabs(found.v[0] - 238) <= 1 && fabs(found.v[1] - 150) <= 1 && found.v[2] == 5);
}

static bool near_vec(Vec found, double x, double y, double z) { return vec_apart(found, (Vec){{x, y, z}}) < 1.8; }

static void an_instance_takes_one_light_for_all_its_corners(void)
{
    Made ball = {.shape = LIGHT_BALL, .size = {{100, 100, 100}}, .colour = {{200, 100, 50}}, .edge = 0.01, .flat = 1};
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(ball));
    WholeLight light = lights_whole(&lights, (Vec){{50, 0, 0}});
    /* Half of the flat share comes from all sides, and the rest from the middle of the ball. */
    CHECK(near_vec(light.ambient, 100, 50, 25) && near_vec(light.diffuse, 100, 50, 25) && vec_apart(light.towards, (Vec){{-1, 0, 0}}) < 1e-9);
    lights.items[0].flat = 0;
    light = lights_whole(&lights, (Vec){{50, 0, 0}});
    CHECK(near_vec(light.ambient, 5, 5, 5) && near_vec(light.diffuse, 200, 100, 50));
    /* Two that shine against each other leave no way, and half of each goes behind. */
    PUSH(&lights, lights.items[0]);
    lights.items[1].at.v[0] = 100;
    light = lights_whole(&lights, (Vec){{50, 0, 0}});
    CHECK(near_vec(light.ambient, 100, 50, 25) && near_vec(light.diffuse, 200, 100, 50) && vec_length(light.towards) == 0);
    /* What a dark one takes below nothing it takes from the light with a way too. */
    lights.items[1] = lights.items[0];
    lights.items[1].dark = true;
    lights.items[1].flat = 1;
    light = lights_whole(&lights, (Vec){{50, 0, 0}});
    CHECK(near_vec(light.ambient, 5, 5, 5) && near_vec(light.diffuse, 5, 5, 5));
    light = lights_whole(&lights, (Vec){{500, 0, 0}});
    CHECK(near_vec(light.ambient, 5, 5, 5) && near_vec(light.diffuse, 5, 5, 5));
}

static void a_grid_cell_over(Archive *level, double low_x, double high_x, LightVolumes lights)
{
    LightVolumes *own = mem(1, sizeof *own);
    *own = lights;
    PUSH(&level->cells, (Cell){low_x, -1000, high_x, 1000, own});
}

static void an_instance_takes_the_first_ten_volumes_of_its_cell(void)
{
    Made far = BALL, near = {.shape = LIGHT_BALL, .size = {{100, 100, 100}}, .colour = {{1, 1, 1}}, .edge = 0.5};
    LightVolumes first = {0}, second = {0};
    PUSH(&first, volume_of(far)); /* its box does not hold the place */
    for (int i = 0; i < 11; i++) {
        near.colour.v[0] = i + 1;
        PUSH(&first, volume_of(near));
    }
    PUSH(&second, volume_of(near));
    Archive level = {0};
    a_grid_cell_over(&level, -100, 10, first);
    a_grid_cell_over(&level, 10, 200, second);
    LightVolumes found = lights_at(&level, (Vec){{10, 0, 0}}); /* on the edge of both, so the first cell of the grid */
    CHECK(found.count == 10 && fabs(found.items[0].colour.v[0] - 1) < 1e-3 && fabs(found.items[9].colour.v[0] - 10) < 1e-3);
    CHECK(lights_at(&level, (Vec){{11, 0, 0}}).count == 1);
    CHECK(!lights_at(&level, (Vec){{500, 0, 0}}).count);
    /* A box holds its low side and not its high one. */
    CHECK(lights_at(&level, (Vec){{-100, 0, 0}}).count == 10 && !lights_at(&level, (Vec){{100, 0, 0}}).count);
}

static void a_box_around_a_volume_turns_with_it(void)
{
    Made made = {.shape = LIGHT_CONE, .size = {{100, 10, 10}}, .turn = {{0, 0, M_PI / 2}}, .colour = {{1, 1, 1}}};
    LightVolumes lights = {0};
    PUSH(&lights, volume_of(made));
    CHECK(lights_within(&lights, (double[]){-1, 50, -1, 1, 60, 1}).count == 1);
    CHECK(!lights_within(&lights, (double[]){50, -1, -1, 60, 1, 1}).count);
    lights.items[0].shape = LIGHT_BOX; /* the angles of a box turn its light alone */
    CHECK(lights_within(&lights, (double[]){50, -1, -1, 60, 1, 1}).count == 1);
    while (lights.count < 70) {
        PUSH(&lights, lights.items[0]);
    }
    CHECK(lights_within(&lights, (double[]){-1, -1, -1, 1, 1, 1}).count == 64);
}

static void an_instance_is_lit_where_its_actor_says(void)
{
    uint8_t *record = mem(120, 1);
    record[3] = ACTOR_PLATFORM;
    CHECK(actor_middle((Bytes){record, 120}) == 0);
    record[3] = ACTOR_DOOR;
    CHECK(actor_middle((Bytes){record, 120}) == 51.2);
    record[3] = ACTOR_PROP;
    record[0x1C] = 0x42; /* 32 as a float */
    CHECK(actor_middle((Bytes){record, 120}) == 16);
}

/* A level whose rig has the ambient light 51 and a white light from above, with one ball at a corner of the made object. */
static Archive made_level(void)
{
    static const uint8_t light[24] = {[10] = 255, 255, 255, 51, 51, 51, [18] = 127};
    Made ball = {.shape = LIGHT_BALL, .size = {{100, 100, 100}}, .colour = {{200, 100, 50}}, .flat = 1, .edge = 0.01};
    Archive level = {.name = "made", .light = {light, sizeof light}};
    PUSH(&level.lights, volume_of(ball));
    a_grid_cell_over(&level, -1000, 1000, level.lights);
    return level;
}

/* Paints a made object, whose corners are its vertices. */
static void paint_made(PlacedObject *placed, const Archive *level, const Thing *thing)
{
    Batch *batch = &placed->batches.items[0];
    Batch lit = {.corners = mem(batch->corner_count, sizeof(Corner))};
    for (size_t i = 0; i < batch->corner_count; i++) {
        if (!(batch->corners[i].flags & VERTEX_KEEPS_COLOUR)) {
            lit.corners[lit.corner_count++] = batch->corners[i];
        }
    }
    lights_paint(placed, level, thing, &lit, TUROK2_METRES);
}

/* A triangle of 10 units on the ground, z up as an object is, some units along x. */
static PlacedObject made_placed(double x)
{
    static const Vec places[] = {{{0, 0, 0}}, {{0, 10, 0}}, {{10, 0, 0}}};
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .colour = {255, 255, 255, 255}, .corners = mem(3, sizeof(Corner)), .corner_count = 3};
    for (size_t i = 0; i < 3; i++) {
        batch.corners[i] = (Corner){.position = places[i], .normal = {{0, 0, 127}}, .vertex = i};
    }
    PUSH(&batch.faces, (Face){{0, 1, 2}});
    PlacedObject out = {.object = 7, .matrix = level_placement((Vec){{x, 0, 0}}, (Vec){{1, 1, 1}}, NO_TURN, TUROK2_METRES)};
    PUSH(&out.batches, batch);
    return out;
}

static void the_paint_shows_the_light_of_the_volumes_under_the_rig(void)
{
    Archive level = made_level();
    PlacedObject lit = made_placed(1);
    paint_made(&lit, &level, &(Thing){0});
    const Vec *paint = lit.batches.items[0].paint;
    /* The rig gives a floor all it has, which is cut to 1. */
    CHECK(fabs(paint[0].v[0] * 255 - 200) <= 1 && fabs(paint[0].v[1] * 255 - 100) <= 1 && fabs(paint[0].v[2] * 255 - 50) <= 1);
    PlacedObject wall = made_placed(1);
    wall.batches.items[0].corners[0].normal = (Vec){{127, 0, 0}};
    paint_made(&wall, &level, &(Thing){0});
    /* A wall has the ambient light alone, a fifth, so its paint is five times as strong. */
    CHECK(fabs(wall.batches.items[0].paint[0].v[0] * 51 - 200) <= 1 && wall.batches.items[0].paint[0].v[0] > 1);
    PlacedObject away = made_placed(1);
    paint_made(&away, &level, &(Thing){.lights = &(LightVolumes){0}}); /* a cell without a volume */
    CHECK(fabs(away.batches.items[0].paint[0].v[0] * 255 - 5) < 0.01);
    PlacedObject platform = made_placed(1);
    level.lights.items[0].flat = 0;
    paint_made(&platform, &level, &(Thing){.at = {{0, 0, 0}}, .whole = true, .middle = 50});
    /* The light comes from below its middle, so its floor gets the least there is. All corners are alike. */
    CHECK(fabs(platform.batches.items[0].paint[0].v[0] * 255 - 5) < 0.01 && !memcmp(&platform.batches.items[0].paint[0], &platform.batches.items[0].paint[2], sizeof(Vec)));
    paint_made(&platform, &level, &(Thing){.at = {{0, 0, 0}}, .whole = true, .middle = -50});
    CHECK(fabs(platform.batches.items[0].paint[0].v[0] * 255 - 205) <= 1);
}

static void a_level_without_a_volume_is_lit_by_the_sun(void)
{
    Archive level = made_level();
    level.lights.count = 0;
    level.cells.count = 0;
    PlacedObject floor = made_placed(1), wall = made_placed(1), platform = made_placed(1);
    paint_made(&floor, &level, &(Thing){0});
    CHECK(fabs(floor.batches.items[0].paint[0].v[0] * 255 - 255) < 0.01);
    wall.batches.items[0].corners[0].normal = (Vec){{127, 0, 0}};
    memcpy(wall.batches.items[0].corners[0].added, (int[]){10, 0, 0}, sizeof(int[3]));
    paint_made(&wall, &level, &(Thing){0});
    /* A side that looks away from the sun is grey, with its own color on top. The rig gives it a fifth. */
    CHECK(fabs(wall.batches.items[0].paint[0].v[0] * 51 - 66) <= 1 && fabs(wall.batches.items[0].paint[0].v[1] * 51 - 56) <= 1);
    paint_made(&platform, &level, &(Thing){.whole = true});
    double facing = 30 / sqrt(42.0 * 42 + 30 * 30 + 36 * 36);
    CHECK(fabs(platform.batches.items[0].paint[0].v[0] * 255 - (56 + 255 * facing)) <= 1);
}

static void a_flicker_holds_every_corner_of_its_object(void)
{
    Archive level = made_level();
    level.lights.items[0].flickers = true;
    level.lights.items[0].colour = (Vec){{400, 10, 100}};
    PlacedObject lit = made_placed(1);
    Corner *kept = &lit.batches.items[0].corners[2];
    kept->flags = VERTEX_KEEPS_COLOUR;
    memcpy(kept->stored, (uint8_t[]){0, 250, 100}, sizeof kept->stored);
    paint_made(&lit, &level, &(Thing){0});
    const Vec *paint = lit.batches.items[0].paint;
    CHECK(fabs(paint[0].v[0] * 255 - 225) < 0.01 && fabs(paint[0].v[1] * 255 - 30) < 0.01);
    CHECK(fabs(paint[2].v[0] * 255 - 30) < 0.01 && fabs(paint[2].v[1] * 255 - 225) < 0.01);
}

static void a_vertex_that_keeps_its_colour_takes_no_light(void)
{
    Archive level = made_level();
    PlacedObject lit = made_placed(1);
    Corner *corner = &lit.batches.items[0].corners[0];
    corner->flags = VERTEX_KEEPS_COLOUR;
    memcpy(corner->stored, (uint8_t[]){10, 200, 255}, sizeof corner->stored);
    paint_made(&lit, &level, &(Thing){0});
    const Vec *paint = lit.batches.items[0].paint;
    CHECK(fabs(paint[0].v[0] * 255 - 10) < 0.01 && fabs(paint[0].v[1] * 255 - 200) < 0.01 && fabs(paint[0].v[2] * 255 - 255) < 0.01);
    /* The light of the second vertex that takes it lands on the second vertex, and none is left for the third. */
    CHECK(fabs(paint[1].v[0] * 255 - 200) <= 1 && fabs(paint[2].v[0] * 255 - 5) < 0.01);
}

static void placements_of_one_object_share_all_but_their_paint(void)
{
    Archive level = made_level();
    LevelPictures pictures = {0};
    PlacedObjects placed = {0};
    static const double along[] = {1, 500};
    for (size_t i = 0; i < COUNT(along); i++) {
        PUSH(&placed, made_placed(along[i]));
        paint_made(&placed.items[i], &level, &(Thing){0});
    }
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *row = JSON_NEW({"overlay", json_text("made")});
    pack_add_from(&pack, "levels/demo/walk/level.glb", level_glb(&placed, &pictures), row);
    Bytes blob;
    const Json *document = glb_parts(pack_bytes(&pack, "levels/demo/walk/level.glb"), &blob), *meshes = json_get(document, "meshes");
    CHECK(meshes->count == 2 && json_get(document, "materials")->count == 1);
    const Json *one = json_get(json_get(meshes->items[0], "primitives")->items[0], "attributes");
    const Json *two = json_get(json_get(meshes->items[1], "primitives")->items[0], "attributes");
    CHECK(json_get_int(one, "POSITION") == json_get_int(two, "POSITION") && json_get_int(one, "COLOR_0") != json_get_int(two, "COLOR_0"));
    Scene scene = scene_read(&pack, "levels/demo/walk/level.glb");
    CHECK(scene.faces.count == 2);
    CHECK(fabs(scene.faces.items[0].paint[0].v[0] * 255 - 200) <= 1 && fabs(scene.faces.items[1].paint[0].v[0] * 255 - 5) < 0.01);
    /* Without paint they share the mesh too. */
    for (size_t i = 0; i < placed.count; i++) {
        placed.items[i].batches.items[0].paint = nullptr;
    }
    document = glb_parts(level_glb(&placed, &pictures), &blob);
    meshes = json_get(document, "meshes");
    CHECK(meshes->count == 1 && !json_find(json_get(json_get(meshes->items[0], "primitives")->items[0], "attributes"), "COLOR_0"));
}

TestList turok2_lights_tests(void)
{
    static const Test tests[] = {
        {"the_fourth_table_of_a_cell_holds_its_light", the_fourth_table_of_a_cell_holds_its_light},
        {"a_volume_of_two_cells_counts_once_and_a_cell_lights_its_own_scenery", a_volume_of_two_cells_counts_once_and_a_cell_lights_its_own_scenery},
        {"a_volume_of_an_unknown_kind_is_refused", a_volume_of_an_unknown_kind_is_refused},
        {"a_flickering_volume_has_the_colour_that_it_rests_on", a_flickering_volume_has_the_colour_that_it_rests_on},
        {"a_volume_with_a_side_of_no_length_lights_nothing", a_volume_with_a_side_of_no_length_lights_nothing},
        {"a_vertex_that_keeps_its_colour_takes_no_light", a_vertex_that_keeps_its_colour_takes_no_light},
        {"a_ball_with_a_side_below_zero_lights_as_one_above", a_ball_with_a_side_below_zero_lights_as_one_above},
        {"an_object_adds_its_own_colour_to_the_light", an_object_adds_its_own_colour_to_the_light},
        {"a_ball_falls_off_with_the_root_of_the_way", a_ball_falls_off_with_the_root_of_the_way},
        {"a_box_shines_one_way_and_turns_with_its_row", a_box_shines_one_way_and_turns_with_its_row},
        {"a_cone_shines_along_its_axis", a_cone_shines_along_its_axis},
        {"volumes_add_up_and_a_dark_one_takes_away", volumes_add_up_and_a_dark_one_takes_away},
        {"an_instance_takes_one_light_for_all_its_corners", an_instance_takes_one_light_for_all_its_corners},
        {"an_instance_is_lit_where_its_actor_says", an_instance_is_lit_where_its_actor_says},
        {"an_instance_takes_the_first_ten_volumes_of_its_cell", an_instance_takes_the_first_ten_volumes_of_its_cell},
        {"a_box_around_a_volume_turns_with_it", a_box_around_a_volume_turns_with_it},
        {"a_level_without_a_volume_is_lit_by_the_sun", a_level_without_a_volume_is_lit_by_the_sun},
        {"a_flicker_holds_every_corner_of_its_object", a_flicker_holds_every_corner_of_its_object},
        {"the_paint_shows_the_light_of_the_volumes_under_the_rig", the_paint_shows_the_light_of_the_volumes_under_the_rig},
        {"placements_of_one_object_share_all_but_their_paint", placements_of_one_object_share_all_but_their_paint},
    };
    return (TestList){tests, COUNT(tests)};
}
