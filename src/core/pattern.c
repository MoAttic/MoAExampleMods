/* The patterns of the schemas. A pattern is read from left to right, and `next` holds what has to fit after the part at hand. */
#include <stdlib.h>

#include "core/schema.h"

typedef struct Next Next;
struct Next {
    bool (*fits)(const Next *next, const char *value);
    const Next *after;
    const char *start, *end; /* of the part of the pattern */
    const Next *outer;
    const char *one, *one_end; /* of the piece that repeats */
    long done, least, most;
    const char *from; /* where the last repeat began */
};

static bool sequence(const char *start, const char *end, const char *value, const Next *next);

static bool resume(const Next *next, const char *value) { return sequence(next->start, next->end, value, next->outer); }
static bool whole_value(const Next *, const char *value) { return !*value; }

/* The end of the piece at p: a class, a group, an escape or one letter. */
static const char *piece_end(const char *p, const char *end)
{
    if (*p == '\\') {
        NEED(p + 1 < end, "a pattern ends in an escape");
        return p + 2;
    }
    if (*p == '[') {
        const char *close = strchr(p + 1, ']');
        NEED(close && close < end, "a pattern holds an open class");
        return close + 1;
    }
    if (*p != '(') {
        return p + 1;
    }
    int depth = 0;
    for (const char *q = p; q < end; q = *q == '\\' || *q == '[' ? piece_end(q, end) : q + 1) {
        depth += (*q == '(') - (*q == ')');
        if (!depth) {
            return q + 1;
        }
    }
    fail("a pattern holds an open group");
}

/* The bytes of the first letter of the value that the piece takes, or 0. */
static size_t take(const char *piece, const char *end, const char *value)
{
    unsigned char c = (unsigned char)*value;
    if (!c) {
        return 0;
    }
    if (*piece == '.') {
        size_t size = 1;
        while (c >= 0xC0 && ((unsigned char)value[size] & 0xC0) == 0x80) {
            size++;
        }
        return c == '\n' ? 0 : size;
    }
    if (*piece == '\\') {
        return (char)c == piece[1];
    }
    if (*piece != '[') {
        return (char)c == *piece;
    }
    for (const char *p = piece + 1; p < end - 1; p++) {
        if (p + 2 < end - 1 && p[1] == '-') {
            if (c >= (unsigned char)p[0] && c <= (unsigned char)p[2]) {
                return 1;
            }
            p += 2;
        } else if ((char)c == *p) {
            return 1;
        }
    }
    return 0;
}

static bool any_branch(const char *start, const char *end, const char *value, const Next *next)
{
    const char *from = start;
    for (const char *p = start; p < end; p = piece_end(p, end)) {
        if (*p == '|') {
            if (sequence(from, p, value, next)) {
                return true;
            }
            from = p + 1;
        }
    }
    return sequence(from, end, value, next);
}

static bool repeat(const Next *state, const char *value)
{
    if (state->done > state->least && value == state->from) {
        return false; /* a repeat that took nothing leads nowhere new */
    }
    if (state->done < state->most) {
        Next more = *state;
        more.done++;
        more.from = value;
        if (*state->one == '(') {
            if (any_branch(state->one + 1, state->one_end - 1, value, &more)) {
                return true;
            }
        } else {
            size_t size = take(state->one, state->one_end, value);
            if (size && repeat(&more, value + size)) {
                return true;
            }
        }
    }
    return state->done >= state->least && resume(state, value);
}

static bool sequence(const char *start, const char *end, const char *value, const Next *next)
{
    if (start == end) {
        return next->fits(next, value);
    }
    Next state = {.fits = repeat, .outer = next, .end = end, .one = start, .least = 1, .most = 1};
    const char *p = state.one_end = piece_end(start, end);
    if (p < end && strchr("?*+{", *p)) {
        state.least = *p == '+';
        state.most = *p == '?' ? 1 : 1 << 20;
        if (*p == '{') {
            char *stop;
            state.least = state.most = strtol(p + 1, &stop, 10);
            if (*stop == ',') {
                state.most = stop[1] == '}' ? 1 << 20 : strtol(stop + 1, &stop, 10);
                stop += *stop == ',';
            }
            NEED(*stop == '}' && stop < end, "a pattern holds a wrong repeat");
            p = stop;
        }
        p++;
    }
    state.start = p;
    return repeat(&state, value);
}

bool pattern_fits(const char *pattern, const char *value)
{
    static const Next last = {.fits = whole_value};
    return any_branch(pattern, pattern + strlen(pattern), value, &last);
}
