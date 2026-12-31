#include "core/level_view.h"

#include <math.h>

#include "core/files.h"
#include "core/number.h"

/* The picture is drawn FINE times as large and then shrunk, which smooths its edges. A scout is a small drawing without colour that
 * judges one place to look from. */
enum { FINE = 2, SCOUT_WIDTH = 96, SCOUT_HEIGHT = 54, SPOTS = 24, HEADINGS = 8, CORNERS = 4 };
static const double EYE = 1.6;      /* metres over the floor */
static const double NEAR = 0.1;     /* metres, nothing nearer is drawn */
static const double REACH = 24;     /* metres, a place farther off counts as this far */
static const double FLOOR = 0.7;    /* the least share of a normal that points up in a floor */
static const double DOWN = -0.12;   /* the view looks a little down */
static const uint8_t EMPTY[3] = {24, 24, 28};

/* One face of the level, in metres. paint multiplies its colour. */
typedef struct {
    Vec corner[3];
    double uv[3][2]; /* shares of the picture */
    Vec paint[3];
    const Batch *batch;
    const uint8_t *texels; /* or NULL, then the colour of the batch shows */
    size_t width, height;
    bool cutout;
} Wall;

typedef struct {
    Wall *items;
    size_t count, room;
} Walls;

/* A corner in the space of the eye: x right, y up, z ahead. */
typedef struct {
    double at[3], uv[2], paint[3];
} Seen;

typedef struct {
    Vec eye, right, up, ahead;
} View;

typedef struct {
    size_t width, height;
    double *nearness; /* 1 over the distance ahead, 0 where nothing shows */
    uint8_t *rgb;     /* or NULL for a scout */
} Canvas;

static Vec unit(Vec v)
{
    double length = sqrt(vec_dot(v, v));
    return length > 0 ? vec_scaled(v, 1 / length) : v;
}

/* A face without paint of its own gets the light of one high sun, so that its walls stand apart. */
static double shade_of(const Vec corner[static 3])
{
    const Vec sun = unit((Vec){{0.4, 0.8, 0.45}});
    return 0.45 + 0.55 * fabs(vec_dot(unit(triangle_normal(corner)), sun));
}

static Walls walls_of(const PlacedObjects *placed, const LevelPictures *pictures)
{
    Walls out = {0};
    for (size_t i = 0; i < placed->count; i++) {
        const PlacedObject *item = &placed->items[i];
        for (size_t b = 0; b < item->batches.count; b++) {
            const Batch *batch = &item->batches.items[b];
            const LevelPicture *picture = level_picture(pictures, batch);
            Wall wall = {.batch = batch};
            if (picture) {
                size_t frame = item->variation == RUNS_THROUGH ? 0 : (size_t)item->variation % picture->count;
                wall.texels = picture->frames[frame];
                wall.width = picture->width;
                wall.height = picture->height;
                wall.cutout = picture->cutout;
            }
            for (size_t f = 0; f < batch->faces.count; f++) {
                for (int k = 0; k < 3; k++) {
                    int c = batch->faces.items[f].corner[k];
                    wall.corner[k] = matrix_apply(&item->matrix, batch->corners[c].position);
                    wall.uv[k][0] = picture ? batch->corners[c].uv[0] / (double)picture->width : 0;
                    wall.uv[k][1] = picture ? batch->corners[c].uv[1] / (double)picture->height : 0;
                    wall.paint[k] = batch->paint ? batch->paint[c] : (Vec){{1, 1, 1}};
                }
                if (!batch->paint) {
                    double shade = shade_of(wall.corner);
                    for (int k = 0; k < 3; k++) {
                        wall.paint[k] = (Vec){{shade, shade, shade}};
                    }
                }
                PUSH(&out, wall);
            }
        }
    }
    return out;
}

/* Cuts a face at the near plane. Answers the corners of what is left, three or four, or none. */
static size_t clipped(const Seen in[static 3], Seen out[static CORNERS])
{
    size_t count = 0;
    for (int i = 0; i < 3; i++) {
        const Seen *a = &in[i], *b = &in[(i + 1) % 3];
        bool kept = a->at[2] >= NEAR, next = b->at[2] >= NEAR;
        if (kept) {
            out[count++] = *a;
        }
        if (kept != next) {
            double share = (NEAR - a->at[2]) / (b->at[2] - a->at[2]);
            Seen *cut = &out[count++];
            for (int k = 0; k < 3; k++) {
                cut->at[k] = a->at[k] + share * (b->at[k] - a->at[k]);
                cut->paint[k] = a->paint[k] + share * (b->paint[k] - a->paint[k]);
            }
            for (int k = 0; k < 2; k++) {
                cut->uv[k] = a->uv[k] + share * (b->uv[k] - a->uv[k]);
            }
        }
    }
    return count;
}

/* The texel at a place of a wall, or its plain colour. */
static const uint8_t *texel_at(const Wall *wall, double u, double v)
{
    if (!wall->texels) {
        return wall->batch->colour;
    }
    u = wall->batch->mirror ? 1 - fabs(modulo(u, 2) - 1) : modulo(u, 1);
    v = modulo(v, 1);
    size_t column = (size_t)(u * (double)wall->width), row = (size_t)(v * (double)wall->height);
    column = column < wall->width ? column : wall->width - 1;
    row = row < wall->height ? row : wall->height - 1;
    return wall->texels + 4 * (row * wall->width + column);
}

/* A pixel position held to the canvas. */
static size_t held(double value, size_t most) { return value <= 0 ? 0 : value >= (double)most ? most : (size_t)value; }

static void draw(Canvas *canvas, const Wall *wall, const Seen *a, const Seen *b, const Seen *c)
{
    const Seen *corner[3] = {a, b, c};
    double x[3], y[3], near[3];
    double focal = (double)canvas->width / 2; /* a quarter turn from side to side */
    for (int i = 0; i < 3; i++) {
        near[i] = 1 / corner[i]->at[2];
        x[i] = (double)canvas->width / 2 + focal * corner[i]->at[0] * near[i];
        y[i] = (double)canvas->height / 2 - focal * corner[i]->at[1] * near[i];
    }
    double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabs(area) < 1e-9) {
        return;
    }
    size_t left = held(fmin(fmin(x[0], x[1]), x[2]), canvas->width), top = held(fmin(fmin(y[0], y[1]), y[2]), canvas->height);
    size_t right = held(fmax(fmax(x[0], x[1]), x[2]) + 1, canvas->width);
    size_t bottom = held(fmax(fmax(y[0], y[1]), y[2]) + 1, canvas->height);
    for (size_t row = top; row < bottom; row++) {
        for (size_t column = left; column < right; column++) {
            double px = (double)column + 0.5, py = (double)row + 0.5;
            double s = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area;
            double t = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area;
            double weights[3] = {1 - s - t, s, t};
            if (weights[0] < -1e-9 || s < -1e-9 || t < -1e-9) {
                continue;
            }
            size_t pixel = row * canvas->width + column;
            double nearness = weights[0] * near[0] + weights[1] * near[1] + weights[2] * near[2];
            if (nearness <= canvas->nearness[pixel]) {
                continue;
            }
            double uv[2] = {0}, paint[3] = {0};
            for (int i = 0; i < 3; i++) {
                double share = weights[i] * near[i] / nearness; /* straight on the face, not on the screen */
                uv[0] += share * corner[i]->uv[0];
                uv[1] += share * corner[i]->uv[1];
                for (int k = 0; k < 3; k++) {
                    paint[k] += share * corner[i]->paint[k];
                }
            }
            const uint8_t *texel = texel_at(wall, uv[0], uv[1]);
            if (wall->cutout && texel[3] < 128) {
                continue;
            }
            canvas->nearness[pixel] = nearness;
            for (int k = 0; canvas->rgb && k < 3; k++) {
                canvas->rgb[3 * pixel + (size_t)k] = (uint8_t)fmin(fmax(texel[k] * paint[k], 0), 255);
            }
        }
    }
}

static void render(Canvas *canvas, const Walls *walls, const View *view)
{
    for (size_t i = 0; i < canvas->width * canvas->height; i++) {
        canvas->nearness[i] = 0;
        for (int k = 0; canvas->rgb && k < 3; k++) {
            canvas->rgb[3 * i + (size_t)k] = EMPTY[k];
        }
    }
    for (size_t i = 0; i < walls->count; i++) {
        const Wall *wall = &walls->items[i];
        /* A face shows from the side that sees its corners turn counter clockwise, unless it shows from both. */
        if (!wall->batch->double_sided && vec_dot(triangle_normal(wall->corner), vec_minus(view->eye, wall->corner[0])) <= 0) {
            continue;
        }
        Seen in[3], out[CORNERS];
        for (int k = 0; k < 3; k++) {
            Vec from = vec_minus(wall->corner[k], view->eye);
            in[k] = (Seen){{vec_dot(from, view->right), vec_dot(from, view->up), vec_dot(from, view->ahead)},
                           {wall->uv[k][0], wall->uv[k][1]},
                           {wall->paint[k].v[0], wall->paint[k].v[1], wall->paint[k].v[2]}};
        }
        size_t count = clipped(in, out);
        for (size_t k = 2; k < count; k++) {
            draw(canvas, wall, &out[0], &out[k - 1], &out[k]);
        }
    }
}

static View view_of(Vec spot, int heading)
{
    static const double AROUND[HEADINGS][2] = {{0, 1}, {0.7071, 0.7071}, {1, 0}, {0.7071, -0.7071},
                                               {0, -1}, {-0.7071, -0.7071}, {-1, 0}, {-0.7071, 0.7071}};
    View out = {.eye = vec_add(spot, (Vec){{0, EYE, 0}})};
    out.ahead = unit((Vec){{AROUND[heading][0], DOWN, AROUND[heading][1]}});
    out.right = unit(vec_cross(out.ahead, (Vec){{0, 1, 0}}));
    out.up = vec_cross(out.right, out.ahead);
    return out;
}

/* The area of a floor, or 0 for a face that is none. */
static double floor_area(const Triangle *face)
{
    Vec normal = triangle_normal(face->corner);
    double length = sqrt(vec_dot(normal, normal));
    return length > 0 && normal.v[1] >= FLOOR * length ? length / 2 : 0;
}

/* Spots that are spread over the floors by their area. */
static size_t spots_of(const Triangles *solid, Vec out[static SPOTS])
{
    double total = 0, passed = 0;
    for (size_t i = 0; i < solid->count; i++) {
        total += floor_area(&solid->items[i]);
    }
    NEED(total > 0, "the level has no floor to look from");
    size_t count = 0;
    for (size_t i = 0; i < solid->count && count < SPOTS; i++) {
        const Triangle *face = &solid->items[i];
        passed += floor_area(face);
        if (passed > ((double)count + 0.5) * total / SPOTS) {
            out[count++] = vec_scaled(vec_add(vec_add(face->corner[0], face->corner[1]), face->corner[2]), 1.0 / 3);
            while (count < SPOTS && passed > ((double)count + 0.5) * total / SPOTS) {
                out[count] = out[count - 1];
                count++;
            }
        }
    }
    return count;
}

static View best_view(const Walls *walls, const Triangles *solid)
{
    Vec spots[SPOTS];
    size_t count = spots_of(solid, spots);
    Canvas scout = {SCOUT_WIDTH, SCOUT_HEIGHT, mem(SCOUT_WIDTH * SCOUT_HEIGHT, sizeof(double)), nullptr};
    View best = {0};
    double most = 0;
    for (size_t i = 0; i < count; i++) {
        if (i && !memcmp(&spots[i], &spots[i - 1], sizeof *spots)) {
            continue; /* a wide floor holds several spots */
        }
        for (int heading = 0; heading < HEADINGS; heading++) {
            View view = view_of(spots[i], heading);
            render(&scout, walls, &view);
            double seen = 0;
            for (size_t p = 0; p < SCOUT_WIDTH * SCOUT_HEIGHT; p++) {
                seen += scout.nearness[p] > 0 ? fmin(1 / scout.nearness[p], REACH) : 0;
            }
            if (seen > most) {
                most = seen;
                best = view;
            }
        }
    }
    NEED(most > 0, "the level shows nothing from its floors");
    return best;
}

const char *level_view_path(const char *pack, const char *arena) { return text("images/%s/levels/%s.png", pack, arena); }

Bytes level_view(const PlacedObjects *placed, const LevelPictures *pictures, const Triangles *solid)
{
    MemMark mark = mem_mark();
    Walls walls = walls_of(placed, pictures);
    View view = best_view(&walls, solid);
    size_t wide = VIEW_WIDTH * FINE, high = VIEW_HEIGHT * FINE;
    Canvas canvas = {wide, high, mem(wide * high, sizeof(double)), mem(wide * high, 3)};
    render(&canvas, &walls, &view);
    uint8_t *out = mem(VIEW_WIDTH * VIEW_HEIGHT, 4);
    for (size_t i = 0; i < VIEW_WIDTH * VIEW_HEIGHT; i++) {
        size_t column = i % VIEW_WIDTH * FINE, row = i / VIEW_WIDTH * FINE;
        for (size_t k = 0; k < 3; k++) {
            unsigned sum = 0;
            for (size_t f = 0; f < FINE * FINE; f++) {
                sum += canvas.rgb[3 * ((row + f / FINE) * wide + column + f % FINE) + k];
            }
            out[4 * i + k] = (uint8_t)(sum / (FINE * FINE));
        }
        out[4 * i + 3] = 255;
    }
    return mem_free_but(mark, png_write(VIEW_WIDTH, VIEW_HEIGHT, out));
}
