#include "core/navmesh.h"

#include <math.h>

#include "core/number.h"
#include "core/sha256.h"

enum { HEADER = 136, TILE_HEAD = 100, POLY = 32, LINK = 36, DETOUR_VERSION = 7, CORNERS = 6 };
static const uint32_t DETOUR_MAGIC = 0x444E4156; /* DNAV */
/* The snap reach in metres. SIDE leads out of a corner of two walls, and UP covers voxel rounding and warps that sit low. */
static const double SIDE = 1.7, DOWN = 2, UP = 0.5;

static Vec point_at(Bytes data, size_t at) { return (Vec){{le_float(data, at), le_float(data, at + 4), le_float(data, at + 8)}}; }
static size_t padded(size_t size) { return (size + 3) & ~(size_t)3; }

NavMesh nav_read_tile(Bytes tile)
{
    NEED(tile.size >= TILE_HEAD && le32(tile, 0) == DETOUR_MAGIC && le32(tile, 4) == DETOUR_VERSION,
         "the tile is no Detour tile of version %d", DETOUR_VERSION);
    size_t polys = le32(tile, 24), verts = le32(tile, 28), links = le32(tile, 32), details = le32(tile, 36);
    size_t detail_verts = le32(tile, 40), detail_tris = le32(tile, 44), nodes = le32(tile, 48), jumps = le32(tile, 52);
    size_t base = le32(tile, 56), points = TILE_HEAD, rows = points + 12 * verts;
    NEED(base <= polys && rows + POLY * polys <= tile.size, "the tile is cut short");
    NavMesh out = {.polys = mem(base, sizeof *out.polys), .poly_count = base, .links = mem(jumps, sizeof *out.links),
                   .link_count = jumps};
    for (size_t i = 0; i < base; i++) {
        size_t row = rows + POLY * i;
        NavPoly *poly = &out.polys[i];
        poly->count = u8(tile, row + 30);
        poly->area = (int)(u8(tile, row + 31) & 0x3F);
        NEED(poly->count >= 3 && poly->count <= CORNERS, "a polygon of the tile has %zu corners", poly->count);
        for (size_t k = 0; k < poly->count; k++) {
            unsigned vertex = le16(tile, row + 4 + 2 * k), other = le16(tile, row + 16 + 2 * k);
            NEED(vertex < verts, "a polygon of the tile names no vertex");
            poly->verts[k] = point_at(tile, points + 12 * vertex);
            poly->neighbours[k] = other > 0 && other <= base ? (int)other - 1 : -1;
        }
    }
    size_t at = rows + padded(POLY * polys) + padded(12 * links) + padded(12 * details) + padded(12 * detail_verts) +
                padded(4 * detail_tris) + padded(16 * nodes);
    for (size_t i = 0; i < jumps; i++) {
        size_t row = at + LINK * i, poly = le16(tile, row + 28);
        NEED(poly >= base && poly < polys, "an off mesh link of the tile names no polygon");
        int kind = (int)(u8(tile, rows + POLY * poly + 31) & 0x3F);
        NEED(kind == NAV_JUMP || kind == NAV_DROP || kind == NAV_SHORE || kind == NAV_DIVE,
             "an off mesh link of the tile has the kind %d, and no arena has such a link", kind);
        out.links[i] = (NavLink){point_at(tile, row), point_at(tile, row + 12), kind, u8(tile, row + 30) & 1};
    }
    return out;
}

NavMesh nav_read(Bytes data, Bytes collision)
{
    NEED(data.size >= HEADER + 4 && !memcmp(data.data, "MTNV", 4) && le32(data, 4) == 1 && le32(data, 8) == HEADER,
         "navmesh.bin: no MTNV header of version 1");
    NEED(!strcmp(hex_text(data.data + 12), sha256_text(collision)), "navmesh.bin was made for another collision.bin");
    NEED(le32(data, HEADER - 4) == 1 && data.size == HEADER + 4 + (size_t)le32(data, HEADER),
         "navmesh.bin does not hold exactly one whole tile");
    return nav_read_tile(cut(data, HEADER + 4, data.size));
}

/* Whether one place comes before another by x, then y, then z. */
static bool before(Vec a, Vec b)
{
    for (int k = 0; k < 3; k++) {
        if (a.v[k] != b.v[k]) {
            return a.v[k] < b.v[k];
        }
    }
    return false;
}

double nav_nearest(const NavPoly *poly, Vec point, Vec *at)
{
    double x = point.v[0], z = point.v[2];
    const double *a = poly->verts[0].v;
    for (size_t i = 1; i + 1 < poly->count; i++) {
        const double *b = poly->verts[i].v, *c = poly->verts[i + 1].v;
        double size = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
        if (fabs(size) > 1e-9) {
            double u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / size;
            double v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / size;
            if (fmin(fmin(u, v), 1 - u - v) >= -1e-6) {
                *at = (Vec){{x, u * a[1] + v * b[1] + (1 - u - v) * c[1], z}};
                return 0;
            }
        }
    }
    double best = INFINITY;
    for (size_t i = 0; i < poly->count; i++) {
        const double *p = poly->verts[i].v, *q = poly->verts[(i + 1) % poly->count].v;
        double dx = q[0] - p[0], dz = q[2] - p[2], size = dx * dx + dz * dz;
        double t = fmax(0, fmin(1, ((x - p[0]) * dx + (z - p[2]) * dz) / (size != 0 ? size : 1)));
        Vec edge = {{p[0] + t * dx, p[1] + t * (q[1] - p[1]), p[2] + t * dz}};
        double away = pow(pow(x - edge.v[0], 2) + pow(z - edge.v[2], 2), 0.5);
        if (away < best || (away == best && before(edge, *at))) {
            best = away;
            *at = edge;
        }
    }
    return best;
}

int nav_snap(const NavMesh *mesh, Vec point, int area, Vec *at)
{
    int found = -1;
    double least = 0, least_drop = 0;
    for (size_t i = 0; i < mesh->poly_count; i++) {
        Vec place;
        if (area && mesh->polys[i].area != area) {
            continue;
        }
        double away = nav_nearest(&mesh->polys[i], point, &place), drop = point.v[1] - place.v[1];
        if (away > SIDE || drop < -UP || drop > DOWN) {
            continue;
        }
        away = rounded(away, 3);
        drop = fabs(drop);
        if (found < 0 || away < least || (away == least && drop < least_drop)) {
            found = (int)i;
            least = away;
            least_drop = drop;
            *at = place;
        }
    }
    return found;
}

uint8_t *nav_steps(const NavMesh *mesh)
{
    size_t count = mesh->poly_count;
    uint8_t *out = mem(count, count);
    for (size_t i = 0; i < count; i++) {
        for (size_t k = 0; k < mesh->polys[i].count; k++) {
            int other = mesh->polys[i].neighbours[k];
            if (other >= 0) {
                out[i * count + (size_t)other] = 1;
            }
        }
    }
    for (size_t i = 0; i < mesh->link_count; i++) {
        const NavLink *link = &mesh->links[i];
        Vec at;
        int start = nav_snap(mesh, link->start, 0, &at), end = nav_snap(mesh, link->end, 0, &at);
        NEED(start >= 0 && end >= 0, "an off mesh link from %g, %g, %g ends on no polygon", link->start.v[0], link->start.v[1],
             link->start.v[2]);
        out[(size_t)start * count + (size_t)end] = 1;
        if (link->both) {
            out[(size_t)end * count + (size_t)start] = 1;
        }
    }
    return out;
}

void nav_reach(const uint8_t *steps, size_t count, uint8_t *found, bool back)
{
    Ints stack = {0};
    for (size_t i = 0; i < count; i++) {
        if (found[i]) {
            PUSH(&stack, (int)i);
        }
    }
    while (stack.count) {
        size_t at = (size_t)stack.items[--stack.count];
        for (size_t other = 0; other < count; other++) {
            if (!found[other] && steps[back ? other * count + at : at * count + other]) {
                found[other] = 1;
                PUSH(&stack, (int)other);
            }
        }
    }
}

void nav_check_swim(const NavMesh *mesh, const uint8_t *steps)
{
    uint8_t *dry = mem(mesh->poly_count, 1);
    for (size_t i = 0; i < mesh->poly_count; i++) {
        dry[i] = mesh->polys[i].area == NAV_WALK;
    }
    nav_reach(steps, mesh->poly_count, dry, true);
    for (size_t i = 0; i < mesh->poly_count; i++) {
        const double *at = mesh->polys[i].verts[0].v;
        NEED(mesh->polys[i].area != NAV_SWIM || dry[i], "a swim polygon at %g, %g, %g has no way out", at[0], at[1], at[2]);
    }
}
