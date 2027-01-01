#include "test.h"

#include "core/assets.h"
#include "core/sets.h"

int test_failures;

Bytes bytes_text(const char *value) { return (Bytes){(const uint8_t *)value, strlen(value)}; }

Bytes made_cartridge(size_t size)
{
    uint8_t *out = mem(size, 1);
    for (size_t i = 0; i < size; i++) {
        out[i] = (uint8_t)i;
    }
    static const uint8_t mark[] = {0x80, 0x37, 0x12, 0x40}, code[] = {'N', 'T', 'S', 'T', 2};
    memcpy(out, mark, sizeof mark);
    memcpy(out + 0x3B, code, sizeof code);
    return (Bytes){out, size};
}

Source made_source(void) { return n64_source(made_cartridge(0x100)); }

Bytes made_actor(size_t size, size_t at, int variation)
{
    uint8_t *out = mem(size, 1);
    out[at] = (uint8_t)variation;
    return (Bytes){out, size};
}

Bytes made_set(const Bytes *members, size_t count)
{
    Buffer out = {0};
    size_t at = 8 + 4 * count;
    put_be32(&out, (uint32_t)count);
    put_be32(&out, (uint32_t)at);
    for (size_t i = 0; i < count; i++) {
        at += members[i].size;
        put_be32(&out, (uint32_t)at);
    }
    for (size_t i = 0; i < count; i++) {
        put_bytes(&out, members[i]);
    }
    return bytes_of(&out);
}

Bytes made_block(unsigned method, Bytes plain, Bytes stream)
{
    Buffer out = {0};
    put_text(&out, "RNC");
    put_u8(&out, method);
    put_be32(&out, (uint32_t)plain.size);
    put_be32(&out, (uint32_t)stream.size);
    put_be16(&out, rnc_crc(plain));
    put_be16(&out, rnc_crc(stream));
    put_be16(&out, 1);
    put_bytes(&out, stream);
    return bytes_of(&out);
}

int main(int argc, char **argv)
{
    const TestList lists[] = {core_tests(), media_tests(), level_tests(), warps_tests(), light_tests(), light_level_tests(), light_tiles_tests(), disc_tests(),
                              pack_tests(), levels_tests(), sounds_tests(), shapes_tests(), figures_tests(), gtasa_tests(), turok1_tests(), turok2_character_tests(), turok2_tests(), turok2_lights_tests(), turok2_catalog_tests(),
                              turok3_tests(), skin_tests(), gibs_tests(), swing_tests(), pairing_tests(), relist_tests(), facts_tests(), falls_tests(), scope_tests(), normalization_tests(), deflate_tests(), install_tests(), ledger_tests(),
                              weapon_tests(), pickup_tests()};
    static const char *const suites[] = {"weapon", "pickup"}; /* the last lists */
    int suite = argc == 3 && !strcmp(argv[1], "--suite") ? text_index(suites, COUNT(suites), argv[2]) : -1;
    if (argc != 1 && suite < 0) {
        fprintf(stderr, "usage: %s [--suite weapon|pickup]\n", argv[0]);
        return 2;
    }
    size_t ran = 0;
    for (size_t i = 0; i < COUNT(lists); i++) {
        if (suite >= 0 && i != COUNT(lists) - COUNT(suites) + (size_t)suite) {
            continue;
        }
        for (volatile size_t k = 0; k < lists[i].count; k++) { /* a refusal jumps back into the loop */
            jmp_buf trap;
            fail_trap = &trap;
            if (!setjmp(trap)) {
                lists[i].tests[k].run();
            } else {
                printf("%s was refused: %s\n", lists[i].tests[k].name, fail_message);
                test_failures++;
            }
            fail_trap = nullptr;
            ran++;
            assets_forget();
            mem_free_all();
        }
    }
    printf("%zu tests, %d failures\n", ran, test_failures);
    return test_failures != 0;
}
