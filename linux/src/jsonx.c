#include "jsonx.h"

#include <gio/gio.h>
#include <string.h>

struct Jsonx {
    JsonxType type;
    gboolean boolean;
    double number;
    char *string;
    GPtrArray *items; // Jsonx* (array), or values parallel to keys (object)
    GPtrArray *keys;  // char* (object only)
};

typedef struct {
    const char *s;
    gsize len;
    gsize pos;
    int depth;
    GError **error;
    gboolean failed;
} JParser;

static void jp_fail(JParser *p, const char *message) {
    if (!p->failed && p->error != NULL)
        g_set_error(p->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "JSON: %s", message);
    p->failed = TRUE;
}

void jsonx_free(Jsonx *v) {
    if (v == NULL) return;
    g_free(v->string);
    if (v->items != NULL) g_ptr_array_unref(v->items);
    if (v->keys != NULL) g_ptr_array_unref(v->keys);
    g_free(v);
}

static Jsonx *jx_new(JsonxType type) {
    Jsonx *v = g_new0(Jsonx, 1);
    v->type = type;
    return v;
}

static void jp_skip_ws(JParser *p) {
    while (p->pos < p->len) {
        char c = p->s[p->pos];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') p->pos++;
        else break;
    }
}

static int jp_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void append_utf8(GString *out, gunichar c) {
    char buf[8];
    int n = g_unichar_to_utf8(c, buf);
    if (n > 0) g_string_append_len(out, buf, n);
}

static char *jp_parse_string_raw(JParser *p) {
    if (p->pos >= p->len || p->s[p->pos] != '"') {
        jp_fail(p, "expected string");
        return NULL;
    }
    p->pos++;
    GString *out = g_string_new(NULL);
    while (p->pos < p->len) {
        gunichar c = (guchar)p->s[p->pos++];
        if (c == '"') return g_string_free(out, FALSE);
        if (c < 0x20) {
            jp_fail(p, "control character in string");
            g_string_free(out, TRUE);
            return NULL;
        }
        if (c != '\\') {
            g_string_append_c(out, (char)c);
            continue;
        }
        if (p->pos >= p->len) {
            jp_fail(p, "unterminated escape");
            g_string_free(out, TRUE);
            return NULL;
        }
        char e = p->s[p->pos++];
        switch (e) {
        case '"': g_string_append_c(out, '"'); break;
        case '\\': g_string_append_c(out, '\\'); break;
        case '/': g_string_append_c(out, '/'); break;
        case 'b': g_string_append_c(out, '\b'); break;
        case 'f': g_string_append_c(out, '\f'); break;
        case 'n': g_string_append_c(out, '\n'); break;
        case 'r': g_string_append_c(out, '\r'); break;
        case 't': g_string_append_c(out, '\t'); break;
        case 'u': {
            if (p->pos + 4 > p->len) {
                jp_fail(p, "short \\u escape");
                g_string_free(out, TRUE);
                return NULL;
            }
            gunichar code = 0;
            for (int i = 0; i < 4; i++) {
                int h = jp_hex(p->s[p->pos + i]);
                if (h < 0) {
                    jp_fail(p, "bad \\u escape");
                    g_string_free(out, TRUE);
                    return NULL;
                }
                code = (code << 4) | (gunichar)h;
            }
            p->pos += 4;
            if (code >= 0xd800 && code <= 0xdbff && p->pos + 6 <= p->len &&
                p->s[p->pos] == '\\' && p->s[p->pos + 1] == 'u') {
                gunichar low = 0;
                gboolean ok = TRUE;
                for (int i = 0; i < 4; i++) {
                    int h = jp_hex(p->s[p->pos + 2 + i]);
                    if (h < 0) {
                        ok = FALSE;
                        break;
                    }
                    low = (low << 4) | (gunichar)h;
                }
                if (ok && low >= 0xdc00 && low <= 0xdfff) {
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    p->pos += 6;
                }
            }
            append_utf8(out, code);
            break;
        }
        default:
            jp_fail(p, "unknown escape");
            g_string_free(out, TRUE);
            return NULL;
        }
    }
    jp_fail(p, "unterminated string");
    g_string_free(out, TRUE);
    return NULL;
}

static Jsonx *jp_parse_value(JParser *p);

static Jsonx *jp_parse_array(JParser *p) {
    p->pos++; // '['
    Jsonx *arr = jx_new(JSONX_ARRAY);
    arr->items = g_ptr_array_new_with_free_func((GDestroyNotify)jsonx_free);
    jp_skip_ws(p);
    if (p->pos < p->len && p->s[p->pos] == ']') {
        p->pos++;
        return arr;
    }
    while (p->pos < p->len) {
        Jsonx *item = jp_parse_value(p);
        if (item == NULL) {
            jsonx_free(arr);
            return NULL;
        }
        g_ptr_array_add(arr->items, item);
        jp_skip_ws(p);
        if (p->pos < p->len && p->s[p->pos] == ',') {
            p->pos++;
            continue;
        }
        if (p->pos < p->len && p->s[p->pos] == ']') {
            p->pos++;
            return arr;
        }
        jp_fail(p, "expected , or ] in array");
        jsonx_free(arr);
        return NULL;
    }
    jp_fail(p, "unterminated array");
    jsonx_free(arr);
    return NULL;
}

static Jsonx *jp_parse_object(JParser *p) {
    p->pos++; // '{'
    Jsonx *obj = jx_new(JSONX_OBJECT);
    obj->items = g_ptr_array_new_with_free_func((GDestroyNotify)jsonx_free);
    obj->keys = g_ptr_array_new_with_free_func(g_free);
    jp_skip_ws(p);
    if (p->pos < p->len && p->s[p->pos] == '}') {
        p->pos++;
        return obj;
    }
    while (p->pos < p->len) {
        jp_skip_ws(p);
        char *key = jp_parse_string_raw(p);
        if (key == NULL) {
            jsonx_free(obj);
            return NULL;
        }
        jp_skip_ws(p);
        if (p->pos >= p->len || p->s[p->pos] != ':') {
            g_free(key);
            jp_fail(p, "expected : after object key");
            jsonx_free(obj);
            return NULL;
        }
        p->pos++;
        Jsonx *value = jp_parse_value(p);
        if (value == NULL) {
            g_free(key);
            jsonx_free(obj);
            return NULL;
        }
        g_ptr_array_add(obj->keys, key);
        g_ptr_array_add(obj->items, value);
        jp_skip_ws(p);
        if (p->pos < p->len && p->s[p->pos] == ',') {
            p->pos++;
            jp_skip_ws(p);
            continue;
        }
        if (p->pos < p->len && p->s[p->pos] == '}') {
            p->pos++;
            return obj;
        }
        jp_fail(p, "expected , or } in object");
        jsonx_free(obj);
        return NULL;
    }
    jp_fail(p, "unterminated object");
    jsonx_free(obj);
    return NULL;
}

static Jsonx *jp_parse_number(JParser *p) {
    gsize start = p->pos;
    if (p->pos < p->len && p->s[p->pos] == '-') p->pos++;
    if (p->pos >= p->len || !g_ascii_isdigit(p->s[p->pos])) {
        jp_fail(p, "bad number");
        return NULL;
    }
    if (p->s[p->pos] == '0') p->pos++;
    else while (p->pos < p->len && g_ascii_isdigit(p->s[p->pos])) p->pos++;
    if (p->pos < p->len && p->s[p->pos] == '.') {
        p->pos++;
        if (p->pos >= p->len || !g_ascii_isdigit(p->s[p->pos])) {
            jp_fail(p, "bad number fraction");
            return NULL;
        }
        while (p->pos < p->len && g_ascii_isdigit(p->s[p->pos])) p->pos++;
    }
    if (p->pos < p->len && (p->s[p->pos] == 'e' || p->s[p->pos] == 'E')) {
        p->pos++;
        if (p->pos < p->len && (p->s[p->pos] == '+' || p->s[p->pos] == '-')) p->pos++;
        if (p->pos >= p->len || !g_ascii_isdigit(p->s[p->pos])) {
            jp_fail(p, "bad number exponent");
            return NULL;
        }
        while (p->pos < p->len && g_ascii_isdigit(p->s[p->pos])) p->pos++;
    }
    char *text = g_strndup(p->s + start, p->pos - start);
    Jsonx *v = jx_new(JSONX_NUMBER);
    v->number = g_ascii_strtod(text, NULL);
    g_free(text);
    return v;
}

static Jsonx *jp_parse_value(JParser *p) {
    if (p->depth > 64) {
        jp_fail(p, "nesting too deep");
        return NULL;
    }
    jp_skip_ws(p);
    if (p->pos >= p->len) {
        jp_fail(p, "unexpected end of input");
        return NULL;
    }
    char c = p->s[p->pos];
    p->depth++;
    Jsonx *result = NULL;
    if (c == '{') result = jp_parse_object(p);
    else if (c == '[') result = jp_parse_array(p);
    else if (c == '"') {
        char *str = jp_parse_string_raw(p);
        if (str != NULL) {
            result = jx_new(JSONX_STRING);
            result->string = str;
        }
    } else if (c == 't' && p->pos + 4 <= p->len && strncmp(p->s + p->pos, "true", 4) == 0) {
        p->pos += 4;
        result = jx_new(JSONX_BOOL);
        result->boolean = TRUE;
    } else if (c == 'f' && p->pos + 5 <= p->len && strncmp(p->s + p->pos, "false", 5) == 0) {
        p->pos += 5;
        result = jx_new(JSONX_BOOL);
        result->boolean = FALSE;
    } else if (c == 'n' && p->pos + 4 <= p->len && strncmp(p->s + p->pos, "null", 4) == 0) {
        p->pos += 4;
        result = jx_new(JSONX_NULL);
    } else if (c == '-' || g_ascii_isdigit(c)) {
        result = jp_parse_number(p);
    } else {
        jp_fail(p, "unexpected character");
    }
    p->depth--;
    return result;
}

Jsonx *jsonx_parse(const char *text, gsize len, GError **error) {
    if (text == NULL) {
        if (error != NULL) g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "JSON: no input");
        return NULL;
    }
    JParser p = {text, len, 0, 0, error, FALSE};
    Jsonx *root = jp_parse_value(&p);
    if (root == NULL) return NULL;
    jp_skip_ws(&p);
    if (p.pos != p.len) {
        jp_fail(&p, "trailing characters");
        jsonx_free(root);
        return NULL;
    }
    return root;
}

JsonxType jsonx_type(const Jsonx *value) {
    return value != NULL ? value->type : JSONX_NULL;
}

Jsonx *jsonx_get(const Jsonx *obj, const char *key) {
    if (obj == NULL || obj->type != JSONX_OBJECT || key == NULL) return NULL;
    for (guint i = 0; i < obj->keys->len; i++) {
        if (strcmp(g_ptr_array_index(obj->keys, i), key) == 0)
            return g_ptr_array_index(obj->items, i);
    }
    return NULL;
}

gboolean jsonx_has(const Jsonx *obj, const char *key) {
    return jsonx_get(obj, key) != NULL;
}

const char *jsonx_string(const Jsonx *obj, const char *key) {
    Jsonx *v = jsonx_get(obj, key);
    return v != NULL && v->type == JSONX_STRING ? v->string : NULL;
}

gboolean jsonx_bool(const Jsonx *obj, const char *key, gboolean fallback) {
    Jsonx *v = jsonx_get(obj, key);
    return v != NULL && v->type == JSONX_BOOL ? v->boolean : fallback;
}

int jsonx_int(const Jsonx *obj, const char *key, int fallback) {
    Jsonx *v = jsonx_get(obj, key);
    return v != NULL && v->type == JSONX_NUMBER ? (int)v->number : fallback;
}

double jsonx_double(const Jsonx *obj, const char *key, double fallback) {
    Jsonx *v = jsonx_get(obj, key);
    return v != NULL && v->type == JSONX_NUMBER ? v->number : fallback;
}

guint jsonx_len(const Jsonx *value) {
    if (value == NULL || value->items == NULL) return 0;
    return value->items->len;
}

Jsonx *jsonx_at(const Jsonx *value, guint index) {
    if (value == NULL || value->items == NULL || index >= value->items->len) return NULL;
    return g_ptr_array_index(value->items, index);
}

const char *jsonx_key_at(const Jsonx *value, guint index) {
    if (value == NULL || value->keys == NULL || index >= value->keys->len) return NULL;
    return g_ptr_array_index(value->keys, index);
}

const char *jsonx_as_string(const Jsonx *value) {
    return value != NULL && value->type == JSONX_STRING ? value->string : NULL;
}

gboolean jsonx_as_bool(const Jsonx *value, gboolean fallback) {
    return value != NULL && value->type == JSONX_BOOL ? value->boolean : fallback;
}

double jsonx_as_double(const Jsonx *value, double fallback) {
    return value != NULL && value->type == JSONX_NUMBER ? value->number : fallback;
}

gboolean jsonx_is_null(const Jsonx *value) {
    return value == NULL || value->type == JSONX_NULL;
}

void jsonx_append_quoted(GString *out, const char *text) {
    g_string_append_c(out, '"');
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    while (*p) {
        unsigned char c = *p;
        switch (c) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (c < 0x20) {
                g_string_append_printf(out, "\\u%04x", c);
            } else if (c == 0xE2 && p[1] == 0x80 && (p[2] == 0xA8 || p[2] == 0xA9)) {
                g_string_append_printf(out, "\\u202%c", p[2] == 0xA8 ? '8' : '9');
                p += 2;
            } else {
                g_string_append_c(out, (char)c);
            }
            break;
        }
        p++;
    }
    g_string_append_c(out, '"');
}

char *jsonx_quote(const char *text) {
    GString *out = g_string_new(NULL);
    jsonx_append_quoted(out, text);
    return g_string_free(out, FALSE);
}
