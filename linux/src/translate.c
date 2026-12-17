#include "translate.h"

#include <string.h>

static const TranslateLanguage languages[] = {
    {"en", "English"},
    {"de", "German"},
    {"fr", "French"},
    {"es", "Spanish"},
    {"it", "Italian"},
    {"nl", "Dutch"},
    {"pl", "Polish"},
    {"ru", "Russian"},
    {"zh-CN", "Chinese"},
};

const TranslateLanguage *translate_languages(gsize *count) {
    if (count) *count = G_N_ELEMENTS(languages);
    return languages;
}

const char *translate_language_code_for_name(const char *name) {
    if (name == NULL) return NULL;
    for (guint i = 0; i < G_N_ELEMENTS(languages); i++) {
        if (g_ascii_strcasecmp(name, languages[i].name) == 0) return languages[i].code;
    }
    return NULL;
}

gboolean translate_language_known(const char *code) {
    if (code == NULL) return FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(languages); i++) {
        if (g_strcmp0(code, languages[i].code) == 0) return TRUE;
    }
    return FALSE;
}

const char *translate_language_name(const char *code) {
    if (code == NULL) return "English";
    for (guint i = 0; i < G_N_ELEMENTS(languages); i++) {
        if (g_strcmp0(code, languages[i].code) == 0) return languages[i].name;
    }
    return code;
}

static char *replace_all(const char *text, const char *needle, const char *replacement) {
    GString *out = g_string_new(NULL);
    const char *p = text ? text : "";
    gsize nlen = strlen(needle);
    while (TRUE) {
        const char *hit = strstr(p, needle);
        if (hit == NULL) {
            g_string_append(out, p);
            break;
        }
        g_string_append_len(out, p, hit - p);
        g_string_append(out, replacement);
        p = hit + nlen;
    }
    return g_string_free(out, FALSE);
}

char *translate_build_url(const char *endpoint, const char *target, const char *text) {
    const char *tpl = (endpoint && endpoint[0]) ? endpoint : TRANSLATE_DEFAULT_ENDPOINT;
    const char *lang = (target && target[0]) ? target : TRANSLATE_DEFAULT_TARGET;
    char *escaped_lang = g_uri_escape_string(lang, NULL, TRUE);
    char *escaped_text = g_uri_escape_string(text ? text : "", NULL, TRUE);
    gboolean has_q = strstr(tpl, "{q}") != NULL;
    gboolean has_lang = strstr(tpl, "{lang}") != NULL;

    char *with_lang = has_lang ? replace_all(tpl, "{lang}", escaped_lang) : g_strdup(tpl);
    char *with_q = has_q ? replace_all(with_lang, "{q}", escaped_text) : g_strdup(with_lang);
    GString *out = g_string_new(with_q);

    // Templates without placeholders still work: append the missing query
    // parameters, choosing ? or & from what the URL already has.
    if (!has_q || !has_lang) {
        gboolean has_query = strchr(out->str, '?') != NULL;
        if (!has_q) {
            g_string_append(out, has_query ? "&" : "?");
            g_string_append(out, "q=");
            g_string_append(out, escaped_text);
            has_query = TRUE;
        }
        if (!has_lang) {
            g_string_append(out, has_query ? "&" : "?");
            g_string_append(out, "tl=");
            g_string_append(out, escaped_lang);
        }
    }
    g_free(escaped_lang);
    g_free(escaped_text);
    g_free(with_lang);
    g_free(with_q);
    return g_string_free(out, FALSE);
}

// Byte-wise UTF-8 helpers: walk back to the start of a code point.
static gboolean utf8_boundary(const char *text, gsize len, gsize pos) {
    if (pos == 0 || pos >= len) return TRUE;
    return ((unsigned char)text[pos] & 0xC0) != 0x80;
}

GPtrArray *translate_chunk_text(const char *text, gsize max_bytes) {
    if (max_bytes == 0) max_bytes = TRANSLATE_DEFAULT_CHUNK_BYTES;
    GPtrArray *chunks = g_ptr_array_new_with_free_func(g_free);
    if (text == NULL || text[0] == '\0') {
        g_ptr_array_add(chunks, g_strdup(""));
        return chunks;
    }
    gsize len = strlen(text);
    gsize start = 0;
    while (start < len) {
        if (len - start <= max_bytes) {
            g_ptr_array_add(chunks, g_strndup(text + start, len - start));
            break;
        }
        gsize hard_end = start + max_bytes;
        while (hard_end > start && !utf8_boundary(text, len, hard_end)) hard_end--;
        if (hard_end == start) hard_end = start + max_bytes; // degenerate, should not happen

        gsize cut = hard_end;
        // Prefer a newline boundary in the second half of the window.
        gsize min_cut = start + max_bytes / 2;
        gboolean found = FALSE;
        for (gsize i = hard_end; i > min_cut; i--) {
            char c = text[i - 1];
            if (c == '\n') {
                cut = i;
                found = TRUE;
                break;
            }
        }
        // Then a sentence end followed by whitespace.
        if (!found) {
            for (gsize i = hard_end; i > min_cut; i--) {
                char c = text[i - 1];
                if ((c == '.' || c == '!' || c == '?' || c == ';') &&
                    (i == len || g_ascii_isspace(text[i]))) {
                    cut = i;
                    found = TRUE;
                    break;
                }
            }
        }
        // Then any whitespace, keeping the whitespace in the left chunk.
        if (!found) {
            for (gsize i = hard_end; i > start; i--) {
                if (g_ascii_isspace(text[i - 1])) {
                    cut = i;
                    found = TRUE;
                    break;
                }
            }
        }
        if (!found) cut = hard_end;
        if (cut <= start) cut = hard_end;
        while (cut > start && !utf8_boundary(text, len, cut)) cut--;
        if (cut <= start) cut = hard_end;
        g_ptr_array_add(chunks, g_strndup(text + start, cut - start));
        start = cut;
    }
    if (chunks->len == 0) g_ptr_array_add(chunks, g_strdup(""));
    return chunks;
}

void translate_chunks_free(GPtrArray *chunks) {
    if (chunks) g_ptr_array_free(chunks, TRUE);
}

// ── minimal JSON reader ─────────────────────────────────────────────────────

static void skip_ws(const char **p, const char *end) {
    while (*p < end && (**p == ' ' || **p == '\n' || **p == '\r' || **p == '\t')) (*p)++;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static gboolean parse_hex4(const char **p, const char *end, gunichar *out) {
    if (end - *p < 4) return FALSE;
    gunichar v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex_value((*p)[i]);
        if (h < 0) return FALSE;
        v = (v << 4) | (gunichar)h;
    }
    *p += 4;
    *out = v;
    return TRUE;
}

static void append_utf8(GString *out, gunichar cp) {
    char buf[6];
    int n = g_unichar_to_utf8(cp, buf);
    g_string_append_len(out, buf, n);
}

static gboolean parse_json_string(const char **p, const char *end, GString *out) {
    if (*p >= end || **p != '"') return FALSE;
    (*p)++;
    while (*p < end) {
        unsigned char c = (unsigned char)**p;
        if (c == '"') {
            (*p)++;
            return TRUE;
        }
        if (c < 0x20) return FALSE;
        if (c == '\\') {
            (*p)++;
            if (*p >= end) return FALSE;
            char e = **p;
            (*p)++;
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
                gunichar cp = 0;
                if (!parse_hex4(p, end, &cp)) return FALSE;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (end - *p < 2 || (*p)[0] != '\\' || (*p)[1] != 'u') return FALSE;
                    *p += 2;
                    gunichar low = 0;
                    if (!parse_hex4(p, end, &low)) return FALSE;
                    if (low < 0xDC00 || low > 0xDFFF) return FALSE;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return FALSE;
                }
                append_utf8(out, cp);
                break;
            }
            default: return FALSE;
            }
        } else {
            g_string_append_c(out, (char)c);
            (*p)++;
        }
    }
    return FALSE;
}

static gboolean skip_json_value(const char **p, const char *end);

static gboolean skip_json_array(const char **p, const char *end) {
    if (*p >= end || **p != '[') return FALSE;
    (*p)++;
    skip_ws(p, end);
    if (*p < end && **p == ']') {
        (*p)++;
        return TRUE;
    }
    while (*p < end) {
        skip_ws(p, end);
        if (!skip_json_value(p, end)) return FALSE;
        skip_ws(p, end);
        if (*p < end && **p == ',') {
            (*p)++;
            continue;
        }
        if (*p < end && **p == ']') {
            (*p)++;
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

static gboolean skip_json_object(const char **p, const char *end) {
    if (*p >= end || **p != '{') return FALSE;
    (*p)++;
    skip_ws(p, end);
    if (*p < end && **p == '}') {
        (*p)++;
        return TRUE;
    }
    while (*p < end) {
        skip_ws(p, end);
        GString *key = g_string_new(NULL);
        gboolean ok = parse_json_string(p, end, key);
        g_string_free(key, TRUE);
        if (!ok) return FALSE;
        skip_ws(p, end);
        if (*p >= end || **p != ':') return FALSE;
        (*p)++;
        skip_ws(p, end);
        if (!skip_json_value(p, end)) return FALSE;
        skip_ws(p, end);
        if (*p < end && **p == ',') {
            (*p)++;
            continue;
        }
        if (*p < end && **p == '}') {
            (*p)++;
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

static gboolean skip_json_value(const char **p, const char *end) {
    skip_ws(p, end);
    if (*p >= end) return FALSE;
    char c = **p;
    if (c == '"') {
        GString *tmp = g_string_new(NULL);
        gboolean ok = parse_json_string(p, end, tmp);
        g_string_free(tmp, TRUE);
        return ok;
    }
    if (c == '[') return skip_json_array(p, end);
    if (c == '{') return skip_json_object(p, end);
    if (c == '-' || (c >= '0' && c <= '9')) {
        while (*p < end && (g_ascii_isdigit(**p) || **p == '-' || **p == '+' || **p == '.' ||
                            **p == 'e' || **p == 'E'))
            (*p)++;
        return TRUE;
    }
    if (end - *p >= 4 && strncmp(*p, "true", 4) == 0) {
        *p += 4;
        return TRUE;
    }
    if (end - *p >= 5 && strncmp(*p, "false", 5) == 0) {
        *p += 5;
        return TRUE;
    }
    if (end - *p >= 4 && strncmp(*p, "null", 4) == 0) {
        *p += 4;
        return TRUE;
    }
    return FALSE;
}

static void set_error(GError **error, const char *message) {
    if (error) {
        g_set_error_literal(error, g_quark_from_static_string("search-translate-error"), 1, message);
    }
}

char *translate_parse_google_response(const char *json, gsize len, GError **error) {
    if (json == NULL) {
        set_error(error, "empty translation response");
        return NULL;
    }
    const char *p = json;
    const char *end = json + len;
    skip_ws(&p, end);
    if (p >= end || *p != '[') {
        set_error(error, "translation response is not a JSON array");
        return NULL;
    }
    p++;
    skip_ws(&p, end);
    if (p >= end || *p != '[') {
        set_error(error, "translation response has no segments array");
        return NULL;
    }
    p++;
    GString *out = g_string_new(NULL);
    skip_ws(&p, end);
    if (p < end && *p == ']') {
        p++;
    } else {
        while (p < end) {
            skip_ws(&p, end);
            if (p < end && *p == ']') {
                p++;
                break;
            }
            if (p >= end || *p != '[') {
                g_string_free(out, TRUE);
                set_error(error, "translation segment is not an array");
                return NULL;
            }
            p++;
            skip_ws(&p, end);
            if (p < end && *p == '"') {
                if (!parse_json_string(&p, end, out)) {
                    g_string_free(out, TRUE);
                    set_error(error, "invalid translated string");
                    return NULL;
                }
                // Skip the rest of this segment (original text, scores, ...).
                while (TRUE) {
                    skip_ws(&p, end);
                    if (p < end && *p == ',') {
                        p++;
                        skip_ws(&p, end);
                        if (!skip_json_value(&p, end)) {
                            g_string_free(out, TRUE);
                            set_error(error, "invalid value in translation segment");
                            return NULL;
                        }
                        continue;
                    }
                    if (p < end && *p == ']') {
                        p++;
                        break;
                    }
                    g_string_free(out, TRUE);
                    set_error(error, "unterminated translation segment");
                    return NULL;
                }
            } else {
                // A segment without a translated string: skip it if it is a
                // valid JSON value, otherwise fail.
                if (!skip_json_value(&p, end)) {
                    g_string_free(out, TRUE);
                    set_error(error, "invalid translation segment");
                    return NULL;
                }
                skip_ws(&p, end);
                if (p < end && *p == ']') p++;
                else {
                    g_string_free(out, TRUE);
                    set_error(error, "unterminated translation segment");
                    return NULL;
                }
            }
            skip_ws(&p, end);
            if (p < end && *p == ',') {
                p++;
                continue;
            }
            if (p < end && *p == ']') {
                p++;
                break;
            }
            g_string_free(out, TRUE);
            set_error(error, "invalid translation segments array");
            return NULL;
        }
    }
    // The rest of the top-level array (detected language, ...) is optional;
    // as long as it is valid JSON we accept it.
    skip_ws(&p, end);
    while (p < end && *p == ',') {
        p++;
        if (!skip_json_value(&p, end)) {
            g_string_free(out, TRUE);
            set_error(error, "invalid trailing value in translation response");
            return NULL;
        }
        skip_ws(&p, end);
    }
    if (p >= end || *p != ']') {
        g_string_free(out, TRUE);
        set_error(error, "translation response is truncated");
        return NULL;
    }
    return g_string_free(out, FALSE);
}

GPtrArray *translate_parse_string_array(const char *json, gsize len, GError **error) {
    if (json == NULL) {
        set_error(error, "empty JSON");
        return NULL;
    }
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    const char *p = json;
    const char *end = json + len;
    skip_ws(&p, end);
    if (p >= end || *p != '[') {
        set_error(error, "expected a JSON string array");
        g_ptr_array_free(out, TRUE);
        return NULL;
    }
    p++;
    skip_ws(&p, end);
    if (p < end && *p == ']') {
        return out;
    }
    while (p < end) {
        skip_ws(&p, end);
        if (p >= end || *p != '"') {
            set_error(error, "expected a string in the JSON array");
            g_ptr_array_free(out, TRUE);
            return NULL;
        }
        GString *s = g_string_new(NULL);
        if (!parse_json_string(&p, end, s)) {
            g_string_free(s, TRUE);
            set_error(error, "invalid JSON string");
            g_ptr_array_free(out, TRUE);
            return NULL;
        }
        g_ptr_array_add(out, g_string_free(s, FALSE));
        skip_ws(&p, end);
        if (p < end && *p == ',') {
            p++;
            continue;
        }
        if (p < end && *p == ']') {
            p++;
            skip_ws(&p, end);
            if (p != end) {
                set_error(error, "trailing data after JSON array");
                g_ptr_array_free(out, TRUE);
                return NULL;
            }
            return out;
        }
        set_error(error, "malformed JSON array");
        g_ptr_array_free(out, TRUE);
        return NULL;
    }
    set_error(error, "truncated JSON array");
    g_ptr_array_free(out, TRUE);
    return NULL;
}

void translate_string_array_free(GPtrArray *strings) {
    if (strings) g_ptr_array_free(strings, TRUE);
}

char *translate_json_quote(const char *text) {
    GString *out = g_string_new("\"");
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    while (*p) {
        unsigned char c = *p;
        if (c == '"') {
            g_string_append(out, "\\\"");
            p++;
        } else if (c == '\\') {
            g_string_append(out, "\\\\");
            p++;
        } else if (c == '\n') {
            g_string_append(out, "\\n");
            p++;
        } else if (c == '\r') {
            g_string_append(out, "\\r");
            p++;
        } else if (c == '\t') {
            g_string_append(out, "\\t");
            p++;
        } else if (c == '\b') {
            g_string_append(out, "\\b");
            p++;
        } else if (c == '\f') {
            g_string_append(out, "\\f");
            p++;
        } else if (c < 0x20) {
            g_string_append_printf(out, "\\u%04x", c);
            p++;
        } else if (c == 0xE2 && p[1] == 0x80 && (p[2] == 0xA8 || p[2] == 0xA9)) {
            // U+2028 / U+2029 are legal JSON but break JS string literals.
            g_string_append(out, p[2] == 0xA8 ? "\\u2028" : "\\u2029");
            p += 3;
        } else {
            g_string_append_c(out, (char)c);
            p++;
        }
    }
    g_string_append_c(out, '"');
    return g_string_free(out, FALSE);
}

// ── cache ───────────────────────────────────────────────────────────────────

struct TranslateCache {
    GHashTable *entries; // "target\nsource" -> translation
};

static char *cache_key(const char *target, const char *text) {
    return g_strdup_printf("%s\n%s", target ? target : "", text ? text : "");
}

TranslateCache *translate_cache_new(void) {
    TranslateCache *cache = g_new0(TranslateCache, 1);
    cache->entries = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    return cache;
}

void translate_cache_free(TranslateCache *cache) {
    if (cache == NULL) return;
    g_hash_table_destroy(cache->entries);
    g_free(cache);
}

const char *translate_cache_lookup(TranslateCache *cache, const char *target, const char *text) {
    if (cache == NULL || text == NULL) return NULL;
    char *key = cache_key(target, text);
    const char *found = g_hash_table_lookup(cache->entries, key);
    g_free(key);
    return found;
}

void translate_cache_insert(TranslateCache *cache, const char *target, const char *text, const char *translation) {
    if (cache == NULL || text == NULL || translation == NULL) return;
    char *key = cache_key(target, text);
    g_hash_table_replace(cache->entries, key, g_strdup(translation));
}
