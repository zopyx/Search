#include "extensions.h"

#include <gio/gio.h>
#include <gmp.h>
#include <nettle/dsa.h>
#include <nettle/ecc.h>
#include <nettle/ecc-curve.h>
#include <nettle/ecdsa.h>
#include <nettle/rsa.h>
#include <nettle/sha1.h>
#include <nettle/sha2.h>
#include <string.h>
#include <stdlib.h>

// ── minimal JSON parser ─────────────────────────────────────────────────────
// Only what manifest.json and native-messaging host manifests need: objects,
// arrays, strings with escapes (including \uXXXX), numbers, booleans and null.

enum { JV_NULL, JV_BOOL, JV_NUMBER, JV_STRING, JV_ARRAY, JV_OBJECT };

typedef struct JVal JVal;
struct JVal {
    int type;
    gboolean boolean;
    double number;
    char *string;
    GPtrArray *items; // JVal* (array), or values parallel to keys (object)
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
        g_set_error(p->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest JSON: %s", message);
    p->failed = TRUE;
}

static void jval_free(gpointer data) {
    JVal *v = data;
    if (v == NULL) return;
    g_free(v->string);
    if (v->items != NULL) g_ptr_array_unref(v->items);
    if (v->keys != NULL) g_ptr_array_unref(v->keys);
    g_free(v);
}

static JVal *jval_new(int type) {
    JVal *v = g_new0(JVal, 1);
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

static JVal *jp_parse_value(JParser *p);

static JVal *jp_parse_array(JParser *p) {
    p->pos++; // '['
    JVal *arr = jval_new(JV_ARRAY);
    arr->items = g_ptr_array_new_with_free_func(jval_free);
    jp_skip_ws(p);
    if (p->pos < p->len && p->s[p->pos] == ']') {
        p->pos++;
        return arr;
    }
    while (p->pos < p->len) {
        JVal *item = jp_parse_value(p);
        if (item == NULL) {
            jval_free(arr);
            return NULL;
        }
        g_ptr_array_add(arr->items, item);
        jp_skip_ws(p);
        if (p->pos < p->len && p->s[p->pos] == ',') {
            p->pos++;
            jp_skip_ws(p);
            continue;
        }
        if (p->pos < p->len && p->s[p->pos] == ']') {
            p->pos++;
            return arr;
        }
        jp_fail(p, "expected , or ] in array");
        jval_free(arr);
        return NULL;
    }
    jp_fail(p, "unterminated array");
    jval_free(arr);
    return NULL;
}

static JVal *jp_parse_object(JParser *p) {
    p->pos++; // '{'
    JVal *obj = jval_new(JV_OBJECT);
    obj->items = g_ptr_array_new_with_free_func(jval_free);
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
            jval_free(obj);
            return NULL;
        }
        jp_skip_ws(p);
        if (p->pos >= p->len || p->s[p->pos] != ':') {
            g_free(key);
            jp_fail(p, "expected : after object key");
            jval_free(obj);
            return NULL;
        }
        p->pos++;
        JVal *value = jp_parse_value(p);
        if (value == NULL) {
            g_free(key);
            jval_free(obj);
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
        jval_free(obj);
        return NULL;
    }
    jp_fail(p, "unterminated object");
    jval_free(obj);
    return NULL;
}

static JVal *jp_parse_number(JParser *p) {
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
    JVal *v = jval_new(JV_NUMBER);
    v->number = g_ascii_strtod(text, NULL);
    g_free(text);
    return v;
}

static JVal *jp_parse_value(JParser *p) {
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
    JVal *result = NULL;
    if (c == '{') result = jp_parse_object(p);
    else if (c == '[') result = jp_parse_array(p);
    else if (c == '"') {
        char *str = jp_parse_string_raw(p);
        if (str != NULL) {
            result = jval_new(JV_STRING);
            result->string = str;
        }
    } else if (c == 't' && p->pos + 4 <= p->len && strncmp(p->s + p->pos, "true", 4) == 0) {
        p->pos += 4;
        result = jval_new(JV_BOOL);
        result->boolean = TRUE;
    } else if (c == 'f' && p->pos + 5 <= p->len && strncmp(p->s + p->pos, "false", 5) == 0) {
        p->pos += 5;
        result = jval_new(JV_BOOL);
        result->boolean = FALSE;
    } else if (c == 'n' && p->pos + 4 <= p->len && strncmp(p->s + p->pos, "null", 4) == 0) {
        p->pos += 4;
        result = jval_new(JV_NULL);
    } else if (c == '-' || g_ascii_isdigit(c)) {
        result = jp_parse_number(p);
    } else {
        jp_fail(p, "unexpected character");
    }
    p->depth--;
    return result;
}

static JVal *json_parse(const char *text, gsize len, GError **error) {
    JParser p = {text, len, 0, 0, error, FALSE};
    JVal *root = jp_parse_value(&p);
    if (root == NULL) return NULL;
    jp_skip_ws(&p);
    if (p.pos != p.len) {
        jp_fail(&p, "trailing characters");
        jval_free(root);
        return NULL;
    }
    return root;
}

static JVal *jv_get(JVal *obj, const char *key) {
    if (obj == NULL || obj->type != JV_OBJECT) return NULL;
    for (guint i = 0; i < obj->keys->len; i++) {
        if (strcmp(g_ptr_array_index(obj->keys, i), key) == 0)
            return g_ptr_array_index(obj->items, i);
    }
    return NULL;
}

static const char *jv_string(JVal *v) {
    return v != NULL && v->type == JV_STRING ? v->string : NULL;
}

static gboolean jv_bool(JVal *v, gboolean fallback) {
    return v != NULL && v->type == JV_BOOL ? v->boolean : fallback;
}

static int jv_int(JVal *v, int fallback) {
    return v != NULL && v->type == JV_NUMBER ? (int)v->number : fallback;
}

// ── quoting / hashing / ids ─────────────────────────────────────────────────

static void append_json_quoted(GString *out, const char *text) {
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) {
        switch (*p) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (*p < 0x20) g_string_append_printf(out, "\\u%04x", *p);
            else g_string_append_c(out, (char)*p);
            break;
        }
    }
    g_string_append_c(out, '"');
}

char *extensions_json_quote(const char *text) {
    GString *out = g_string_new(NULL);
    append_json_quoted(out, text);
    return g_string_free(out, FALSE);
}

static char *js_quote_string(const char *text) {
    // JSON quoting is a valid JS string literal for the characters we emit.
    return extensions_json_quote(text);
}

static void sha256_raw(const guint8 *data, gsize len, guint8 out[32]) {
    GChecksum *checksum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(checksum, data, (gssize)len);
    gsize digest_len = 32;
    g_checksum_get_digest(checksum, out, &digest_len);
    g_checksum_free(checksum);
}

char *extension_id_encode_bytes(const guint8 *bytes, gsize len) {
    gsize n = len < 16 ? len : 16;
    char *out = g_malloc0(n * 2 + 1);
    for (gsize i = 0; i < n; i++) {
        out[i * 2] = (char)('a' + (bytes[i] >> 4));
        out[i * 2 + 1] = (char)('a' + (bytes[i] & 0x0f));
    }
    out[n * 2] = '\0';
    return out;
}

char *extension_id_for_path(const char *path) {
    if (path == NULL) return NULL;
    gsize len = strlen(path);
    guint8 digest[32];
    sha256_raw((const guint8 *)path, len, digest);
    return extension_id_encode_bytes(digest, 16);
}

// ── Chrome match patterns ───────────────────────────────────────────────────

static gboolean wildcard_match(const char *pattern, const char *text) {
    const char *star = NULL;
    const char *mark = NULL;
    while (*text != '\0') {
        if (*pattern == '*') {
            star = pattern++;
            mark = text;
        } else if (*pattern == *text) {
            pattern++;
            text++;
        } else if (star != NULL) {
            pattern = star + 1;
            text = ++mark;
        } else {
            return FALSE;
        }
    }
    while (*pattern == '*') pattern++;
    return *pattern == '\0';
}

static gboolean scheme_matches(const char *pattern_scheme, const char *url_scheme) {
    if (pattern_scheme == NULL || url_scheme == NULL) return FALSE;
    if (strcmp(pattern_scheme, "*") == 0)
        return g_ascii_strcasecmp(url_scheme, "http") == 0 ||
               g_ascii_strcasecmp(url_scheme, "https") == 0;
    return g_ascii_strcasecmp(pattern_scheme, url_scheme) == 0;
}

static gboolean host_matches(const char *pattern_host, const char *url_host) {
    if (pattern_host == NULL) return FALSE;
    const char *host = url_host != NULL ? url_host : "";
    if (strcmp(pattern_host, "*") == 0) return TRUE;
    if (pattern_host[0] == '\0') return host[0] == '\0' || g_ascii_strcasecmp(host, "localhost") == 0;
    if (g_str_has_prefix(pattern_host, "*.")) {
        const char *base = pattern_host + 2;
        if (g_ascii_strcasecmp(host, base) == 0) return TRUE;
        gsize hl = strlen(host);
        gsize bl = strlen(base);
        if (hl > bl && g_ascii_strcasecmp(host + (hl - bl), base) == 0 && host[hl - bl - 1] == '.')
            return TRUE;
        return FALSE;
    }
    return g_ascii_strcasecmp(pattern_host, host) == 0;
}

gboolean extensions_match_pattern(const char *pattern, const char *url) {
    if (pattern == NULL || url == NULL) return FALSE;
    if (strcmp(pattern, "<all_urls>") == 0) {
        GUri *parsed = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
        if (parsed == NULL) return FALSE;
        const char *scheme = g_uri_get_scheme(parsed);
        gboolean ok = scheme != NULL &&
                      (g_ascii_strcasecmp(scheme, "http") == 0 ||
                       g_ascii_strcasecmp(scheme, "https") == 0 ||
                       g_ascii_strcasecmp(scheme, "file") == 0 ||
                       g_ascii_strcasecmp(scheme, "ftp") == 0);
        g_uri_unref(parsed);
        return ok;
    }
    const char *sep = strstr(pattern, "://");
    if (sep == NULL || sep == pattern) return FALSE;
    char *pattern_scheme = g_strndup(pattern, sep - pattern);
    const char *rest = sep + 3;
    const char *slash = strchr(rest, '/');
    if (slash == NULL) {
        g_free(pattern_scheme);
        return FALSE;
    }
    char *pattern_host = g_strndup(rest, slash - rest);
    const char *pattern_path = slash;
    gboolean valid_scheme = strcmp(pattern_scheme, "*") == 0 ||
                            g_ascii_strcasecmp(pattern_scheme, "http") == 0 ||
                            g_ascii_strcasecmp(pattern_scheme, "https") == 0 ||
                            g_ascii_strcasecmp(pattern_scheme, "file") == 0 ||
                            g_ascii_strcasecmp(pattern_scheme, "ftp") == 0;
    if (!valid_scheme) {
        g_free(pattern_scheme);
        g_free(pattern_host);
        return FALSE;
    }
    GUri *parsed = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) {
        g_free(pattern_scheme);
        g_free(pattern_host);
        return FALSE;
    }
    const char *url_scheme = g_uri_get_scheme(parsed);
    const char *url_host = g_uri_get_host(parsed);
    const char *url_path = g_uri_get_path(parsed);
    if (url_path == NULL || url_path[0] == '\0') url_path = "/";
    gboolean ok = scheme_matches(pattern_scheme, url_scheme) &&
                  host_matches(pattern_host, url_host) &&
                  wildcard_match(pattern_path, url_path);
    g_uri_unref(parsed);
    g_free(pattern_scheme);
    g_free(pattern_host);
    return ok;
}

gboolean extension_matches_url(const Extension *extension, const char *url) {
    if (extension == NULL || url == NULL) return FALSE;
    for (guint i = 0; i < extension->content_scripts->len; i++) {
        ExtContentScript *script = g_ptr_array_index(extension->content_scripts, i);
        for (guint j = 0; j < script->matches->len; j++) {
            if (extensions_match_pattern(g_ptr_array_index(script->matches, j), url)) return TRUE;
        }
    }
    return FALSE;
}

static gboolean pattern_is_valid(const char *pattern) {
    if (pattern == NULL || pattern[0] == '\0') return FALSE;
    if (strcmp(pattern, "<all_urls>") == 0) return TRUE;
    const char *sep = strstr(pattern, "://");
    if (sep == NULL || sep == pattern) return FALSE;
    const char *rest = sep + 3;
    return strchr(rest, '/') != NULL;
}

char **extension_content_script_allow_list(const ExtContentScript *script) {
    if (script == NULL) return NULL;
    GPtrArray *out = g_ptr_array_new();
    for (guint i = 0; i < script->matches->len; i++) {
        const char *pattern = g_ptr_array_index(script->matches, i);
        if (strcmp(pattern, "<all_urls>") == 0) {
            gboolean have_http = FALSE, have_file = FALSE;
            for (guint k = 0; k < out->len; k++) {
                const char *existing = g_ptr_array_index(out, k);
                if (strcmp(existing, "*://*/*") == 0) have_http = TRUE;
                if (strcmp(existing, "file:///*") == 0) have_file = TRUE;
            }
            if (!have_http) g_ptr_array_add(out, g_strdup("*://*/*"));
            if (!have_file) g_ptr_array_add(out, g_strdup("file:///*"));
        } else {
            g_ptr_array_add(out, g_strdup(pattern));
        }
    }
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

// ── manifest parsing ────────────────────────────────────────────────────────

static gboolean safe_rel_path(const char *path) {
    if (path == NULL || path[0] == '\0') return FALSE;
    if (path[0] == '/' || strchr(path, '\\') != NULL) return FALSE;
    gchar **parts = g_strsplit(path, "/", -1);
    gboolean ok = TRUE;
    for (guint i = 0; parts[i] != NULL; i++) {
        if (parts[i][0] == '\0' || strcmp(parts[i], ".") == 0 || strcmp(parts[i], "..") == 0) {
            ok = FALSE;
            break;
        }
    }
    g_strfreev(parts);
    return ok;
}

static GPtrArray *new_string_array(void) {
    return g_ptr_array_new_with_free_func(g_free);
}

static void content_script_free(gpointer data) {
    ExtContentScript *script = data;
    if (script == NULL) return;
    if (script->matches != NULL) g_ptr_array_unref(script->matches);
    if (script->js != NULL) g_ptr_array_unref(script->js);
    if (script->css != NULL) g_ptr_array_unref(script->css);
    g_free(script->run_at);
    g_free(script->world);
    g_free(script);
}

static gboolean parse_string_list(JVal *array, GPtrArray *out, gboolean validate_patterns,
                                  const char *what, GError **error) {
    if (array == NULL) return TRUE;
    if (array->type != JV_ARRAY) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest %s must be an array", what);
        return FALSE;
    }
    for (guint i = 0; i < array->items->len; i++) {
        JVal *item = g_ptr_array_index(array->items, i);
        const char *s = jv_string(item);
        if (s == NULL || s[0] == '\0') {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest %s entry %u must be a string", what, i);
            return FALSE;
        }
        if (validate_patterns && !pattern_is_valid(s)) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest %s entry %u is not a match pattern", what, i);
            return FALSE;
        }
        g_ptr_array_add(out, g_strdup(s));
    }
    return TRUE;
}

static gboolean parse_content_scripts(JVal *array, GPtrArray *out, GError **error) {
    if (array == NULL) return TRUE;
    if (array->type != JV_ARRAY) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest content_scripts must be an array");
        return FALSE;
    }
    for (guint i = 0; i < array->items->len; i++) {
        JVal *entry = g_ptr_array_index(array->items, i);
        if (entry->type != JV_OBJECT) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest content_scripts[%u] must be an object", i);
            return FALSE;
        }
        ExtContentScript *script = g_new0(ExtContentScript, 1);
        script->matches = new_string_array();
        script->js = new_string_array();
        script->css = new_string_array();
        script->run_at = g_strdup("document_idle");
        script->world = g_strdup("ISOLATED");
        script->all_frames = jv_bool(jv_get(entry, "all_frames"), FALSE);
        gboolean ok = parse_string_list(jv_get(entry, "matches"), script->matches, TRUE, "matches", error) &&
                      parse_string_list(jv_get(entry, "js"), script->js, FALSE, "js", error) &&
                      parse_string_list(jv_get(entry, "css"), script->css, FALSE, "css", error);
        if (ok && script->matches->len == 0) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest content_scripts[%u] needs matches", i);
            ok = FALSE;
        }
        if (ok) {
            for (guint k = 0; k < script->js->len && ok; k++) {
                if (!safe_rel_path(g_ptr_array_index(script->js, k))) {
                    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "manifest content_scripts[%u] has an unsafe js path", i);
                    ok = FALSE;
                }
            }
            for (guint k = 0; k < script->css->len && ok; k++) {
                if (!safe_rel_path(g_ptr_array_index(script->css, k))) {
                    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "manifest content_scripts[%u] has an unsafe css path", i);
                    ok = FALSE;
                }
            }
        }
        if (ok) {
            const char *run_at = jv_string(jv_get(entry, "run_at"));
            if (run_at != NULL && run_at[0] != '\0') {
                if (strcmp(run_at, "document_start") != 0 && strcmp(run_at, "document_end") != 0 &&
                    strcmp(run_at, "document_idle") != 0) {
                    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "manifest content_scripts[%u] has invalid run_at", i);
                    ok = FALSE;
                } else {
                    g_free(script->run_at);
                    script->run_at = g_strdup(run_at);
                }
            }
        }
        if (ok) {
            const char *world = jv_string(jv_get(entry, "world"));
            if (world != NULL && world[0] != '\0') {
                if (strcmp(world, "MAIN") != 0 && strcmp(world, "ISOLATED") != 0) {
                    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "manifest content_scripts[%u] has invalid world", i);
                    ok = FALSE;
                } else {
                    g_free(script->world);
                    script->world = g_strdup(world);
                }
            }
        }
        if (!ok) {
            content_script_free(script);
            return FALSE;
        }
        g_ptr_array_add(out, script);
    }
    return TRUE;
}

// ── manifest string localization (__MSG_name__ via _locales) ─────────────────

static GHashTable *load_locale_messages(const char *dir, const char *locale) {
    if (dir == NULL || locale == NULL || locale[0] == '\0') return NULL;
    char *path = g_build_filename(dir, "_locales", locale, "messages.json", NULL);
    char *contents = NULL;
    gsize length = 0;
    gboolean ok = g_file_get_contents(path, &contents, &length, NULL);
    g_free(path);
    if (!ok) {
        g_free(contents);
        return NULL;
    }
    const char *text = contents;
    gsize text_len = length;
    if (text_len >= 3 && (guchar)text[0] == 0xef && (guchar)text[1] == 0xbb && (guchar)text[2] == 0xbf) {
        text += 3;
        text_len -= 3;
    }
    JVal *root = json_parse(text, text_len, NULL);
    g_free(contents);
    if (root == NULL || root->type != JV_OBJECT) {
        jval_free(root);
        return NULL;
    }
    GHashTable *messages = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    for (guint i = 0; i < root->keys->len; i++) {
        JVal *entry = g_ptr_array_index(root->items, i);
        if (entry == NULL || entry->type != JV_OBJECT) continue;
        const char *message = jv_string(jv_get(entry, "message"));
        if (message == NULL) continue;
        const char *key = g_ptr_array_index(root->keys, i);
        g_hash_table_replace(messages, g_ascii_strdown(key, -1), g_strdup(message));
    }
    jval_free(root);
    return messages;
}

static char *localize_manifest_string(const char *value, GHashTable *messages) {
    if (value == NULL || messages == NULL) return g_strdup(value != NULL ? value : "");
    GString *out = g_string_new(NULL);
    const char *p = value;
    while (*p != '\0') {
        const char *start = strstr(p, "__MSG_");
        if (start == NULL) {
            g_string_append(out, p);
            break;
        }
        g_string_append_len(out, p, start - p);
        const char *key_start = start + 6;
        const char *end = strstr(key_start, "__");
        if (end == NULL) {
            g_string_append(out, start);
            break;
        }
        char *key = g_strndup(key_start, end - key_start);
        char *lower = g_ascii_strdown(key, -1);
        g_free(key);
        const char *message = g_hash_table_lookup(messages, lower);
        g_free(lower);
        if (message != NULL) {
            // Chrome messages write a literal '$' as "$$".
            for (const char *m = message; *m != '\0'; m++) {
                if (m[0] == '$' && m[1] == '$') {
                    g_string_append_c(out, '$');
                    m++;
                } else {
                    g_string_append_c(out, *m);
                }
            }
        } else {
            g_string_append_len(out, start, (end + 2) - start);
        }
        p = end + 2;
    }
    return g_string_free(out, FALSE);
}

gboolean extension_manifest_parse(const char *dir, Extension **out, GError **error) {
    if (out != NULL) *out = NULL;
    if (dir == NULL || dir[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "extension folder is empty");
        return FALSE;
    }
    if (!g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "not a folder: %s", dir);
        return FALSE;
    }
    char *canonical = g_canonicalize_filename(dir, NULL);
    char *manifest_path = g_build_filename(canonical, "manifest.json", NULL);
    char *contents = NULL;
    gsize length = 0;
    GError *read_error = NULL;
    if (!g_file_get_contents(manifest_path, &contents, &length, &read_error)) {
        g_set_error(error, G_IO_ERROR, read_error->code, "cannot read manifest.json: %s",
                    read_error->message);
        g_error_free(read_error);
        g_free(manifest_path);
        g_free(canonical);
        return FALSE;
    }
    // Strip a UTF-8 BOM if present.
    const char *text = contents;
    gsize text_len = length;
    if (text_len >= 3 && (guchar)text[0] == 0xef && (guchar)text[1] == 0xbb && (guchar)text[2] == 0xbf) {
        text += 3;
        text_len -= 3;
    }
    JVal *root = json_parse(text, text_len, error);
    char *manifest_copy = g_strndup(text, text_len);
    g_free(contents);
    g_free(manifest_path);
    if (root == NULL) {
        g_free(manifest_copy);
        g_free(canonical);
        return FALSE;
    }
    if (root->type != JV_OBJECT) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest.json must be an object");
        jval_free(root);
        g_free(manifest_copy);
        g_free(canonical);
        return FALSE;
    }
    Extension *ext = g_new0(Extension, 1);
    ext->path = canonical;
    ext->manifest_json = manifest_copy;
    GHashTable *messages = NULL;
    ext->permissions = new_string_array();
    ext->host_permissions = new_string_array();
    ext->content_scripts = g_ptr_array_new_with_free_func(content_script_free);
    ext->background_scripts = new_string_array();
    ext->enabled = TRUE;
    gboolean ok = FALSE;
    int mv = jv_int(jv_get(root, "manifest_version"), 0);
    if (mv != 2 && mv != 3) {
        if (mv == 0)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest.json: missing manifest_version");
        else
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest.json: unsupported manifest_version %d", mv);
        goto done;
    }
    ext->manifest_version = mv;
    const char *name = jv_string(jv_get(root, "name"));
    const char *version = jv_string(jv_get(root, "version"));
    if (name == NULL || name[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest.json: missing name");
        goto done;
    }
    if (version == NULL || version[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest.json: missing version");
        goto done;
    }
    const char *default_locale = jv_string(jv_get(root, "default_locale"));
    messages = load_locale_messages(ext->path,
                                    default_locale != NULL && default_locale[0] != '\0'
                                        ? default_locale
                                        : "en");
    if (messages == NULL && default_locale != NULL && strcmp(default_locale, "en") != 0)
        messages = load_locale_messages(ext->path, "en");
    ext->name = localize_manifest_string(name, messages);
    ext->version = g_strdup(version);
    const char *short_name = jv_string(jv_get(root, "short_name"));
    char *raw_short_name = g_strdup(short_name && short_name[0] ? short_name : name);
    ext->short_name = localize_manifest_string(raw_short_name, messages);
    g_free(raw_short_name);
    const char *description = jv_string(jv_get(root, "description"));
    ext->description = localize_manifest_string(description ? description : "", messages);
    if (ext->name == NULL || ext->name[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest.json: missing name");
        goto done;
    }

    // MV2 may put host patterns in "permissions"; keep them in host_permissions.
    JVal *perms = jv_get(root, "permissions");
    if (perms != NULL && perms->type != JV_ARRAY) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "manifest permissions must be an array");
        goto done;
    }
    if (perms != NULL) {
        for (guint i = 0; i < perms->items->len; i++) {
            const char *p = jv_string(g_ptr_array_index(perms->items, i));
            if (p == NULL || p[0] == '\0') {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "manifest permissions entry %u must be a string", i);
                goto done;
            }
            if (strcmp(p, "<all_urls>") == 0 || strstr(p, "://") != NULL)
                g_ptr_array_add(ext->host_permissions, g_strdup(p));
            else
                g_ptr_array_add(ext->permissions, g_strdup(p));
        }
    }
    if (!parse_string_list(jv_get(root, "host_permissions"), ext->host_permissions, TRUE,
                           "host_permissions", error))
        goto done;
    if (!parse_content_scripts(jv_get(root, "content_scripts"), ext->content_scripts, error))
        goto done;

    JVal *action = jv_get(root, "action");
    if (action == NULL && ext->manifest_version == 2) action = jv_get(root, "browser_action");
    if (action != NULL && action->type == JV_OBJECT) {
        const char *popup = jv_string(jv_get(action, "default_popup"));
        if (popup != NULL && popup[0] != '\0') {
            if (!safe_rel_path(popup)) {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "manifest action.default_popup has an unsafe path");
                goto done;
            }
            ext->popup = g_strdup(popup);
        }
        const char *title = jv_string(jv_get(action, "default_title"));
        if (title != NULL && title[0] != '\0') ext->action_title = localize_manifest_string(title, messages);
    }
    const char *options_page = jv_string(jv_get(root, "options_page"));
    if (options_page == NULL) options_page = jv_string(jv_get(jv_get(root, "options_ui"), "page"));
    if (options_page != NULL && options_page[0] != '\0') {
        if (!safe_rel_path(options_page)) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "manifest options page has an unsafe path");
            goto done;
        }
        ext->options_page = g_strdup(options_page);
    }
    JVal *background = jv_get(root, "background");
    if (background != NULL && background->type == JV_OBJECT) {
        const char *worker = jv_string(jv_get(background, "service_worker"));
        if (worker != NULL && worker[0] != '\0') {
            if (!safe_rel_path(worker)) {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "manifest background.service_worker has an unsafe path");
                goto done;
            }
            ext->background_worker = g_strdup(worker);
        }
        if (!parse_string_list(jv_get(background, "scripts"), ext->background_scripts, FALSE,
                               "background.scripts", error))
            goto done;
        const char *bg_type = jv_string(jv_get(background, "type"));
        ext->background_module = bg_type != NULL && strcmp(bg_type, "module") == 0;
    }
    ext->id = extension_id_for_path(ext->path);
    ok = TRUE;
done:
    if (!ok && messages != NULL) {
        g_hash_table_unref(messages);
        messages = NULL;
    }
    ext->messages = messages;
    jval_free(root);
    if (!ok) {
        extension_free(ext);
        return FALSE;
    }
    if (out != NULL) *out = ext;
    else extension_free(ext);
    return TRUE;
}

void extension_free(Extension *ext) {
    if (ext == NULL) return;
    g_free(ext->id);
    g_free(ext->path);
    g_free(ext->name);
    g_free(ext->short_name);
    g_free(ext->version);
    g_free(ext->description);
    if (ext->permissions != NULL) g_ptr_array_unref(ext->permissions);
    if (ext->host_permissions != NULL) g_ptr_array_unref(ext->host_permissions);
    if (ext->content_scripts != NULL) g_ptr_array_unref(ext->content_scripts);
    if (ext->background_scripts != NULL) g_ptr_array_unref(ext->background_scripts);
    if (ext->messages != NULL) g_hash_table_unref(ext->messages);
    g_free(ext->popup);
    g_free(ext->options_page);
    g_free(ext->action_title);
    g_free(ext->background_worker);
    g_free(ext->manifest_json);
    g_free(ext->crx_note);
    g_free(ext->crx_id);
    g_free(ext);
}

void extension_set_id(Extension *ext, const char *id) {
    if (ext == NULL || id == NULL || id[0] == '\0') return;
    g_free(ext->id);
    ext->id = g_strdup(id);
}

char *extension_permission_summary(const Extension *ext) {
    if (ext == NULL) return g_strdup("");
    GString *out = g_string_new(NULL);
    if (ext->permissions->len > 0) {
        g_string_append(out, "Permissions: ");
        for (guint i = 0; i < ext->permissions->len; i++) {
            if (i > 0) g_string_append(out, ", ");
            g_string_append(out, g_ptr_array_index(ext->permissions, i));
        }
        g_string_append_c(out, '\n');
    }
    if (ext->host_permissions->len > 0) {
        g_string_append(out, "Host access: ");
        for (guint i = 0; i < ext->host_permissions->len; i++) {
            if (i > 0) g_string_append(out, ", ");
            g_string_append(out, g_ptr_array_index(ext->host_permissions, i));
        }
        g_string_append_c(out, '\n');
    }
    GPtrArray *seen = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < ext->content_scripts->len; i++) {
        ExtContentScript *script = g_ptr_array_index(ext->content_scripts, i);
        for (guint j = 0; j < script->matches->len; j++) {
            const char *m = g_ptr_array_index(script->matches, j);
            gboolean dup = FALSE;
            for (guint k = 0; k < seen->len; k++) {
                if (strcmp(g_ptr_array_index(seen, k), m) == 0) {
                    dup = TRUE;
                    break;
                }
            }
            if (!dup) g_ptr_array_add(seen, g_strdup(m));
        }
    }
    if (seen->len > 0) {
        g_string_append(out, "Content scripts run on: ");
        for (guint i = 0; i < seen->len; i++) {
            if (i > 0) g_string_append(out, ", ");
            g_string_append(out, g_ptr_array_index(seen, i));
        }
        g_string_append_c(out, '\n');
    }
    g_ptr_array_unref(seen);
    if (out->len == 0) g_string_append(out, "No special permissions requested.\n");
    if (ext->background_worker != NULL || ext->background_scripts->len > 0)
        g_string_append(out, "Note: the background script runs in a hidden WebView with a "
                             "ServiceWorkerGlobalScope-style shim (not a real network-intercepting "
                             "Service Worker).\n");
    if (out->len > 0 && out->str[out->len - 1] == '\n')
        g_string_truncate(out, out->len - 1);
    return g_string_free(out, FALSE);
}

// ── chrome.* shim and content-script assembly ──────────────────────────────

static char *ext_detect_language(void) {
    const char *names[] = {"SEARCH_LANG", "LC_ALL", "LC_MESSAGES", "LANGUAGE", "LANG", NULL};
    for (int i = 0; names[i] != NULL; i++) {
        const char *value = g_getenv(names[i]);
        if (value == NULL || value[0] == '\0') continue;
        if (!g_ascii_isalpha(value[0]) || !g_ascii_isalpha(value[1])) continue;
        char lang[3] = {g_ascii_tolower(value[0]), g_ascii_tolower(value[1]), '\0'};
        if (strcmp(lang, "de") == 0) return g_strdup("de-DE");
        if (strcmp(lang, "en") == 0) return g_strdup("en-US");
        if (strcmp(lang, "fr") == 0) return g_strdup("fr-FR");
        if (strcmp(lang, "es") == 0) return g_strdup("es-ES");
        if (strcmp(lang, "it") == 0) return g_strdup("it-IT");
        if (strcmp(lang, "nl") == 0) return g_strdup("nl-NL");
        return g_strdup(lang);
    }
    return g_strdup("en-US");
}

static char *ext_shim_config_json(const Extension *ext, gboolean worker, gboolean install_global) {
    const char *ext_id = ext != NULL && ext->id != NULL ? ext->id : "";
    const char *ext_name = ext != NULL && ext->name != NULL ? ext->name : "";
    char *qid = extensions_json_quote(ext_id);
    char *qname = extensions_json_quote(ext_name);
    char *qmanifest = extensions_json_quote(
        ext != NULL && ext->manifest_json != NULL ? ext->manifest_json : "{}");
    char *base = g_strdup_printf("chrome-extension://%s/", ext_id);
    char *qbase = extensions_json_quote(base);
    g_free(base);
    char *language = ext_detect_language();
    char *qlang = extensions_json_quote(language);
    g_free(language);
    GString *out = g_string_new("{");
    g_string_append_printf(out,
        "\"id\":%s,\"name\":%s,\"base\":%s,\"worker\":%s,\"installGlobal\":%s,\"manifest\":%s,\"language\":%s,",
        qid, qname, qbase, worker ? "true" : "false", install_global ? "true" : "false", qmanifest, qlang);
#if defined(__aarch64__)
    g_string_append(out, "\"arch\":\"arm64\",\"nacl_arch\":\"arm64\",");
#else
    g_string_append(out, "\"arch\":\"x86_64\",\"nacl_arch\":\"x86-64\",");
#endif
    g_string_append(out, "\"i18n\":{");
    if (ext != NULL && ext->messages != NULL) {
        GList *keys = g_hash_table_get_keys(ext->messages);
        keys = g_list_sort(keys, (GCompareFunc)g_strcmp0);
        gboolean first = TRUE;
        for (GList *l = keys; l != NULL; l = l->next) {
            const char *key = l->data;
            const char *value = g_hash_table_lookup(ext->messages, key);
            if (value == NULL) continue;
            char *qkey = extensions_json_quote(key);
            char *qvalue = extensions_json_quote(value);
            if (!first) g_string_append_c(out, ',');
            first = FALSE;
            g_string_append_printf(out, "%s:%s", qkey, qvalue);
            g_free(qkey);
            g_free(qvalue);
        }
        g_list_free(keys);
    }
    g_string_append(out, "}}");
    g_free(qid);
    g_free(qname);
    g_free(qmanifest);
    g_free(qbase);
    g_free(qlang);
    return g_string_free(out, FALSE);
}

static const char *ext_shim_template(void) {
    static char *shim_template = NULL;
    if (shim_template == NULL) {
        GBytes *bytes = g_resources_lookup_data("/app/search/extension-shim.js",
                                                G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
        if (bytes != NULL) {
            gsize size = 0;
            const char *data = g_bytes_get_data(bytes, &size);
            shim_template = g_strndup(data, size);
            g_bytes_unref(bytes);
        }
    }
    if (shim_template == NULL) {
        g_warning("search: extension-shim.js resource is missing");
        return "";
    }
    return shim_template;
}

static char *chrome_shim_js(const Extension *ext, gboolean install_global, gboolean worker) {
    const char *tmpl = ext_shim_template();
    const char *marker = "/*__SEARCH_EXT_CONFIG__*/null";
    const char *at = strstr(tmpl, marker);
    if (at == NULL) return g_strdup(tmpl);
    char *config = ext_shim_config_json(ext, worker, install_global);
    GString *out = g_string_new_len(tmpl, (gssize)(at - tmpl));
    g_string_append(out, config);
    g_string_append(out, at + strlen(marker));
    g_free(config);
    return g_string_free(out, FALSE);
}

char *extensions_chrome_shim_js(const Extension *ext) {
    // Extension pages (options/popup) use the shim as window.chrome directly.
    return chrome_shim_js(ext, TRUE, FALSE);
}

char *extensions_content_shim_js(const Extension *ext) {
    return chrome_shim_js(ext, FALSE, FALSE);
}

char *extensions_service_worker_shim_js(const Extension *ext) {
    return chrome_shim_js(ext, TRUE, TRUE);
}

char *extensions_background_html(const Extension *ext) {
    if (ext == NULL) return NULL;
    gboolean has_worker = ext->background_worker != NULL && ext->background_worker[0] != '\0';
    gboolean has_scripts = ext->background_scripts != NULL && ext->background_scripts->len > 0;
    if (!has_worker && !has_scripts) return NULL;
    GString *html = g_string_new(
        "<!doctype html>\n<html><head><meta charset=\"utf-8\"><title>background</title></head><body>\n");
    if (has_worker) {
        char *escaped = g_markup_escape_text(ext->background_worker, -1);
        g_string_append_printf(html, "<script%s src=\"chrome-extension://%s/%s\"></script>\n",
                               ext->background_module ? " type=\"module\"" : "", ext->id, escaped);
        g_free(escaped);
    } else {
        for (guint i = 0; i < ext->background_scripts->len; i++) {
            const char *script = g_ptr_array_index(ext->background_scripts, i);
            char *escaped = g_markup_escape_text(script, -1);
            g_string_append_printf(html, "<script src=\"chrome-extension://%s/%s\"></script>\n", ext->id,
                                   escaped);
            g_free(escaped);
        }
    }
    g_string_append(html, "</body></html>\n");
    return g_string_free(html, FALSE);
}

gboolean extension_read_file(const Extension *ext, const char *rel_path, char **out,
                             GError **error) {
    if (!safe_rel_path(rel_path)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "unsafe extension path: %s",
                    rel_path ? rel_path : "(null)");
        return FALSE;
    }
    char *full = g_build_filename(ext->path, rel_path, NULL);
    char *contents = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    gboolean ok = g_file_get_contents(full, &contents, &len, &read_error);
    if (!ok) {
        g_set_error(error, G_IO_ERROR, read_error->code, "%s: %s", rel_path, read_error->message);
        g_error_free(read_error);
        g_free(full);
        return FALSE;
    }
    if (len > 8 * 1024 * 1024) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_TOO_MANY_OPEN_FILES, "%s: file too large", rel_path);
        g_free(contents);
        g_free(full);
        return FALSE;
    }
    g_free(full);
    *out = contents;
    return TRUE;
}

char *extension_content_script_source(const Extension *ext, const ExtContentScript *script,
                                      GError **error) {
    if (ext == NULL || script == NULL) return NULL;
    if (script->js->len == 0 && script->css->len == 0) return NULL;
    // "world": "MAIN" runs in the page world without extension APIs; the
    // default isolated world gets its own chrome.* object per extension.
    gboolean main_world = script->world != NULL && strcmp(script->world, "MAIN") == 0;
    GString *out = g_string_new(NULL);
    if (!main_world) g_string_append(out, "(function(chrome){\n");
    for (guint i = 0; i < script->js->len; i++) {
        const char *path = g_ptr_array_index(script->js, i);
        char *source = NULL;
        if (!extension_read_file(ext, path, &source, error)) {
            g_string_free(out, TRUE);
            return NULL;
        }
        g_string_append(out, "// ");
        g_string_append(out, path);
        g_string_append_c(out, '\n');
        g_string_append(out, source);
        g_string_append(out, "\n;\n");
        g_free(source);
    }
    if (script->css->len > 0) {
        GString *css = g_string_new(NULL);
        for (guint i = 0; i < script->css->len; i++) {
            const char *path = g_ptr_array_index(script->css, i);
            char *source = NULL;
            if (!extension_read_file(ext, path, &source, error)) {
                g_string_free(css, TRUE);
                g_string_free(out, TRUE);
                return NULL;
            }
            g_string_append(css, source);
            g_string_append_c(css, '\n');
            g_free(source);
        }
        char *quoted_css = js_quote_string(css->str);
        guint hash = g_str_hash(css->str);
        char *quoted_id = js_quote_string(ext->id);
        char *quoted_style_id = NULL;
        char *style_id = g_strdup_printf("search-ext-css-%s-%u", ext->id, hash);
        quoted_style_id = js_quote_string(style_id);
        g_string_append_printf(out,
            "(function(){var css=%s;var sid=%s;var s=document.getElementById(sid);"
            "if(!s){s=document.createElement('style');s.id=sid;s.setAttribute('data-search-ext',%s);"
            "(document.head||document.documentElement).appendChild(s);}s.textContent=css;})();\n",
            quoted_css, quoted_style_id, quoted_id);
        g_free(style_id);
        g_free(quoted_style_id);
        g_free(quoted_css);
        g_free(quoted_id);
        g_string_free(css, TRUE);
    }
    // Each content script gets its own chrome.* object as the local `chrome`
    // binding, so several extensions on one page (or a page that defines its
    // own chrome global) cannot steal each other's id, getURL base or storage.
    // It stays local: the page and MAIN-world scripts must not see a shim.
    if (!main_world) {
        char *shim = chrome_shim_js(ext, FALSE, FALSE);
        g_string_append(out, "\n}).call(window, ");
        g_string_append(out, shim);
        g_string_append(out, ");\n");
        g_free(shim);
    }
    return g_string_free(out, FALSE);
}

// ── persistent extension storage ────────────────────────────────────────────

struct ExtensionStorage {
    char *path;
    GKeyFile *file;
};

ExtensionStorage *extension_storage_open(const char *path) {
    ExtensionStorage *storage = g_new0(ExtensionStorage, 1);
    storage->path = g_strdup(path);
    storage->file = g_key_file_new();
    if (path != NULL && g_file_test(path, G_FILE_TEST_EXISTS))
        g_key_file_load_from_file(storage->file, path, G_KEY_FILE_NONE, NULL);
    return storage;
}

void extension_storage_free(ExtensionStorage *storage) {
    if (storage == NULL) return;
    g_free(storage->path);
    if (storage->file != NULL) g_key_file_free(storage->file);
    g_free(storage);
}

static char *b64_encode_string(const char *text) {
    return g_base64_encode((const guchar *)(text ? text : ""), strlen(text ? text : ""));
}

static char *b64_decode_string(const char *encoded) {
    gsize len = 0;
    guchar *decoded = g_base64_decode(encoded, &len);
    char *out = g_strndup((const char *)decoded, len);
    g_free(decoded);
    return out;
}

// Key names must be valid GKeyFile keys, so arbitrary storage keys are stored
// as hex (alphanumeric, no escaping needed).
static char *hex_encode_string(const char *text) {
    const guchar *p = (const guchar *)(text ? text : "");
    gsize len = strlen((const char *)p);
    char *out = g_malloc0(len * 2 + 1);
    for (gsize i = 0; i < len; i++) g_snprintf(out + i * 2, 3, "%02x", p[i]);
    return out;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static char *hex_decode_string(const char *encoded) {
    if (encoded == NULL) return NULL;
    gsize len = strlen(encoded);
    if (len % 2 != 0) return NULL;
    char *out = g_malloc0(len / 2 + 1);
    for (gsize i = 0; i < len / 2; i++) {
        int hi = hex_digit(encoded[i * 2]);
        int lo = hex_digit(encoded[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            g_free(out);
            return NULL;
        }
        out[i] = (char)((hi << 4) | lo);
    }
    return out;
}

char *extension_storage_get(ExtensionStorage *storage, const char *ext_id, const char *key) {
    if (storage == NULL || ext_id == NULL || key == NULL) return NULL;
    char *encoded_key = hex_encode_string(key);
    char *value = NULL;
    if (g_key_file_has_group(storage->file, ext_id) &&
        g_key_file_has_key(storage->file, ext_id, encoded_key, NULL)) {
        char *raw = g_key_file_get_value(storage->file, ext_id, encoded_key, NULL);
        if (raw != NULL) {
            value = b64_decode_string(raw);
            g_free(raw);
        }
    }
    g_free(encoded_key);
    return value;
}

gboolean extension_storage_save(ExtensionStorage *storage, GError **error) {
    if (storage == NULL || storage->path == NULL) return FALSE;
    char *dir = g_path_get_dirname(storage->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    gsize len = 0;
    char *data = g_key_file_to_data(storage->file, &len, NULL);
    GError *write_error = NULL;
    gboolean ok = g_file_set_contents(storage->path, data, (gssize)len, &write_error);
    g_free(data);
    if (!ok && write_error != NULL) {
        g_propagate_error(error, write_error);
    }
    return ok;
}

gboolean extension_storage_set(ExtensionStorage *storage, const char *ext_id, const char *key,
                               const char *json) {
    if (storage == NULL || ext_id == NULL || key == NULL || json == NULL) return FALSE;
    char *encoded_key = hex_encode_string(key);
    char *encoded_value = b64_encode_string(json);
    g_key_file_set_value(storage->file, ext_id, encoded_key, encoded_value);
    g_free(encoded_key);
    g_free(encoded_value);
    return extension_storage_save(storage, NULL);
}

gboolean extension_storage_remove(ExtensionStorage *storage, const char *ext_id, const char *key) {
    if (storage == NULL || ext_id == NULL || key == NULL) return FALSE;
    char *encoded_key = hex_encode_string(key);
    if (g_key_file_has_group(storage->file, ext_id) &&
        g_key_file_has_key(storage->file, ext_id, encoded_key, NULL))
        g_key_file_remove_key(storage->file, ext_id, encoded_key, NULL);
    g_free(encoded_key);
    return extension_storage_save(storage, NULL);
}

gboolean extension_storage_clear(ExtensionStorage *storage, const char *ext_id) {
    if (storage == NULL || ext_id == NULL) return FALSE;
    if (g_key_file_has_group(storage->file, ext_id))
        g_key_file_remove_group(storage->file, ext_id, NULL);
    return extension_storage_save(storage, NULL);
}

static gint extension_key_compare(gconstpointer a, gconstpointer b) {
    return g_strcmp0(*(const char *const *)a, *(const char *const *)b);
}

char **extension_storage_keys(ExtensionStorage *storage, const char *ext_id) {
    if (storage == NULL || ext_id == NULL) {
        return g_new0(char *, 1);
    }
    if (!g_key_file_has_group(storage->file, ext_id)) return g_new0(char *, 1);
    gsize n = 0;
    char **encoded = g_key_file_get_keys(storage->file, ext_id, &n, NULL);
    if (encoded == NULL) return g_new0(char *, 1);
    GPtrArray *keys = g_ptr_array_new();
    for (gsize i = 0; i < n; i++) {
        char *decoded = hex_decode_string(encoded[i]);
        if (decoded != NULL) g_ptr_array_add(keys, decoded);
    }
    g_strfreev(encoded);
    g_ptr_array_sort(keys, extension_key_compare);
    g_ptr_array_add(keys, NULL);
    return (char **)g_ptr_array_free(keys, FALSE);
}

// ── installed extensions registry ───────────────────────────────────────────

struct ExtensionsStore {
    char *path;
    GPtrArray *items; // Extension*
};

ExtensionsStore *extensions_store_open(const char *registry_path) {
    ExtensionsStore *store = g_new0(ExtensionsStore, 1);
    store->path = g_strdup(registry_path);
    store->items = g_ptr_array_new_with_free_func((GDestroyNotify)extension_free);
    if (registry_path == NULL || !g_file_test(registry_path, G_FILE_TEST_EXISTS)) return store;
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_file(file, registry_path, G_KEY_FILE_NONE, NULL)) {
        g_key_file_free(file);
        return store;
    }
    gsize n_groups = 0;
    char **groups = g_key_file_get_groups(file, &n_groups);
    for (gsize i = 0; i < n_groups; i++) {
        if (!g_str_has_prefix(groups[i], "extension:")) continue;
        const char *id = groups[i] + strlen("extension:");
        if (id[0] == '\0') continue;
        char *path = g_key_file_get_string(file, groups[i], "path", NULL);
        if (path == NULL || path[0] == '\0') {
            g_free(path);
            continue;
        }
        Extension *ext = NULL;
        GError *parse_error = NULL;
        if (!extension_manifest_parse(path, &ext, &parse_error)) {
            g_free(path);
            if (parse_error != NULL) g_error_free(parse_error);
            continue;
        }
        g_free(path);
        extension_set_id(ext, id);
        ext->enabled = g_key_file_has_key(file, groups[i], "enabled", NULL)
                           ? g_key_file_get_boolean(file, groups[i], "enabled", NULL)
                           : TRUE;
        ext->from_crx = g_key_file_has_key(file, groups[i], "from-crx", NULL)
                            ? g_key_file_get_boolean(file, groups[i], "from-crx", NULL)
                            : FALSE;
        char *crx_note = g_key_file_get_string(file, groups[i], "crx-note", NULL);
        if (crx_note != NULL && crx_note[0] != '\0') {
            g_free(ext->crx_note);
            ext->crx_note = crx_note;
        } else {
            g_free(crx_note);
        }
        char *crx_id = g_key_file_get_string(file, groups[i], "crx-id", NULL);
        if (crx_id != NULL && crx_id[0] != '\0') {
            g_free(ext->crx_id);
            ext->crx_id = crx_id;
        } else {
            g_free(crx_id);
        }
        g_ptr_array_add(store->items, ext);
    }
    g_strfreev(groups);
    g_key_file_free(file);
    return store;
}

void extensions_store_free(ExtensionsStore *store) {
    if (store == NULL) return;
    g_free(store->path);
    if (store->items != NULL) g_ptr_array_unref(store->items);
    g_free(store);
}

guint extensions_store_count(const ExtensionsStore *store) {
    return store != NULL ? store->items->len : 0;
}

Extension *extensions_store_at(const ExtensionsStore *store, guint index) {
    if (store == NULL || index >= store->items->len) return NULL;
    return g_ptr_array_index(store->items, index);
}

Extension *extensions_store_find(const ExtensionsStore *store, const char *id) {
    if (store == NULL || id == NULL) return NULL;
    for (guint i = 0; i < store->items->len; i++) {
        Extension *ext = g_ptr_array_index(store->items, i);
        if (g_strcmp0(ext->id, id) == 0) return ext;
    }
    return NULL;
}

gboolean extensions_store_save(ExtensionsStore *store, GError **error) {
    if (store == NULL || store->path == NULL) return FALSE;
    GKeyFile *file = g_key_file_new();
    for (guint i = 0; i < store->items->len; i++) {
        Extension *ext = g_ptr_array_index(store->items, i);
        char *group = g_strdup_printf("extension:%s", ext->id);
        g_key_file_set_string(file, group, "path", ext->path);
        g_key_file_set_boolean(file, group, "enabled", ext->enabled);
        if (ext->from_crx) g_key_file_set_boolean(file, group, "from-crx", TRUE);
        if (ext->crx_id != NULL) g_key_file_set_string(file, group, "crx-id", ext->crx_id);
        if (ext->crx_note != NULL) g_key_file_set_string(file, group, "crx-note", ext->crx_note);
        g_free(group);
    }
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    char *dir = g_path_get_dirname(store->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *write_error = NULL;
    gboolean ok = g_file_set_contents(store->path, data, (gssize)len, &write_error);
    g_free(data);
    if (!ok && write_error != NULL) g_propagate_error(error, write_error);
    return ok;
}

gboolean extensions_store_add(ExtensionsStore *store, Extension *ext, GError **error) {
    if (store == NULL) {
        extension_free(ext);
        return FALSE;
    }
    if (ext == NULL || ext->id == NULL || ext->id[0] == '\0') {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "extension has no id");
        extension_free(ext);
        return FALSE;
    }
    for (guint i = 0; i < store->items->len; i++) {
        Extension *existing = g_ptr_array_index(store->items, i);
        if (g_strcmp0(existing->id, ext->id) == 0) {
            g_ptr_array_index(store->items, i) = ext;
            extension_free(existing);
            return extensions_store_save(store, error);
        }
    }
    g_ptr_array_add(store->items, ext);
    return extensions_store_save(store, error);
}

gboolean extensions_store_remove(ExtensionsStore *store, const char *id) {
    if (store == NULL || id == NULL) return FALSE;
    for (guint i = 0; i < store->items->len; i++) {
        Extension *ext = g_ptr_array_index(store->items, i);
        if (g_strcmp0(ext->id, id) == 0) {
            g_ptr_array_remove_index(store->items, i);
            return extensions_store_save(store, NULL);
        }
    }
    return FALSE;
}

gboolean extensions_store_set_enabled(ExtensionsStore *store, const char *id, gboolean enabled) {
    Extension *ext = extensions_store_find(store, id);
    if (ext == NULL) return FALSE;
    ext->enabled = enabled;
    return extensions_store_save(store, NULL);
}

gboolean extensions_store_reload(ExtensionsStore *store, const char *id, GError **error) {
    if (store == NULL || id == NULL) return FALSE;
    for (guint i = 0; i < store->items->len; i++) {
        Extension *old = g_ptr_array_index(store->items, i);
        if (g_strcmp0(old->id, id) != 0) continue;
        Extension *fresh = NULL;
        if (!extension_manifest_parse(old->path, &fresh, error)) return FALSE;
        extension_set_id(fresh, old->id);
        fresh->enabled = old->enabled;
        fresh->from_crx = old->from_crx;
        if (old->crx_id != NULL) {
            g_free(fresh->crx_id);
            fresh->crx_id = g_strdup(old->crx_id);
        }
        if (old->crx_note != NULL) {
            g_free(fresh->crx_note);
            fresh->crx_note = g_strdup(old->crx_note);
        }
        g_ptr_array_index(store->items, i) = fresh;
        extension_free(old);
        return extensions_store_save(store, error);
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "no extension with id %s", id);
    return FALSE;
}

// ── CRX2 / CRX3 containers ──────────────────────────────────────────────────

void crx_info_free(CrxInfo *info) {
    if (info == NULL) return;
    g_free(info->signature_algorithm);
    g_free(info->crx_id);
    g_free(info->payload_sha256);
    g_free(info);
}

static guint32 read_le32(const guint8 *p) {
    return (guint32)p[0] | ((guint32)p[1] << 8) | ((guint32)p[2] << 16) | ((guint32)p[3] << 24);
}

static gboolean pb_varint(const guint8 *data, gsize len, gsize *pos, guint64 *out) {
    guint64 value = 0;
    int shift = 0;
    while (*pos < len && shift <= 63) {
        guint8 byte = data[(*pos)++];
        value |= ((guint64)(byte & 0x7f)) << shift;
        if ((byte & 0x80) == 0) {
            *out = value;
            return TRUE;
        }
        shift += 7;
    }
    return FALSE;
}

static gboolean pb_skip_field(const guint8 *data, gsize len, gsize *pos, guint wire) {
    guint64 value = 0;
    if (wire == 0) return pb_varint(data, len, pos, &value);
    if (wire == 1) {
        if (*pos + 8 > len) return FALSE;
        *pos += 8;
        return TRUE;
    }
    if (wire == 2) {
        if (!pb_varint(data, len, pos, &value) || value > len - *pos) return FALSE;
        *pos += (gsize)value;
        return TRUE;
    }
    if (wire == 5) {
        if (*pos + 4 > len) return FALSE;
        *pos += 4;
        return TRUE;
    }
    return FALSE;
}

static gboolean pb_read_bytes(const guint8 *data, gsize len, gsize *pos, const guint8 **out,
                              gsize *out_len) {
    guint64 size = 0;
    if (!pb_varint(data, len, pos, &size) || size > len - *pos) return FALSE;
    *out = data + *pos;
    *out_len = (gsize)size;
    *pos += (gsize)size;
    return TRUE;
}

static gboolean parse_asymmetric_proof(const guint8 *data, gsize len, GBytes **pubkey, GBytes **sig,
                                       gboolean *complete) {
    *pubkey = NULL;
    *sig = NULL;
    *complete = FALSE;
    gsize pos = 0;
    const guint8 *key = NULL;
    gsize key_len = 0;
    const guint8 *signature = NULL;
    gsize sig_len = 0;
    while (pos < len) {
        guint64 tag = 0;
        if (!pb_varint(data, len, &pos, &tag)) return FALSE;
        guint field = (guint)(tag >> 3);
        guint wire = (guint)(tag & 7);
        if (field == 1 && wire == 2) {
            if (!pb_read_bytes(data, len, &pos, &key, &key_len)) return FALSE;
        } else if (field == 2 && wire == 2) {
            if (!pb_read_bytes(data, len, &pos, &signature, &sig_len)) return FALSE;
        } else if (!pb_skip_field(data, len, &pos, wire)) {
            return FALSE;
        }
    }
    if (key != NULL && key_len > 0) *pubkey = g_bytes_new(key, key_len);
    if (signature != NULL && sig_len > 0) *sig = g_bytes_new(signature, sig_len);
    *complete = key != NULL && key_len > 0 && signature != NULL && sig_len > 0;
    return TRUE;
}

static gboolean parse_signed_header_data(const guint8 *data, gsize len, guint8 crx_id[16],
                                         gboolean *found) {
    gsize pos = 0;
    *found = FALSE;
    while (pos < len) {
        guint64 tag = 0;
        if (!pb_varint(data, len, &pos, &tag)) return FALSE;
        guint field = (guint)(tag >> 3);
        guint wire = (guint)(tag & 7);
        if (field == 1 && wire == 2) {
            const guint8 *bytes = NULL;
            gsize bytes_len = 0;
            if (!pb_read_bytes(data, len, &pos, &bytes, &bytes_len)) return FALSE;
            if (bytes_len != 16) return FALSE;
            memcpy(crx_id, bytes, 16);
            *found = TRUE;
        } else if (!pb_skip_field(data, len, &pos, wire)) {
            return FALSE;
        }
    }
    return TRUE;
}

// ── CRX public-key parsing and signature verification (nettle) ──────────────

typedef struct {
    const guint8 *data;
    gsize len;
    gsize pos;
} CrxDer;

static gboolean crx_der_read(CrxDer *r, guint8 *tag, const guint8 **val, gsize *val_len) {
    if (r->pos + 2 > r->len) return FALSE;
    guint8 t = r->data[r->pos++];
    if ((t & 0x1f) == 0x1f) return FALSE; // multi-byte tags are not used here
    guint8 l = r->data[r->pos++];
    gsize len = 0;
    if ((l & 0x80) == 0) {
        len = l;
    } else {
        gsize n = l & 0x7f;
        if (n == 0 || n > 4 || r->pos + n > r->len) return FALSE;
        for (gsize i = 0; i < n; i++) len = (len << 8) | r->data[r->pos++];
    }
    if (len > r->len - r->pos) return FALSE;
    *tag = t;
    *val = r->data + r->pos;
    *val_len = len;
    r->pos += len;
    return TRUE;
}

static gboolean crx_der_integer_to_mpz(const guint8 *val, gsize len, mpz_t out) {
    if (len == 0 || (val[0] & 0x80) != 0) return FALSE; // negative INTEGER
    mpz_import(out, len, 1, 1, 1, 0, val);
    return TRUE;
}

// SubjectPublicKeyInfo with rsaEncryption: SEQUENCE { SEQUENCE { OID, NULL },
// BIT STRING { SEQUENCE { INTEGER n, INTEGER e } } }.
static gboolean crx_parse_rsa_spki(const guint8 *key, gsize len, mpz_t n, mpz_t e) {
    static const guint8 rsa_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01};
    CrxDer r = {key, len, 0};
    guint8 tag;
    const guint8 *seq;
    gsize seq_len;
    if (!crx_der_read(&r, &tag, &seq, &seq_len) || tag != 0x30 || r.pos != len) return FALSE;
    CrxDer outer = {seq, seq_len, 0};
    guint8 atag;
    const guint8 *alg;
    gsize alg_len;
    if (!crx_der_read(&outer, &atag, &alg, &alg_len) || atag != 0x30) return FALSE;
    CrxDer a = {alg, alg_len, 0};
    guint8 otag;
    const guint8 *oid;
    gsize oid_len;
    if (!crx_der_read(&a, &otag, &oid, &oid_len) || otag != 0x06) return FALSE;
    if (oid_len != sizeof rsa_oid || memcmp(oid, rsa_oid, sizeof rsa_oid) != 0) return FALSE;
    if (a.pos < a.len) {
        guint8 ntag;
        const guint8 *null_body;
        gsize null_len;
        if (!crx_der_read(&a, &ntag, &null_body, &null_len) || ntag != 0x05 || null_len != 0)
            return FALSE;
    }
    if (a.pos != a.len) return FALSE;
    guint8 btag;
    const guint8 *bits;
    gsize bits_len;
    if (!crx_der_read(&outer, &btag, &bits, &bits_len) || btag != 0x03 || bits_len < 2 ||
        bits[0] != 0)
        return FALSE;
    if (outer.pos != outer.len) return FALSE;
    CrxDer b = {bits + 1, bits_len - 1, 0};
    guint8 ktag;
    const guint8 *key_seq;
    gsize key_len;
    if (!crx_der_read(&b, &ktag, &key_seq, &key_len) || ktag != 0x30 || b.pos != b.len)
        return FALSE;
    CrxDer k = {key_seq, key_len, 0};
    guint8 ntag;
    const guint8 *nbytes;
    gsize nlen;
    if (!crx_der_read(&k, &ntag, &nbytes, &nlen) || ntag != 0x02) return FALSE;
    if (!crx_der_integer_to_mpz(nbytes, nlen, n)) return FALSE;
    guint8 etag;
    const guint8 *ebytes;
    gsize elen;
    if (!crx_der_read(&k, &etag, &ebytes, &elen) || etag != 0x02 || k.pos != k.len) return FALSE;
    if (!crx_der_integer_to_mpz(ebytes, elen, e)) return FALSE;
    return mpz_cmp_ui(n, 0) > 0 && mpz_cmp_ui(e, 1) > 0 && mpz_odd_p(e);
}

// SubjectPublicKeyInfo with id-ecPublicKey on prime256v1: BIT STRING holds the
// uncompressed point 0x04 || X(32) || Y(32).
static gboolean crx_parse_ec_spki(const guint8 *key, gsize len, struct ecc_point *pub) {
    static const guint8 ec_oid[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01};
    static const guint8 p256_oid[] = {0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07};
    CrxDer r = {key, len, 0};
    guint8 tag;
    const guint8 *seq;
    gsize seq_len;
    if (!crx_der_read(&r, &tag, &seq, &seq_len) || tag != 0x30 || r.pos != len) return FALSE;
    CrxDer outer = {seq, seq_len, 0};
    guint8 atag;
    const guint8 *alg;
    gsize alg_len;
    if (!crx_der_read(&outer, &atag, &alg, &alg_len) || atag != 0x30) return FALSE;
    CrxDer a = {alg, alg_len, 0};
    guint8 otag;
    const guint8 *oid;
    gsize oid_len;
    if (!crx_der_read(&a, &otag, &oid, &oid_len) || otag != 0x06) return FALSE;
    if (oid_len != sizeof ec_oid || memcmp(oid, ec_oid, sizeof ec_oid) != 0) return FALSE;
    guint8 ctag;
    const guint8 *curve;
    gsize curve_len;
    if (!crx_der_read(&a, &ctag, &curve, &curve_len) || ctag != 0x06) return FALSE;
    if (curve_len != sizeof p256_oid || memcmp(curve, p256_oid, sizeof p256_oid) != 0) return FALSE;
    if (a.pos != a.len) return FALSE;
    guint8 btag;
    const guint8 *bits;
    gsize bits_len;
    if (!crx_der_read(&outer, &btag, &bits, &bits_len) || btag != 0x03 || bits_len != 66 ||
        bits[0] != 0 || bits[1] != 0x04)
        return FALSE;
    if (outer.pos != outer.len) return FALSE;
    mpz_t x, y;
    mpz_inits(x, y, NULL);
    mpz_import(x, 32, 1, 1, 1, 0, bits + 2);
    mpz_import(y, 32, 1, 1, 1, 0, bits + 34);
    ecc_point_init(pub, nettle_get_secp_256r1());
    gboolean ok = ecc_point_set(pub, x, y) != 0;
    mpz_clears(x, y, NULL);
    if (!ok) ecc_point_clear(pub);
    return ok;
}

static gboolean crx_rsa_verify_digest(const guint8 *spki, gsize spki_len, gboolean sha256,
                                      const guint8 *digest, const guint8 *sig, gsize sig_len) {
    struct rsa_public_key key;
    rsa_public_key_init(&key);
    mpz_t n, e, s;
    mpz_inits(n, e, s, NULL);
    gboolean ok = FALSE;
    if (crx_parse_rsa_spki(spki, spki_len, n, e)) {
        mpz_set(key.n, n);
        mpz_set(key.e, e);
        if (rsa_public_key_prepare(&key) && mpz_sizeinbase(key.n, 2) >= 1024 &&
            key.size == sig_len) {
            mpz_import(s, sig_len, 1, 1, 1, 0, sig);
            if (mpz_cmp(s, key.n) < 0) {
                int verified = sha256 ? rsa_sha256_verify_digest(&key, digest, s)
                                      : rsa_sha1_verify_digest(&key, digest, s);
                ok = verified != 0;
            }
        }
    }
    rsa_public_key_clear(&key);
    mpz_clears(n, e, s, NULL);
    return ok;
}

static gboolean crx_parse_ecdsa_sig(const guint8 *sig, gsize len, mpz_t r, mpz_t s) {
    CrxDer rd = {sig, len, 0};
    guint8 tag;
    const guint8 *seq;
    gsize seq_len;
    if (!crx_der_read(&rd, &tag, &seq, &seq_len) || tag != 0x30 || rd.pos != len) return FALSE;
    CrxDer inner = {seq, seq_len, 0};
    guint8 rtag;
    const guint8 *rbytes;
    gsize rlen;
    if (!crx_der_read(&inner, &rtag, &rbytes, &rlen) || rtag != 0x02) return FALSE;
    if (!crx_der_integer_to_mpz(rbytes, rlen, r)) return FALSE;
    guint8 stag;
    const guint8 *sbytes;
    gsize slen;
    if (!crx_der_read(&inner, &stag, &sbytes, &slen) || stag != 0x02 || inner.pos != inner.len)
        return FALSE;
    if (!crx_der_integer_to_mpz(sbytes, slen, s)) return FALSE;
    return mpz_cmp_ui(r, 0) > 0 && mpz_cmp_ui(s, 0) > 0;
}

static gboolean crx_ecdsa_verify_digest(const guint8 *spki, gsize spki_len, const guint8 digest[32],
                                        const guint8 *sig, gsize sig_len) {
    struct ecc_point pub;
    if (!crx_parse_ec_spki(spki, spki_len, &pub)) return FALSE;
    gboolean ok = FALSE;
    mpz_t r, s;
    mpz_inits(r, s, NULL);
    if (crx_parse_ecdsa_sig(sig, sig_len, r, s)) {
        struct dsa_signature ds;
        dsa_signature_init(&ds);
        mpz_set(ds.r, r);
        mpz_set(ds.s, s);
        ok = ecdsa_verify(&pub, 32, digest, &ds) != 0;
        dsa_signature_clear(&ds);
    }
    mpz_clears(r, s, NULL);
    ecc_point_clear(&pub);
    return ok;
}

static void crx3_signed_digest(const guint8 *signed_header, gsize signed_len, const guint8 *zip,
                               gsize zip_len, guint8 out[32]) {
    static const guint8 context[16] = {'C', 'R', 'X', '3', ' ', 'S', 'i', 'g',
                                       'n', 'e', 'd', 'D', 'a', 't', 'a', 0x00};
    guint8 le[4] = {(guint8)(signed_len & 0xff), (guint8)((signed_len >> 8) & 0xff),
                    (guint8)((signed_len >> 16) & 0xff), (guint8)((signed_len >> 24) & 0xff)};
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, sizeof context, context);
    sha256_update(&ctx, 4, le);
    if (signed_len > 0) sha256_update(&ctx, signed_len, signed_header);
    if (zip_len > 0) sha256_update(&ctx, zip_len, zip);
    sha256_digest(&ctx, 32, out);
}

typedef struct {
    GBytes *pubkey;
    GBytes *sig;
    gboolean ecdsa;
} CrxProof;

static void crx_proof_free(gpointer data) {
    CrxProof *proof = data;
    if (proof == NULL) return;
    if (proof->pubkey != NULL) g_bytes_unref(proof->pubkey);
    if (proof->sig != NULL) g_bytes_unref(proof->sig);
    g_free(proof);
}

gboolean crx_unwrap(const char *crx_path, const char *zip_out_path, CrxInfo **info, GError **error) {
    if (info != NULL) *info = NULL;
    if (crx_path == NULL || zip_out_path == NULL) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "CRX path is missing");
        return FALSE;
    }
    guint8 *data = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    if (!g_file_get_contents(crx_path, (char **)&data, &len, &read_error)) {
        g_set_error(error, G_IO_ERROR, read_error->code, "cannot read CRX: %s", read_error->message);
        g_error_free(read_error);
        return FALSE;
    }
    if (len < 16 || memcmp(data, "Cr24", 4) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "not a CRX file (missing Cr24 header)");
        g_free(data);
        return FALSE;
    }
    guint32 version = read_le32(data + 4);
    const guint8 *zip = NULL;
    gsize zip_len = 0;
    guint32 proof_count = 0;
    gboolean key_matches = FALSE;
    guint8 crx_id[16];
    gboolean have_crx_id = FALSE;
    char *sig_alg = NULL;
    memset(crx_id, 0, sizeof crx_id);

    if (version == 3) {
        guint32 header_size = read_le32(data + 8);
        if (header_size == 0 || (gsize)header_size > len - 12) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX3 header is truncated");
            g_free(data);
            return FALSE;
        }
        const guint8 *header = data + 12;
        gsize header_len = header_size;
        GPtrArray *proofs = g_ptr_array_new_with_free_func(crx_proof_free);
        const guint8 *signed_hdr = NULL;
        gsize signed_hdr_len = 0;
        gsize pos = 0;
        gboolean ok = TRUE;
        while (pos < header_len && ok) {
            guint64 tag = 0;
            if (!pb_varint(header, header_len, &pos, &tag)) {
                ok = FALSE;
                break;
            }
            guint field = (guint)(tag >> 3);
            guint wire = (guint)(tag & 7);
            if ((field == 2 || field == 3) && wire == 2) {
                const guint8 *proof_data = NULL;
                gsize proof_len = 0;
                if (!pb_read_bytes(header, header_len, &pos, &proof_data, &proof_len)) {
                    ok = FALSE;
                    break;
                }
                GBytes *pubkey = NULL;
                GBytes *signature = NULL;
                gboolean complete = FALSE;
                if (!parse_asymmetric_proof(proof_data, proof_len, &pubkey, &signature, &complete) ||
                    !complete) {
                    if (pubkey != NULL) g_bytes_unref(pubkey);
                    if (signature != NULL) g_bytes_unref(signature);
                    ok = FALSE;
                    break;
                }
                CrxProof *proof = g_new0(CrxProof, 1);
                proof->pubkey = pubkey;
                proof->sig = signature;
                proof->ecdsa = field == 3;
                g_ptr_array_add(proofs, proof);
                proof_count++;
            } else if (field == 10000 && wire == 2) {
                const guint8 *signed_data = NULL;
                gsize signed_len = 0;
                if (!pb_read_bytes(header, header_len, &pos, &signed_data, &signed_len)) {
                    ok = FALSE;
                    break;
                }
                signed_hdr = signed_data;
                signed_hdr_len = signed_len;
                if (!parse_signed_header_data(signed_data, signed_len, crx_id, &have_crx_id)) {
                    ok = FALSE;
                    break;
                }
            } else if (!pb_skip_field(header, header_len, &pos, wire)) {
                ok = FALSE;
                break;
            }
        }
        if (!ok) {
            g_ptr_array_unref(proofs);
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX3 header protobuf is invalid");
            g_free(data);
            return FALSE;
        }
        if (proof_count == 0) {
            g_ptr_array_unref(proofs);
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX3 has no signatures");
            g_free(data);
            return FALSE;
        }
        if (!have_crx_id || signed_hdr == NULL) {
            g_ptr_array_unref(proofs);
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "CRX3 header is missing signed_header_data.crx_id");
            g_free(data);
            return FALSE;
        }
        zip = data + 12 + header_size;
        zip_len = len - 12 - header_size;
        guint8 signed_digest[32];
        crx3_signed_digest(signed_hdr, signed_hdr_len, zip, zip_len, signed_digest);
        gboolean any_failed = FALSE;
        gboolean matching_verified = FALSE;
        const char *matching_alg = NULL;
        for (guint i = 0; i < proofs->len; i++) {
            CrxProof *proof = g_ptr_array_index(proofs, i);
            gsize pk_len = 0;
            const guint8 *pk_data = g_bytes_get_data(proof->pubkey, &pk_len);
            gsize sig_len = 0;
            const guint8 *sig_data = g_bytes_get_data(proof->sig, &sig_len);
            guint8 key_digest[32];
            sha256_raw(pk_data, pk_len, key_digest);
            gboolean matches = memcmp(key_digest, crx_id, 16) == 0;
            gboolean verified =
                proof->ecdsa
                    ? crx_ecdsa_verify_digest(pk_data, pk_len, signed_digest, sig_data, sig_len)
                    : crx_rsa_verify_digest(pk_data, pk_len, TRUE, signed_digest, sig_data, sig_len);
            if (!verified) any_failed = TRUE;
            if (matches) {
                key_matches = TRUE;
                if (verified) {
                    matching_verified = TRUE;
                    matching_alg = proof->ecdsa ? "sha256_with_ecdsa" : "sha256_with_rsa";
                }
            }
        }
        g_ptr_array_unref(proofs);
        if (!key_matches) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "CRX public key does not match signed crx_id");
            g_free(data);
            return FALSE;
        }
        if (!matching_verified || any_failed) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "CRX3 signature verification failed");
            g_free(data);
            return FALSE;
        }
        sig_alg = g_strdup(matching_alg);
    } else if (version == 2) {
        if (len < 16) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX2 header is truncated");
            g_free(data);
            return FALSE;
        }
        guint32 pk_len = read_le32(data + 8);
        guint32 sig_len = read_le32(data + 12);
        if (pk_len == 0 || sig_len == 0 || (gsize)pk_len + (gsize)sig_len > len - 16) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX2 header lengths are invalid");
            g_free(data);
            return FALSE;
        }
        const guint8 *pk = data + 16;
        const guint8 *sig = data + 16 + pk_len;
        guint8 digest[32];
        sha256_raw(pk, pk_len, digest);
        memcpy(crx_id, digest, 16);
        have_crx_id = TRUE;
        proof_count = 1;
        key_matches = TRUE;
        zip = data + 16 + pk_len + sig_len;
        zip_len = len - 16 - pk_len - sig_len;
        if (zip_len == 0) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX has no payload");
            g_free(data);
            return FALSE;
        }
        guint8 zip256[32];
        sha256_raw(zip, zip_len, zip256);
        if (crx_rsa_verify_digest(pk, pk_len, TRUE, zip256, sig, sig_len)) {
            sig_alg = g_strdup("rsa_sha256");
        } else {
            GChecksum *sha1 = g_checksum_new(G_CHECKSUM_SHA1);
            guint8 zip1[20];
            gsize sha1_len = sizeof zip1;
            g_checksum_update(sha1, zip, (gssize)zip_len);
            g_checksum_get_digest(sha1, zip1, &sha1_len);
            g_checksum_free(sha1);
            if (crx_rsa_verify_digest(pk, pk_len, FALSE, zip1, sig, sig_len)) {
                sig_alg = g_strdup("rsa_sha1");
            } else {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "CRX2 signature verification failed");
                g_free(data);
                return FALSE;
            }
        }
    } else {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "unsupported CRX version %u", version);
        g_free(data);
        return FALSE;
    }
    if (zip_len == 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "CRX has no payload");
        g_free(data);
        return FALSE;
    }
    GError *write_error = NULL;
    if (!g_file_set_contents(zip_out_path, (const char *)zip, (gssize)zip_len, &write_error)) {
        g_set_error(error, G_IO_ERROR, write_error->code, "cannot write CRX payload: %s",
                    write_error->message);
        g_error_free(write_error);
        g_free(data);
        return FALSE;
    }
    guint8 payload_digest[32];
    sha256_raw(zip, zip_len, payload_digest);
    CrxInfo *result = g_new0(CrxInfo, 1);
    result->version = version;
    result->proof_count = proof_count;
    result->key_matches_id = key_matches;
    result->signature_verified = sig_alg != NULL;
    result->signature_algorithm = sig_alg;
    result->crx_id = extension_id_encode_bytes(crx_id, 16);
    result->payload_sha256 = g_malloc0(65);
    for (int i = 0; i < 32; i++)
        g_snprintf(result->payload_sha256 + i * 2, 3, "%02x", payload_digest[i]);
    result->payload_sha256[64] = '\0';
    g_free(data);
    if (info != NULL) *info = result;
    else crx_info_free(result);
    return TRUE;
}

// ── one-shot native messaging ───────────────────────────────────────────────

guint8 *extensions_native_frame_encode(const char *json, gsize *out_len) {
    if (json == NULL) json = "null";
    gsize len = strlen(json);
    guint8 *frame = g_malloc(4 + len);
    frame[0] = (guint8)(len & 0xff);
    frame[1] = (guint8)((len >> 8) & 0xff);
    frame[2] = (guint8)((len >> 16) & 0xff);
    frame[3] = (guint8)((len >> 24) & 0xff);
    memcpy(frame + 4, json, len);
    if (out_len != NULL) *out_len = 4 + len;
    return frame;
}

char *extensions_native_frame_decode(const guint8 *data, gsize len, gsize *consumed) {
    if (consumed != NULL) *consumed = 0;
    if (data == NULL || len < 4) return NULL;
    guint32 size = read_le32(data);
    if (size > 64 * 1024 * 1024) return NULL;
    if ((gsize)size > len - 4) return NULL;
    char *json = g_strndup((const char *)data + 4, size);
    if (consumed != NULL) *consumed = 4 + (gsize)size;
    return json;
}

static gboolean valid_host_name(const char *name) {
    if (name == NULL || name[0] == '\0') return FALSE;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return FALSE;
    if (strstr(name, "..") != NULL) return FALSE;
    for (const char *p = name; *p; p++) {
        if (!(g_ascii_isalnum(*p) || *p == '.' || *p == '_' || *p == '-')) return FALSE;
    }
    return TRUE;
}

char *extensions_native_host_path(const char *hosts_dir, const char *host_name, const char *ext_id,
                                  GError **error) {
    if (hosts_dir == NULL || ext_id == NULL || !valid_host_name(host_name)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "invalid native messaging host");
        return NULL;
    }
    char *filename = g_strdup_printf("%s.json", host_name);
    char *manifest_path = g_build_filename(hosts_dir, filename, NULL);
    g_free(filename);
    char *contents = NULL;
    gsize len = 0;
    GError *read_error = NULL;
    if (!g_file_get_contents(manifest_path, &contents, &len, &read_error)) {
        g_set_error(error, G_IO_ERROR, read_error->code, "native host manifest %s: %s",
                    host_name, read_error->message);
        g_error_free(read_error);
        g_free(manifest_path);
        return NULL;
    }
    g_free(manifest_path);
    JVal *root = json_parse(contents, len, error);
    g_free(contents);
    if (root == NULL) return NULL;
    if (root->type != JV_OBJECT) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "native host manifest must be an object");
        jval_free(root);
        return NULL;
    }
    const char *manifest_name = jv_string(jv_get(root, "name"));
    const char *type = jv_string(jv_get(root, "type"));
    const char *path = jv_string(jv_get(root, "path"));
    if (manifest_name == NULL || strcmp(manifest_name, host_name) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                    "native host manifest name does not match %s", host_name);
        jval_free(root);
        return NULL;
    }
    if (type == NULL || strcmp(type, "stdio") != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "native host type must be stdio");
        jval_free(root);
        return NULL;
    }
    if (path == NULL || !g_path_is_absolute(path)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "native host path must be absolute");
        jval_free(root);
        return NULL;
    }
    char *expected_origin = g_strdup_printf("chrome-extension://%s/", ext_id);
    gboolean origin_ok = FALSE;
    JVal *origins = jv_get(root, "allowed_origins");
    if (origins != NULL && origins->type == JV_ARRAY) {
        for (guint i = 0; i < origins->items->len; i++) {
            const char *origin = jv_string(g_ptr_array_index(origins->items, i));
            if (origin != NULL && strcmp(origin, expected_origin) == 0) {
                origin_ok = TRUE;
                break;
            }
        }
    }
    g_free(expected_origin);
    if (!origin_ok) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                    "native host %s is not allowed for extension %s", host_name, ext_id);
        jval_free(root);
        return NULL;
    }
    char *result = g_strdup(path);
    jval_free(root);
    return result;
}

char *extensions_native_send(const char *hosts_dir, const char *ext_id, const char *host_name,
                             const char *message_json, GError **error) {
    char *host_path = extensions_native_host_path(hosts_dir, host_name, ext_id, error);
    if (host_path == NULL) return NULL;
    gsize frame_len = 0;
    guint8 *frame = extensions_native_frame_encode(message_json, &frame_len);
    GSubprocess *process = g_subprocess_new(
        G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE,
        error, host_path, NULL);
    if (process == NULL) {
        g_free(frame);
        g_free(host_path);
        return NULL;
    }
    GBytes *input = g_bytes_new_take(frame, frame_len);
    GBytes *stdout_bytes = NULL;
    GBytes *stderr_bytes = NULL;
    GError *comm_error = NULL;
    if (!g_subprocess_communicate(process, input, NULL, &stdout_bytes, &stderr_bytes, &comm_error)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "native host %s failed: %s", host_name,
                    comm_error != NULL ? comm_error->message : "unknown error");
        if (comm_error != NULL) g_error_free(comm_error);
        g_bytes_unref(input);
        g_object_unref(process);
        g_free(host_path);
        return NULL;
    }
    g_bytes_unref(input);
    gsize out_len = 0;
    const guint8 *out_data = g_bytes_get_data(stdout_bytes, &out_len);
    gsize consumed = 0;
    char *reply = extensions_native_frame_decode(out_data, out_len, &consumed);
    if (reply == NULL) {
        gsize err_len = 0;
        const char *err_data = stderr_bytes != NULL ? g_bytes_get_data(stderr_bytes, &err_len) : "";
        char *err_text = g_strndup(err_data ? err_data : "", err_len < 300 ? err_len : 300);
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "native host %s did not return a framed reply%s%s", host_name,
                    err_len > 0 ? ": " : "", err_text);
        g_free(err_text);
    }
    if (stdout_bytes != NULL) g_bytes_unref(stdout_bytes);
    if (stderr_bytes != NULL) g_bytes_unref(stderr_bytes);
    g_object_unref(process);
    g_free(host_path);
    return reply;
}
