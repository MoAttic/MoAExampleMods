/* The choice of a body and of its clips among all that a game shows of one fighter.
 *
 * A fighter wears the whole body with the most triangles. It plays the set of clips that brings the most of its moves. A body of a cutscene
 * seldom brings the moves of a match, and then it is laid on the joints of the match and plays those clips. */
#ifndef CORE_PAIRING_H
#define CORE_PAIRING_H

#include "core/skin.h"

typedef struct {
    size_t triangles;
    size_t moves; /* of the fighter that its own clips show */
    bool whole;   /* it has a head, a trunk, both arms and both legs */
} PairingBody;

/* The places of the chosen body and of the body whose clips are the best. The clips are retrofitted where the two differ. */
typedef struct {
    size_t body, clips;
} Pairing;

/* Of two that are equal the first one is taken. A list without a whole body or without a move is refused. */
[[nodiscard]] Pairing pairing_of(const PairingBody *bodies, size_t count);
[[nodiscard]] size_t pairing_triangles(const Batches *batches);
[[nodiscard]] bool pairing_whole(const Batches *batches, const char *const *joints, size_t count);

/* Gives a figure the best of its own body and of further looks on its joints. The others become its costumes in their order, and its own
 * body comes last as the look classic. The clips of the figure stay. A look whose own clips show more of the moves is refused, for they
 * have to be read then. */
void pairing_wear(Figure *figure, const Costume *looks, size_t count);

#endif
