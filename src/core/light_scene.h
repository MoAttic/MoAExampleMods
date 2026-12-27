/* The light scene of a level: its indexed triangles, its materials and the lamps that light them. It names no game.
 *
 * One scene feeds both ways to light a level. The bake reads it while a pack is built, and a renderer that traces rays on the graphics
 * card reads the same two files. So nothing in it belongs to the bake alone.
 *
 * light_scene.bin is little endian and holds, after a header of the magic MTLS, the version 1 and six counts:
 *
 * 1. positions, three floats for each vertex, in the units of the mesh
 * 2. normals, three floats for each vertex
 * 3. texture coordinates, two floats for each vertex
 * 4. indices, three u32 for each triangle, counted from the first vertex of the mesh
 * 5. the material of each triangle, one u32
 * 6. meshes, four u32: first vertex, vertices, first triangle, triangles. One mesh is one bottom level structure
 * 7. instances, a matrix of three rows of four floats to metres, then the mesh and the flags. One is one entry of the top level
 *
 * The matrix has the layout of VkTransformMatrixKHR. The flag SCENE_MOVING marks a part that the game moves, so it casts no baked shadow.
 * light_scene.json holds the materials in their order and the lamps. */
#ifndef CORE_LIGHT_SCENE_H
#define CORE_LIGHT_SCENE_H

#include "core/files.h"
#include "core/pack.h"
#include "core/space.h"

enum { SCENE_MOVING = 1 };

/* albedo is the mean share of light that the surface gives back, for each colour, as linear light. */
typedef struct {
    const char *name, *image; /* image may be NULL */
    Vec albedo;
    double metallic, roughness;
    bool cutout, mirror;
    Picture picture; /* of a cutout */
} Material;

/* A small ball that shines. At d metres a surface that faces it gets intensity / (d * d + radius * radius). */
typedef struct {
    Vec at, colour;
    double intensity, radius, range;
} Lamp;

typedef struct {
    size_t first_vertex, vertices, first_triangle, triangles;
} SceneMesh;

typedef struct {
    double matrix[12];
    size_t mesh;
    uint32_t flags;
} SceneInstance;

typedef struct {
    double *positions, *normals, *coordinates;
    int *indices, *materials_of;
    size_t vertex_count, triangle_count;
    SceneMesh *meshes;
    SceneInstance *instances;
    Material *materials;
    size_t mesh_count, instance_count, material_count;
    const Lamp *lamps;
    size_t lamp_count;
} Scene;

/* The scene of a level.glb of the pack. level is its level.json: only a node that its lifts name moves, and each lift names one node. Any
 * other part stands still and casts a shadow, with a name or without. The numbers are those that the files hold. */
[[nodiscard]] Scene scene_read(const Pack *pack, const char *geometry, const Json *level, const Lamp *lamps, size_t lamp_count);
[[nodiscard]] Bytes scene_write(const Scene *scene);
[[nodiscard]] Json *scene_materials(const Scene *scene);
[[nodiscard]] Json *scene_lamps(const Scene *scene);

#endif
