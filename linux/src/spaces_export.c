#include "spaces_export.h"

#include <glib/gstdio.h>
#include <math.h>
#include <string.h>

// Own error domain so the core module links with glib only (like session.c).
#define SPACES_EXPORT_ERROR (spaces_export_error_quark())
G_DEFINE_QUARK(search-spaces-export-error-quark, spaces_export_error)

// ── a small JSON reader ─────────────────────────────────────────────────────
// Only what the spaces file needs: objects, arrays, strings, numbers, booleans
// and null. Written out rather than pulled from a library because the rest of
// the Linux port's core modules are plain GLib.

typedef enum { J_NULL, J_BOOL, J_NUMBER, J_STRING, J_ARRAY, J_OBJECT } JKind;

typedef struct JVal JVal;
struct JVal {
    JKind kind;
    gboolean boolean;
    double number;
    char *string;
    GPtrArray *array; // JVal*
    GHashTable *object; // char* -> JVal*
};

static void jval_free(gpointer data) {
    JVal *v = data;
    if (v == NULL) return;
    if (v->kind == J_STRING) g_free(v->string);
    else if (v->kind == J_ARRAY && v->array != NULL) g_ptr_array_unref(v->array);
    else if (v->kind == J_OBJECT && v->object != NULL) g_hash_table_unref(v->object);
    g_free(v);
}

typedef struct {
    const char *p;
    GError **error;
    gboolean failed;
} JParser;

static void jp_fail(JParser *jp, const char *message) {
    if (jp->failed) return;
    jp->failed = TRUE;
    if (jp->error != NULL && *jp->error == NULL)
        g_set_error(jp->error, SPACES_EXPORT_ERROR, 1, "invalid spaces JSON: %s", message);
}

static void jp_ws(JParser *jp) {
    while (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\n' || *jp->p == '\r') jp->p++;
}

static JVal *jp_value(JParser *jp);

static char *jp_string_raw(JParser *jp) {
    if (*jp->p != '"') {
        jp_fail(jp, "expected string");
        return NULL;
    }
    jp->p++;
    GString *out = g_string_new(NULL);
    while (*jp->p != '\0' && *jp->p != '"') {
        unsigned char c = (unsigned char)*jp->p++;
        if (c == '\\') {
            char esc = *jp->p++;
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
                    char h = jp->p[i];
                    if (h == '\0') {
                        jp_fail(jp, "short \\u escape");
                        g_string_free(out, TRUE);
                        return NULL;
                    }
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= (guint)(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= (guint)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= (guint)(h - 'A' + 10);
                    else {
                        jp_fail(jp, "bad \\u escape");
                        g_string_free(out, TRUE);
                        return NULL;
                    }
                }
                jp->p += 4;
                char buf[8];
                int n = g_unichar_to_utf8((gunichar)code, buf);
                g_string_append_len(out, buf, n);
                break;
            }
            default:
                jp_fail(jp, "bad string escape");
                g_string_free(out, TRUE);
                return NULL;
            }
        } else {
            g_string_append_c(out, (char)c);
        }
    }
    if (*jp->p != '"') {
        jp_fail(jp, "unterminated string");
        g_string_free(out, TRUE);
        return NULL;
    }
    jp->p++;
    return g_string_free(out, FALSE);
}

static JVal *jp_value(JParser *jp) {
    jp_ws(jp);
    JVal *v = g_new0(JVal, 1);
    char c = *jp->p;
    if (c == '{') {
        jp->p++;
        v->kind = J_OBJECT;
        v->object = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, jval_free);
        jp_ws(jp);
        if (*jp->p == '}') {
            jp->p++;
            return v;
        }
        for (;;) {
            jp_ws(jp);
            char *key = jp_string_raw(jp);
            if (key == NULL) {
                jval_free(v);
                return NULL;
            }
            jp_ws(jp);
            if (*jp->p != ':') {
                g_free(key);
                jp_fail(jp, "expected ':'");
                jval_free(v);
                return NULL;
            }
            jp->p++;
            JVal *child = jp_value(jp);
            if (child == NULL) {
                g_free(key);
                jval_free(v);
                return NULL;
            }
            g_hash_table_replace(v->object, key, child);
            jp_ws(jp);
            if (*jp->p == ',') {
                jp->p++;
                continue;
            }
            if (*jp->p == '}') {
                jp->p++;
                return v;
            }
            jp_fail(jp, "expected ',' or '}'");
            jval_free(v);
            return NULL;
        }
    }
    if (c == '[') {
        jp->p++;
        v->kind = J_ARRAY;
        v->array = g_ptr_array_new_with_free_func(jval_free);
        jp_ws(jp);
        if (*jp->p == ']') {
            jp->p++;
            return v;
        }
        for (;;) {
            JVal *child = jp_value(jp);
            if (child == NULL) {
                jval_free(v);
                return NULL;
            }
            g_ptr_array_add(v->array, child);
            jp_ws(jp);
            if (*jp->p == ',') {
                jp->p++;
                continue;
            }
            if (*jp->p == ']') {
                jp->p++;
                return v;
            }
            jp_fail(jp, "expected ',' or ']'");
            jval_free(v);
            return NULL;
        }
    }
    if (c == '"') {
        v->kind = J_STRING;
        v->string = jp_string_raw(jp);
        if (v->string == NULL) {
            g_free(v);
            return NULL;
        }
        return v;
    }
    if (strncmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        v->kind = J_BOOL;
        v->boolean = TRUE;
        return v;
    }
    if (strncmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        v->kind = J_BOOL;
        v->boolean = FALSE;
        return v;
    }
    if (strncmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        v->kind = J_NULL;
        return v;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end = NULL;
        v->kind = J_NUMBER;
        v->number = g_ascii_strtod(jp->p, &end);
        if (end == jp->p) {
            jp_fail(jp, "bad number");
            g_free(v);
            return NULL;
        }
        jp->p = end;
        return v;
    }
    jp_fail(jp, "unexpected token");
    g_free(v);
    return NULL;
}

static JVal *j_get(JVal *v, const char *key) {
    if (v == NULL || v->kind != J_OBJECT || v->object == NULL) return NULL;
    return g_hash_table_lookup(v->object, key);
}

static const char *j_string(JVal *v, const char *key, const char *fallback) {
    JVal *f = j_get(v, key);
    return f != NULL && f->kind == J_STRING && f->string != NULL ? f->string : fallback;
}

static double j_number(JVal *v, const char *key, double fallback) {
    JVal *f = j_get(v, key);
    if (f != NULL && f->kind == J_NUMBER && isfinite(f->number)) return f->number;
    return fallback;
}

static gboolean j_bool(JVal *v, const char *key, gboolean fallback) {
    JVal *f = j_get(v, key);
    return f != NULL && f->kind == J_BOOL ? f->boolean : fallback;
}

static JVal *j_array(JVal *v, const char *key) {
    JVal *f = j_get(v, key);
    return f != NULL && f->kind == J_ARRAY ? f : NULL;
}

// ── writing ─────────────────────────────────────────────────────────────────

static void json_indent(GString *out, int depth) {
    for (int i = 0; i < depth; i++) g_string_append(out, "  ");
}

static void json_escape(GString *out, const char *text) {
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p != '\0'; p++) {
        switch (*p) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        default:
            if (*p < 0x20) g_string_append_printf(out, "\\u%04x", *p);
            else g_string_append_c(out, (char)*p);
        }
    }
    g_string_append_c(out, '"');
}

static void json_field_string(GString *out, int depth, const char *key, const char *value, gboolean last) {
    json_indent(out, depth);
    json_escape(out, key);
    g_string_append(out, ": ");
    json_escape(out, value);
    g_string_append(out, last ? "\n" : ",\n");
}

static void json_pin_array(GString *out, int depth, const Session *session) {
    if (session->pins->len == 0) {
        g_string_append(out, "[]");
        return;
    }
    g_string_append(out, "[\n");
    for (guint i = 0; i < session->pins->len; i++) {
        SessionPage *p = g_ptr_array_index(session->pins, i);
        json_indent(out, depth + 1);
        g_string_append(out, "{\n");
        json_field_string(out, depth + 2, "title", p->title ? p->title : "", FALSE);
        json_field_string(out, depth + 2, "url", p->url ? p->url : "", TRUE);
        json_indent(out, depth + 1);
        g_string_append(out, i + 1 == session->pins->len ? "}\n" : "},\n");
    }
    json_indent(out, depth);
    g_string_append(out, "]");
}

static void json_group_array(GString *out, int depth, const SessionSpace *s) {
    if (s->groups == NULL || s->groups->len == 0) {
        g_string_append(out, "[]");
        return;
    }
    g_string_append(out, "[\n");
    for (guint i = 0; i < s->groups->len; i++) {
        SessionGroup *g = g_ptr_array_index(s->groups, i);
        char id[32];
        g_snprintf(id, sizeof id, "%d", g->id);
        json_indent(out, depth + 1);
        g_string_append(out, "{\n");
        json_field_string(out, depth + 2, "id", id, FALSE);
        json_field_string(out, depth + 2, "name", g->name ? g->name : "", TRUE);
        json_indent(out, depth + 1);
        g_string_append(out, i + 1 == s->groups->len ? "}\n" : "},\n");
    }
    json_indent(out, depth);
    g_string_append(out, "]");
}

static void json_tab_array(GString *out, int depth, const SessionSpace *s) {
    if (s->tabs == NULL || s->tabs->len == 0) {
        g_string_append(out, "[]");
        return;
    }
    g_string_append(out, "[\n");
    for (guint i = 0; i < s->tabs->len; i++) {
        SessionPage *p = g_ptr_array_index(s->tabs, i);
        json_indent(out, depth + 1);
        g_string_append(out, "{\n");
        json_field_string(out, depth + 2, "title", p->title ? p->title : "", FALSE);
        json_field_string(out, depth + 2, "url", p->url ? p->url : "", p->group == 0);
        if (p->group != 0) {
            char gid[32];
            g_snprintf(gid, sizeof gid, "%d", p->group);
            json_indent(out, depth + 2);
            json_escape(out, "group");
            g_string_append(out, ": ");
            json_escape(out, gid);
            g_string_append(out, "\n");
        }
        json_indent(out, depth + 1);
        g_string_append(out, i + 1 == s->tabs->len ? "}\n" : "},\n");
    }
    json_indent(out, depth);
    g_string_append(out, "]");
}

static void json_space(GString *out, int depth, const SessionSpace *s) {
    json_indent(out, depth);
    g_string_append(out, "{\n");
    json_field_string(out, depth + 1, "name", s->name ? s->name : "Space", FALSE);
    char num[32];
    g_snprintf(num, sizeof num, "%d", s->color);
    json_indent(out, depth + 1);
    json_escape(out, "colour");
    g_string_append_printf(out, ": %s,\n", num);
    if (s->icon != NULL && s->icon[0]) {
        json_field_string(out, depth + 1, "icon", s->icon, FALSE);
    }
    if (s->gradient_count >= 2) {
        json_indent(out, depth + 1);
        json_escape(out, "gradient");
        g_string_append(out, ": {\n");
        json_indent(out, depth + 2);
        json_escape(out, "colours");
        g_string_append(out, ": [");
        for (guint i = 0; i < s->gradient_count; i++) {
            if (i > 0) g_string_append(out, ", ");
            json_escape(out, s->gradient[i] ? s->gradient[i] : "");
        }
        g_string_append(out, "],\n");
        json_indent(out, depth + 2);
        json_escape(out, "angle");
        g_string_append_printf(out, ": %g,\n", s->gradient_angle);
        json_indent(out, depth + 2);
        json_escape(out, "grain");
        g_string_append_printf(out, ": %s\n", s->gradient_grain ? "true" : "false");
        json_indent(out, depth + 1);
        g_string_append(out, "},\n");
    }
    json_indent(out, depth + 1);
    json_escape(out, "pins");
    g_string_append(out, ": [],\n");
    json_indent(out, depth + 1);
    json_escape(out, "folders");
    g_string_append(out, ": [],\n");
    json_indent(out, depth + 1);
    json_escape(out, "tabs");
    g_string_append(out, ": ");
    json_tab_array(out, depth + 1, s);
    g_string_append(out, ",\n");
    json_indent(out, depth + 1);
    json_escape(out, "groups");
    g_string_append(out, ": ");
    json_group_array(out, depth + 1, s);
    g_string_append(out, "\n");
    json_indent(out, depth);
    g_string_append(out, "}");
}

char *spaces_export_json(const Session *session, const char *profile_name, const char *exported_iso) {
    GString *out = g_string_new(NULL);
    g_string_append(out, "{\n");
    json_field_string(out, 1, "format", SPACES_EXPORT_FORMAT, FALSE);
    g_string_append_printf(out, "  \"version\": %d,\n", SPACES_EXPORT_VERSION);
    json_field_string(out, 1, "exported",
                      exported_iso && exported_iso[0] ? exported_iso : "1970-01-01T00:00:00Z", FALSE);
    json_indent(out, 1);
    json_escape(out, "profiles");
    g_string_append(out, ": [\n");
    json_indent(out, 2);
    g_string_append(out, "{\n");
    json_field_string(out, 3, "name", profile_name && profile_name[0] ? profile_name : "Personal", FALSE);
    json_indent(out, 3);
    json_escape(out, "everySpace");
    g_string_append(out, ": ");
    json_pin_array(out, 3, session);
    g_string_append(out, ",\n");
    json_indent(out, 3);
    json_escape(out, "spaces");
    g_string_append(out, ": [");
    if (session->spaces != NULL && session->spaces->len > 0) {
        g_string_append(out, "\n");
        for (guint i = 0; i < session->spaces->len; i++) {
            SessionSpace *s = g_ptr_array_index(session->spaces, i);
            json_space(out, 4, s);
            g_string_append(out, i + 1 == session->spaces->len ? "\n" : ",\n");
        }
        json_indent(out, 3);
    }
    g_string_append(out, "]\n");
    json_indent(out, 2);
    g_string_append(out, "}\n");
    json_indent(out, 1);
    g_string_append(out, "]\n");
    g_string_append(out, "}\n");
    return g_string_free(out, FALSE);
}

gboolean spaces_export_write_file(const Session *session, const char *profile_name, const char *path,
                                  GError **error) {
    if (session == NULL || path == NULL) return FALSE;
    GDateTime *now = g_date_time_new_now_utc();
    char *iso = now ? g_date_time_format(now, "%Y-%m-%dT%H:%M:%SZ") : NULL;
    char *json = spaces_export_json(session, profile_name, iso);
    if (now) g_date_time_unref(now);
    g_free(iso);
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    gboolean ok = g_file_set_contents(path, json, -1, error);
    g_free(json);
    return ok;
}

// ── reading ─────────────────────────────────────────────────────────────────

Session *spaces_import_json(const char *text, char **profile_name_out, GError **error) {
    if (profile_name_out != NULL) *profile_name_out = NULL;
    if (text == NULL) {
        if (error != NULL) g_set_error(error, SPACES_EXPORT_ERROR, 1, "empty spaces file");
        return NULL;
    }
    JParser jp = { .p = text, .error = error };
    JVal *root = jp_value(&jp);
    if (root == NULL) return NULL;
    jp_ws(&jp);
    if (jp.failed) {
        jval_free(root);
        return NULL;
    }
    const char *format = j_string(root, "format", NULL);
    if (g_strcmp0(format, SPACES_EXPORT_FORMAT) != 0) {
        if (error != NULL && *error == NULL)
            g_set_error(error, SPACES_EXPORT_ERROR, 1, "not a Search spaces file");
        jval_free(root);
        return NULL;
    }
    JVal *profiles = j_array(root, "profiles");
    if (profiles == NULL || profiles->array->len == 0) {
        if (error != NULL && *error == NULL)
            g_set_error(error, SPACES_EXPORT_ERROR, 1, "spaces file has no profiles");
        jval_free(root);
        return NULL;
    }
    JVal *profile = g_ptr_array_index(profiles->array, 0);
    const char *pname = j_string(profile, "name", "Personal");
    if (profile_name_out != NULL) *profile_name_out = g_strdup(pname ? pname : "Personal");

    Session *session = session_new();
    JVal *every = j_array(profile, "everySpace");
    for (guint i = 0; every != NULL && i < every->array->len; i++) {
        JVal *pin = g_ptr_array_index(every->array, i);
        const char *url = j_string(pin, "url", NULL);
        if (url != NULL && url[0]) session_pin_add(session, url, j_string(pin, "title", url));
    }

    JVal *spaces = j_array(profile, "spaces");
    for (guint i = 0; spaces != NULL && i < spaces->array->len; i++) {
        JVal *sv = g_ptr_array_index(spaces->array, i);
        const char *name = j_string(sv, "name", "Space");
        guint at = session_space_add(session, name && name[0] ? name : "Space");
        double colour = j_number(sv, "colour", 0.0);
        if (colour != 0.0) session_space_set_color(session, at, (int)colour);
        const char *icon = j_string(sv, "icon", NULL);
        if (icon != NULL && icon[0]) session_space_set_icon(session, at, icon);
        JVal *grad = j_get(sv, "gradient");
        if (grad != NULL && grad->kind == J_OBJECT) {
            JVal *cols = j_array(grad, "colours");
            char *c[3] = {0};
            guint got = 0;
            for (guint k = 0; cols != NULL && k < cols->array->len && got < 3; k++) {
                JVal *cv = g_ptr_array_index(cols->array, k);
                if (cv->kind == J_STRING && cv->string && cv->string[0]) c[got++] = cv->string;
            }
            if (got >= 2)
                session_space_set_gradient(session, at, (const char *const *)c, got,
                                           j_number(grad, "angle", 135.0), j_bool(grad, "grain", FALSE));
        }

        // Groups first, so tabs can point at them. Numeric ids are kept;
        // anything else gets the next free integer, mapped back for tabs.
        GHashTable *group_map = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
        GHashTable *used_ids = g_hash_table_new(g_direct_hash, g_direct_equal);
        JVal *groups = j_array(sv, "groups");
        int next_group = 1;
        for (guint k = 0; groups != NULL && k < groups->array->len; k++) {
            JVal *gv = g_ptr_array_index(groups->array, k);
            const char *gid = j_string(gv, "id", NULL);
            const char *gname = j_string(gv, "name", "Group");
            char *numeric_end = NULL;
            long parsed = gid ? strtol(gid, &numeric_end, 10) : 0;
            int id = 0;
            if (gid && numeric_end && *numeric_end == '\0' && parsed > 0 && parsed < 100000 &&
                !g_hash_table_contains(used_ids, GINT_TO_POINTER((int)parsed)))
                id = (int)parsed;
            if (id == 0) {
                id = next_group;
                while (g_hash_table_contains(used_ids, GINT_TO_POINTER(id))) id++;
            }
            g_hash_table_add(used_ids, GINT_TO_POINTER(id));
            while (g_hash_table_contains(used_ids, GINT_TO_POINTER(next_group))) next_group++;
            if (gid != NULL && gid[0]) g_hash_table_insert(group_map, g_strdup(gid), GINT_TO_POINTER(id));
            session_group_add(session, at, id, gname, 0, FALSE);
        }
        JVal *tabs = j_array(sv, "tabs");
        for (guint k = 0; tabs != NULL && k < tabs->array->len; k++) {
            JVal *tv = g_ptr_array_index(tabs->array, k);
            const char *url = j_string(tv, "url", NULL);
            if (url == NULL || !url[0]) continue;
            const char *gid = j_string(tv, "group", NULL);
            int tab_group = 0;
            if (gid != NULL && gid[0]) {
                gpointer mapped = g_hash_table_lookup(group_map, gid);
                tab_group = GPOINTER_TO_INT(mapped);
            }
            session_space_add_tab(session, at, url, j_string(tv, "title", url), tab_group);
        }
        // If a file has per-space pins instead of everySpace, keep them too.
        if (every == NULL || every->array->len == 0) {
            JVal *pins = j_array(sv, "pins");
            for (guint k = 0; pins != NULL && k < pins->array->len; k++) {
                JVal *pin = g_ptr_array_index(pins->array, k);
                const char *url = j_string(pin, "url", NULL);
                if (url != NULL && url[0]) session_pin_add(session, url, j_string(pin, "title", url));
            }
        }
        g_hash_table_unref(group_map);
        g_hash_table_unref(used_ids);
    }
    jval_free(root);
    return session;
}

Session *spaces_import_file(const char *path, char **profile_name_out, GError **error) {
    if (profile_name_out != NULL) *profile_name_out = NULL;
    char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, error)) return NULL;
    Session *session = spaces_import_json(text, profile_name_out, error);
    g_free(text);
    return session;
}
