// A small JSON value tree for the modules that speak JSON over a pipe or a
// socket (the local AI engine, the scripting API, agent.sock). Plain GLib,
// no extra dependency: objects, arrays, strings with escapes (including
// \uXXXX and surrogate pairs), numbers, booleans and null.
#ifndef SEARCH_JSONX_H
#define SEARCH_JSONX_H

#include <glib.h>

typedef enum {
    JSONX_NULL,
    JSONX_BOOL,
    JSONX_NUMBER,
    JSONX_STRING,
    JSONX_ARRAY,
    JSONX_OBJECT,
} JsonxType;

typedef struct Jsonx Jsonx;

// Parses one JSON value (surrounding whitespace allowed). NULL and error on
// malformed input; nesting deeper than 64 is refused.
Jsonx *jsonx_parse(const char *text, gsize len, GError **error);
void jsonx_free(Jsonx *value);

JsonxType jsonx_type(const Jsonx *value);
// Object field, or NULL when `obj` is not an object or has no such key.
Jsonx *jsonx_get(const Jsonx *obj, const char *key);
const char *jsonx_string(const Jsonx *obj, const char *key);
gboolean jsonx_bool(const Jsonx *obj, const char *key, gboolean fallback);
int jsonx_int(const Jsonx *obj, const char *key, int fallback);
double jsonx_double(const Jsonx *obj, const char *key, double fallback);
gboolean jsonx_has(const Jsonx *obj, const char *key);
// Array (or object values) length and indexing; 0 / NULL for other types.
guint jsonx_len(const Jsonx *value);
Jsonx *jsonx_at(const Jsonx *value, guint index);
const char *jsonx_key_at(const Jsonx *value, guint index);
// Scalar accessors for values that are not inside an object.
const char *jsonx_as_string(const Jsonx *value);
gboolean jsonx_as_bool(const Jsonx *value, gboolean fallback);
double jsonx_as_double(const Jsonx *value, double fallback);
gboolean jsonx_is_null(const Jsonx *value);

// JSON string quoting including the surrounding quotes; control characters,
// quotes, backslashes and U+2028/U+2029 escaped, UTF-8 passed through.
char *jsonx_quote(const char *text);
void jsonx_append_quoted(GString *out, const char *text);

#endif
