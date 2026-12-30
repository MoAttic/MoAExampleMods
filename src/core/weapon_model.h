/* The meshes of a weapon as glTF files, and a picture of one.
 *
 * A mesh is in metres, y up and right handed, and its barrel points along +z. A first person mesh keeps its joints and is skinned. A held
 * mesh is still: its pose is baked into its corners and it has no joint. A batch that the chip blends stays blended. */
#ifndef CORE_WEAPON_MODEL_H
#define CORE_WEAPON_MODEL_H

#include "core/level.h"

typedef struct {
    const char *name;
    Batches batches; /* each corner in the space of its joint, or of the model for a still mesh */
    const char *const *joints;
    const int *parents; /* -1 for a root, else a lower number */
    size_t joint_count; /* 0 for a still mesh */
    const Place *rest;  /* of each joint in the space of its parent */
} WeaponMesh;

/* A place of a source with z up that looks along -y, as a place of a mesh. */
[[nodiscard]] Place weapon_place(Place place, double metres);
/* A mesh from batches, joints and a rest pose of such a source. The source stays as it is. */
[[nodiscard]] WeaponMesh weapon_mesh(const char *name, const Batches *batches, const char *const *joints, const int *parents,
                                     size_t joint_count, const Place *rest, double metres, LevelPictures *pictures);
/* The mirror in x of a place and of a mesh, for a source with x to the right of what it faces. A face turns round with its mesh. */
[[nodiscard]] Place weapon_mirrored(Place place);
void weapon_mirror(WeaponMesh *mesh);
/* What a view model shows beside the weapon. Clear light without a picture, as the beam of a sight, never belongs to a weapon. */
typedef struct {
    uint32_t joints;     /* bits */
    const int *pictures; /* the texture numbers of skin, sleeves and gloves */
    size_t picture_count;
} WeaponArms;

/* The mesh in its rest pose without its joints and without the arms, which may be NULL for a mesh that has none. */
[[nodiscard]] WeaponMesh weapon_still(const WeaponMesh *mesh, const WeaponArms *arms);
/* Turns a still mesh, scales it until its longest side has the length, and puts the grip on the origin. The grip is a share of the box
 * around the mesh for each axis. */
void weapon_settle(WeaponMesh *still, Quat turn, double length, Vec grip);
/* The box around the corners of a mesh in its rest pose. */
void weapon_box(const WeaponMesh *mesh, Vec *low, Vec *high);

typedef struct {
    int joint; /* that carries most of the tip */
    Vec at;    /* in the space of the model */
} WeaponTip;
/* The end of the barrel: the middle of the corners that lie furthest along +z in the rest pose. */
[[nodiscard]] WeaponTip weapon_tip(const WeaponMesh *mesh, const WeaponArms *arms);

/* A small bolt of one colour along +z, for a shot that a game draws as a flat glow. It is made here and comes from no cartridge. */
[[nodiscard]] WeaponMesh weapon_bolt(const char *name, const uint8_t colour[static 4]);

[[nodiscard]] Bytes weapon_model(const WeaponMesh *mesh, const LevelPictures *pictures);
/* The mesh seen from its right side, so that the barrel points to the right, as a square PNG with a clear ground. */
[[nodiscard]] Bytes weapon_picture(const WeaponMesh *still, const LevelPictures *pictures, size_t side);

#endif
