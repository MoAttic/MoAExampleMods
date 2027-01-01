/* The bytes of an image that the player owns: a file as it lies, or one file of a ZIP archive, which is unpacked as it is read. An archive may
 * be larger than the memory, and a part far into it is found again without the parts before it. */
#ifndef CORE_STORE_H
#define CORE_STORE_H

#include "core/common.h"

typedef struct Store Store;
typedef struct {
    Store **items;
    size_t count, room;
} Stores;

/* Opens a file. It stays open until store_close_all. */
[[nodiscard]] Store *store_open(const char *path);
void store_close_all(void);
/* The name of the file without its folder, and its bytes. */
[[nodiscard]] const char *store_name(const Store *store);
[[nodiscard]] uint64_t store_size(const Store *store);

/* True for a ZIP archive. */
[[nodiscard]] bool store_is_archive(Store *store);
/* The files of an archive, which are not read yet. One with too many of them is refused. */
[[nodiscard]] Stores store_members(Store *archive);
/* The file with this name beside another one: in its folder or in its archive. */
[[nodiscard]] Store *store_beside(const Store *store, const char *name);

/* Reads a range into a room. */
void store_read(Store *store, uint64_t start, uint8_t *out, size_t size);
[[nodiscard]] Bytes store_bytes(Store *store, uint64_t start, size_t size);
/* Gives all bytes in order, and refuses a file of an archive that fails its checksum. */
void store_give(Store *store, void (*take)(void *context, Bytes part), void *context);

#endif
