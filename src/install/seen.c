#include "install/seen.h"

#include <inttypes.h>
#include <pthread.h>
#include <time.h>

#include "core/image.h"
#include "core/progress.h"
#include "core/sha256.h"

static const char DISC_MARK[] = "MComprHD", NO_IMAGE[] = "-", HEAD[] = "moa_example_mods.seen 1\n";
enum { MARK = sizeof DISC_MARK - 1, CARTRIDGE_MOST = 64 << 20, PART = 1 << 20, DIGEST = 64 };

typedef struct {
    FILE *file;
    const char *name;
    uint64_t size;
    const char *digest;
} Look;

static void hash_disc(void *context)
{
    static uint8_t part[PART];
    Look *look = context;
    Sha256 hash;
    uint8_t digest[32];
    sha256_start(&hash);
    file_seek(look->file, 0);
    for (size_t held; (held = fread(part, 1, sizeof part, look->file)) > 0;) {
        sha256_add(&hash, part, held);
        tell(MOA_MODS_CHECKING, look->name, hash.length / PART, look->size / PART);
    }
    NEED(hash.length == look->size, "%s cannot be read to its end", look->name);
    sha256_end(&hash, digest);
    look->digest = hex_text(digest);
}

typedef struct {
    const char *path;
    char digest[DIGEST + 1];
} Cartridge;

static void hash_cartridge(void *context)
{
    Cartridge *cartridge = context;
    const Source source = load_n64(cartridge->path);
    NEED(line_put(cartridge->digest, sizeof cartridge->digest, "%s", source.sha256), "a digest is too long");
}

/* A file may start as an image does and still be none, such as an archive of other files. */
static const char *cartridge_digest(const char *path)
{
    Cartridge cartridge = {.path = path};
    const MemMark mark = mem_mark();
    bool good = run_trapped(hash_cartridge, &cartridge);
    mem_free_since(mark); /* a folder may hold many images */
    return good ? text("%s", cartridge.digest) : NO_IMAGE;
}

static bool starts_as_cartridge(const uint8_t *mark)
{
    static const uint8_t marks[][4] = {{0x80, 0x37, 0x12, 0x40}, {0x37, 0x80, 0x40, 0x12}, {0x40, 0x12, 0x37, 0x80}, {'P', 'K', 3, 4}};
    for (size_t i = 0; i < COUNT(marks); i++) {
        if (!memcmp(mark, marks[i], sizeof marks[i])) {
            return true;
        }
    }
    return false;
}

const char *image_digest(const char *path, const FileFacts *facts)
{
    uint8_t mark[MARK];
    Look look = {.file = file_open(path, FILE_TO_READ), .name = path_name(path), .size = facts->size};
    bool marked = fread(mark, 1, MARK, look.file) == MARK;
    bool disc = marked && !memcmp(mark, DISC_MARK, MARK);
    bool good = !disc || run_trapped(hash_disc, &look);
    (void)fclose(look.file);
    NEED(good, "%s", text("%s", fail_message));
    if (disc) {
        return look.digest;
    }
    if (!marked || facts->size > CARTRIDGE_MOST || !starts_as_cartridge(mark)) {
        return NO_IMAGE;
    }
    tell(MOA_MODS_CHECKING, look.name, 1, 1);
    return cartridge_digest(path);
}

static const char *memory_path(const char *user) { return text("%s/cache/moa_example_mods.seen", user); }

static bool read_line(const char *line, SeenFile *out)
{
    char digest[DIGEST + 1];
    int path = 0;
    if (sscanf(line, "%" SCNu64 " %" SCNd64 " %64s %n", &out->size, &out->changed, digest, &path) != 3 || !path || !line[path] ||
        (strcmp(digest, NO_IMAGE) && strlen(digest) != DIGEST)) {
        return false;
    }
    out->digest = text("%s", digest);
    out->path = line + path;
    return true;
}

Seen seen_read(const char *user)
{
    Seen out = {0};
    FileFacts facts;
    const char *path = memory_path(user);
    if (!file_facts(path, &facts)) {
        return out;
    }
    Bytes data = read_file(path);
    char *all = mem(data.size + 1, 1);
    if (data.size) {
        memcpy(all, data.data, data.size);
    }
    if (strncmp(all, HEAD, strlen(HEAD)) != 0) {
        return out;
    }
    for (char *line = all + strlen(HEAD), *end; (end = strchr(line, '\n')); line = end + 1) {
        SeenFile file;
        *end = '\0';
        if (!read_line(line, &file)) {
            return (Seen){0};
        }
        PUSH(&out, file);
    }
    return out;
}

const char *seen_find(const Seen *seen, const char *path, const FileFacts *facts)
{
    for (size_t i = 0; i < seen->count; i++) {
        const SeenFile *file = &seen->items[i];
        if (file->size == facts->size && file->changed == facts->changed && !strcmp(file->path, path)) {
            return file->digest;
        }
    }
    return nullptr;
}

void seen_write(const Seen *seen, const char *user)
{
    Buffer out = {0};
    put_text(&out, HEAD);
    for (size_t i = 0; i < seen->count; i++) {
        const SeenFile *file = &seen->items[i];
        if (!strchr(file->path, '\n')) { /* such a file is looked at each time */
            put_text(&out, text("%" PRIu64 " %" PRId64 " %s %s\n", file->size, file->changed, file->digest, file->path));
        }
    }
    folder_make(text("%s/cache", user));
    write_in_one_step(memory_path(user), bytes_of(&out));
}

static double now(void)
{
    struct timespec time;
    (void)clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

void write_in_one_step(const char *target, Bytes data)
{
    const char *fresh = text("%s.new", target);
    const double start = now();
    FILE *file = file_open(fresh, FILE_TO_WRITE);
    bool whole = true, wanted = true;
    for (size_t at = 0; at < data.size && whole && wanted;) {
        size_t part = data.size - at < PART ? data.size - at : PART;
        whole = fwrite(data.data + at, 1, part, file) == part;
        at += part;
        double spent = now() - start;
        wanted = tell_written(path_name(target), at, data.size, spent > 0 ? (double)at / 1e6 / spent : 0);
    }
    whole = !fclose(file) && whole;
    if (!whole || !wanted) {
        file_delete(fresh);
        fail("%s %s", target, whole ? "was not written, since the host stopped the work" : "cannot be written");
    }
    file_put_over(fresh, target);
}
