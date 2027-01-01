/* Shared helpers: refusals, memory, byte order and lists. Input that breaks its form is refused with fail, and nothing is
 * guessed or returned. */
#ifndef CORE_COMMON_H
#define CORE_COMMON_H

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* MinGW reads the printf form as that of the old Microsoft runtime, which lacks %zu. _GNU_SOURCE gives its stdio the C forms. */
#ifdef __MINGW32__
#define PRINTF_FORM gnu_printf
#else
#define PRINTF_FORM printf
#endif

/* Ends the work with a message: it jumps to fail_trap, which every entry point sets. */
[[noreturn, gnu::format(PRINTF_FORM, 1, 2)]] void fail(const char *format, ...);

/* Each thread has its own. */
extern thread_local jmp_buf *fail_trap;
extern thread_local char fail_message[1024];

/* Runs work and answers whether it was not refused. fail_message then tells why. */
[[nodiscard]] bool run_trapped(void (*work)(void *context), void *context);

/* Refuses with the message unless the condition holds. */
#define NEED(condition, ...)   \
    do {                       \
        if (!(condition)) {    \
            fail(__VA_ARGS__); \
        }                      \
    } while (0)

/* Zeroed memory that lives until mem_free_all. One run builds one pack, so nothing is freed on its own. Any thread may ask for it. */
[[nodiscard]] void *mem(size_t count, size_t size);
void mem_free_all(void);


/* Writes a text into fixed memory as printf does. One that does not fit is cut, and the answer is false. */
[[gnu::format(PRINTF_FORM, 3, 4)]] bool line_put(char *out, size_t room, const char *format, ...);
/* The part of a path behind its last separator. */
[[nodiscard]] const char *path_name(const char *path);
/* A text made as printf does. */
[[nodiscard, gnu::format(PRINTF_FORM, 1, 2)]] const char *text(const char *format, ...);

typedef struct {
    const uint8_t *data;
    size_t size;
} Bytes;

typedef struct {
    uint8_t *data;
    size_t size, room;
} Buffer;

/* Work that takes much memory gives back what it no longer needs. */
typedef struct {
    const void *last;
} MemMark;
[[nodiscard]] MemMark mem_mark(void);
/* Frees all memory since the mark but these bytes, and answers where they stand now. No other thread may work. */
[[nodiscard]] Bytes mem_free_but(MemMark mark, Bytes keep);
void mem_free_since(MemMark mark);

typedef struct {
    Bytes *items;
    size_t count;
} BytesList;

/* A run of bytes inside others. A run that leaves them is refused. */
[[nodiscard]] Bytes cut(Bytes bytes, size_t start, size_t end);
[[nodiscard]] bool same_bytes(Bytes a, Bytes b);
[[nodiscard]] bool all_zero(Bytes bytes);

void put(Buffer *out, const void *data, size_t size);
void put_bytes(Buffer *out, Bytes bytes);
void put_zeros(Buffer *out, size_t count);
void put_text(Buffer *out, const char *value);
void put_u8(Buffer *out, unsigned value);
void put_le16(Buffer *out, unsigned value);
void put_le32(Buffer *out, uint32_t value);
void put_be16(Buffer *out, unsigned value);
void put_be32(Buffer *out, uint32_t value);
void put_f32(Buffer *out, double value);
[[nodiscard]] static inline Bytes bytes_of(const Buffer *buffer) { return (Bytes){buffer->data, buffer->size}; }

/* Big endian readers at a place in the bytes. A place outside is refused. */
[[nodiscard]] unsigned be16(Bytes bytes, size_t at);
[[nodiscard]] int be16s(Bytes bytes, size_t at);
[[nodiscard]] uint32_t be32(Bytes bytes, size_t at);
[[nodiscard]] int32_t be32s(Bytes bytes, size_t at);
[[nodiscard]] double be_float(Bytes bytes, size_t at);
/* A float of which only the upper 16 bits are stored. */
[[nodiscard]] double be_half(Bytes bytes, size_t at);
[[nodiscard]] unsigned u8(Bytes bytes, size_t at);
[[nodiscard]] int s8(Bytes bytes, size_t at);
[[nodiscard]] unsigned le16(Bytes bytes, size_t at);
[[nodiscard]] uint32_t le32(Bytes bytes, size_t at);
[[nodiscard]] double le_float(Bytes bytes, size_t at);
[[nodiscard]] double float_of(uint32_t word);

/* Appends to a list: a struct with items, count and room. */
#define PUSH(list, ...)                                                               \
    do {                                                                              \
        if ((list)->count == (list)->room) {                                          \
            size_t room_ = (list)->room ? 2 * (list)->room : 8;                       \
            void *items_ = mem(room_, sizeof *(list)->items);                         \
            if ((list)->count) {                                                      \
                memcpy(items_, (list)->items, (list)->count * sizeof *(list)->items); \
            }                                                                         \
            (list)->items = items_;                                                   \
            (list)->room = room_;                                                     \
        }                                                                             \
        (list)->items[(list)->count++] = (__VA_ARGS__);                               \
    } while (0)

#define COUNT(array) (sizeof(array) / sizeof *(array))

typedef struct {
    int *items;
    size_t count, room;
} Ints;

typedef struct {
    double *items;
    size_t count, room;
} Doubles;

typedef struct {
    const char **items;
    size_t count, room;
} Texts;

/* Sorts the numbers and keeps each once. */
void ints_unique(Ints *list);
/* The place of a number in the list, or -1. */
[[nodiscard]] int ints_index(const Ints *list, int value);
/* The place of a text in the list, or -1. */
[[nodiscard]] int text_index(const char *const *items, size_t count, const char *value);

#endif
