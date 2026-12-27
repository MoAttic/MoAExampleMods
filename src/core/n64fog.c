#include "core/n64fog.h"

#include "core/number.h"

enum { LAST_START = 995 }; /* the chip cannot start the fog later on its screen depth */

Json *fog_colour(Bytes record, size_t at)
{
    double out[3];
    for (size_t k = 0; k < 3; k++) {
        out[k] = rounded((u8(record, at + k) & 0xF8) / 255.0, 4);
    }
    return json_floats(out, 3);
}

/* Metres from the camera to a depth of the screen. */
static double distance(double depth, double near, double far, double metres)
{
    return rounded(far * near / (far - depth / 1000 * (far - near)) * metres, 3);
}

Json *fog_of(Bytes record, size_t colour, double start, double near, double far, double metres)
{
    NEED(far > near, "a fog record has the far plane %g", far);
    return JSON_NEW({"color", fog_colour(record, colour)},
                    {"near", json_float(distance(start < LAST_START ? start : LAST_START, near, far, metres))},
                    {"far", json_float(distance(1000, near, far, metres))});
}
