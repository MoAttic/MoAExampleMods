#include "core/relist.h"

#include "core/json.h"
#include "core/sha256.h"

enum { DIGEST = 64 }; /* digits */

typedef struct {
    const char *old, *now;
} Change;

typedef struct {
    Change *items;
    size_t count, room;
} Changes;

/* A digest stands for one file, so it changes into one other. */
static void add_change(Changes *changes, const char *old, const char *now, const char *file)
{
    NEED(strlen(old) == DIGEST, "%s: %s is no digest", file, old);
    for (size_t i = 0; i < changes->count; i++) {
        if (!strcmp(changes->items[i].old, old)) {
            NEED(!strcmp(changes->items[i].now, now), "%s: the digest %s stands for two files", file, old);
            return;
        }
    }
    PUSH(changes, (Change){old, now});
}

static Bytes file_in(const ZipFiles *pack, const char *path, const char *overlay)
{
    for (size_t i = 0; i < pack->count; i++) {
        if (!strcmp(pack->items[i].name, path)) {
            return pack->items[i].data;
        }
    }
    fail("%s: the pack holds no %s under it", overlay, path);
}

Bytes relist(Bytes list, const ZipFiles *pack, const char *path, Bytes (*overlay_file)(const char *list, const char *file))
{
    const Json *files = json_get(json_read(list, path), "files");
    Changes changes = {0};
    for (size_t i = 0; i < files->count; i++) {
        const Json *entry = files->items[i], *base = json_get(entry, "base");
        const char *file = json_get_text(entry, "file"), *under = json_get_text(base, "path");
        if (strncmp(under, "levels/", strlen("levels/"))) {
            continue;
        }
        add_change(&changes, json_get_text(entry, "sha256"), sha256_text(overlay_file(path, file)), file);
        add_change(&changes, json_get_text(base, "sha256"), sha256_text(file_in(pack, under, file)), file);
    }
    /* Digests have one length, so each changes in its place. All are found in the old text. */
    uint8_t *out = mem(list.size, 1);
    memcpy(out, list.data, list.size);
    for (size_t at = 0; at + DIGEST <= list.size; at++) {
        for (size_t i = 0; i < changes.count; i++) {
            if (!memcmp(list.data + at, changes.items[i].old, DIGEST)) {
                memcpy(out + at, changes.items[i].now, DIGEST);
                at += DIGEST - 1;
                break;
            }
        }
    }
    return (Bytes){out, list.size};
}
