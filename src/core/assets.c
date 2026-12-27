#include "core/assets.h"

#include <stdlib.h>

extern const unsigned char installer_assets[];
extern const size_t installer_assets_size;

static ZipFiles files;
static const Json **values; /* of the files that were read as JSON */

static int by_name(const void *a, const void *b)
{
    const ZipFile *x = a, *y = b;
    return strcmp(x->name, y->name);
}

const ZipFiles *assets(void)
{
    if (!files.count) {
        ZipFiles found = zip_read((Bytes){installer_assets, installer_assets_size});
        NEED(found.count, "the program holds no schemas and no overlays");
        qsort(found.items, found.count, sizeof *found.items, by_name);
        values = mem(found.count, sizeof *values);
        files = found;
    }
    return &files;
}

static size_t find(const char *path)
{
    const ZipFiles *all = assets();
    const ZipFile *found = bsearch(&(ZipFile){.name = path}, all->items, all->count, sizeof *all->items, by_name);
    NEED(found, "the program holds no %s", path);
    return (size_t)(found - all->items);
}

Bytes asset(const char *path)
{
    size_t index = find(path);
    return files.items[index].data;
}

const Json *asset_json(const char *path)
{
    size_t index = find(path);
    if (!values[index]) {
        values[index] = json_read(files.items[index].data, path);
    }
    return values[index];
}

void assets_forget(void)
{
    files = (ZipFiles){0};
    values = nullptr;
}
