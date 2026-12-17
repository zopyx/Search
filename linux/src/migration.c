#include "migration.h"

#include <dlfcn.h>
#include <gio/gio.h>
#include <string.h>

// ── kinds ───────────────────────────────────────────────────────────────────

typedef struct {
    MigrationKind kind;
    const char *id;
    const char *label;
} KindInfo;

static const KindInfo kind_table[] = {
    { MIGRATION_AUTO, "auto", "Detect automatically (HTML, JSON, plist, SQLite, CSV, INI)" },
    { MIGRATION_BOOKMARKS_HTML, "bookmarks-html", "Bookmarks — Netscape HTML (Chrome, Firefox, Safari, Search)" },
    { MIGRATION_BOOKMARKS_CHROME_JSON, "bookmarks-chrome-json",
      "Bookmarks — Chrome, Chromium, Edge or Brave JSON" },
    { MIGRATION_BOOKMARKS_FIREFOX_JSON, "bookmarks-firefox-json", "Bookmarks — Firefox JSON export" },
    { MIGRATION_BOOKMARKS_SAFARI_PLIST, "bookmarks-safari-plist", "Bookmarks — Safari Bookmarks.plist" },
    { MIGRATION_HISTORY_CHROME_SQLITE, "history-chrome-sqlite",
      "History — Chrome, Chromium, Edge or Brave (SQLite)" },
    { MIGRATION_HISTORY_FIREFOX_SQLITE, "history-firefox-sqlite", "History — Firefox places.sqlite" },
    { MIGRATION_HISTORY_JSON, "history-json", "History — JSON export" },
    { MIGRATION_PASSWORDS_CSV, "passwords-csv", "Passwords — CSV (Chrome, Edge, Brave, Arc)" },
    { MIGRATION_SETTINGS_KEYS, "settings-keys", "Settings and shortcuts — Search transfer file (.ini)" },
};

gsize migration_kind_count(void) { return G_N_ELEMENTS(kind_table); }

MigrationKind migration_kind_at(gsize index) {
    if (index >= G_N_ELEMENTS(kind_table)) return MIGRATION_AUTO;
    return kind_table[index].kind;
}

static const KindInfo *kind_info(MigrationKind kind) {
    for (gsize i = 0; i < G_N_ELEMENTS(kind_table); i++) {
        if (kind_table[i].kind == kind) return &kind_table[i];
    }
    return &kind_table[0];
}

const char *migration_kind_id(MigrationKind kind) { return kind_info(kind)->id; }
const char *migration_kind_label(MigrationKind kind) { return kind_info(kind)->label; }

MigrationKind migration_kind_from_id(const char *id) {
    if (id == NULL) return MIGRATION_AUTO;
    for (gsize i = 0; i < G_N_ELEMENTS(kind_table); i++) {
        if (strcmp(kind_table[i].id, id) == 0) return kind_table[i].kind;
    }
    return MIGRATION_AUTO;
}

gboolean migration_kind_is_bookmarks(MigrationKind kind) {
    return kind == MIGRATION_BOOKMARKS_HTML || kind == MIGRATION_BOOKMARKS_CHROME_JSON ||
           kind == MIGRATION_BOOKMARKS_FIREFOX_JSON || kind == MIGRATION_BOOKMARKS_SAFARI_PLIST;
}

gboolean migration_kind_is_history(MigrationKind kind) {
    return kind == MIGRATION_HISTORY_CHROME_SQLITE || kind == MIGRATION_HISTORY_FIREFOX_SQLITE ||
           kind == MIGRATION_HISTORY_JSON;
}

gboolean migration_kind_is_passwords(MigrationKind kind) { return kind == MIGRATION_PASSWORDS_CSV; }
gboolean migration_kind_is_settings(MigrationKind kind) { return kind == MIGRATION_SETTINGS_KEYS; }

// ── a small JSON reader ─────────────────────────────────────────────────────

typedef enum { MV_NULL, MV_BOOL, MV_NUMBER, MV_STRING, MV_ARRAY, MV_OBJECT } MvKind;

typedef struct MVal MVal;
struct MVal {
    MvKind kind;
    gboolean boolean;
    double number;
    gint64 integer;
    gboolean is_integer;
    char *string;
    GPtrArray *array;   // MVal*
    GHashTable *object; // char* -> MVal*
};

static void mval_free(gpointer data) {
    MVal *v = data;
    if (v == NULL) return;
    if (v->kind == MV_STRING) g_free(v->string);
    else if (v->kind == MV_ARRAY && v->array != NULL) g_ptr_array_unref(v->array);
    else if (v->kind == MV_OBJECT && v->object != NULL) g_hash_table_unref(v->object);
    g_free(v);
}

typedef struct {
    const char *p;
    GError **error;
    gboolean failed;
} MParser;

static void mp_fail(MParser *mp, const char *message) {
    if (mp->failed) return;
    mp->failed = TRUE;
    if (mp->error != NULL && *mp->error == NULL)
        g_set_error(mp->error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "invalid JSON: %s", message);
}

static void mp_ws(MParser *mp) {
    while (*mp->p == ' ' || *mp->p == '\t' || *mp->p == '\n' || *mp->p == '\r') mp->p++;
}

static char *mp_string(MParser *mp) {
    if (*mp->p != '"') {
        mp_fail(mp, "expected string");
        return NULL;
    }
    mp->p++;
    GString *out = g_string_new(NULL);
    while (*mp->p != '\0' && *mp->p != '"') {
        unsigned char c = (unsigned char)*mp->p++;
        if (c == '\\') {
            char esc = *mp->p++;
            switch (esc) {
            case '"': g_string_append_c(out, '"'); break;
            case '\\': g_string_append_c(out, '\\'); break;
            case '/': g_string_append_c(out, '/'); break;
            case 'b': g_string_append_c(out, '\b'); break;
            case 'f': g_string_append_c(out, '\f'); break;
            case 'n': g_string_append_c(out, '\n'); break;
            case 'r': g_string_append_c(out, '\r'); break;
            case 't': g_string_append_c(out, '\t'); break;
            case 'u': {
                guint code = 0;
                for (int i = 0; i < 4; i++) {
                    char h = mp->p[i];
                    if (h == '\0') {
                        mp_fail(mp, "short \\u escape");
                        g_string_free(out, TRUE);
                        return NULL;
                    }
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= (guint)(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= (guint)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= (guint)(h - 'A' + 10);
                    else {
                        mp_fail(mp, "bad \\u escape");
                        g_string_free(out, TRUE);
                        return NULL;
                    }
                }
                mp->p += 4;
                char buf[8];
                int n = g_unichar_to_utf8((gunichar)code, buf);
                g_string_append_len(out, buf, n);
                break;
            }
            default:
                mp_fail(mp, "bad string escape");
                g_string_free(out, TRUE);
                return NULL;
            }
        } else {
            g_string_append_c(out, (char)c);
        }
    }
    if (*mp->p != '"') {
        mp_fail(mp, "unterminated string");
        g_string_free(out, TRUE);
        return NULL;
    }
    mp->p++;
    return g_string_free(out, FALSE);
}

static MVal *mp_value(MParser *mp) {
    mp_ws(mp);
    MVal *v = g_new0(MVal, 1);
    char c = *mp->p;
    if (c == '{') {
        mp->p++;
        v->kind = MV_OBJECT;
        v->object = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, mval_free);
        mp_ws(mp);
        if (*mp->p == '}') {
            mp->p++;
            return v;
        }
        for (;;) {
            mp_ws(mp);
            char *key = mp_string(mp);
            if (key == NULL) {
                mval_free(v);
                return NULL;
            }
            mp_ws(mp);
            if (*mp->p != ':') {
                g_free(key);
                mp_fail(mp, "expected ':'");
                mval_free(v);
                return NULL;
            }
            mp->p++;
            MVal *child = mp_value(mp);
            if (child == NULL) {
                g_free(key);
                mval_free(v);
                return NULL;
            }
            g_hash_table_replace(v->object, key, child);
            mp_ws(mp);
            if (*mp->p == ',') {
                mp->p++;
                continue;
            }
            if (*mp->p == '}') {
                mp->p++;
                return v;
            }
            mp_fail(mp, "expected ',' or '}'");
            mval_free(v);
            return NULL;
        }
    }
    if (c == '[') {
        mp->p++;
        v->kind = MV_ARRAY;
        v->array = g_ptr_array_new_with_free_func(mval_free);
        mp_ws(mp);
        if (*mp->p == ']') {
            mp->p++;
            return v;
        }
        for (;;) {
            MVal *child = mp_value(mp);
            if (child == NULL) {
                mval_free(v);
                return NULL;
            }
            g_ptr_array_add(v->array, child);
            mp_ws(mp);
            if (*mp->p == ',') {
                mp->p++;
                continue;
            }
            if (*mp->p == ']') {
                mp->p++;
                return v;
            }
            mp_fail(mp, "expected ',' or ']'");
            mval_free(v);
            return NULL;
        }
    }
    if (c == '"') {
        v->kind = MV_STRING;
        v->string = mp_string(mp);
        if (v->string == NULL) {
            g_free(v);
            return NULL;
        }
        return v;
    }
    if (strncmp(mp->p, "true", 4) == 0) {
        mp->p += 4;
        v->kind = MV_BOOL;
        v->boolean = TRUE;
        return v;
    }
    if (strncmp(mp->p, "false", 5) == 0) {
        mp->p += 5;
        v->kind = MV_BOOL;
        v->boolean = FALSE;
        return v;
    }
    if (strncmp(mp->p, "null", 4) == 0) {
        mp->p += 4;
        v->kind = MV_NULL;
        return v;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end = NULL;
        v->kind = MV_NUMBER;
        v->number = g_ascii_strtod(mp->p, &end);
        if (end == mp->p) {
            mp_fail(mp, "bad number");
            g_free(v);
            return NULL;
        }
        // Keep integers exact for timestamps.
        if (strchr(mp->p, '.') == NULL || strchr(mp->p, '.') >= end) {
            v->integer = g_ascii_strtoll(mp->p, NULL, 10);
            v->is_integer = TRUE;
        }
        mp->p = end;
        return v;
    }
    mp_fail(mp, "unexpected token");
    g_free(v);
    return NULL;
}

static MVal *json_parse_mval(const char *text, GError **error) {
    if (text == NULL) {
        if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "empty JSON");
        return NULL;
    }
    MParser mp = { .p = text, .error = error };
    MVal *root = mp_value(&mp);
    if (root == NULL) return NULL;
    mp_ws(&mp);
    if (mp.failed) {
        mval_free(root);
        return NULL;
    }
    return root;
}

static MVal *mv_get(MVal *v, const char *key) {
    if (v == NULL || v->kind != MV_OBJECT || v->object == NULL) return NULL;
    return g_hash_table_lookup(v->object, key);
}

static const char *mv_string(MVal *v, const char *key, const char *fallback) {
    MVal *f = mv_get(v, key);
    return f != NULL && f->kind == MV_STRING && f->string != NULL ? f->string : fallback;
}

static gint64 mv_int64(MVal *v, const char *key, gint64 fallback) {
    MVal *f = mv_get(v, key);
    if (f == NULL) return fallback;
    if (f->kind == MV_NUMBER && f->is_integer) return f->integer;
    if (f->kind == MV_NUMBER) return (gint64)f->number;
    if (f->kind == MV_STRING && f->string != NULL) return g_ascii_strtoll(f->string, NULL, 10);
    return fallback;
}

// ── links ───────────────────────────────────────────────────────────────────

static gboolean link_url_allowed(const char *url) {
    if (url == NULL || url[0] == '\0') return FALSE;
    return g_ascii_strncasecmp(url, "http://", 7) == 0 ||
           g_ascii_strncasecmp(url, "https://", 8) == 0 ||
           g_ascii_strncasecmp(url, "ftp://", 6) == 0;
}

static char *folder_join(const char *parent, const char *name) {
    if (name == NULL || name[0] == '\0') return g_strdup(parent ? parent : "");
    if (parent == NULL || parent[0] == '\0') return g_strdup(name);
    return g_strdup_printf("%s/%s", parent, name);
}

static void imported_link_free(gpointer data) {
    ImportedLink *l = data;
    if (l == NULL) return;
    g_free(l->url);
    g_free(l->title);
    g_free(l->folder);
    g_free(l);
}

static GPtrArray *links_array_new(void) {
    return g_ptr_array_new_with_free_func(imported_link_free);
}

static void add_link(GPtrArray *links, const char *url, const char *title, const char *folder) {
    if (!link_url_allowed(url)) return;
    ImportedLink *link = g_new0(ImportedLink, 1);
    link->url = g_strdup(url);
    link->title = g_strdup(title != NULL && title[0] ? title : url);
    link->folder = g_strdup(folder ? folder : "");
    g_ptr_array_add(links, link);
}

// ── Chrome/Chromium/Edge/Brave bookmarks JSON ───────────────────────────────

static void chrome_walk(MVal *node, const char *folder, GPtrArray *links) {
    if (node == NULL) return;
    if (node->kind == MV_ARRAY) {
        for (guint i = 0; i < node->array->len; i++)
            chrome_walk(g_ptr_array_index(node->array, i), folder, links);
        return;
    }
    if (node->kind != MV_OBJECT) return;

    const char *type = mv_string(node, "type", NULL);
    const char *url = mv_string(node, "url", NULL);
    MVal *children = mv_get(node, "children");
    if (children != NULL && children->kind == MV_ARRAY) {
        const char *name = mv_string(node, "name", NULL);
        char *child_folder = folder_join(folder, name);
        for (guint i = 0; i < children->array->len; i++)
            chrome_walk(g_ptr_array_index(children->array, i), child_folder, links);
        g_free(child_folder);
        return;
    }
    if (url != NULL && (type == NULL || strcmp(type, "url") == 0))
        add_link(links, url, mv_string(node, "name", url), folder);
}

GPtrArray *migration_bookmarks_chrome_json(const char *json) {
    GPtrArray *out = links_array_new();
    GError *error = NULL;
    MVal *root = json_parse_mval(json, &error);
    if (root == NULL) {
        if (error) g_error_free(error);
        return out;
    }
    MVal *roots = mv_get(root, "roots");
    if (roots != NULL && roots->kind == MV_OBJECT) {
        // Root containers in a stable order: bookmark_bar, other, synced, then
        // anything else the export contains.
        static const char *order[] = { "bookmark_bar", "other", "synced" };
        GHashTableIter iter;
        gpointer key, value;
        for (int o = 0; o < 3; o++) {
            MVal *r = g_hash_table_lookup(roots->object, order[o]);
            if (r != NULL) chrome_walk(r, "", out);
        }
        g_hash_table_iter_init(&iter, roots->object);
        while (g_hash_table_iter_next(&iter, &key, &value)) {
            gboolean done = FALSE;
            for (int o = 0; o < 3; o++) {
                if (strcmp((const char *)key, order[o]) == 0) done = TRUE;
            }
            if (!done) chrome_walk(value, "", out);
        }
    } else {
        chrome_walk(root, "", out);
    }
    mval_free(root);
    return out;
}

// ── Firefox bookmarks JSON ──────────────────────────────────────────────────

static void firefox_walk(MVal *node, const char *folder, GPtrArray *links) {
    if (node == NULL) return;
    if (node->kind == MV_ARRAY) {
        for (guint i = 0; i < node->array->len; i++)
            firefox_walk(g_ptr_array_index(node->array, i), folder, links);
        return;
    }
    if (node->kind != MV_OBJECT) return;
    const char *type = mv_string(node, "type", "");
    const char *uri = mv_string(node, "uri", NULL);
    MVal *children = mv_get(node, "children");
    if (strstr(type, "separator") != NULL) return;
    if (children != NULL && children->kind == MV_ARRAY) {
        const char *title = mv_string(node, "title", "");
        char *child_folder = folder_join(folder, title);
        for (guint i = 0; i < children->array->len; i++)
            firefox_walk(g_ptr_array_index(children->array, i), child_folder, links);
        g_free(child_folder);
        return;
    }
    if (uri != NULL) add_link(links, uri, mv_string(node, "title", uri), folder);
}

GPtrArray *migration_bookmarks_firefox_json(const char *json) {
    GPtrArray *out = links_array_new();
    GError *error = NULL;
    MVal *root = json_parse_mval(json, &error);
    if (root == NULL) {
        if (error) g_error_free(error);
        return out;
    }
    firefox_walk(root, "", out);
    mval_free(root);
    return out;
}

// ── Safari Bookmarks.plist (XML plist subset) ───────────────────────────────

typedef enum { PV_DICT, PV_ARRAY, PV_STRING, PV_BOOL } PvKind;

typedef struct PVal PVal;
struct PVal {
    PvKind kind;
    char *text;
    gboolean boolean;
    GHashTable *dict; // char* -> PVal*
    GPtrArray *array; // PVal*
};

static void pval_free(gpointer data) {
    PVal *v = data;
    if (v == NULL) return;
    g_free(v->text);
    if (v->kind == PV_DICT && v->dict != NULL) g_hash_table_unref(v->dict);
    else if (v->kind == PV_ARRAY && v->array != NULL) g_ptr_array_unref(v->array);
    g_free(v);
}

static PVal *pval_new(PvKind kind) {
    PVal *v = g_new0(PVal, 1);
    v->kind = kind;
    if (kind == PV_DICT) v->dict = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, pval_free);
    else if (kind == PV_ARRAY) v->array = g_ptr_array_new_with_free_func(pval_free);
    return v;
}

typedef struct {
    int kind; // 0 dict, 1 array, 2 text leaf, 3 key
    PVal *node;
    GString *buf;
    char *pending_key;
} PFrame;

typedef struct {
    GPtrArray *stack; // PFrame*
    GPtrArray *roots; // PVal* top-level values
} PlistParser;

static void pframe_free(gpointer data) {
    PFrame *f = data;
    if (f->buf) g_string_free(f->buf, TRUE);
    g_free(f->pending_key);
    g_free(f);
}

static void plist_attach(PlistParser *pp, PVal *val) {
    if (pp->stack->len == 0) {
        g_ptr_array_add(pp->roots, val);
        return;
    }
    PFrame *parent = g_ptr_array_index(pp->stack, pp->stack->len - 1);
    if (parent->node->kind == PV_ARRAY) {
        g_ptr_array_add(parent->node->array, val);
        return;
    }
    if (parent->node->kind == PV_DICT) {
        char *key = parent->pending_key;
        parent->pending_key = NULL;
        g_hash_table_replace(parent->node->dict, key != NULL ? key : g_strdup(""), val);
        return;
    }
    pval_free(val);
}

static void plist_start(GMarkupParseContext *ctx, const char *element, const char **attr_names,
                        const char **attr_values, gpointer data, GError **error) {
    (void)ctx;
    (void)attr_names;
    (void)attr_values;
    (void)error;
    PlistParser *pp = data;
    if (strcmp(element, "dict") == 0 || strcmp(element, "array") == 0) {
        PVal *v = pval_new(element[0] == 'd' ? PV_DICT : PV_ARRAY);
        plist_attach(pp, v);
        PFrame *f = g_new0(PFrame, 1);
        f->kind = v->kind == PV_DICT ? 0 : 1;
        f->node = v;
        g_ptr_array_add(pp->stack, f);
    } else if (strcmp(element, "key") == 0) {
        PFrame *f = g_new0(PFrame, 1);
        f->kind = 3;
        f->buf = g_string_new(NULL);
        g_ptr_array_add(pp->stack, f);
    } else if (strcmp(element, "string") == 0 || strcmp(element, "integer") == 0 ||
               strcmp(element, "date") == 0 || strcmp(element, "real") == 0) {
        PFrame *f = g_new0(PFrame, 1);
        f->kind = 2;
        f->buf = g_string_new(NULL);
        g_ptr_array_add(pp->stack, f);
    } else if (strcmp(element, "true") == 0 || strcmp(element, "false") == 0) {
        PVal *v = pval_new(PV_BOOL);
        v->boolean = element[0] == 't';
        plist_attach(pp, v);
    }
}

static void plist_text(GMarkupParseContext *ctx, const char *text, gsize len, gpointer data,
                       GError **error) {
    (void)ctx;
    (void)error;
    PlistParser *pp = data;
    if (pp->stack->len == 0 || len == 0) return;
    PFrame *top = g_ptr_array_index(pp->stack, pp->stack->len - 1);
    if (top->buf != NULL) g_string_append_len(top->buf, text, (gssize)len);
}

static void plist_end(GMarkupParseContext *ctx, const char *element, gpointer data, GError **error) {
    (void)ctx;
    (void)error;
    PlistParser *pp = data;
    if (pp->stack->len == 0) return;
    PFrame *top = g_ptr_array_index(pp->stack, pp->stack->len - 1);
    if (strcmp(element, "key") == 0 && top->kind == 3) {
        char *key = g_strstrip(g_strdup(top->buf->str));
        g_ptr_array_remove_index(pp->stack, pp->stack->len - 1);
        if (pp->stack->len > 0) {
            PFrame *parent = g_ptr_array_index(pp->stack, pp->stack->len - 1);
            g_free(parent->pending_key);
            parent->pending_key = key;
        } else {
            g_free(key);
        }
    } else if (top->kind == 2 && (strcmp(element, "string") == 0 || strcmp(element, "integer") == 0 ||
                                  strcmp(element, "date") == 0 || strcmp(element, "real") == 0)) {
        char *text = g_strdup(top->buf->str);
        g_ptr_array_remove_index(pp->stack, pp->stack->len - 1);
        PVal *v = pval_new(PV_STRING);
        v->text = text;
        plist_attach(pp, v);
    } else if ((top->kind == 0 && strcmp(element, "dict") == 0) ||
               (top->kind == 1 && strcmp(element, "array") == 0)) {
        g_ptr_array_remove_index(pp->stack, pp->stack->len - 1);
    }
}

static PVal *pval_dict_get(PVal *dict, const char *key) {
    if (dict == NULL || dict->kind != PV_DICT || dict->dict == NULL) return NULL;
    return g_hash_table_lookup(dict->dict, key);
}

static const char *pval_dict_string(PVal *dict, const char *key) {
    PVal *v = pval_dict_get(dict, key);
    return v != NULL && v->kind == PV_STRING && v->text != NULL ? v->text : NULL;
}

static void safari_entry(PVal *entry, const char *folder, GPtrArray *links) {
    if (entry == NULL || entry->kind != PV_DICT) return;
    const char *url = pval_dict_string(entry, "URLString");
    if (url != NULL && url[0]) {
        const char *title = NULL;
        PVal *uri_dict = pval_dict_get(entry, "URIDictionary");
        if (uri_dict != NULL) title = pval_dict_string(uri_dict, "title");
        if (title == NULL) title = pval_dict_string(entry, "Title");
        if (title == NULL) title = pval_dict_string(entry, "TVTitle");
        add_link(links, url, title, folder);
        return;
    }
    PVal *children = pval_dict_get(entry, "Children");
    if (children == NULL || children->kind != PV_ARRAY) return;
    const char *name = pval_dict_string(entry, "Title");
    if (name == NULL) name = pval_dict_string(entry, "TVTitle");
    char *child_folder = folder_join(folder, name);
    for (guint i = 0; i < children->array->len; i++)
        safari_entry(g_ptr_array_index(children->array, i), child_folder, links);
    g_free(child_folder);
}

GPtrArray *migration_bookmarks_safari_plist(const char *xml) {
    GPtrArray *out = links_array_new();
    if (xml == NULL) return out;
    PlistParser pp = {0};
    pp.stack = g_ptr_array_new_with_free_func(pframe_free);
    pp.roots = g_ptr_array_new_with_free_func(pval_free);
    GMarkupParser parser = { .start_element = plist_start, .text = plist_text, .end_element = plist_end };
    GMarkupParseContext *ctx = g_markup_parse_context_new(&parser, 0, &pp, NULL);
    if (!g_markup_parse_context_parse(ctx, xml, -1, NULL) ||
        !g_markup_parse_context_end_parse(ctx, NULL)) {
        g_markup_parse_context_free(ctx);
        g_ptr_array_unref(pp.stack);
        g_ptr_array_unref(pp.roots);
        return out;
    }
    g_markup_parse_context_free(ctx);
    if (pp.roots->len > 0) {
        PVal *root = g_ptr_array_index(pp.roots, 0);
        PVal *children = pval_dict_get(root, "Children");
        if (children != NULL && children->kind == PV_ARRAY) {
            for (guint i = 0; i < children->array->len; i++)
                safari_entry(g_ptr_array_index(children->array, i), "", out);
        } else if (root->kind == PV_DICT && pval_dict_string(root, "URLString") != NULL) {
            safari_entry(root, "", out);
        }
    }
    g_ptr_array_unref(pp.stack);
    g_ptr_array_unref(pp.roots);
    return out;
}

// ── history JSON ────────────────────────────────────────────────────────────

static gint64 history_time_from_json(MVal *obj) {
    static const gint64 webkit_epoch_offset = 11644473600000000LL; // 1601 -> 1970, usec
    MVal *t = mv_get(obj, "time_usec");
    if (t != NULL) return mv_int64(obj, "time_usec", 0);
    t = mv_get(obj, "time");
    if (t != NULL) {
        gint64 value = mv_int64(obj, "time", 0);
        if (value > 0 && value < 100000000000LL) value *= 1000000; // seconds -> usec
        return value;
    }
    t = mv_get(obj, "last_visit_time");
    if (t != NULL) {
        gint64 value = mv_int64(obj, "last_visit_time", 0);
        if (value > webkit_epoch_offset) value -= webkit_epoch_offset;
        return value;
    }
    return 0;
}

static void add_place(GPtrArray *places, const char *url, const char *title, gint64 time) {
    if (url == NULL || url[0] == '\0') return;
    if (g_ascii_strncasecmp(url, "javascript:", 11) == 0 ||
        g_ascii_strncasecmp(url, "data:", 5) == 0 ||
        g_ascii_strncasecmp(url, "vbscript:", 9) == 0 ||
        g_ascii_strncasecmp(url, "search://", 9) == 0)
        return;
    ImportedPlace *p = g_new0(ImportedPlace, 1);
    p->url = g_strdup(url);
    p->title = g_strdup(title != NULL ? title : "");
    p->time = time;
    g_ptr_array_add(places, p);
}

static void history_json_collect(MVal *array, GPtrArray *places) {
    if (array == NULL || array->kind != MV_ARRAY) return;
    for (guint i = 0; i < array->array->len; i++) {
        MVal *obj = g_ptr_array_index(array->array, i);
        if (obj == NULL || obj->kind != MV_OBJECT) continue;
        const char *url = mv_string(obj, "url", NULL);
        if (url == NULL) url = mv_string(obj, "uri", NULL);
        const char *title = mv_string(obj, "title", "");
        add_place(places, url, title, history_time_from_json(obj));
    }
}

GPtrArray *migration_history_json(const char *text, GError **error) {
    GPtrArray *out = g_ptr_array_new();
    MVal *root = json_parse_mval(text, error);
    if (root == NULL) return out;
    if (root->kind == MV_ARRAY) {
        history_json_collect(root, out);
    } else if (root->kind == MV_OBJECT) {
        MVal *history = mv_get(root, "history");
        if (history == NULL) history = mv_get(root, "urls");
        if (history == NULL) history = mv_get(root, "items");
        if (history != NULL && history->kind == MV_ARRAY) history_json_collect(history, out);
    }
    mval_free(root);
    return out;
}

void migration_places_free(GPtrArray *places) {
    if (places == NULL) return;
    for (guint i = 0; i < places->len; i++) {
        ImportedPlace *p = g_ptr_array_index(places, i);
        g_free(p->url);
        g_free(p->title);
        g_free(p);
    }
    g_ptr_array_free(places, TRUE);
}

// ── SQLite (Chrome History / Firefox places.sqlite) through libsqlite3.so.0 ─

typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

typedef struct {
    void *handle;
    int (*open_v2)(const char *, sqlite3 **, int, const char *);
    int (*prepare_v2)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
    int (*step)(sqlite3_stmt *);
    const unsigned char *(*column_text)(sqlite3_stmt *, int);
    gint64 (*column_int64)(sqlite3_stmt *, int);
    int (*finalize)(sqlite3_stmt *);
    int (*close)(sqlite3 *);
    const char *(*errmsg)(sqlite3 *);
} SqliteApi;

static SqliteApi sqlite_api;
static gboolean sqlite_loaded = FALSE;
static gboolean sqlite_ok = FALSE;

static gboolean sqlite_load(void) {
    if (sqlite_loaded) return sqlite_ok;
    sqlite_loaded = TRUE;
    const char *names[] = { "libsqlite3.so.0", "libsqlite3.so", NULL };
    for (int i = 0; names[i] != NULL && sqlite_api.handle == NULL; i++) {
        sqlite_api.handle = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
    }
    if (sqlite_api.handle == NULL) return FALSE;
    sqlite_api.open_v2 = dlsym(sqlite_api.handle, "sqlite3_open_v2");
    sqlite_api.prepare_v2 = dlsym(sqlite_api.handle, "sqlite3_prepare_v2");
    sqlite_api.step = dlsym(sqlite_api.handle, "sqlite3_step");
    sqlite_api.column_text = dlsym(sqlite_api.handle, "sqlite3_column_text");
    sqlite_api.column_int64 = dlsym(sqlite_api.handle, "sqlite3_column_int64");
    sqlite_api.finalize = dlsym(sqlite_api.handle, "sqlite3_finalize");
    sqlite_api.close = dlsym(sqlite_api.handle, "sqlite3_close");
    sqlite_api.errmsg = dlsym(sqlite_api.handle, "sqlite3_errmsg");
    sqlite_ok = sqlite_api.open_v2 && sqlite_api.prepare_v2 && sqlite_api.step &&
                sqlite_api.column_text && sqlite_api.column_int64 && sqlite_api.finalize &&
                sqlite_api.close && sqlite_api.errmsg;
    return sqlite_ok;
}

gboolean migration_sqlite_available(void) { return sqlite_load(); }

static GPtrArray *sqlite_read_history(const char *path, const char *sql, gboolean chrome_epoch,
                                      GError **error) {
    GPtrArray *out = g_ptr_array_new();
    if (!sqlite_load()) {
        if (error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                        "SQLite library (libsqlite3.so.0) is not available");
        return out;
    }
    sqlite3 *db = NULL;
    const int flags = 1; // SQLITE_OPEN_READONLY
    if (sqlite_api.open_v2(path, &db, flags, NULL) != 0 || db == NULL) {
        if (error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "could not open SQLite file %s", path);
        if (db != NULL) sqlite_api.close(db);
        return out;
    }
    sqlite3_stmt *stmt = NULL;
    if (sqlite_api.prepare_v2(db, sql, -1, &stmt, NULL) != 0 || stmt == NULL) {
        if (error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "not a supported browser history database");
        sqlite_api.close(db);
        return out;
    }
    static const gint64 webkit_epoch_offset = 11644473600000000LL; // 1601 -> 1970, usec
    while (sqlite_api.step(stmt) == 100) { // SQLITE_ROW
        const unsigned char *url = sqlite_api.column_text(stmt, 0);
        const unsigned char *title = sqlite_api.column_text(stmt, 1);
        gint64 time = sqlite_api.column_int64(stmt, 2);
        if (chrome_epoch && time > webkit_epoch_offset) time -= webkit_epoch_offset;
        add_place(out, (const char *)url, (const char *)title, time);
    }
    sqlite_api.finalize(stmt);
    sqlite_api.close(db);
    return out;
}

GPtrArray *migration_history_chrome_sqlite(const char *path, GError **error) {
    return sqlite_read_history(path,
                               "SELECT url, title, last_visit_time FROM urls "
                               "ORDER BY last_visit_time DESC LIMIT 10000",
                               TRUE, error);
}

GPtrArray *migration_history_firefox_sqlite(const char *path, GError **error) {
    return sqlite_read_history(path,
                               "SELECT url, title, COALESCE(last_visit_date, 0) FROM moz_places "
                               "ORDER BY last_visit_date DESC LIMIT 10000",
                               FALSE, error);
}

static MigrationKind sqlite_detect_kind(const char *path) {
    if (!sqlite_load()) return MIGRATION_AUTO;
    sqlite3 *db = NULL;
    if (sqlite_api.open_v2(path, &db, 1, NULL) != 0 || db == NULL) {
        if (db != NULL) sqlite_api.close(db);
        return MIGRATION_AUTO;
    }
    MigrationKind found = MIGRATION_AUTO;
    sqlite3_stmt *stmt = NULL;
    if (sqlite_api.prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table'", -1, &stmt, NULL) == 0 &&
        stmt != NULL) {
        while (sqlite_api.step(stmt) == 100) {
            const char *name = (const char *)sqlite_api.column_text(stmt, 0);
            if (name == NULL) continue;
            if (strcmp(name, "moz_places") == 0) {
                found = MIGRATION_HISTORY_FIREFOX_SQLITE;
                break;
            }
            if (strcmp(name, "urls") == 0) found = MIGRATION_HISTORY_CHROME_SQLITE;
        }
        sqlite_api.finalize(stmt);
    }
    sqlite_api.close(db);
    return found;
}

// ── file reading and detection ──────────────────────────────────────────────

static gboolean has_suffix_ci(const char *path, const char *suffix) {
    if (path == NULL) return FALSE;
    gsize plen = strlen(path), slen = strlen(suffix);
    if (plen < slen) return FALSE;
    return g_ascii_strcasecmp(path + plen - slen, suffix) == 0;
}

static const char *skip_ws(const char *text) {
    if (text == NULL) return "";
    while (*text == ' ' || *text == '\t' || *text == '\n' || *text == '\r' || (unsigned char)*text == 0xef ||
           (unsigned char)*text == 0xbb || (unsigned char)*text == 0xbf)
        text++;
    return text;
}

MigrationKind migration_detect(const char *path, const char *data, gsize len) {
    if (data != NULL && len >= 16 && memcmp(data, "SQLite format 3", 15) == 0) {
        MigrationKind db = path != NULL ? sqlite_detect_kind(path) : MIGRATION_AUTO;
        return db;
    }
    const char *text = skip_ws(data);
    if (text[0] == '<') {
        if (strstr(text, "<plist") != NULL || strstr(text, "<!DOCTYPE plist") != NULL ||
            (strstr(text, "<dict>") != NULL && strstr(text, "<key>") != NULL))
            return MIGRATION_BOOKMARKS_SAFARI_PLIST;
        if (g_ascii_strncasecmp(text, "<!DOCTYPE NETSCAPE", 17) == 0 ||
            strstr(text, "<DL") != NULL || strstr(text, "<dl") != NULL || strstr(text, "HREF=") != NULL)
            return MIGRATION_BOOKMARKS_HTML;
        return MIGRATION_BOOKMARKS_HTML;
    }
    if (text[0] == '{' || text[0] == '[') {
        if (strstr(text, "\"format\"") != NULL && strstr(text, "search-spaces") != NULL)
            return MIGRATION_AUTO; // spaces are handled by the spaces importer, not here
        if (strstr(text, "text/x-moz-place") != NULL) return MIGRATION_BOOKMARKS_FIREFOX_JSON;
        if (strstr(text, "\"roots\"") != NULL) return MIGRATION_BOOKMARKS_CHROME_JSON;
        if (strstr(text, "\"history\"") != NULL || strstr(text, "\"time_usec\"") != NULL ||
            strstr(text, "\"last_visit_time\"") != NULL || strstr(text, "\"visits_count\"") != NULL)
            return MIGRATION_HISTORY_JSON;
        if (strstr(text, "\"uri\"") != NULL && strstr(text, "\"title\"") != NULL)
            return MIGRATION_BOOKMARKS_FIREFOX_JSON;
        if (strstr(text, "\"url\"") != NULL && strstr(text, "\"title\"") != NULL)
            return MIGRATION_HISTORY_JSON;
    }
    if (strstr(text, "[transfer]") != NULL || strstr(text, "[general]") != NULL)
        return MIGRATION_SETTINGS_KEYS;
    if (strstr(text, "url,username,password") != NULL || strstr(text, "name,url,username,password") != NULL ||
        has_suffix_ci(path, ".csv"))
        return MIGRATION_PASSWORDS_CSV;
    if (has_suffix_ci(path, ".plist")) return MIGRATION_BOOKMARKS_SAFARI_PLIST;
    if (has_suffix_ci(path, ".html") || has_suffix_ci(path, ".htm")) return MIGRATION_BOOKMARKS_HTML;
    if (has_suffix_ci(path, ".sqlite") || has_suffix_ci(path, ".db")) {
        if (path != NULL) return sqlite_detect_kind(path);
    }
    return MIGRATION_AUTO;
}

static char *read_text_file(const char *path, gsize *len_out, GError **error) {
    char *data = NULL;
    gsize len = 0;
    if (!g_file_get_contents(path, &data, &len, error)) return NULL;
    if (len_out != NULL) *len_out = len;
    return data;
}

GPtrArray *migration_bookmarks_parse(MigrationKind kind, const char *path, const char *data,
                                     gsize len, GError **error) {
    char *owned = NULL;
    if (data == NULL) {
        if (path == NULL) {
            if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "no file given");
            return NULL;
        }
        owned = read_text_file(path, &len, error);
        if (owned == NULL) return NULL;
        data = owned;
    }
    MigrationKind use = kind;
    if (use == MIGRATION_AUTO) use = migration_detect(path, data, len);
    GPtrArray *out = NULL;
    if (use == MIGRATION_BOOKMARKS_HTML) {
        out = importer_bookmarks_html(data);
    } else if (use == MIGRATION_BOOKMARKS_CHROME_JSON) {
        out = migration_bookmarks_chrome_json(data);
        if (out->len == 0 && error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "no bookmarks found in Chrome JSON");
    } else if (use == MIGRATION_BOOKMARKS_FIREFOX_JSON) {
        out = migration_bookmarks_firefox_json(data);
        if (out->len == 0 && error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "no bookmarks found in Firefox JSON");
    } else if (use == MIGRATION_BOOKMARKS_SAFARI_PLIST) {
        out = migration_bookmarks_safari_plist(data);
    } else {
        if (error != NULL && *error == NULL)
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "not a bookmark file type");
    }
    g_free(owned);
    return out;
}

GPtrArray *migration_history_parse(MigrationKind kind, const char *path, const char *data,
                                   gsize len, GError **error) {
    MigrationKind use = kind;
    if (use == MIGRATION_AUTO) {
        if (data != NULL) {
            use = migration_detect(path, data, len);
        } else if (path != NULL) {
            gchar *head = NULL;
            gsize got = 0;
            if (g_file_get_contents(path, &head, &got, error)) {
                use = migration_detect(path, head, got);
                g_free(head);
            } else {
                return NULL;
            }
        }
        if (use == MIGRATION_HISTORY_JSON && path != NULL && data == NULL) {
            // kept JSON
        } else if (use == MIGRATION_AUTO && path != NULL && has_suffix_ci(path, ".sqlite")) {
            use = sqlite_detect_kind(path);
        }
    }
    if (use == MIGRATION_HISTORY_CHROME_SQLITE) {
        if (path == NULL) {
            if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "no file given");
            return NULL;
        }
        return migration_history_chrome_sqlite(path, error);
    }
    if (use == MIGRATION_HISTORY_FIREFOX_SQLITE) {
        if (path == NULL) {
            if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "no file given");
            return NULL;
        }
        return migration_history_firefox_sqlite(path, error);
    }
    if (use == MIGRATION_HISTORY_JSON) {
        char *owned = NULL;
        if (data == NULL) {
            if (path == NULL) {
                if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "no file given");
                return NULL;
            }
            owned = read_text_file(path, &len, error);
            if (owned == NULL) return NULL;
            data = owned;
        }
        GPtrArray *out = migration_history_json(data, error);
        g_free(owned);
        return out;
    }
    if (error != NULL)
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "not a history file type");
    return NULL;
}

// ── What's New notes ────────────────────────────────────────────────────────

static void whatsnew_section_free(gpointer data) {
    WhatsNewSection *s = data;
    if (s == NULL) return;
    g_free(s->version);
    g_free(s->title);
    g_free(s->body);
    g_free(s);
}

GPtrArray *whatsnew_sections_parse(const char *text) {
    GPtrArray *out = g_ptr_array_new_with_free_func(whatsnew_section_free);
    if (text == NULL) return out;
    char **lines = g_strsplit(text, "\n", -1);
    WhatsNewSection *cur = NULL;
    GString *body = NULL;
    for (int i = 0; lines[i] != NULL; i++) {
        char *line = lines[i];
        if (g_str_has_prefix(line, "## ")) {
            if (cur != NULL) {
                char *trimmed = g_strdup(body ? body->str : "");
                g_strstrip(trimmed);
                cur->body = trimmed;
                if (body) g_string_free(body, TRUE);
            }
            cur = g_new0(WhatsNewSection, 1);
            char *heading = g_strstrip(g_strdup(line + 3));
            char *space = heading;
            while (*space != '\0' && !g_ascii_isspace(*space)) space++;
            cur->version = g_strndup(heading, (gsize)(space - heading));
            while (*space != '\0' && g_ascii_isspace(*space)) space++;
            if (g_str_has_prefix(space, "—")) space += strlen("—");
            else if (g_str_has_prefix(space, "-")) space += 1;
            while (*space != '\0' && g_ascii_isspace(*space)) space++;
            cur->title = g_strdup(space);
            g_free(heading);
            body = g_string_new(NULL);
            g_ptr_array_add(out, cur);
        } else if (cur != NULL && body != NULL) {
            g_string_append(body, line);
            g_string_append_c(body, '\n');
        }
    }
    if (cur != NULL) {
        char *trimmed = g_strdup(body ? body->str : "");
        g_strstrip(trimmed);
        cur->body = trimmed;
    }
    if (body) g_string_free(body, TRUE);
    g_strfreev(lines);
    return out;
}

void whatsnew_sections_free(GPtrArray *sections) {
    if (sections != NULL) g_ptr_array_unref(sections);
}
