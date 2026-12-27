/* The light image of a level: each flat wall has a rectangle of texels in it, its chart. It names no game. */
#ifndef CORE_LIGHT_CHART_H
#define CORE_LIGHT_CHART_H

#include "core/light_scene.h"

enum {
    LIGHT_WIDTH = 1024, /* texels of a row of the image */
    COARSE = 4,         /* texels between two places at which the light of other surfaces is gathered */
};

typedef struct {
    double u, v;
} Point;

/* Triangles of one piece that lie in one plane and share edges, with their place in the image. */
typedef struct {
    Ints members;
    Vec axes[2], normal;
    double low[2], scale[2]; /* scale is in texels for each metre along each axis */
    int size[2], corner[2];
    Point (*planes)[3]; /* the corners of each member along the axes */
} Chart;

typedef struct {
    const SceneFaces *faces;
    Chart *items;
    size_t count, height;
    size_t *of;        /* the chart of each face */
    Point (*where)[3]; /* the corners of each face in texels of its chart */
} Charts;

[[nodiscard]] Charts charts_make(const SceneFaces *faces, double density);
/* The member of a chart under a texel, or the nearest one, and the weights of its corners there. */
[[nodiscard]] int chart_member(const Chart *chart, double x, double y, double weights[static 3]);
/* The place a little before the surface under a texel, and the normal there. A texel outside of the triangles takes their nearest place. */
[[nodiscard]] Vec chart_surface(const Charts *charts, const Chart *chart, double x, double y, Vec *normal);
/* The place of a texel in the plane of its chart, inside of a triangle or not. */
[[nodiscard]] Vec chart_plane(const Charts *charts, const Chart *chart, int x, int y);
/* The number of a texel in the image. */
[[nodiscard]] static inline size_t chart_texel(const Chart *chart, int x, int y)
{
    return (size_t)(chart->corner[1] + y) * LIGHT_WIDTH + (size_t)(chart->corner[0] + x);
}
/* The texel under a place of a triangle. */
[[nodiscard]] size_t charts_texel(const Charts *charts, size_t face, double u, double v);
/* The texels of a chart. */
[[nodiscard]] static inline size_t chart_size(const Chart *chart) { return (size_t)chart->size[0] * (size_t)chart->size[1]; }

/* The coarse places of a row of texels. A small row has one in its middle. */
[[nodiscard]] Ints coarse_places(int size);
/* Adds the values at the coarse places of a chart to the image, blended over its texels. */
void chart_spread(const Chart *chart, const Vec *values, double *image);
/* The image coordinates of each corner of each face, two for each. */
[[nodiscard]] Point *charts_corners(const Charts *charts);

/* A number from 0 to 1 of a sequence that fills that span evenly. */
[[nodiscard]] double halton(unsigned index, unsigned base);
/* Directions around +z, more of them where the cosine is large, so every ray counts the same. */
[[nodiscard]] Vec *hemisphere(size_t count);
/* Two axes across a normal, turned by one of 16 steps, so that neighbours do not use the same rays. */
void turned_axes(Vec normal, unsigned turn, Vec out[static 2]);
/* A direction given along two axes and the way that they stand across. */
[[nodiscard]] static inline Vec along_axes(const Vec axes[static 2], Vec out, double a, double b, double c)
{
    return (Vec){{a * axes[0].v[0] + b * axes[1].v[0] + c * out.v[0], a * axes[0].v[1] + b * axes[1].v[1] + c * out.v[1],
                  a * axes[0].v[2] + b * axes[1].v[2] + c * out.v[2]}};
}

#endif
