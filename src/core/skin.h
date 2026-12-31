/* Writes the pack files of one skinned figure: model, rig, gib sheet, clips, ragdoll, textures and icon.
 *
 * A reader gives the figure in the units of its source, z up and facing -y. The files are in metres, y up and facing +z, so every
 * vector turns by (x, y, z) to (x, z, -y). Each vertex follows one joint.
 *
 * clips.bin holds MTCL, version, joint count and clip count as four 32 bit little endian words. Then comes each clip: for each
 * frame, for each joint, seven 32 bit floats: position x, y, z and rotation x, y, z, w in the space of the parent. clips.json
 * gives the byte offset of each clip. */
#ifndef CORE_SKIN_H
#define CORE_SKIN_H

#include "core/catalog.h"
#include "core/gibs.h"
#include "core/n64gfx.h"

enum { CLIP_RATE = 30 };

/* The names that a clip can have, in the order of a file. A clip of another use is called move- and its number. */
extern const char *const CLIP_NAMES[16];
[[nodiscard]] bool clip_loops(const char *name);

/* One bone of the ragdoll. The bone it hangs on is the nearest joint above it that is a bone too. The anatomy names the joint of
 * a body between the two, and the game knows how far that one bends. */
typedef struct {
    const char *joint, *anatomy;
    double mass, strength;
} Body;

typedef struct {
    int number;
    Texture picture;
} FigureTexture;

typedef struct {
    const char *name;
    int source;
    Poses frames;
} FigureClip;

/* How the portrait shows a face, beside the frame that the head gives it. */
typedef struct {
    double zoom;      /* 1 for the frame of the head, more comes closer */
    double right, up; /* a move of the frame in shares of its side */
    double yaw;       /* degrees, more turns the face to the right of the picture */
    double pitch;     /* degrees, more turns the face down */
    double roll;      /* degrees, more leans the head to the left of the picture */
    int clip, frame;  /* the pose: the number of a clip of the source, which may be one that the pack leaves out, and its frame */
} Framing;

/* A look of a figure beside its first one, in the same pose and on the same joints. */
typedef struct {
    const char *id, *title;
    Batches batches;               /* they share no corner with those of another look */
    const FigureTexture *textures; /* sorted by number. No number stands for another picture than it does in the figure */
    size_t texture_count;
    size_t moves; /* of the figure that the clips of its own object show */
} Costume;

typedef struct {
    const char *id, *title;
    double metres; /* for one unit of the source */
    const char *const *joints;
    const int *parents; /* -1 for a root, else a lower number */
    size_t joint_count;
    Batches batches;
    const FigureTexture *textures; /* sorted by number */
    size_t texture_count;
    FigureClip *clips;
    size_t clip_count;
    const char *hand, *head, *chest; /* hand is the joint that holds the weapon */
    const char *const *upper; /* the joints of the mask upper, the body that aims */
    size_t upper_count;
    const Body *bodies;
    size_t body_count;
    Cuts cuts;             /* what shows where the figure comes apart */
    const Place *rest;     /* the bind pose of the source. NULL takes the first frame of the idle clip */
    const Place *stance;   /* the figure as it stands straight and faces the front, from which the reach of a joint counts. NULL for
                            * a figure that stands so once no joint is turned */
    bool faces_back;       /* such a figure faces the back once no joint is turned */
    bool fraction_uvs;     /* the source counts texture places in fractions of the picture and not in texels */
    const char *stray;     /* a joint whose pivot lies away from its limb, or NULL */
    const char *twin;      /* the joint of the other side that shows where the stray one belongs */
    const char *shoulder;  /* the side whose upper arm ring stays on the torso, r or l, or NULL */
    const Framing *face;   /* NULL leaves the frame of the head as it is */
    Place *still;          /* the pose of the portrait. NULL takes the bind pose */
    Costume *costumes;     /* listed in skins.json */
    size_t costume_count;
} Figure;

/* A look with the body of the figure and a picture for each of its textures, in their order. A picture that differs gets a number of its own,
 * for which number is over 0 and differs between the looks of a figure. */
[[nodiscard]] Costume costume_of(const Figure *figure, const char *id, const char *title, const Texture *pictures, int number);

/* Adds the files of the figure to the pack and answers its entry for pack.json. */
[[nodiscard]] Fighter figure_write(Pack *pack, Figure *figure, Json *sources);

/* The pose of a frame of a clip, for the portrait. A frame that the clip does not have is refused. */
[[nodiscard]] Place *still_of(const char *id, const Framing *face, const Poses *frames, size_t joints);

/* The height of the lowest vertex of a figure with a rest pose, in metres. */
[[nodiscard]] double figure_lowest(const Figure *figure);

/* The column major matrices that take a vertex of the model into the space of each joint. */
[[nodiscard]] Doubles inverse_binds(const Place *bind, size_t count);
/* The index of a joint, which has to be there. */
[[nodiscard]] int joint_index(const char *const *names, size_t count, const char *name);

/* The bones that the figures of the cartridges share. weight scales nothing: each row holds its own mass. */
typedef struct {
    double pelvis, chest, head, upper_arm, forearm, hand, thigh, shin, foot;
} Masses;
enum { BODY_COUNT = 15 };
[[nodiscard]] const Body *human_bodies(const Masses *masses);

#endif
