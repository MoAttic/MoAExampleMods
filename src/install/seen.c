#include "install/seen.h"

#include <inttypes.h>
#include <time.h>

#include "core/image.h"
#include "core/progress.h"
#include "disc/disc.h"

static const char NO_IMAGE[] = "-", HEAD[] = "moa_example_mods.seen 3\n";
enum { PART = 1 << 20, DIGEST = 64, BOOT = 11 };

typedef struct {
    const char *path;
    char key[DIGEST + 1], cart[5], volume[33], boot[BOOT + 1];
    int revision;
} Look;

static void look_at(void *context)
{
    Look *look = context;
    Store *file = store_open(look->path);
    if (n64_is_in(file)) {
        const Source source = load_n64(look->path);
        NEED(line_put(look->key, sizeof look->key, "%s", source.sha256) &&
                 line_put(look->cart, sizeof look->cart, "%s", json_get_text(source.identity, "serial")),
             "a name of the image is too long");
        look->revision = (int)json_get_int(source.identity, "revision");
    } else if (disc_is_in(file)) {
        const Disc *disc = disc_open_store(file);
        const char *boot = disc_boot(disc);
        NEED(line_put(look->key, sizeof look->key, "%s", disc_mark(disc)) && line_put(look->volume, sizeof look->volume, "%s", disc->volume) &&
                 line_put(look->boot, sizeof look->boot, "%s", boot ? boot : ""),
             "a name of the image is too long");
    }
}

/* A file may start as an image does and still be none, such as a program that holds the mark of an archive. */
ImageFacts image_look(const char *path)
{
    Look look = {.path = path};
    tell(MOA_MODS_CHECKING, path_name(path), 1, 1);
    const MemMark mark = mem_mark();
    const bool good = run_trapped(look_at, &look);
    store_close_all();
    mem_free_since(mark); /* a folder may hold many images */
    if (!good || !*look.key) {
        return (ImageFacts){.key = NO_IMAGE};
    }
    return (ImageFacts){.key = text("%s", look.key), .cart = *look.cart ? text("%s", look.cart) : nullptr,
                        .volume = *look.volume ? text("%s", look.volume) : nullptr, .boot = *look.boot ? text("%s", look.boot) : nullptr,
                        .revision = look.revision};
}

static const char *memory_path(const char *user) { return text("%s/cache/moa_example_mods.seen", user); }

static bool read_line(const char *line, SeenFile *out)
{
    char digest[DIGEST + 1], boot[BOOT + 1];
    int path = 0;
    if (sscanf(line, "%" SCNu64 " %" SCNd64 " %64s %11s %n", &out->size, &out->changed, digest, boot, &path) != 4 || !path || !line[path] ||
        (strcmp(digest, NO_IMAGE) && strlen(digest) != DIGEST)) {
        return false;
    }
    out->digest = text("%s", digest);
    out->boot = text("%s", boot);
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

const SeenFile *seen_find(const Seen *seen, const char *path, const FileFacts *facts)
{
    for (size_t i = 0; i < seen->count; i++) {
        const SeenFile *file = &seen->items[i];
        if (file->size == facts->size && file->changed == facts->changed && !strcmp(file->path, path)) {
            return file;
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
            put_text(&out, text("%" PRIu64 " %" PRId64 " %s %s %s\n", file->size, file->changed, file->digest, file->boot, file->path));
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
