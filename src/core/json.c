#include "core/json.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/number.h"

enum { DEEPEST = 100 };

static Json *make(JsonKind kind)
{
    Json *out = mem(1, sizeof *out);
    out->kind = kind;
    return out;
}

Json *json_null(void) { return make(JSON_NULL); }

Json *json_bool(bool value)
{
    Json *out = make(JSON_BOOL);
    out->truth = value;
    return out;
}

Json *json_int(int64_t value)
{
    Json *out = make(JSON_INT);
    out->whole = value;
    return out;
}

Json *json_float(double value)
{
    Json *out = make(JSON_FLOAT);
    out->number = value;
    return out;
}

Json *json_tidy(double value) { return value == floor(value) ? json_int((int64_t)value) : json_float(value); }

Json *json_text(const char *value)
{
    Json *out = make(JSON_TEXT);
    out->text = value;
    return out;
}

Json *json_list(void) { return make(JSON_LIST); }

Json *json_floats(const double *values, size_t count)
{
    Json *out = json_list();
    for (size_t i = 0; i < count; i++) {
        json_push(out, json_float(values[i]));
    }
    return out;
}

Json *json_texts(const char *const *values, size_t count)
{
    Json *out = json_list();
    for (size_t i = 0; i < count; i++) {
        json_push(out, json_text(values[i]));
    }
    return out;
}

Json *json_object_of(const JsonField *fields, size_t count)
{
    Json *out = make(JSON_OBJECT);
    for (size_t i = 0; i < count; i++) {
        json_set(out, fields[i].key, fields[i].value);
    }
    return out;
}

static void append(Json *value, const char *key, Json *item)
{
    if (value->count == value->room) {
        size_t room = value->room ? 2 * value->room : 4;
        Json **items = mem(room, sizeof *items);
        const char **keys = mem(room, sizeof *keys);
        if (value->count) {
            memcpy(items, value->items, value->count * sizeof *items);
            memcpy(keys, value->keys, value->count * sizeof *keys);
        }
        value->items = items;
        value->keys = keys;
        value->room = room;
    }
    value->keys[value->count] = key;
    value->items[value->count++] = item;
}

void json_push(Json *list, Json *value)
{
    NEED(list->kind == JSON_LIST, "a value is added to what is no list");
    append(list, nullptr, value);
}

void json_push_once(Json *list, Json *value)
{
    for (size_t i = 0; i < list->count; i++) {
        if (json_equal(list->items[i], value)) {
            return;
        }
    }
    json_push(list, value);
}

void json_set(Json *object, const char *key, Json *value)
{
    NEED(object->kind == JSON_OBJECT, "the field %s is set on what is no object", key);
    for (size_t i = 0; i < object->count; i++) {
        if (!strcmp(object->keys[i], key)) {
            object->items[i] = value;
            return;
        }
    }
    append(object, key, value);
}

void json_drop(Json *object, const char *key)
{
    for (size_t i = 0; i < object->count; i++) {
        if (!strcmp(object->keys[i], key)) {
            object->count--;
            memmove(object->keys + i, object->keys + i + 1, (object->count - i) * sizeof *object->keys);
            memmove(object->items + i, object->items + i + 1, (object->count - i) * sizeof *object->items);
            return;
        }
    }
}

Json *json_copy(const Json *value)
{
    Json *out = mem(1, sizeof *out);
    *out = *value;
    out->count = out->room = 0;
    out->keys = nullptr;
    out->items = nullptr;
    for (size_t i = 0; i < value->count; i++) {
        append(out, value->keys[i], value->items[i]);
    }
    return out;
}

Json *json_find(const Json *object, const char *key)
{
    NEED(object->kind == JSON_OBJECT, "the field %s is asked of what is no object", key);
    for (size_t i = 0; i < object->count; i++) {
        if (!strcmp(object->keys[i], key)) {
            return object->items[i];
        }
    }
    return nullptr;
}

Json *json_get(const Json *object, const char *key)
{
    Json *out = json_find(object, key);
    NEED(out, "the field %s is missing", key);
    return out;
}

const char *json_get_text(const Json *object, const char *key)
{
    const Json *out = json_get(object, key);
    NEED(out->kind == JSON_TEXT, "the field %s is no text", key);
    return out->text;
}

int64_t json_get_int(const Json *object, const char *key)
{
    const Json *out = json_get(object, key);
    NEED(out->kind == JSON_INT, "the field %s is no whole number", key);
    return out->whole;
}

bool json_is_number(const Json *value) { return value->kind == JSON_INT || value->kind == JSON_FLOAT; }

double json_number(const Json *value)
{
    NEED(json_is_number(value), "a value is no number");
    return value->kind == JSON_INT ? (double)value->whole : value->number;
}

double json_get_number(const Json *object, const char *key)
{
    const Json *out = json_get(object, key);
    NEED(json_is_number(out), "the field %s is no number", key);
    return json_number(out);
}

void json_numbers(const Json *list, double *out, size_t count)
{
    NEED(list->kind == JSON_LIST && list->count == count, "a list does not hold %zu numbers", count);
    for (size_t i = 0; i < count; i++) {
        out[i] = json_number(list->items[i]);
    }
}

bool json_equal(const Json *a, const Json *b)
{
    if (json_is_number(a) && json_is_number(b)) {
        return a->kind == JSON_INT && b->kind == JSON_INT ? a->whole == b->whole : json_number(a) == json_number(b);
    }
    if (a->kind != b->kind || a->count != b->count) {
        return false;
    }
    if (a->kind == JSON_BOOL) {
        return a->truth == b->truth;
    }
    if (a->kind == JSON_TEXT) {
        return !strcmp(a->text, b->text);
    }
    for (size_t i = 0; i < a->count; i++) {
        const Json *other = a->kind == JSON_LIST ? b->items[i] : json_find(b, a->keys[i]);
        if (!other || !json_equal(a->items[i], other)) {
            return false;
        }
    }
    return true;
}

typedef struct {
    Bytes bytes;
    size_t at;
    int depth;
    const char *name;
} Reader;

static int look(const Reader *r) { return r->at < r->bytes.size ? r->bytes.data[r->at] : -1; }

static void skip(Reader *r)
{
    while (look(r) == ' ' || look(r) == '\t' || look(r) == '\n' || look(r) == '\r') {
        r->at++;
    }
}

static void expect(Reader *r, const char *word)
{
    size_t size = strlen(word);
    NEED(size <= r->bytes.size - r->at && !memcmp(r->bytes.data + r->at, word, size), "%s is no JSON at byte %zu", r->name,
         r->at);
    r->at += size;
}

static unsigned hex4(Reader *r)
{
    static const char digits[] = "0123456789abcdef";
    unsigned out = 0;
    for (int i = 0; i < 4; i++) {
        int c = look(r);
        const char *digit = c > 0 ? strchr(digits, c >= 'A' && c <= 'F' ? c + 32 : c) : nullptr;
        NEED(digit, "%s holds a wrong escape at byte %zu", r->name, r->at);
        out = out << 4 | (unsigned)(digit - digits);
        r->at++;
    }
    return out;
}

static void put_code(Buffer *out, unsigned code)
{
    if (code < 0x80) {
        put_u8(out, code);
        return;
    }
    int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    put_u8(out, (0xFF00u >> (more + 1) & 0xFF) | code >> (6 * more));
    while (more--) {
        put_u8(out, 0x80 | (code >> (6 * more) & 0x3F));
    }
}

static const char *read_string(Reader *r)
{
    expect(r, "\"");
    Buffer out = {0};
    while (look(r) != '"') {
        int c = look(r);
        NEED(c >= 0x20, "%s holds a text with no end at byte %zu", r->name, r->at);
        r->at++;
        if (c != '\\') {
            put_u8(&out, (unsigned)c);
            continue;
        }
        static const char from[] = "\"\\/bfnrt", to[] = "\"\\/\b\f\n\r\t";
        int kind = look(r);
        r->at++;
        const char *place = kind > 0 ? strchr(from, kind) : nullptr;
        if (place) {
            put_u8(&out, (unsigned char)to[place - from]);
            continue;
        }
        NEED(kind == 'u', "%s holds a wrong escape at byte %zu", r->name, r->at);
        unsigned code = hex4(r);
        if (code >= 0xD800 && code < 0xDC00) {
            expect(r, "\\u");
            unsigned low = hex4(r);
            NEED(low >= 0xDC00 && low < 0xE000, "%s holds half of a character at byte %zu", r->name, r->at);
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        NEED(code, "%s holds a text with a zero in it", r->name);
        put_code(&out, code);
    }
    r->at++;
    put_u8(&out, 0);
    return (const char *)out.data;
}

static Json *read_number(Reader *r)
{
    char digits[64];
    size_t size = 0;
    bool broken = false;
    for (int c = look(r); c > 0 && strchr("+-.0123456789eE", c); c = look(r)) {
        NEED(size < sizeof digits - 1, "%s holds a number of too many digits", r->name);
        digits[size++] = (char)c;
        broken = broken || c == '.' || c == 'e' || c == 'E';
        r->at++;
    }
    digits[size] = '\0';
    const char *first = digits + (digits[0] == '-');
    bool starts = first[0] >= '0' && first[0] <= '9';
    NEED(starts && !(first[0] == '0' && first[1] >= '0' && first[1] <= '9'), "%s is no JSON at byte %zu", r->name, r->at);
    char *end;
    errno = 0;
    Json *out = broken ? json_float(strtod(digits, &end)) : json_int(strtoll(digits, &end, 10));
    NEED(!*end && (broken ? isfinite(out->number) : !errno), "%s holds the wrong number %s", r->name, digits);
    return out;
}

static Json *read_value(Reader *r);

static Json *read_group(Reader *r, bool object)
{
    Json *out = make(object ? JSON_OBJECT : JSON_LIST);
    int end = object ? '}' : ']';
    r->at++;
    NEED(++r->depth < DEEPEST, "%s is nested too deep", r->name);
    skip(r);
    while (look(r) != end) {
        if (out->count) {
            expect(r, ",");
            skip(r);
        }
        if (object) {
            const char *key = read_string(r);
            skip(r);
            expect(r, ":");
            json_set(out, key, read_value(r));
        } else {
            json_push(out, read_value(r));
        }
        skip(r);
    }
    r->at++;
    r->depth--;
    return out;
}

static Json *read_value(Reader *r)
{
    skip(r);
    switch (look(r)) {
    case '{':
        return read_group(r, true);
    case '[':
        return read_group(r, false);
    case '"':
        return json_text(read_string(r));
    case 't':
        expect(r, "true");
        return json_bool(true);
    case 'f':
        expect(r, "false");
        return json_bool(false);
    case 'n':
        expect(r, "null");
        return make(JSON_NULL);
    default:
        return read_number(r);
    }
}

Json *json_read(Bytes bytes, const char *name)
{
    Reader r = {.bytes = bytes, .name = name};
    Json *out = read_value(&r);
    skip(&r);
    NEED(r.at == bytes.size, "%s holds more after its JSON at byte %zu", name, r.at);
    return out;
}

static void write_string(Buffer *out, const char *value)
{
    put_u8(out, '"');
    for (const uint8_t *p = (const uint8_t *)value; *p;) {
        static const char from[] = "\"\\\b\f\n\r\t", to[] = "\"\\bfnrt";
        const char *place = strchr(from, *p);
        if (place) {
            put_u8(out, '\\');
            put_u8(out, (unsigned char)to[place - from]);
            p++;
            continue;
        }
        if (*p >= 0x20 && *p < 0x7F) {
            put_u8(out, *p++);
            continue;
        }
        int more = *p < 0x80 ? 0 : *p < 0xE0 ? 1 : *p < 0xF0 ? 2 : 3;
        unsigned code = more ? *p & (0x3Fu >> more) : *p;
        p++;
        while (more--) {
            NEED((*p & 0xC0) == 0x80, "a text is no UTF-8");
            code = code << 6 | (*p++ & 0x3F);
        }
        if (code >= 0x10000) {
            put_text(out, text("\\u%04x\\u%04x", 0xD800 + ((code - 0x10000) >> 10), 0xDC00 + ((code - 0x10000) & 0x3FF)));
        } else {
            put_text(out, text("\\u%04x", code));
        }
    }
    put_u8(out, '"');
}

typedef struct {
    const char *key;
    const Json *value;
} Field;

static int by_key(const void *a, const void *b)
{
    const Field *x = a, *y = b;
    return strcmp(x->key, y->key);
}

static void new_line(Buffer *out, int depth, bool compact)
{
    if (!compact) {
        put_u8(out, '\n');
        for (int i = 0; i < depth; i++) {
            put_u8(out, ' ');
        }
    }
}

static void write_value(Buffer *out, const Json *value, int depth, bool compact);

static void write_group(Buffer *out, const Json *value, int depth, bool compact)
{
    bool object = value->kind == JSON_OBJECT;
    put_u8(out, object ? '{' : '[');
    Field *fields = mem(value->count, sizeof *fields);
    for (size_t i = 0; i < value->count; i++) {
        fields[i] = (Field){value->keys[i], value->items[i]};
    }
    if (object && value->count) {
        qsort(fields, value->count, sizeof *fields, by_key);
    }
    for (size_t i = 0; i < value->count; i++) {
        if (i) {
            put_u8(out, ',');
        }
        new_line(out, depth + 1, compact);
        if (object) {
            write_string(out, fields[i].key);
            put_text(out, compact ? ":" : ": ");
        }
        write_value(out, fields[i].value, depth + 1, compact);
    }
    if (value->count) {
        new_line(out, depth, compact);
    }
    put_u8(out, object ? '}' : ']');
}

static void write_value(Buffer *out, const Json *value, int depth, bool compact)
{
    char digits[32];
    switch (value->kind) {
    case JSON_NULL:
        put_text(out, "null");
        break;
    case JSON_BOOL:
        put_text(out, value->truth ? "true" : "false");
        break;
    case JSON_INT:
        snprintf(digits, sizeof digits, "%lld", (long long)value->whole);
        put_text(out, digits);
        break;
    case JSON_FLOAT:
        number_text(value->number, digits);
        put_text(out, digits);
        break;
    case JSON_TEXT:
        write_string(out, value->text);
        break;
    case JSON_LIST:
    case JSON_OBJECT:
        write_group(out, value, depth, compact);
        break;
    }
}

Bytes json_write(const Json *value, bool compact)
{
    Buffer out = {0};
    write_value(&out, value, 0, compact);
    put_u8(&out, '\n');
    return bytes_of(&out);
}
