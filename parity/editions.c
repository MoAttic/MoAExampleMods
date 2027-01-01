/* editions: makes the pack of every image in a folder and holds it against the pack of the reference image of its game.
 *
 * What a game reads is the same in both, byte for byte. An edition whose row says how it stands apart has to list the same content under the
 * same names, but for its pictures. A game whose reference image is not in the folder is left out. */
#include <stdio.h>

#include "core/assets.h"
#include "core/store.h"
#include "core/zip.h"
#include "install/install.h"
#include "install/seen.h"

typedef struct {
    const char *path;
    const Converter *game;
    const Edition *edition;
} Image;

typedef struct {
    Image *items;
    size_t count, room;
} Images;

static Images find_images(const char *folder)
{
    size_t games;
    const Converter *const *all = converters(&games);
    const Names names = folder_files(folder);
    Images out = {0};
    for (size_t i = 0; i < names.count; i++) {
        const char *path = text("%s/%s", folder, names.items[i]);
        const ImageFacts image = image_look(path);
        for (size_t g = 0; g < games; g++) {
            const Edition *listed = edition_known(all[g], image.key);
            const Edition *edition = listed ? listed : release_booted(all[g], image.boot);
            if (edition) {
                PUSH(&out, (Image){path, all[g], edition});
            }
        }
    }
    return out;
}

/* What a game reads of the pack of an image, or the reason why there is none. */
typedef struct {
    const Image *image;
    ZipFiles files;
} Made;

static void make(void *context)
{
    Made *made = context;
    const Image *image = made->image;
    const ZipFiles all = zip_read(pack_build(image->game, image->path));
    store_close_all();
    for (size_t i = 0; i < all.count; i++) {
        const char *name = all.items[i].name, *file = path_name(name);
        if (!pack_is_stored(name) && strcmp(file, "extract-manifest.json") != 0) {
            PUSH(&made->files, all.items[i]);
        }
    }
}

static const ZipFile *file_named(const ZipFiles *files, const char *name)
{
    for (size_t i = 0; i < files->count; i++) {
        if (!strcmp(files->items[i].name, name)) {
            return &files->items[i];
        }
    }
    return nullptr;
}

/* Counts the files that differ, and those of them that no edition may have otherwise. */
static size_t compare(const ZipFiles *ours, const ZipFiles *wanted, size_t *wrong)
{
    size_t out = 0;
    for (size_t i = 0; i < wanted->count; i++) {
        const ZipFile *want = &wanted->items[i], *have = file_named(ours, want->name);
        const bool same = have && same_bytes(have->data, want->data), listing = !strcmp(path_name(want->name), "pack.json");
        out += !same;
        *wrong += listing ? !same : !have && strncmp(want->name, "textures/", strlen("textures/")) != 0;
    }
    return out;
}

static int check(const char *folder)
{
    const Images images = find_images(folder);
    size_t bad = 0, held = 0;
    for (size_t i = 0; i < images.count; i++) {
        const Image *reference = &images.items[i];
        if (reference->edition != &reference->game->editions[0]) {
            continue;
        }
        Made first = {.image = reference};
        make(&first);
        const ZipFiles wanted = first.files;
        printf("%s: %s, %zu files that a game reads\n", reference->game->id, reference->edition->name, wanted.count);
        for (size_t k = 0; k < images.count; k++) {
            const Image *image = &images.items[k];
            if (image->game != reference->game || image == reference) {
                continue;
            }
            held++;
            if (image->edition->refusal) {
                printf("  %s (%s): refused, %s\n", image->edition->name, image->edition->serial, image->edition->refusal);
                continue;
            }
            const MemMark mark = mem_mark();
            Made made = {.image = image};
            if (!run_trapped(make, &made)) {
                printf("  %s (%s): no pack, %s, WRONG\n", image->edition->name, image->edition->serial, fail_message);
                bad++;
                store_close_all();
                mem_free_since(mark);
                assets_forget();
                continue;
            }
            const ZipFiles ours = made.files;
            size_t wrong = 0;
            const size_t apart = compare(&ours, &wanted, &wrong);
            const bool good = !wrong && (image->edition->apart || (!apart && ours.count == wanted.count));
            bad += !good;
            printf("  %s (%s): %zu files differ%s%s%s\n", image->edition->name, image->edition->serial, apart, image->edition->apart ? ", it " : "",
                   image->edition->apart ? image->edition->apart : "", good ? "" : ", WRONG");
            (void)fflush(stdout);
            mem_free_since(mark);
            assets_forget(); /* the schemas stood in that memory */
        }
    }
    printf("%zu images held, %zu wrong\n", held, bad);
    return bad || !held;
}

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        (void)fprintf(stderr, "editions: %s\n", fail_message);
        return 1;
    }
    NEED(count == 2, "usage: editions <folder of images>");
    return check(arguments[1]);
}
