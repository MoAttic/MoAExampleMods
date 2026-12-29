/* JSON values, read from text and written with sorted keys. */
#ifndef CORE_JSON_H
#define CORE_JSON_H

#include "core/common.h"

typedef enum { JSON_NULL, JSON_BOOL, JSON_INT, JSON_FLOAT, JSON_TEXT, JSON_LIST, JSON_OBJECT } JsonKind;

typedef struct Json Json;
struct Json {
    JsonKind kind;
    bool truth;
    int64_t whole;
    double number;
    const char *text;
    /* The entries of a list, or the values of an object with their keys in the order of the file. */
    const char **keys;
    Json **items;
    size_t count, room;
};

[[nodiscard]] Json *json_null(void);
[[nodiscard]] Json *json_bool(bool value);
[[nodiscard]] Json *json_int(int64_t value);
[[nodiscard]] Json *json_float(double value);
/* A number of an authored table. A whole one is written without a point. */
[[nodiscard]] Json *json_tidy(double value);
[[nodiscard]] Json *json_text(const char *value);
[[nodiscard]] Json *json_list(void);
[[nodiscard]] Json *json_floats(const double *values, size_t count);
[[nodiscard]] Json *json_texts(const char *const *values, size_t count);

typedef struct {
    const char *key;
    Json *value;
} JsonField;
[[nodiscard]] Json *json_object_of(const JsonField *fields, size_t count);
/* JSON_NEW({"name", json_text("x")}, ...) makes an object. */
#define JSON_NEW(...) \
    json_object_of((const JsonField[]){__VA_ARGS__}, sizeof((const JsonField[]){__VA_ARGS__}) / sizeof(JsonField))

void json_push(Json *list, Json *value);
/* Adds a value that the list does not hold yet. */
void json_push_once(Json *list, Json *value);
/* Puts a field, in place of an earlier one with the same key. */
void json_set(Json *object, const char *key, Json *value);
void json_drop(Json *object, const char *key);
/* A copy whose entries are the same values. */
[[nodiscard]] Json *json_copy(const Json *value);

/* The field, or NULL. */
[[nodiscard]] Json *json_find(const Json *object, const char *key);
/* The field, which has to be there. */
[[nodiscard]] Json *json_get(const Json *object, const char *key);
[[nodiscard]] const char *json_get_text(const Json *object, const char *key);
[[nodiscard]] int64_t json_get_int(const Json *object, const char *key);
[[nodiscard]] double json_get_number(const Json *object, const char *key);
[[nodiscard]] bool json_is_number(const Json *value);
[[nodiscard]] double json_number(const Json *value);
/* Reads a list of exactly count numbers. */
void json_numbers(const Json *list, double *out, size_t count);
[[nodiscard]] bool json_equal(const Json *a, const Json *b);

/* Reads a whole text. name stands in the message of a refusal. */
[[nodiscard]] Json *json_read(Bytes bytes, const char *name);
/* Writes one line for each value, or no space at all when compact. A line end closes the text. */
[[nodiscard]] Bytes json_write(const Json *value, bool compact);

#endif
