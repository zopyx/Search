#include "migration.h"

#include <dlfcn.h>
#include <gio/gio.h>
#include <stdlib.h>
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
    { MIGRATION_BOOKMARKS_SAFARI_PLIST, "bookmarks-safari-plist",
      "Bookmarks — Safari Bookmarks.plist (XML or binary plist)" },
    { MIGRATION_HISTORY_CHROME_SQLITE, "history-chrome-sqlite",
      "History — Chrome, Chromium, Edge or Brave (SQLite)" },
    { MIGRATION_HISTORY_FIREFOX_SQLITE, "history-firefox-sqlite", "History — Firefox places.sqlite" },
    { MIGRATION_HISTORY_SAFARI_SQLITE, "history-safari-sqlite", "History — Safari History.db (SQLite)" },
    { MIGRATION_HISTORY_JSON, "history-json", "History — JSON export (Search or Safari export)" },
    { MIGRATION_PASSWORDS_CSV, "passwords-csv", "Passwords — CSV (Chrome, Edge, Brave, Arc, Safari)" },
    { MIGRATION_SETTINGS_KEYS, "settings-keys", "Settings and shortcuts — Search transfer file (.ini)" },
    { MIGRATION_TABS_CHROMIUM_SESSION, "tabs-chrome-session",
      "Open tabs — Chrome, Chromium, Edge or Brave session file (Current Session)" },
    { MIGRATION_EXTENSIONS_DIR, "extensions-dir",
      "Extensions — unpacked Chrome, Chromium, Edge or Brave extension folder" },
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
           kind == MIGRATION_HISTORY_SAFARI_SQLITE || kind == MIGRATION_HISTORY_JSON;
}

gboolean migration_kind_is_passwords(MigrationKind kind) { return kind == MIGRATION_PASSWORDS_CSV; }
gboolean migration_kind_is_settings(MigrationKind kind) { return kind == MIGRATION_SETTINGS_KEYS; }
gboolean migration_kind_is_tabs(MigrationKind kind) { return kind == MIGRATION_TABS_CHROMIUM_SESSION; }
gboolean migration_kind_is_extensions(MigrationKind kind) { return kind == MIGRATION_EXTENSIONS_DIR; }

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

// ── binary plist (bplist00) ────────────────────────────────────────────────
// Modern macOS writes Safari's Bookmarks.plist as a binary plist. The file is
// a header, objects at offsets named by an offset table, and a 32-byte
// trailer that names the offset/reference widths and the top object. Only
// the types bookmarks are made of are read: dictionaries, arrays, strings,
// booleans and numbers (kept as text); everything else becomes an empty
// string or is skipped. Every offset and size is checked against the buffer.

typedef struct {
    const guint8 *bytes;
    gsize len;
    guint8 offset_size;
    guint8 ref_size;
    guint64 num_objects;
    guint64 top_object;
    guint64 offset_table;
} BPlist;

static gboolean bp_read_be(const guint8 *p, gsize n, guint64 *out) {
    if (n == 0 || n > 8) return FALSE;
    guint64 v = 0;
    for (gsize i = 0; i < n; i++) v = (v << 8) | (guint64)p[i];
    *out = v;
    return TRUE;
}

static gboolean bp_position(const BPlist *bp, guint64 index, gsize *pos) {
    if (index >= bp->num_objects) return FALSE;
    if (index > (bp->len - bp->offset_table) / bp->offset_size) return FALSE;
    guint64 at = bp->offset_table + index * bp->offset_size;
    if (at + bp->offset_size > bp->len) return FALSE;
    guint64 off = 0;
    if (!bp_read_be(bp->bytes + at, bp->offset_size, &off)) return FALSE;
    if (off >= bp->len) return FALSE;
    *pos = (gsize)off;
    return TRUE;
}

// An extended count or length is an integer object right after the marker.
static gboolean bp_extended_length(const BPlist *bp, gsize *pos, guint64 *out) {
    if (*pos >= bp->len) return FALSE;
    guint8 marker = bp->bytes[*pos];
    if ((marker >> 4) != 0x1) return FALSE;
    gsize n = (gsize)1 << (marker & 0x0F);
    if (n > 8 || n + 1 > bp->len - *pos) return FALSE;
    if (!bp_read_be(bp->bytes + *pos + 1, n, out)) return FALSE;
    *pos += 1 + n;
    return TRUE;
}

static gboolean bp_count(const BPlist *bp, gsize *pos, guint8 info, guint64 *count,
                         gsize element_size) {
    if (info != 0x0F) {
        *count = info;
        return TRUE;
    }
    if (!bp_extended_length(bp, pos, count)) return FALSE;
    // No count can name more elements than the file has bytes for.
    return element_size == 0 || *count <= bp->len / element_size;
}

static PVal *bp_object(const BPlist *bp, guint64 index, int depth) {
    if (depth > 64) return NULL;
    gsize pos = 0;
    if (!bp_position(bp, index, &pos)) return NULL;
    guint8 marker = bp->bytes[pos++];
    guint8 type = marker >> 4;
    guint8 info = marker & 0x0F;
    if (type == 0x0) {
        if (info == 0x8 || info == 0x9) {
            PVal *v = pval_new(PV_BOOL);
            v->boolean = info == 0x9;
            return v;
        }
        PVal *v = pval_new(PV_STRING);
        v->text = g_strdup("");
        return v;
    }
    if (type == 0x1) {
        gsize n = (gsize)1 << (info > 4 ? 4 : info);
        guint64 value = 0;
        PVal *v = pval_new(PV_STRING);
        if (pos + n <= bp->len && bp_read_be(bp->bytes + pos, n, &value))
            v->text = g_strdup_printf("%" G_GUINT64_FORMAT, value);
        else
            v->text = g_strdup("");
        return v;
    }
    if (type == 0x2) {
        gsize n = (gsize)1 << info;
        double d = 0;
        if (n == 4 && pos + 4 <= bp->len) {
            guint64 bits = 0;
            bp_read_be(bp->bytes + pos, 4, &bits);
            guint32 fbits = (guint32)bits;
            float f = 0;
            memcpy(&f, &fbits, sizeof f);
            d = f;
        } else if (n == 8 && pos + 8 <= bp->len) {
            guint64 bits = 0;
            bp_read_be(bp->bytes + pos, 8, &bits);
            memcpy(&d, &bits, sizeof d);
        }
        char buf[G_ASCII_DTOSTR_BUF_SIZE];
        g_ascii_dtostr(buf, sizeof buf, d);
        PVal *v = pval_new(PV_STRING);
        v->text = g_strdup(buf);
        return v;
    }
    if (type == 0x3) { // date: seconds since 2001, not shown
        PVal *v = pval_new(PV_STRING);
        v->text = g_strdup("");
        return v;
    }
    if (type == 0x4) { // data: not shown
        guint64 count = 0;
        if (!bp_count(bp, &pos, info, &count, 1)) return NULL;
        if (count > bp->len - pos) return NULL;
        PVal *v = pval_new(PV_STRING);
        v->text = g_strdup("");
        return v;
    }
    if (type == 0x5) { // ASCII string
        guint64 count = 0;
        if (!bp_count(bp, &pos, info, &count, 1)) return NULL;
        if (count > bp->len - pos) return NULL;
        PVal *v = pval_new(PV_STRING);
        v->text = g_strndup((const char *)bp->bytes + pos, (gsize)count);
        return v;
    }
    if (type == 0x6) { // UTF-16BE string
        guint64 count = 0;
        if (!bp_count(bp, &pos, info, &count, 2)) return NULL;
        if (count > (bp->len - pos) / 2) return NULL;
        PVal *v = pval_new(PV_STRING);
        if (count > 0) {
            v->text = g_convert((const gchar *)bp->bytes + pos, (gssize)(count * 2), "UTF-8", "UTF-16BE",
                                NULL, NULL, NULL);
        }
        if (v->text == NULL) v->text = g_strdup("");
        return v;
    }
    if (type == 0x8) { // UID
        gsize n = (gsize)info + 1;
        guint64 value = 0;
        PVal *v = pval_new(PV_STRING);
        if (n <= 8 && pos + n <= bp->len && bp_read_be(bp->bytes + pos, n, &value))
            v->text = g_strdup_printf("%" G_GUINT64_FORMAT, value);
        else
            v->text = g_strdup("");
        return v;
    }
    if (type == 0xA || type == 0xC) { // array (or set)
        guint64 count = 0;
        if (!bp_count(bp, &pos, info, &count, bp->ref_size)) return NULL;
        if (count > (bp->len - pos) / bp->ref_size) return NULL;
        PVal *v = pval_new(PV_ARRAY);
        for (guint64 i = 0; i < count; i++) {
            guint64 ref = 0;
            if (!bp_read_be(bp->bytes + pos + i * bp->ref_size, bp->ref_size, &ref)) break;
            PVal *child = bp_object(bp, ref, depth + 1);
            if (child != NULL) g_ptr_array_add(v->array, child);
        }
        return v;
    }
    if (type == 0xD) { // dict: count key refs, then count value refs
        guint64 count = 0;
        if (!bp_count(bp, &pos, info, &count, (gsize)bp->ref_size * 2)) return NULL;
        if (count > (bp->len - pos) / ((gsize)bp->ref_size * 2)) return NULL;
        PVal *v = pval_new(PV_DICT);
        gsize keys_at = pos;
        gsize vals_at = pos + (gsize)(count * bp->ref_size);
        for (guint64 i = 0; i < count; i++) {
            guint64 kref = 0, vref = 0;
            if (!bp_read_be(bp->bytes + keys_at + i * bp->ref_size, bp->ref_size, &kref)) break;
            if (!bp_read_be(bp->bytes + vals_at + i * bp->ref_size, bp->ref_size, &vref)) break;
            PVal *key = bp_object(bp, kref, depth + 1);
            if (key == NULL || key->kind != PV_STRING || key->text == NULL) {
                pval_free(key);
                continue;
            }
            PVal *val = bp_object(bp, vref, depth + 1);
            if (val == NULL) {
                pval_free(key);
                continue;
            }
            char *key_text = key->text;
            key->text = NULL;
            pval_free(key);
            g_hash_table_replace(v->dict, key_text, val);
        }
        return v;
    }
    return NULL;
}

static PVal *bplist_parse(const guint8 *data, gsize len) {
    if (data == NULL || len < 8 + 32 || memcmp(data, "bplist00", 8) != 0) return NULL;
    const guint8 *trailer = data + len - 32;
    BPlist bp;
    memset(&bp, 0, sizeof bp);
    bp.bytes = data;
    bp.len = len;
    bp.offset_size = trailer[6];
    bp.ref_size = trailer[7];
    if (bp.offset_size < 1 || bp.offset_size > 8 || bp.ref_size < 1 || bp.ref_size > 8) return NULL;
    if (!bp_read_be(trailer + 8, 8, &bp.num_objects) ||
        !bp_read_be(trailer + 16, 8, &bp.top_object) ||
        !bp_read_be(trailer + 24, 8, &bp.offset_table))
        return NULL;
    if (bp.num_objects == 0 || bp.num_objects > len) return NULL;
    if (bp.offset_table >= len || bp.offset_table < 8) return NULL;
    if (bp.num_objects > (len - bp.offset_table) / bp.offset_size) return NULL;
    if (bp.top_object >= bp.num_objects) return NULL;
    return bp_object(&bp, bp.top_object, 0);
}

static void safari_collect_root(PVal *root, GPtrArray *out) {
    if (root == NULL || root->kind != PV_DICT) return;
    PVal *children = pval_dict_get(root, "Children");
    if (children != NULL && children->kind == PV_ARRAY) {
        for (guint i = 0; i < children->array->len; i++)
            safari_entry(g_ptr_array_index(children->array, i), "", out);
    } else if (pval_dict_string(root, "URLString") != NULL) {
        safari_entry(root, "", out);
    }
}

GPtrArray *migration_bookmarks_safari_plist(const char *data, gsize len) {
    GPtrArray *out = links_array_new();
    if (data == NULL) return out;
    if (len == 0 && data[0] != '\0') len = strlen(data);
    if (len >= 8 && memcmp(data, "bplist00", 8) == 0) {
        PVal *root = bplist_parse((const guint8 *)data, len);
        if (root != NULL) {
            safari_collect_root(root, out);
            pval_free(root);
        }
        return out;
    }
    PlistParser pp = {0};
    pp.stack = g_ptr_array_new_with_free_func(pframe_free);
    pp.roots = g_ptr_array_new_with_free_func(pval_free);
    GMarkupParser parser = { .start_element = plist_start, .text = plist_text, .end_element = plist_end };
    GMarkupParseContext *ctx = g_markup_parse_context_new(&parser, 0, &pp, NULL);
    if (!g_markup_parse_context_parse(ctx, data, (gssize)len, NULL) ||
        !g_markup_parse_context_end_parse(ctx, NULL)) {
        g_markup_parse_context_free(ctx);
        g_ptr_array_unref(pp.stack);
        g_ptr_array_unref(pp.roots);
        return out;
    }
    g_markup_parse_context_free(ctx);
    if (pp.roots->len > 0) safari_collect_root(g_ptr_array_index(pp.roots, 0), out);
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
        // Safari's "Export Browsing Data" history: steps of a redirect and
        // pages that failed to load are not places anyone meant to go.
        if (mv_get(obj, "destination_url") != NULL) continue;
        MVal *failed = mv_get(obj, "latest_visit_was_load_failure");
        if (failed != NULL && failed->kind == MV_BOOL && failed->boolean) continue;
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

// How a history database's timestamps become Unix microseconds.
typedef enum {
    SQLITE_EPOCH_NONE,   // already microseconds since 1970 (Firefox)
    SQLITE_EPOCH_WEBKIT, // microseconds since 1601 (Chrome)
    SQLITE_EPOCH_MAC,    // seconds since 2001 (Safari)
} SqliteEpoch;

static GPtrArray *sqlite_read_history(const char *path, const char *sql, SqliteEpoch epoch,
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
    static const gint64 mac_epoch_offset = 978307200LL;            // 2001 -> 1970, seconds
    while (sqlite_api.step(stmt) == 100) { // SQLITE_ROW
        const unsigned char *url = sqlite_api.column_text(stmt, 0);
        const unsigned char *title = sqlite_api.column_text(stmt, 1);
        gint64 time = sqlite_api.column_int64(stmt, 2);
        if (epoch == SQLITE_EPOCH_WEBKIT && time > webkit_epoch_offset) time -= webkit_epoch_offset;
        else if (epoch == SQLITE_EPOCH_MAC && time > 0) time = (time + mac_epoch_offset) * 1000000LL;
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
                               SQLITE_EPOCH_WEBKIT, error);
}

GPtrArray *migration_history_firefox_sqlite(const char *path, GError **error) {
    return sqlite_read_history(path,
                               "SELECT url, title, COALESCE(last_visit_date, 0) FROM moz_places "
                               "ORDER BY last_visit_date DESC LIMIT 10000",
                               SQLITE_EPOCH_NONE, error);
}

// Safari's History.db: one row per history_items entry with the newest visit's
// time and its newest non-empty title (titles live on visits).
GPtrArray *migration_history_safari_sqlite(const char *path, GError **error) {
    return sqlite_read_history(
        path,
        "SELECT i.url, "
        "COALESCE((SELECT v2.title FROM history_visits v2 WHERE v2.history_item = i.id "
        "AND v2.title IS NOT NULL AND v2.title != '' ORDER BY v2.visit_time DESC LIMIT 1), ''), "
        "CAST(MAX(v.visit_time) AS INTEGER) "
        "FROM history_items i JOIN history_visits v ON v.history_item = i.id "
        "WHERE i.url IS NOT NULL "
        "GROUP BY i.id ORDER BY MAX(v.visit_time) DESC LIMIT 10000",
        SQLITE_EPOCH_MAC, error);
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
            if (strcmp(name, "history_items") == 0) {
                found = MIGRATION_HISTORY_SAFARI_SQLITE;
                break;
            }
            if (strcmp(name, "urls") == 0) found = MIGRATION_HISTORY_CHROME_SQLITE;
        }
        sqlite_api.finalize(stmt);
    }
    sqlite_api.close(db);
    return found;
}

// ── open tabs: Chromium session file (SNSS) ─────────────────────────────────

typedef struct {
    const guint8 *data;
    gsize len;
    gsize at;
} SnssCursor;

static gboolean snss_take(SnssCursor *c, gsize n, const guint8 **out) {
    if (n > c->len - c->at) return FALSE;
    if (out != NULL) *out = c->data + c->at;
    c->at += n;
    return TRUE;
}

static gboolean snss_u8(SnssCursor *c, guint8 *out) {
    const guint8 *p = NULL;
    if (!snss_take(c, 1, &p)) return FALSE;
    *out = p[0];
    return TRUE;
}

static gboolean snss_u16(SnssCursor *c, guint16 *out) {
    const guint8 *p = NULL;
    if (!snss_take(c, 2, &p)) return FALSE;
    *out = (guint16)(p[0] | ((guint16)p[1] << 8));
    return TRUE;
}

static gboolean snss_i32(SnssCursor *c, gint32 *out) {
    const guint8 *p = NULL;
    if (!snss_take(c, 4, &p)) return FALSE;
    guint32 v = (guint32)p[0] | ((guint32)p[1] << 8) | ((guint32)p[2] << 16) | ((guint32)p[3] << 24);
    *out = (gint32)v;
    return TRUE;
}

static gboolean snss_u64(SnssCursor *c, guint64 *out) {
    const guint8 *p = NULL;
    if (!snss_take(c, 8, &p)) return FALSE;
    guint64 v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | (guint64)p[i];
    *out = v;
    return TRUE;
}

static void snss_skip(SnssCursor *c, gsize n) {
    if (n >= c->len - c->at) c->at = c->len;
    else c->at += n;
}

// A pickle string: a byte count, the bytes, padding to four.
static char *snss_utf8(SnssCursor *c) {
    gint32 count = 0;
    if (!snss_i32(c, &count) || count < 0) return NULL;
    const guint8 *bytes = NULL;
    if (!snss_take(c, (gsize)count, &bytes)) return NULL;
    snss_skip(c, (4 - ((gsize)count % 4)) % 4);
    return g_strndup((const char *)bytes, (gsize)count);
}

// A pickle string16: a unit count, UTF-16LE, padding to four.
static char *snss_utf16(SnssCursor *c) {
    gint32 count = 0;
    if (!snss_i32(c, &count) || count < 0) return NULL;
    gsize units = (gsize)count;
    if (units > (c->len - c->at) / 2) return NULL;
    const guint8 *bytes = NULL;
    if (!snss_take(c, units * 2, &bytes)) return NULL;
    snss_skip(c, (4 - ((units * 2) % 4)) % 4);
    GString *be = g_string_sized_new(units * 2);
    for (gsize i = 0; i < units; i++) {
        g_string_append_c(be, (char)bytes[i * 2 + 1]);
        g_string_append_c(be, (char)bytes[i * 2]);
    }
    gchar *utf8 = g_convert(be->str, (gssize)be->len, "UTF-8", "UTF-16BE", NULL, NULL, NULL);
    g_string_free(be, TRUE);
    return utf8 != NULL ? utf8 : g_strdup("");
}

typedef struct {
    char *url;
    char *title;
} NavEntry;

static void nav_entry_free(gpointer data) {
    NavEntry *e = data;
    if (e == NULL) return;
    g_free(e->url);
    g_free(e->title);
    g_free(e);
}

static void tab_entries_free(gpointer data) {
    if (data != NULL) g_hash_table_unref(data);
}

typedef struct {
    char *title;
    gboolean collapsed;
} GroupMeta;

static void group_meta_free(gpointer data) {
    GroupMeta *m = data;
    if (m == NULL) return;
    g_free(m->title);
    g_free(m);
}

typedef struct {
    gint32 tab;
    gint32 index;
    int seen;
} TabOrder;

static int tab_order_compare(const void *a, const void *b) {
    const TabOrder *x = a, *y = b;
    if (x->index != y->index) return x->index < y->index ? -1 : 1;
    if (x->seen != y->seen) return x->seen < y->seen ? -1 : 1;
    return x->tab < y->tab ? -1 : (x->tab > y->tab ? 1 : 0);
}

static void imported_tab_free(gpointer data) {
    ImportedTab *t = data;
    if (t == NULL) return;
    g_free(t->url);
    g_free(t->title);
    g_free(t->group);
    g_free(t);
}

#define SNSS_LIMIT 300

typedef struct {
    GHashTable *window_of;    // tab -> window
    GHashTable *window_tabs;  // window -> GPtrArray of tabs (as pointers)
    GArray *window_order;     // gint32, insertion order
    GHashTable *window_seen;  // window -> window
    GHashTable *window_type;  // window -> type (0 encoded as NULL)
    GHashTable *tab_index;    // tab -> index
    GHashTable *tab_seen;     // tab -> first-seen order (0 encoded as NULL)
    GHashTable *entries;      // tab -> GHashTable index -> NavEntry*
    GHashTable *selected;     // tab -> selected index
    GHashTable *pinned;       // tab -> tab
    GHashTable *tab_group;    // tab -> token string (owned)
    GHashTable *meta;         // token -> GroupMeta*
    int seen_count;
} SnssState;

static gpointer tab_key(gint32 value) { return GINT_TO_POINTER((gint)value); }
static gint32 tab_id(gpointer key) { return (gint32)GPOINTER_TO_INT(key); }

static void snss_note_tab(SnssState *st, gint32 tab) {
    if (g_hash_table_contains(st->tab_seen, tab_key(tab))) return;
    g_hash_table_insert(st->tab_seen, tab_key(tab), GINT_TO_POINTER(st->seen_count));
    st->seen_count++;
}

static void snss_note_window(SnssState *st, gint32 window) {
    if (g_hash_table_contains(st->window_seen, tab_key(window))) return;
    g_hash_table_insert(st->window_seen, tab_key(window), tab_key(window));
    g_array_append_val(st->window_order, window);
}

static void snss_window_remove_tab(SnssState *st, gint32 window, gint32 tab) {
    GPtrArray *tabs = g_hash_table_lookup(st->window_tabs, tab_key(window));
    if (tabs == NULL) return;
    for (guint i = 0; i < tabs->len; i++) {
        if (tab_id(g_ptr_array_index(tabs, i)) == tab) {
            g_ptr_array_remove_index(tabs, i);
            return;
        }
    }
}

static void snss_close_tab(SnssState *st, gint32 tab) {
    gpointer window = g_hash_table_lookup(st->window_of, tab_key(tab));
    if (window != NULL) snss_window_remove_tab(st, tab_id(window), tab);
    g_hash_table_remove(st->window_of, tab_key(tab));
    g_hash_table_remove(st->tab_index, tab_key(tab));
    g_hash_table_remove(st->entries, tab_key(tab));
    g_hash_table_remove(st->selected, tab_key(tab));
    g_hash_table_remove(st->pinned, tab_key(tab));
    g_hash_table_remove(st->tab_group, tab_key(tab));
}

static char *snss_token_key(guint64 high, guint64 low) {
    return g_strdup_printf("%" G_GUINT64_FORMAT "/%" G_GUINT64_FORMAT, high, low);
}

static char *snss_title_fit(const char *title, const char *url) {
    char *copy = g_strdup(title != NULL ? title : "");
    g_strstrip(copy);
    if (copy[0] != '\0') {
        if (g_utf8_strlen(copy, -1) > 300) {
            char *shortened = g_utf8_substring(copy, 0, 300);
            g_free(copy);
            return shortened;
        }
        return copy;
    }
    g_free(copy);
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    const char *host = uri != NULL ? g_uri_get_host(uri) : NULL;
    char *out = host != NULL && host[0] != '\0' ? g_strdup(host) : g_strdup(url);
    if (uri != NULL) g_uri_unref(uri);
    return out;
}

static gboolean snss_web_url(const char *url) {
    return url != NULL && (g_ascii_strncasecmp(url, "http://", 7) == 0 ||
                           g_ascii_strncasecmp(url, "https://", 8) == 0);
}

GPtrArray *migration_tabs_chromium_session(const void *data, gsize len) {
    GPtrArray *out = g_ptr_array_new_with_free_func(imported_tab_free);
    if (data == NULL || len < 8 || memcmp(data, "SNSS", 4) != 0) return out;
    SnssCursor file = { .data = data, .len = len, .at = 4 };
    gint32 version = 0;
    if (!snss_i32(&file, &version) || (version != 1 && version != 3)) return out;

    SnssState st;
    memset(&st, 0, sizeof st);
    st.window_of = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.window_tabs = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, (GDestroyNotify)g_ptr_array_unref);
    st.window_order = g_array_new(FALSE, FALSE, sizeof(gint32));
    st.window_seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.window_type = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.tab_index = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.tab_seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.entries = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, tab_entries_free);
    st.selected = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.pinned = g_hash_table_new(g_direct_hash, g_direct_equal);
    st.tab_group = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    st.meta = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, group_meta_free);

    while (file.at < file.len) {
        guint16 size = 0;
        if (!snss_u16(&file, &size) || size < 1) break;
        guint8 command = 0;
        if (!snss_u8(&file, &command)) break;
        if ((gsize)(size - 1) > file.len - file.at) break;
        SnssCursor frame = { .data = file.data + file.at, .len = (gsize)(size - 1), .at = 0 };
        file.at += (gsize)(size - 1);
        switch (command) {
        case 0: { // window: which window a tab is in
            gint32 window = 0, tab = 0;
            if (snss_i32(&frame, &window) && snss_i32(&frame, &tab)) {
                gpointer old = g_hash_table_lookup(st.window_of, tab_key(tab));
                if (old != NULL) snss_window_remove_tab(&st, tab_id(old), tab);
                g_hash_table_insert(st.window_of, tab_key(tab), tab_key(window));
                GPtrArray *tabs = g_hash_table_lookup(st.window_tabs, tab_key(window));
                if (tabs == NULL) {
                    tabs = g_ptr_array_new();
                    g_hash_table_insert(st.window_tabs, tab_key(window), tabs);
                }
                gboolean present = FALSE;
                for (guint i = 0; i < tabs->len; i++) {
                    if (tab_id(g_ptr_array_index(tabs, i)) == tab) { present = TRUE; break; }
                }
                if (!present) g_ptr_array_add(tabs, tab_key(tab));
                snss_note_window(&st, window);
                snss_note_tab(&st, tab);
            }
            break;
        }
        case 2: { // index: a tab's place in its window
            gint32 tab = 0, index = 0;
            if (snss_i32(&frame, &tab) && snss_i32(&frame, &index)) {
                g_hash_table_replace(st.tab_index, tab_key(tab), tab_key(index));
                snss_note_tab(&st, tab);
            }
            break;
        }
        case 6: { // navigation: pickle size, tab, entry index, url, title
            snss_skip(&frame, 4);
            gint32 tab = 0, index = 0;
            char *url = NULL, *title = NULL;
            if (snss_i32(&frame, &tab) && snss_i32(&frame, &index) &&
                (url = snss_utf8(&frame)) != NULL && (title = snss_utf16(&frame)) != NULL) {
                NavEntry *e = g_new0(NavEntry, 1);
                e->url = url;
                e->title = title;
                GHashTable *tabmap = g_hash_table_lookup(st.entries, tab_key(tab));
                if (tabmap == NULL) {
                    tabmap = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, nav_entry_free);
                    g_hash_table_insert(st.entries, tab_key(tab), tabmap);
                }
                g_hash_table_replace(tabmap, tab_key(index), e);
                snss_note_tab(&st, tab);
            } else {
                g_free(url);
                g_free(title);
            }
            break;
        }
        case 7: { // selectedNavigation
            gint32 tab = 0, index = 0;
            if (snss_i32(&frame, &tab) && snss_i32(&frame, &index)) {
                g_hash_table_replace(st.selected, tab_key(tab), tab_key(index));
                snss_note_tab(&st, tab);
            }
            break;
        }
        case 9: { // windowType: 0 is a normal window
            gint32 window = 0, type = 0;
            if (snss_i32(&frame, &window) && snss_i32(&frame, &type)) {
                g_hash_table_replace(st.window_type, tab_key(window), tab_key(type));
                snss_note_window(&st, window);
            }
            break;
        }
        case 12: { // pinned
            gint32 tab = 0;
            guint8 state = 0;
            if (snss_i32(&frame, &tab) && snss_u8(&frame, &state)) {
                if (state != 0) g_hash_table_insert(st.pinned, tab_key(tab), tab_key(tab));
                else g_hash_table_remove(st.pinned, tab_key(tab));
                snss_note_tab(&st, tab);
            }
            break;
        }
        case 16: { // tabClosed
            gint32 tab = 0;
            if (snss_i32(&frame, &tab)) snss_close_tab(&st, tab);
            break;
        }
        case 17: { // windowClosed
            gint32 window = 0;
            if (snss_i32(&frame, &window)) {
                g_hash_table_remove(st.window_type, tab_key(window));
                GPtrArray *tabs = g_hash_table_lookup(st.window_tabs, tab_key(window));
                while (tabs != NULL && tabs->len > 0) snss_close_tab(&st, tab_id(g_ptr_array_index(tabs, 0)));
                g_hash_table_remove(st.window_tabs, tab_key(window));
            }
            break;
        }
        case 24: { // pruned: entries [index, index + count) are gone
            gint32 tab = 0, index = 0, count = 0;
            if (snss_i32(&frame, &tab) && snss_i32(&frame, &index) && snss_i32(&frame, &count) &&
                index >= 0 && count > 0) {
                GHashTable *tabmap = g_hash_table_lookup(st.entries, tab_key(tab));
                if (tabmap != NULL) {
                    GHashTable *kept = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, nav_entry_free);
                    gint64 from = index, end = (gint64)index + count;
                    typedef struct {
                        gint32 from;
                        gint32 to;
                        gpointer value;
                    } MovedEntry;
                    GArray *moved = g_array_new(FALSE, FALSE, sizeof(MovedEntry));
                    GHashTableIter it;
                    gpointer k, v;
                    g_hash_table_iter_init(&it, tabmap);
                    while (g_hash_table_iter_next(&it, &k, &v)) {
                        gint64 at = tab_id(k);
                        gint64 to = at < from ? at : (at >= end ? at - count : -1);
                        if (to < 0) continue;
                        MovedEntry m = { .from = tab_id(k), .to = (gint32)to, .value = v };
                        g_array_append_val(moved, m);
                    }
                    for (guint i = 0; i < moved->len; i++) {
                        MovedEntry *m = &g_array_index(moved, MovedEntry, i);
                        g_hash_table_steal(tabmap, tab_key(m->from));
                        g_hash_table_replace(kept, tab_key(m->to), m->value);
                    }
                    g_array_free(moved, TRUE);
                    g_hash_table_unref(tabmap); // frees the entries not moved
                    g_hash_table_steal(st.entries, tab_key(tab));
                    g_hash_table_insert(st.entries, tab_key(tab), kept);
                    gpointer cur_p = g_hash_table_lookup(st.selected, tab_key(tab));
                    if (g_hash_table_contains(st.selected, tab_key(tab))) {
                        gint64 current = tab_id(cur_p);
                        if (current < from) {
                            // unchanged
                        } else if (current >= end) {
                            g_hash_table_replace(st.selected, tab_key(tab), tab_key((gint32)(current - count)));
                        } else if (index > 0) {
                            g_hash_table_replace(st.selected, tab_key(tab), tab_key(index - 1));
                        } else {
                            g_hash_table_remove(st.selected, tab_key(tab));
                        }
                    }
                }
            }
            break;
        }
        case 25: { // group: tab, padding, token (high, low), in-a-group
            gint32 tab = 0;
            if (snss_i32(&frame, &tab)) {
                snss_skip(&frame, 4);
                guint64 high = 0, low = 0;
                guint8 in_group = 0;
                if (snss_u64(&frame, &high) && snss_u64(&frame, &low) && snss_u8(&frame, &in_group)) {
                    if (in_group == 0) {
                        g_hash_table_remove(st.tab_group, tab_key(tab));
                    } else {
                        g_hash_table_replace(st.tab_group, tab_key(tab), snss_token_key(high, low));
                    }
                }
                snss_note_tab(&st, tab);
            }
            break;
        }
        case 27: { // groupMetadata: token, title, colour, collapsed
            snss_skip(&frame, 4);
            guint64 high = 0, low = 0;
            char *title = NULL;
            if (snss_u64(&frame, &high) && snss_u64(&frame, &low) && (title = snss_utf16(&frame)) != NULL) {
                snss_skip(&frame, 4);
                gint32 collapsed = 0;
                gboolean have_collapsed = snss_i32(&frame, &collapsed);
                char *token = snss_token_key(high, low);
                GroupMeta *m = g_new0(GroupMeta, 1);
                m->title = title;
                m->collapsed = have_collapsed && collapsed != 0;
                g_hash_table_replace(st.meta, token, m);
            } else {
                g_free(title);
            }
            break;
        }
        default:
            break;
        }
    }

    GHashTable *group_titles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    for (guint wi = 0; wi < st.window_order->len && out->len < SNSS_LIMIT; wi++) {
        gint32 window = g_array_index(st.window_order, gint32, wi);
        gpointer type_p = g_hash_table_lookup(st.window_type, tab_key(window));
        if (type_p != NULL && tab_id(type_p) != 0) continue; // popups, apps, devtools
        GPtrArray *tabs = g_hash_table_lookup(st.window_tabs, tab_key(window));
        if (tabs == NULL || tabs->len == 0) continue;

        GArray *order = g_array_new(FALSE, FALSE, sizeof(TabOrder));
        for (guint i = 0; i < tabs->len; i++) {
            gint32 tab = tab_id(g_ptr_array_index(tabs, i));
            TabOrder item = { .tab = tab, .index = G_MAXINT32, .seen = G_MAXINT };
            gpointer ip = g_hash_table_lookup(st.tab_index, tab_key(tab));
            if (g_hash_table_contains(st.tab_index, tab_key(tab))) item.index = tab_id(ip);
            gpointer sp = g_hash_table_lookup(st.tab_seen, tab_key(tab));
            if (g_hash_table_contains(st.tab_seen, tab_key(tab)))
                item.seen = (int)GPOINTER_TO_INT(sp);
            g_array_append_val(order, item);
        }
        qsort(order->data, order->len, sizeof(TabOrder), tab_order_compare);
        for (guint i = 0; i < order->len && out->len < SNSS_LIMIT; i++) {
            TabOrder *item = &g_array_index(order, TabOrder, i);
            GHashTable *tabmap = g_hash_table_lookup(st.entries, tab_key(item->tab));
            if (tabmap == NULL || g_hash_table_size(tabmap) == 0) continue;
            gboolean have_at = FALSE;
            gint32 at = 0;
            if (g_hash_table_contains(st.selected, tab_key(item->tab))) {
                gint32 sel = tab_id(g_hash_table_lookup(st.selected, tab_key(item->tab)));
                if (g_hash_table_contains(tabmap, tab_key(sel))) {
                    at = sel;
                    have_at = TRUE;
                }
            }
            if (!have_at) {
                GHashTableIter it;
                gpointer k, v;
                (void)v;
                gboolean first = TRUE;
                g_hash_table_iter_init(&it, tabmap);
                while (g_hash_table_iter_next(&it, &k, &v)) {
                    if (first || tab_id(k) > at) {
                        at = tab_id(k);
                        first = FALSE;
                    }
                }
            }
            NavEntry *entry = g_hash_table_lookup(tabmap, tab_key(at));
            if (entry == NULL || !snss_web_url(entry->url)) continue;
            ImportedTab *tab = g_new0(ImportedTab, 1);
            tab->url = g_strdup(entry->url);
            tab->title = snss_title_fit(entry->title, entry->url);
            tab->pinned = g_hash_table_contains(st.pinned, tab_key(item->tab));
            if (!tab->pinned) {
                const char *token = g_hash_table_lookup(st.tab_group, tab_key(item->tab));
                if (token != NULL) {
                    const char *known = g_hash_table_lookup(group_titles, token);
                    if (known != NULL) {
                        tab->group = g_strdup(known);
                    } else {
                        GroupMeta *m = g_hash_table_lookup(st.meta, token);
                        char *name = NULL;
                        if (m != NULL && m->title != NULL) {
                            char *trimmed = g_strstrip(g_strdup(m->title));
                            if (trimmed[0] != '\0') name = g_utf8_strlen(trimmed, -1) > 300
                                                              ? g_utf8_substring(trimmed, 0, 300)
                                                              : g_strdup(trimmed);
                            g_free(trimmed);
                        }
                        if (name == NULL)
                            name = g_strdup_printf("Group %u", g_hash_table_size(group_titles) + 1);
                        g_hash_table_insert(group_titles, g_strdup(token), g_strdup(name));
                        tab->group = name;
                    }
                }
            }
            g_ptr_array_add(out, tab);
        }
        g_array_free(order, TRUE);
    }

    g_hash_table_unref(group_titles);
    g_hash_table_unref(st.window_of);
    g_hash_table_unref(st.window_tabs);
    g_array_free(st.window_order, TRUE);
    g_hash_table_unref(st.window_seen);
    g_hash_table_unref(st.window_type);
    g_hash_table_unref(st.tab_index);
    g_hash_table_unref(st.tab_seen);
    g_hash_table_unref(st.entries);
    g_hash_table_unref(st.selected);
    g_hash_table_unref(st.pinned);
    g_hash_table_unref(st.tab_group);
    g_hash_table_unref(st.meta);
    return out;
}

void migration_tabs_free(GPtrArray *tabs) {
    if (tabs != NULL) g_ptr_array_unref(tabs);
}

// ── unpacked extension folders ──────────────────────────────────────────────

static int version_part_compare(const char *a, const char *b) {
    for (;;) {
        while (*a == '.' || *a == '_') a++;
        while (*b == '.' || *b == '_') b++;
        if (*a == '\0' || *b == '\0') return *a == *b ? 0 : (*a == '\0' ? -1 : 1);
        char *ea = NULL, *eb = NULL;
        long long na = g_ascii_strtoll(a, &ea, 10);
        long long nb = g_ascii_strtoll(b, &eb, 10);
        if (ea != a && eb != b) {
            if (na != nb) return na < nb ? -1 : 1;
        } else {
            while (*a != '\0' && *a != '.' && *a != '_' && *b != '\0' && *b != '.' && *b != '_') {
                if (*a != *b) return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
                a++;
                b++;
            }
        }
        a = ea != NULL ? ea : a;
        b = eb != NULL ? eb : b;
        while (*a != '\0' && *a != '.' && *a != '_' && *b != '\0' && *b != '.' && *b != '_') a++;
        while (*b != '\0' && *b != '.' && *b != '_') b++;
    }
}

static gboolean has_manifest(const char *dir) {
    char *manifest = g_build_filename(dir, "manifest.json", NULL);
    gboolean ok = g_file_test(manifest, G_FILE_TEST_IS_REGULAR);
    g_free(manifest);
    return ok;
}

static void add_extension_dir(GPtrArray *dirs, const char *dir) {
    char *canonical = realpath(dir, NULL);
    char *path = canonical != NULL ? g_strdup(canonical) : g_canonicalize_filename(dir, NULL);
    free(canonical);
    g_ptr_array_add(dirs, path);
}

static int str_compare(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

char **migration_extension_dirs(const char *dir) {
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    if (dir != NULL && dir[0] != '\0' && g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        if (has_manifest(dir)) {
            add_extension_dir(dirs, dir);
        } else {
            GDir *root = g_dir_open(dir, 0, NULL);
            const char *name = NULL;
            while (root != NULL && (name = g_dir_read_name(root)) != NULL) {
                if (name[0] == '.') continue;
                char *id_dir = g_build_filename(dir, name, NULL);
                if (!g_file_test(id_dir, G_FILE_TEST_IS_DIR)) {
                    g_free(id_dir);
                    continue;
                }
                if (has_manifest(id_dir)) {
                    add_extension_dir(dirs, id_dir);
                } else {
                    // A browser's Extensions/<id>/<version>/: highest version.
                    char *best = NULL;
                    GDir *versions = g_dir_open(id_dir, 0, NULL);
                    const char *vname = NULL;
                    while (versions != NULL && (vname = g_dir_read_name(versions)) != NULL) {
                        if (vname[0] == '.') continue;
                        char *vdir = g_build_filename(id_dir, vname, NULL);
                        if (g_file_test(vdir, G_FILE_TEST_IS_DIR) && has_manifest(vdir)) {
                            if (best == NULL || version_part_compare(vname, best) > 0) {
                                g_free(best);
                                best = g_strdup(vname);
                            }
                        }
                        g_free(vdir);
                    }
                    if (versions != NULL) g_dir_close(versions);
                    if (best != NULL) {
                        char *chosen = g_build_filename(id_dir, best, NULL);
                        add_extension_dir(dirs, chosen);
                        g_free(chosen);
                        g_free(best);
                    }
                }
                g_free(id_dir);
            }
            if (root != NULL) g_dir_close(root);
        }
    }
    if (dirs->len > 1) g_ptr_array_sort(dirs, str_compare);
    g_ptr_array_add(dirs, NULL);
    char **out = (char **)g_ptr_array_free(dirs, FALSE);
    return out;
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
    if (data != NULL && len >= 8 && memcmp(data, "bplist00", 8) == 0)
        return MIGRATION_BOOKMARKS_SAFARI_PLIST;
    if (data != NULL && len >= 8 && memcmp(data, "SNSS", 4) == 0) {
        guint32 version = (guint32)(guint8)data[4] | ((guint32)(guint8)data[5] << 8) |
                          ((guint32)(guint8)data[6] << 16) | ((guint32)(guint8)data[7] << 24);
        if (version == 1 || version == 3) return MIGRATION_TABS_CHROMIUM_SESSION;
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
        out = migration_bookmarks_safari_plist(data, len);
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
    if (use == MIGRATION_HISTORY_SAFARI_SQLITE) {
        if (path == NULL) {
            if (error != NULL) g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "no file given");
            return NULL;
        }
        return migration_history_safari_sqlite(path, error);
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
