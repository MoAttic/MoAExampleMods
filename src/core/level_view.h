/* The preview picture of a level: a view from the height of a player standing on one of its floors. The program draws it itself, so
 * equal input gives equal bytes on every machine. */
#ifndef CORE_LEVEL_VIEW_H
#define CORE_LEVEL_VIEW_H

#include "core/level.h"

enum { VIEW_WIDTH = 384, VIEW_HEIGHT = 216 };

/* Where the view of an arena stands in its pack. The game reads a picture under images and not under levels. */
[[nodiscard]] const char *level_view_path(const char *pack, const char *arena);

/* The PNG file of the view. It looks from the spot and heading, of those spread over the floors of solid, that sees the most of the
 * level far off. A level with no floor, or one that shows nothing from its floors, is refused. */
[[nodiscard]] Bytes level_view(const PlacedObjects *placed, const LevelPictures *pictures, const Triangles *solid);

#endif
