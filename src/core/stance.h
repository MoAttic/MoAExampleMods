/* The straight stance of a figure whose source has none. Every pose of such a figure bends its limbs, and the axes of a limb are rolled
 * about it, so no pose without turns stands. A bent elbow or knee shows the plane that it bends in, which is all a straight limb
 * needs: it hangs down with that plane to the front. */
#ifndef CORE_STANCE_H
#define CORE_STANCE_H

#include <stddef.h>

#include "core/space.h"

/* The pose with both arms and both legs hanging straight from where they start, elbows that bend to the front and knees that bend to
 * the back. A hand and a foot keep the way they stand on their limb. down and front are unit directions in the space of the pose. A
 * limb of it that is straight already shows no plane, and is refused. */
[[nodiscard]] Place *stance_of_limbs(const char *const *names, const int *parents, size_t count, const Place *pose, Vec down, Vec front);

#endif
