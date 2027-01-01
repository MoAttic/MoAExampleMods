/* The export of every figure of a cartridge as it is stored. It names no game.
 *
 * A figure is an object of the object bank with joints and at least one move that holds bytes. data/<pack>/figures.json lists each with
 * the parent of every joint, its moves and its variants. data/<pack>/figures/<object>.bin holds the moves one after the other, all as
 * little endian floats of the decoded numbers: the rest places of the move, then each frame, then the turn of the root of each frame for a
 * game that keeps one. A place is the offset from the parent and a rotation x, y, z, w. Nothing is scaled, posed or turned. A move may
 * hold fewer places than the figure has joints. The list also counts the empty moves of all objects, and as unread those moves that hold
 * bytes and belong to an object without joints.
 *
 * A variant points at the file that the shapes export made of it. The variants of a cast object are characters and then the weapons that
 * sit on the hand joint. Each bin is read back against what was decoded. One that does not read refuses the pack. */
#ifndef CORE_FIGURES_H
#define CORE_FIGURES_H

#include "core/shapes/shapes.h"

typedef struct {
    Poses frames;
    const Place *rest; /* one for each of joints */
    size_t joints;
    const int *turns; /* of the root, one for each frame, as stored. NULL for a game that keeps none */
} FigureMove;

/* An object whose variants are characters and then weapons. */
typedef struct {
    int object;
    size_t characters, weapons;
    int hand; /* the joint that every vertex of a weapon hangs on */
} FigureCast;

/* How a game keeps its figures. */
typedef struct {
    /* The joints of an object that holds bytes and the parent of each, -1 for a root. 0 for an object without joints. */
    size_t (*joints)(Bytes object, const int **parents);
    FigureMove (*move)(Bytes move); /* one move that holds bytes */
    const ShapeReader *shapes;
    const FigureCast *cast; /* or NULL */
} FigureReader;

/* Adds every figure of the bank "objects" of a layout. The shapes of the pack have to be there. */
void figures_export(Pack *pack, const Layout *layout, const FigureReader *reader);

#endif
