#include "core/loudness.h"

#include <math.h>

#include "core/number.h"

enum { BLOCKS_PER_SECOND = 50, FULL = 32768 };

static const double CEILING = 0.89125; /* -1 dBFS */
static const double GATE = 0.01;       /* a block counts from 20 dB below the loudest one */

/* The targets as parts of full scale: -17, -16 and -26 dBFS. Music keeps its own, see core/n64music.h. */
static const struct {
    const char *name;
    double rms;
} TARGETS[] = {[LOUD_VOICE] = {"voice", 0.14125}, [LOUD_WEAPON] = {"weapon", 0.15849}, [LOUD_AMBIENT] = {"ambient", 0.050119}};

/* The cues of each kind. The sounds of a body and of the world are ambient ones. */
static const char *const CUES[][16] = {
    [LOUD_VOICE] = {"jump", "pain", "death", "select", "attack", "quip", "enemy_spot", "announce"},
    [LOUD_WEAPON] = {"raise", "lower", "fire", "alt_fire", "reload", "empty", "charge", "spin_up", "flight", "impact", "explode",
                     "pickup", "respawn"},
    [LOUD_AMBIENT] = {"footstep", "land", "swim", "splash", "gib", "ambient", "water", "door", "lift", "portal", "hazard"},
};

Loudness loudness_kind(const char *cue)
{
    for (size_t kind = 0; kind < COUNT(CUES); kind++) {
        for (size_t i = 0; i < COUNT(CUES[kind]) && CUES[kind][i]; i++) {
            if (!strcmp(CUES[kind][i], cue)) {
                return (Loudness)kind;
            }
        }
    }
    fail("the cue %s has no loudness", cue);
}

const char *loudness_name(Loudness kind) { return TARGETS[kind].name; }

static size_t block_size(size_t count, size_t block, size_t at) { return (at + 1) * block <= count ? block : count - at * block; }

int16_t *loudness_fit(const double *samples, size_t count, uint32_t rate, Loudness kind)
{
    size_t block = rate / BLOCKS_PER_SECOND;
    NEED(count && block, "a sound has no samples or no rate");
    size_t blocks = (count + block - 1) / block;
    double *squares = mem(blocks, sizeof *squares);
    double loudest = 0, peak = 0;
    for (size_t i = 0; i < count; i++) {
        squares[i / block] += samples[i] * samples[i];
        peak = fabs(samples[i]) > peak ? fabs(samples[i]) : peak;
    }
    for (size_t i = 0; i < blocks; i++) {
        double mean = squares[i] / (double)block_size(count, block, i);
        loudest = mean > loudest ? mean : loudest;
    }
    double sum = 0;
    size_t held = 0;
    for (size_t i = 0; i < blocks; i++) {
        size_t size = block_size(count, block, i);
        if (squares[i] / (double)size >= GATE * loudest) {
            sum += squares[i];
            held += size;
        }
    }
    double gain = 0; /* silence stays silence */
    if (peak > 0) {
        gain = TARGETS[kind].rms * FULL / sqrt(sum / (double)held);
        gain = gain * peak > CEILING * FULL ? CEILING * FULL / peak : gain;
    }
    int16_t *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        out[i] = (int16_t)whole(samples[i] * gain);
    }
    return out;
}
