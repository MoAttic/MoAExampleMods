#include "core/common.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

thread_local jmp_buf *fail_trap;
thread_local char fail_message[1024];

typedef struct Block Block;
struct Block {
    Block *next;
    max_align_t data[];
};

static _Atomic(Block *) blocks;

void fail(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(fail_message, sizeof fail_message, format, arguments);
    va_end(arguments);
    if (fail_trap) {
        longjmp(*fail_trap, 1);
    }
    (void)fprintf(stderr, "refused: %s\n", fail_message);
    exit(1);
}

bool run_trapped(void (*work)(void *context), void *context)
{
    jmp_buf *const outer = fail_trap;
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fail_trap = outer;
        return false;
    }
    work(context);
    fail_trap = outer;
    return true;
}

static Block *new_block(size_t bytes)
{
    Block *block = calloc(1, sizeof *block + (bytes ? bytes : 1));
    NEED(block, "there is no memory for %zu bytes", bytes);
    return block;
}

static void *hold(Block *block)
{
    block->next = atomic_load(&blocks);
    while (!atomic_compare_exchange_weak(&blocks, &block->next, block)) {
    }
    return block->data;
}

void *mem(size_t count, size_t size)
{
    size_t bytes;
    NEED(!__builtin_mul_overflow(count, size, &bytes) && bytes < SIZE_MAX / 2, "%zu items of %zu bytes are too many", count,
         size);
    return hold(new_block(bytes));
}

void mem_free_since(MemMark mark)
{
    Block *block = atomic_load(&blocks);
    while (block != mark.last) {
        Block *next = block->next;
        free(block);
        block = next;
    }
    atomic_store(&blocks, block);
}

void mem_free_all(void) { mem_free_since((MemMark){0}); }

MemMark mem_mark(void) { return (MemMark){atomic_load(&blocks)}; }

Bytes mem_free_but(MemMark mark, Bytes keep)
{
    Block *block = new_block(keep.size);
    if (keep.size) {
        memcpy(block->data, keep.data, keep.size);
    }
    mem_free_since(mark);
    return (Bytes){hold(block), keep.size};
}

const char *text(const char *format, ...)
{
    va_list arguments, again;
    va_start(arguments, format);
    va_copy(again, arguments);
    int length = vsnprintf(nullptr, 0, format, arguments);
    va_end(arguments);
    NEED(length >= 0, "a text cannot be formatted");
    char *out = mem((size_t)length + 1, 1);
    (void)vsnprintf(out, (size_t)length + 1, format, again);
    va_end(again);
    return out;
}

bool line_put(char *out, size_t room, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(out, room, format, arguments);
    va_end(arguments);
    return length >= 0 && (size_t)length < room;
}

const char *path_name(const char *path)
{
    const char *out = path;
    for (const char *at = path; *at; at++) {
        out = (*at == '/' || *at == '\\') && at[1] ? at + 1 : out;
    }
    return out;
}

Bytes cut(Bytes bytes, size_t start, size_t end)
{
    NEED(start <= end && end <= bytes.size, "the bytes %zu to %zu leave a part of %zu bytes", start, end, bytes.size);
    return (Bytes){bytes.data + start, end - start};
}

bool same_bytes(Bytes a, Bytes b) { return a.size == b.size && (!a.size || !memcmp(a.data, b.data, a.size)); }

bool all_zero(Bytes bytes)
{
    for (size_t i = 0; i < bytes.size; i++) {
        if (bytes.data[i]) {
            return false;
        }
    }
    return true;
}

void put(Buffer *out, const void *data, size_t size)
{
    if (out->size + size > out->room) {
        size_t room = out->room ? out->room : 256;
        while (room < out->size + size) {
            room *= 2;
        }
        uint8_t *grown = mem(room, 1);
        if (out->size) {
            memcpy(grown, out->data, out->size);
        }
        out->data = grown;
        out->room = room;
    }
    if (size) {
        memcpy(out->data + out->size, data, size);
    }
    out->size += size;
}

void put_bytes(Buffer *out, Bytes bytes) { put(out, bytes.data, bytes.size); }

void put_zeros(Buffer *out, size_t count)
{
    static const uint8_t zeros[64];
    for (; count > sizeof zeros; count -= sizeof zeros) {
        put(out, zeros, sizeof zeros);
    }
    put(out, zeros, count);
}

void put_text(Buffer *out, const char *value) { put(out, value, strlen(value)); }
void put_u8(Buffer *out, unsigned value) { put(out, &(uint8_t){(uint8_t)value}, 1); }
void put_le16(Buffer *out, unsigned value) { put(out, (uint8_t[]){(uint8_t)value, (uint8_t)(value >> 8U)}, 2); }
void put_be16(Buffer *out, unsigned value) { put(out, (uint8_t[]){(uint8_t)(value >> 8U), (uint8_t)value}, 2); }

void put_le32(Buffer *out, uint32_t value)
{
    put_le16(out, value & 0xFFFFU);
    put_le16(out, value >> 16U);
}

void put_be32(Buffer *out, uint32_t value)
{
    put_be16(out, value >> 16U);
    put_be16(out, value & 0xFFFFU);
}

void put_f32(Buffer *out, double value)
{
    float narrow = (float)value;
    uint32_t word;
    memcpy(&word, &narrow, sizeof word);
    put_le32(out, word);
}

static const uint8_t *place(Bytes bytes, size_t at, size_t size)
{
    NEED(at <= bytes.size && size <= bytes.size - at, "a number at %zu lies outside a part of %zu bytes", at, bytes.size);
    return bytes.data + at;
}

unsigned u8(Bytes bytes, size_t at) { return *place(bytes, at, 1); }
int s8(Bytes bytes, size_t at) { return (int8_t)u8(bytes, at); }

unsigned be16(Bytes bytes, size_t at)
{
    const uint8_t *p = place(bytes, at, 2);
    return (unsigned)p[0] << 8U | p[1];
}

int be16s(Bytes bytes, size_t at) { return (int16_t)be16(bytes, at); }

uint32_t be32(Bytes bytes, size_t at)
{
    const uint8_t *p = place(bytes, at, 4);
    return (uint32_t)p[0] << 24U | (uint32_t)p[1] << 16U | (uint32_t)p[2] << 8U | p[3];
}

int32_t be32s(Bytes bytes, size_t at) { return (int32_t)be32(bytes, at); }

double float_of(uint32_t word)
{
    float value;
    memcpy(&value, &word, sizeof value);
    return (double)value;
}

double be_float(Bytes bytes, size_t at) { return float_of(be32(bytes, at)); }
double be_half(Bytes bytes, size_t at) { return float_of((uint32_t)be16(bytes, at) << 16U); }

unsigned le16(Bytes bytes, size_t at)
{
    const uint8_t *p = place(bytes, at, 2);
    return (unsigned)p[1] << 8U | p[0];
}

uint32_t le32(Bytes bytes, size_t at)
{
    const uint8_t *p = place(bytes, at, 4);
    return (uint32_t)p[3] << 24U | (uint32_t)p[2] << 16U | (uint32_t)p[1] << 8U | p[0];
}

double le_float(Bytes bytes, size_t at) { return float_of(le32(bytes, at)); }

static int by_number(const void *a, const void *b)
{
    const int *x = a, *y = b;
    return (*x > *y) - (*x < *y);
}

void ints_unique(Ints *list)
{
    if (!list->count) {
        return;
    }
    qsort(list->items, list->count, sizeof *list->items, by_number);
    size_t kept = 1;
    for (size_t i = 1; i < list->count; i++) {
        if (list->items[i] != list->items[kept - 1]) {
            list->items[kept++] = list->items[i];
        }
    }
    list->count = kept;
}

int ints_index(const Ints *list, int value)
{
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i] == value) {
            return (int)i;
        }
    }
    return -1;
}

int text_index(const char *const *items, size_t count, const char *value)
{
    for (size_t i = 0; i < count; i++) {
        if (!strcmp(items[i], value)) {
            return (int)i;
        }
    }
    return -1;
}
