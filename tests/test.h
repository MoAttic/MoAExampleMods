/* The unit tests. They build all their input in code and need no ROM and no disc. */
#ifndef TESTS_TEST_H
#define TESTS_TEST_H

#include <stdio.h>

#include "core/common.h"
#include "core/image.h"
#include "core/swing.h"

extern int test_failures;

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            printf("%s:%d: %s: %s\n", __FILE__, __LINE__, __func__, #condition);      \
            test_failures++;                                                          \
        }                                                                             \
    } while (0)

/* Checks that a statement is refused with a message that holds a part. */
#define REFUSED(part, ...)                                                                                      \
    do {                                                                                                        \
        jmp_buf *outer_ = fail_trap, inner_;                                                                    \
        fail_trap = &inner_;                                                                                    \
        if (!setjmp(inner_)) {                                                                                  \
            __VA_ARGS__;                                                                                        \
            printf("%s:%d: %s was not refused: %s\n", __FILE__, __LINE__, __func__, #__VA_ARGS__);              \
            test_failures++;                                                                                    \
        } else if (!strstr(fail_message, (part))) {                                                             \
            printf("%s:%d: %s was refused with: %s\n", __FILE__, __LINE__, __func__, fail_message);             \
            test_failures++;                                                                                    \
        }                                                                                                       \
        fail_trap = outer_;                                                                                     \
    } while (0)

typedef struct {
    const char *name;
    void (*run)(void);
} Test;
typedef struct {
    const Test *tests;
    size_t count;
} TestList;

[[nodiscard]] TestList core_tests(void);
[[nodiscard]] TestList gtasa_tests(void);
[[nodiscard]] TestList media_tests(void);
[[nodiscard]] TestList level_tests(void);
[[nodiscard]] TestList warps_tests(void);
[[nodiscard]] TestList light_tests(void);
[[nodiscard]] TestList light_level_tests(void);
[[nodiscard]] TestList light_tiles_tests(void);
[[nodiscard]] TestList disc_tests(void);
[[nodiscard]] TestList pack_tests(void);
[[nodiscard]] TestList levels_tests(void);
[[nodiscard]] TestList sounds_tests(void);
[[nodiscard]] TestList shapes_tests(void);
[[nodiscard]] TestList figures_tests(void);
[[nodiscard]] TestList turok1_tests(void);
[[nodiscard]] TestList turok2_character_tests(void);
[[nodiscard]] TestList turok2_tests(void);
[[nodiscard]] TestList turok2_lights_tests(void);
[[nodiscard]] TestList turok2_catalog_tests(void);
[[nodiscard]] TestList turok3_tests(void);
[[nodiscard]] TestList normalization_tests(void);
[[nodiscard]] TestList relist_tests(void);
[[nodiscard]] TestList facts_tests(void);
[[nodiscard]] TestList falls_tests(void);
[[nodiscard]] TestList scope_tests(void);
[[nodiscard]] TestList deflate_tests(void);
[[nodiscard]] TestList install_tests(void);
[[nodiscard]] TestList ledger_tests(void);
[[nodiscard]] TestList weapon_tests(void);
[[nodiscard]] TestList pickup_tests(void);
[[nodiscard]] TestList skin_tests(void);
[[nodiscard]] TestList gibs_tests(void);
[[nodiscard]] TestList swing_tests(void);
[[nodiscard]] TestList pairing_tests(void);

/* Checks that a rig names joints of a body of that many joints, and none twice. */
void check_swing_rig(const SwingRig *rig, size_t joints);

/* A made cartridge image and its source. */
[[nodiscard]] Bytes made_cartridge(size_t size);
[[nodiscard]] Source made_source(void);
/* A record of an actor whose byte at a place names a picture. */
[[nodiscard]] Bytes made_actor(size_t size, size_t at, int variation);
/* A set of members, and a packed block of a stream. */
[[nodiscard]] Bytes made_set(const Bytes *members, size_t count);
[[nodiscard]] Bytes made_block(unsigned method, Bytes plain, Bytes stream);
[[nodiscard]] Bytes bytes_text(const char *value);
#define SET(...) made_set((const Bytes[]){__VA_ARGS__}, sizeof((const Bytes[]){__VA_ARGS__}) / sizeof(Bytes))

#endif
