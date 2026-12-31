/* The skin of a written fighter in its standing space, and which of it a cut takes.
 *
 * The space is that of rig.json: metres, y up, facing +z with the left hand at +x and every limb straight. The rules are those that the
 * game goes by when it takes a fighter apart, so what holds here holds there. */
#ifndef CORE_GIB_SKIN_H
#define CORE_GIB_SKIN_H

#include "core/n64gfx.h"
#include "core/pack.h"

typedef struct {
    const char **joints;
    int *parents;
    Vec *stands; /* where each joint stands */
    size_t joint_count;
    Vec *places; /* of each vertex */
    int *bones;  /* the joint of each vertex */
    int *same;   /* the first vertex at the place of each vertex. A model holds a corner once for each of its texture places */
    size_t count;
    Face *faces; /* those with three places */
    size_t face_count;
} GibSkin;

/* Vertices nearer than this are at one place, in metres. */
extern const double GIB_WELD;

/* Reads the model and the rig of a fighter. Vertices are at one place when they follow one joint and lie at the same numbers. */
[[nodiscard]] GibSkin gib_skin_read(const Pack *pack, const char *fighter, const char *path);
/* Joins the vertices of different joints too when no more than a length lies between them. */
void gib_skin_weld(GibSkin *skin, double apart);

/* Where a part lies: the bounds of its skin and the plane that cuts it from the torso, with the unit normal into the part. */
typedef struct {
    Vec low, high, point, normal;
} GibRegion;

/* How far a place lies beyond the plane of a part. */
[[nodiscard]] static inline double gib_beyond(const GibRegion *region, Vec at) { return vec_dot(vec_minus(at, region->point), region->normal); }
[[nodiscard]] bool gib_within(const GibRegion *region, Vec at);

/* Room for the search of one part, which the caller keeps from search to search. */
typedef struct {
    int *roots;
    bool *reached, *seeds;
    bool *part; /* the answer: whether each vertex belongs to the part */
} GibSearch;
[[nodiscard]] GibSearch gib_search_new(const GibSkin *skin);
/* Finds the skin beyond the plane and in the bounds that hangs together with skin of an owned joint. owners holds the part of each
 * joint. */
void gib_search(GibSearch *search, const GibSkin *skin, const GibRegion *region, const int *owners, int part);

#endif
