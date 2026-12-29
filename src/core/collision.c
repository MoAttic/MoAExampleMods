#include "core/collision.h"

#include <math.h>

enum { HEAD = 16, POINT = 12, FACE = 12, SURFACE = 2 };

static Bytes collision_write(const Soup *soup)
{
    Buffer out = {0};
    NEED(soup->face_count, "a level has no triangle to stand on");
    put_text(&out, "MTLM");
    put_le32(&out, 1);
    put_le32(&out, (uint32_t)soup->point_count);
    put_le32(&out, (uint32_t)soup->face_count);
    for (size_t i = 0; i < 3 * soup->point_count; i++) {
        put_f32(&out, soup->points[i / 3].v[i % 3]);
    }
    for (size_t i = 0; i < 3 * soup->face_count; i++) {
        put_le32(&out, (uint32_t)soup->faces[i / 3].corner[i % 3]);
    }
    for (size_t i = 0; i < soup->face_count; i++) {
        NEED(soup->surfaces[i] >= 0 && soup->surfaces[i] <= 0xFFFF, "a triangle has the surface %d", soup->surfaces[i]);
        put_le16(&out, (unsigned)soup->surfaces[i]);
    }
    put_zeros(&out, -out.size % 4);
    return bytes_of(&out);
}

static size_t hash_of(Vec point)
{
    uint64_t out = 0xcbf29ce484222325;
    for (int k = 0; k < 3; k++) {
        double value = point.v[k] + 0.0; /* both zeros are one number */
        uint64_t word;
        memcpy(&word, &value, sizeof word);
        out = (out ^ word) * 0x100000001b3;
        out ^= out >> 29;
    }
    return (size_t)out;
}

static bool same_point(Vec a, Vec b) { return a.v[0] == b.v[0] && a.v[1] == b.v[1] && a.v[2] == b.v[2]; }

Bytes collision_write_triangles(const Triangles *triangles)
{
    size_t slots = 64, count = 0;
    while (slots < 6 * triangles->count) {
        slots *= 2;
    }
    int *table = mem(slots, sizeof *table); /* the number of a point plus one */
    Vec *points = mem(3 * triangles->count, sizeof *points);
    Face *faces = mem(triangles->count, sizeof *faces);
    int *surfaces = mem(triangles->count, sizeof *surfaces);
    for (size_t i = 0; i < 3 * triangles->count; i++) {
        Vec point = triangles->items[i / 3].corner[i % 3];
        size_t at = hash_of(point) % slots;
        while (table[at] && !same_point(points[table[at] - 1], point)) {
            at = (at + 1) % slots;
        }
        if (!table[at]) {
            points[count++] = point;
            table[at] = (int)count;
        }
        faces[i / 3].corner[i % 3] = table[at] - 1;
        surfaces[i / 3] = triangles->items[i / 3].surface;
    }
    return collision_write(&(Soup){points, count, faces, surfaces, triangles->count});
}

Soup collision_read(Bytes data)
{
    NEED(data.size >= HEAD && !memcmp(data.data, "MTLM", 4) && le32(data, 4) == 1, "this is no MTLM version 1 collision file");
    size_t points = le32(data, 8), faces = le32(data, 12);
    NEED(faces && data.size >= HEAD + POINT * points + (FACE + SURFACE) * faces, "the collision file is empty or cut short");
    Vec *corners = mem(points, sizeof *corners);
    Face *rows = mem(faces, sizeof *rows);
    int *surfaces = mem(faces, sizeof *surfaces);
    for (size_t i = 0; i < 3 * points; i++) {
        corners[i / 3].v[i % 3] = le_float(data, HEAD + 4 * i);
    }
    size_t start = HEAD + POINT * points;
    for (size_t i = 0; i < 3 * faces; i++) {
        size_t number = le32(data, start + 4 * i);
        NEED(number < points, "a triangle names no vertex");
        rows[i / 3].corner[i % 3] = (int)number;
    }
    for (size_t i = 0; i < faces; i++) {
        surfaces[i] = (int)le16(data, start + FACE * faces + SURFACE * i);
    }
    return (Soup){corners, points, rows, surfaces, faces};
}

Triangles soup_triangles(const Soup *soup)
{
    Triangles out = {0};
    for (size_t i = 0; i < soup->face_count; i++) {
        const int *corner = soup->faces[i].corner;
        PUSH(&out, (Triangle){{soup->points[corner[0]], soup->points[corner[1]], soup->points[corner[2]]}, soup->surfaces[i]});
    }
    return out;
}

Vec triangle_normal(const Vec corner[static 3])
{
    return vec_cross(vec_minus(corner[1], corner[0]), vec_minus(corner[2], corner[0]));
}

bool triangle_over(const Vec corner[static 3], double x, double z, double slack, double *height)
{
    const double *a = corner[0].v, *b = corner[1].v, *c = corner[2].v;
    double size = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
    if (fabs(size) <= 1e-9) {
        return false;
    }
    double u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / size;
    double v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / size;
    if (fmin(fmin(u, v), 1 - u - v) < -slack) {
        return false;
    }
    *height = u * a[1] + v * b[1] + (1 - u - v) * c[1];
    return true;
}
