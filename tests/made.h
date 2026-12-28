/* Levels made in code for the tests of the light. */
#ifndef TESTS_MADE_H
#define TESTS_MADE_H

#include "core/light_layers.h"

/* Four corners of a flat part, in the order in which they turn counter clockwise seen from its front. */
typedef struct {
    Vec corner[4];
    bool turned; /* the part looks to the other side */
} Part;

/* A sheet that lies at the height y0 along z0 and at y1 along z1, and looks up. */
[[nodiscard]] Part made_sheet(double x0, double x1, double z0, double z1, double y0, double y1);
/* Adds a part as a piece of its own, in the material with that number. */
void made_add(Scene *scene, Part part, int material);
/* A scene with one grey material and no part. */
[[nodiscard]] Scene made_scene(void);
/* A profile without a light. */
[[nodiscard]] LightProfile made_profile(double density, size_t rays, size_t bounces);
/* Adds a lamp of white light. */
Lamp *made_lamp(LightProfile *profile, const char *name, Vec at);

/* A made level with its tracked light file. The step of the waves is in steps on screen. */
typedef struct {
    Scene *scene;
    LightProfile *profile;
    Lit *lit;
    Layers *layers;
    double exposure;
    Bytes file;
} MadeTiles;
[[nodiscard]] MadeTiles made_tiles(double quality);

#endif
