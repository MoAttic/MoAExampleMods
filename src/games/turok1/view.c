/* Where the program puts the first person model of a weapon before the eye.
 *
 * The draw of a model (0x80018C74) asks the routine at 0x80058858 for a place and adds it to the model in the model's own units. The
 * routine jumps through a table with a case for each weapon number. A case loads x, y and z and goes on at 0x80058A94, where all cases
 * meet. The routine returns -x, -z and y, each times one number and divided by another, and the draw takes a third number off the last.
 * The program draws the model as it is stored, without a mirror. */
#include <string.h>

#include "games/turok1/turok1.h"

/* Addresses of the program as it is loaded. */
enum : uint32_t {
    LOADED_AT = 0x80001300,
    CASES = 0x800F3584, /* the jump table, weapon 100 first */
    GROWTH = 0x800F3648, /* a double: the units of the world of a unit of x, y and z */
    SHRINK = 0x800F3650, /* a double: the units of the world of a unit of a model */
    DROP = 0x800F1388,   /* a double: how far the draw lowers the model */
    MEET = 0x80058A94,
};
enum { FIRST = 100, LAST = 114, LONGEST_CASE = 16, AT = 1, X = 14, Y = 12, Z = 16 };
static const double EYE = TUROK1_VIEW_METRES;

static size_t place_of(uint32_t address) { return (size_t)(address - LOADED_AT); }

static double double_at(Bytes program, uint32_t address)
{
    size_t at = place_of(address);
    uint64_t bits = (uint64_t)be32(program, at) << 32 | be32(program, at + 4);
    double out;
    memcpy(&out, &bits, sizeof out);
    return out;
}

/* Runs one case: the few instructions that set the three float registers, the delay slot of the branch to the meeting point included. */
static void run_case(Bytes program, uint32_t address, double fpr[static 32])
{
    uint32_t at = 0;
    bool leaving = false;
    unsigned loaded = 0; /* bits of the registers */
    for (int step = 0; step < LONGEST_CASE; step++, address += 4) {
        uint32_t word = be32(program, place_of(address));
        unsigned op = word >> 26, rs = word >> 21 & 31, rt = word >> 16 & 31, rd = word >> 11 & 31, shift = word >> 6 & 31;
        int set = -1;
        if (op == 0x0F && rt == AT) { /* lui at */
            at = word << 16;
        } else if (op == 0x31 && rs == AT) { /* lwc1 */
            set = (int)rt;
            fpr[set] = be_float(program, place_of(at + (uint32_t)(int16_t)(word & 0xFFFF)));
        } else if (op == 0x11 && rs == 4 && rt == AT) { /* mtc1 at */
            set = (int)rd;
            fpr[set] = float_of(at);
        } else if (op == 0x11 && rs == 16 && (word & 63) == 6) { /* mov.s */
            set = (int)shift;
            fpr[set] = fpr[rd];
        } else if (op == 4 && !rs && !rt && !leaving) { /* b */
            leaving = true;
            continue;
        } else {
            fail("the program holds the instruction %08x in a case of a view model, which is not read", word);
        }
        loaded |= set < 0 ? 0 : 1u << set;
        if (leaving || address + 4 == MEET) {
            NEED((loaded & (1u << X | 1u << Y | 1u << Z)) == (1u << X | 1u << Y | 1u << Z), "a case of a view model leaves x, y or z unset");
            return;
        }
    }
    fail("a case of a view model does not end");
}

Vec turok1_view_eye(Bytes program, int number)
{
    NEED(number >= FIRST && number <= LAST, "no first person model has the number %d", number);
    double fpr[32] = {0};
    run_case(program, be32(program, place_of(CASES) + 4 * (size_t)(number - FIRST)), fpr);
    double growth = double_at(program, GROWTH) / double_at(program, SHRINK), drop = double_at(program, DROP);
    /* The program's (-x, -z, y - drop) is z up. A model of a pack is y up with +x to the left, which the program's x already is. */
    return (Vec){{-fpr[X] * growth * EYE, (fpr[Y] * growth - drop) * EYE, fpr[Z] * growth * EYE}};
}
