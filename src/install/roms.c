#include "install/roms.h"

#include <errno.h>
#include <stdio.h>

#include "core/sha256.h"
#include "install/install.h"

static const char DISC_MARK[] = "MComprHD";
enum { MARK = sizeof DISC_MARK - 1, CARTRIDGE_MOST = 64 << 20 };

/* What a file is: the digest that the games name, and how to call it in a refusal. */
typedef struct {
    const char *sha256, *name;
} Identity;

/* A disc is too large for the memory, so it is hashed in parts. */
static Identity disc_identity(FILE *file, const uint8_t mark[static MARK])
{
    static uint8_t part[1 << 20];
    Sha256 hash;
    uint8_t digest[32];
    sha256_start(&hash);
    sha256_add(&hash, mark, MARK);
    for (size_t size; (size = fread(part, 1, sizeof part, file)) > 0;) {
        sha256_add(&hash, part, size);
    }
    sha256_end(&hash, digest);
    return (Identity){hex_text(digest), "This disc"};
}

static Identity cartridge_identity(FILE *file, const uint8_t *mark, size_t held)
{
    static uint8_t part[1 << 16];
    Buffer raw = {0};
    put(&raw, mark, held);
    for (size_t size; (size = fread(part, 1, sizeof part, file)) > 0;) {
        put(&raw, part, size);
        NEED(raw.size <= CARTRIDGE_MOST, "the file is no Nintendo 64 image and no disc image");
    }
    const Source source = open_n64(bytes_of(&raw));
    return (Identity){source.sha256, text("The cartridge %s, revision %lld,", json_get_text(source.identity, "serial"),
                                          (long long)json_get_int(source.identity, "revision"))};
}

static Identity identity_of(FILE *file)
{
    uint8_t mark[MARK];
    size_t held = fread(mark, 1, MARK, file);
    return held == MARK && !memcmp(mark, DISC_MARK, MARK) ? disc_identity(file, mark) : cartridge_identity(file, mark, held);
}

static void list_characters(const Converter *game, Rom *out)
{
    size_t count = 0;
    for (const char *name; (name = game->character(count)); count++) {
        NEED(count < ROM_CHARACTERS && line_put(out->characters[count], ROM_NAME, "%s", name), "%s has too many characters", game->title);
    }
    out->character_count = count;
}

static void recognise(const Converter *const *games, size_t count, FILE *file, Rom *out)
{
    const Identity found = identity_of(file);
    NEED(!ferror(file), "the file cannot be read to its end");
    for (size_t i = 0; i < count; i++) {
        if (text_index(games[i]->sources, games[i]->source_count, found.sha256) >= 0) {
            list_characters(games[i], out);
            out->converter = games[i];
            return;
        }
    }
    fail("%s is no release that characters are imported from", found.name);
}

void rom_read_for(const Converter *const *games, size_t count, const char *path, Rom *out)
{
    *out = (Rom){0};
    if (!line_put(out->path, sizeof out->path, "%s", path)) {
        (void)line_put(out->reason, sizeof out->reason, "the path is too long");
        return;
    }
    FILE *const file = fopen(path, "rb");
    if (!file) {
        (void)line_put(out->reason, sizeof out->reason, "the file cannot be opened: %s", strerror(errno));
        return;
    }
    jmp_buf *const outer = fail_trap;
    jmp_buf trap;
    fail_trap = &trap;
    if (!setjmp(trap)) {
        recognise(games, count, file, out);
    } else {
        out->character_count = 0;
        (void)line_put(out->reason, sizeof out->reason, "%s", fail_message);
    }
    fail_trap = outer;
    (void)fclose(file);
}

void rom_read(const char *path, Rom *out)
{
    size_t count;
    const Converter *const *games = converters(&count);
    rom_read_for(games, count, path, out);
}
