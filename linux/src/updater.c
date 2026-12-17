#include "updater.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <libsoup/soup.h>
#include <string.h>

const char *updater_version(void) { return SEARCH_LINUX_VERSION; }

void updater_release_free(UpdateRelease *release) {
    if (release == NULL) return;
    g_free(release->tag_name);
    g_free(release->version);
    g_free(release->name);
    g_free(release->release_url);
    g_free(release->notes);
    g_free(release->asset_name);
    g_free(release->asset_url);
    g_free(release->checksum_name);
    g_free(release->checksum_url);
    g_free(release);
}

// ── version comparison ─────────────────────────────────────────────────────

static gboolean semver_parse(const char *input, long core[3], char **pre_out) {
    if (pre_out != NULL) *pre_out = NULL;
    if (input == NULL) return FALSE;
    const char *p = input;
    if (*p == 'v' || *p == 'V') p++;
    for (int i = 0; i < 3; i++) core[i] = 0;
    int parts = 0;
    while (parts < 3) {
        if (!g_ascii_isdigit(*p)) {
            if (parts == 0) return FALSE;
            break;
        }
        long n = 0;
        while (g_ascii_isdigit(*p)) {
            if (n > 100000000L) return FALSE;
            n = n * 10 + (*p - '0');
            p++;
        }
        core[parts++] = n;
        if (parts < 3) {
            if (*p == '.') {
                p++;
                if (!g_ascii_isdigit(*p)) return FALSE;
            } else {
                break;
            }
        }
    }
    if (parts == 0) return FALSE;
    if (parts == 3 && *p == '.') return FALSE;

    char *pre = NULL;
    if (*p == '-') {
        p++;
        const char *start = p;
        while (*p != '\0' && *p != '+') p++;
        if (p == start) return FALSE;
        for (const char *q = start; q < p; q++) {
            if (!(g_ascii_isalnum(*q) || *q == '-' || *q == '.')) return FALSE;
        }
        pre = g_strndup(start, (gsize)(p - start));
    }
    if (*p == '+') {
        p++;
        const char *start = p;
        while (*p != '\0') p++;
        if (p == start) {
            g_free(pre);
            return FALSE;
        }
        for (const char *q = start; q < p; q++) {
            if (!(g_ascii_isalnum(*q) || *q == '-' || *q == '.')) {
                g_free(pre);
                return FALSE;
            }
        }
    }
    if (*p != '\0') {
        g_free(pre);
        return FALSE;
    }
    if (pre_out != NULL) *pre_out = pre;
    else g_free(pre);
    return TRUE;
}

static int compare_prerelease(const char *a, const char *b) {
    const char *pa = a, *pb = b;
    while (*pa != '\0' || *pb != '\0') {
        if (*pa == '\0') return -1;
        if (*pb == '\0') return 1;
        const char *ea = strchr(pa, '.');
        if (ea == NULL) ea = pa + strlen(pa);
        const char *eb = strchr(pb, '.');
        if (eb == NULL) eb = pb + strlen(pb);
        gsize la = (gsize)(ea - pa), lb = (gsize)(eb - pb);
        gboolean na = TRUE, nb = TRUE;
        for (gsize i = 0; i < la; i++) {
            if (!g_ascii_isdigit(pa[i])) {
                na = FALSE;
                break;
            }
        }
        for (gsize i = 0; i < lb; i++) {
            if (!g_ascii_isdigit(pb[i])) {
                nb = FALSE;
                break;
            }
        }
        if (na && nb) {
            char *sa = g_strndup(pa, la);
            char *sb = g_strndup(pb, lb);
            long long va = g_ascii_strtoll(sa, NULL, 10);
            long long vb = g_ascii_strtoll(sb, NULL, 10);
            g_free(sa);
            g_free(sb);
            if (va != vb) return va < vb ? -1 : 1;
        } else if (na != nb) {
            return na ? -1 : 1; // numeric identifiers sort before alphanumeric
        } else {
            gsize min = la < lb ? la : lb;
            int cmp = memcmp(pa, pb, min);
            if (cmp != 0) return cmp < 0 ? -1 : 1;
            if (la != lb) return la < lb ? -1 : 1;
        }
        pa = *ea == '.' ? ea + 1 : ea;
        pb = *eb == '.' ? eb + 1 : eb;
    }
    return 0;
}

int updater_version_compare(const char *a, const char *b) {
    long ca[3], cb[3];
    char *prea = NULL, *preb = NULL;
    gboolean oka = semver_parse(a, ca, &prea);
    gboolean okb = semver_parse(b, cb, &preb);
    if (!oka || !okb) {
        g_free(prea);
        g_free(preb);
        return g_strcmp0(a ? a : "", b ? b : "");
    }
    int result = 0;
    for (int i = 0; i < 3; i++) {
        if (ca[i] != cb[i]) {
            result = ca[i] < cb[i] ? -1 : 1;
            break;
        }
    }
    if (result == 0) {
        if (prea == NULL && preb != NULL) result = 1;
        else if (prea != NULL && preb == NULL) result = -1;
        else if (prea != NULL && preb != NULL) result = compare_prerelease(prea, preb);
    }
    g_free(prea);
    g_free(preb);
    return result;
}

gboolean updater_version_is_newer(const char *candidate, const char *current) {
    return updater_version_compare(candidate, current) > 0;
}

char *updater_version_from_tag(const char *tag) {
    if (tag == NULL || !g_str_has_prefix(tag, "linux-v")) return NULL;
    const char *version = tag + strlen("linux-v");
    long core[3];
    if (!semver_parse(version, core, NULL)) return NULL;
    return g_strdup(version);
}

// ── minimal JSON reader ────────────────────────────────────────────────────

typedef enum { J_NULL, J_BOOL, J_NUMBER, J_STRING, J_ARRAY, J_OBJECT } JType;

typedef struct JNode JNode;
struct JNode {
    JType type;
    char *str;
    double number;
    gboolean boolean;
    GPtrArray *items; // JNode* for arrays
    GPtrArray *keys;  // char* for objects
    GPtrArray *values; // JNode* for objects
};

typedef struct {
    const char *p;
    const char *end;
    int depth;
} JParser;

static void jnode_free(gpointer data) {
    JNode *n = data;
    if (n == NULL) return;
    g_free(n->str);
    if (n->items != NULL) {
        for (guint i = 0; i < n->items->len; i++) jnode_free(g_ptr_array_index(n->items, i));
        g_ptr_array_unref(n->items);
    }
    if (n->keys != NULL) {
        for (guint i = 0; i < n->keys->len; i++) g_free(g_ptr_array_index(n->keys, i));
        g_ptr_array_unref(n->keys);
    }
    if (n->values != NULL) {
        for (guint i = 0; i < n->values->len; i++) jnode_free(g_ptr_array_index(n->values, i));
        g_ptr_array_unref(n->values);
    }
    g_free(n);
}

static void jskip_ws(JParser *jp) {
    while (jp->p < jp->end && (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\n' || *jp->p == '\r'))
        jp->p++;
}

static int jhex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static gboolean jparse_hex4(JParser *jp, gunichar *out) {
    if (jp->end - jp->p < 4) return FALSE;
    gunichar value = 0;
    for (int i = 0; i < 4; i++) {
        int d = jhex(jp->p[i]);
        if (d < 0) return FALSE;
        value = (value << 4) | (gunichar)d;
    }
    jp->p += 4;
    *out = value;
    return TRUE;
}

static char *jparse_string_raw(JParser *jp) {
    if (jp->p >= jp->end || *jp->p != '"') return NULL;
    jp->p++;
    GString *out = g_string_new(NULL);
    while (jp->p < jp->end) {
        unsigned char c = (unsigned char)*jp->p++;
        if (c == '"') return g_string_free(out, FALSE);
        if (c < 0x20) {
            g_string_free(out, TRUE);
            return NULL;
        }
        if (c != '\\') {
            g_string_append_c(out, (char)c);
            continue;
        }
        if (jp->p >= jp->end) {
            g_string_free(out, TRUE);
            return NULL;
        }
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
            gunichar cp = 0;
            if (!jparse_hex4(jp, &cp)) {
                g_string_free(out, TRUE);
                return NULL;
            }
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                if (jp->end - jp->p < 6 || jp->p[0] != '\\' || jp->p[1] != 'u') {
                    g_string_free(out, TRUE);
                    return NULL;
                }
                jp->p += 2;
                gunichar low = 0;
                if (!jparse_hex4(jp, &low) || low < 0xDC00 || low > 0xDFFF) {
                    g_string_free(out, TRUE);
                    return NULL;
                }
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                g_string_free(out, TRUE);
                return NULL;
            }
            char utf8[8];
            int n = g_unichar_to_utf8((gunichar)cp, utf8);
            g_string_append_len(out, utf8, n);
            break;
        }
        default:
            g_string_free(out, TRUE);
            return NULL;
        }
    }
    g_string_free(out, TRUE);
    return NULL;
}

static JNode *jparse_value(JParser *jp);

static JNode *jparse_number(JParser *jp) {
    const char *start = jp->p;
    if (*jp->p == '-') jp->p++;
    if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p)) return NULL;
    while (jp->p < jp->end && g_ascii_isdigit(*jp->p)) jp->p++;
    if (jp->p < jp->end && *jp->p == '.') {
        jp->p++;
        if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p)) return NULL;
        while (jp->p < jp->end && g_ascii_isdigit(*jp->p)) jp->p++;
    }
    if (jp->p < jp->end && (*jp->p == 'e' || *jp->p == 'E')) {
        jp->p++;
        if (jp->p < jp->end && (*jp->p == '+' || *jp->p == '-')) jp->p++;
        if (jp->p >= jp->end || !g_ascii_isdigit(*jp->p)) return NULL;
        while (jp->p < jp->end && g_ascii_isdigit(*jp->p)) jp->p++;
    }
    char *text = g_strndup(start, (gsize)(jp->p - start));
    char *endptr = NULL;
    double number = g_ascii_strtod(text, &endptr);
    gboolean ok = endptr != NULL && *endptr == '\0';
    g_free(text);
    if (!ok) return NULL;
    JNode *node = g_new0(JNode, 1);
    node->type = J_NUMBER;
    node->number = number;
    return node;
}

static JNode *jparse_array(JParser *jp) {
    jp->p++; // [
    JNode *node = g_new0(JNode, 1);
    node->type = J_ARRAY;
    node->items = g_ptr_array_new();
    jskip_ws(jp);
    if (jp->p < jp->end && *jp->p == ']') {
        jp->p++;
        return node;
    }
    for (;;) {
        jskip_ws(jp);
        JNode *item = jparse_value(jp);
        if (item == NULL) {
            jnode_free(node);
            return NULL;
        }
        g_ptr_array_add(node->items, item);
        jskip_ws(jp);
        if (jp->p >= jp->end) {
            jnode_free(node);
            return NULL;
        }
        if (*jp->p == ']') {
            jp->p++;
            return node;
        }
        if (*jp->p != ',') {
            jnode_free(node);
            return NULL;
        }
        jp->p++;
    }
}

static JNode *jparse_object(JParser *jp) {
    jp->p++; // {
    JNode *node = g_new0(JNode, 1);
    node->type = J_OBJECT;
    node->keys = g_ptr_array_new();
    node->values = g_ptr_array_new();
    jskip_ws(jp);
    if (jp->p < jp->end && *jp->p == '}') {
        jp->p++;
        return node;
    }
    for (;;) {
        jskip_ws(jp);
        char *key = jparse_string_raw(jp);
        if (key == NULL) {
            jnode_free(node);
            return NULL;
        }
        jskip_ws(jp);
        if (jp->p >= jp->end || *jp->p != ':') {
            g_free(key);
            jnode_free(node);
            return NULL;
        }
        jp->p++;
        jskip_ws(jp);
        JNode *value = jparse_value(jp);
        if (value == NULL) {
            g_free(key);
            jnode_free(node);
            return NULL;
        }
        g_ptr_array_add(node->keys, key);
        g_ptr_array_add(node->values, value);
        jskip_ws(jp);
        if (jp->p >= jp->end) {
            jnode_free(node);
            return NULL;
        }
        if (*jp->p == '}') {
            jp->p++;
            return node;
        }
        if (*jp->p != ',') {
            jnode_free(node);
            return NULL;
        }
        jp->p++;
    }
}

static JNode *jparse_value(JParser *jp) {
    jskip_ws(jp);
    if (jp->p >= jp->end || jp->depth > 128) return NULL;
    char c = *jp->p;
    if (c == '{' || c == '[') {
        jp->depth++;
        JNode *node = c == '{' ? jparse_object(jp) : jparse_array(jp);
        jp->depth--;
        return node;
    }
    if (c == '"') {
        char *text = jparse_string_raw(jp);
        if (text == NULL) return NULL;
        JNode *node = g_new0(JNode, 1);
        node->type = J_STRING;
        node->str = text;
        return node;
    }
    if (c == 't' && jp->end - jp->p >= 4 && memcmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        JNode *node = g_new0(JNode, 1);
        node->type = J_BOOL;
        node->boolean = TRUE;
        return node;
    }
    if (c == 'f' && jp->end - jp->p >= 5 && memcmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        JNode *node = g_new0(JNode, 1);
        node->type = J_BOOL;
        node->boolean = FALSE;
        return node;
    }
    if (c == 'n' && jp->end - jp->p >= 4 && memcmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        JNode *node = g_new0(JNode, 1);
        node->type = J_NULL;
        return node;
    }
    if (c == '-' || g_ascii_isdigit(c)) return jparse_number(jp);
    return NULL;
}

static JNode *json_parse(const char *text, gsize len) {
    if (text == NULL) return NULL;
    JParser jp = {text, text + len, 0};
    JNode *root = jparse_value(&jp);
    if (root == NULL) return NULL;
    jskip_ws(&jp);
    if (jp.p != jp.end) {
        jnode_free(root);
        return NULL;
    }
    return root;
}

static JNode *jobj_get(const JNode *obj, const char *key) {
    if (obj == NULL || obj->type != J_OBJECT || key == NULL) return NULL;
    for (guint i = 0; i < obj->keys->len; i++) {
        if (strcmp(g_ptr_array_index(obj->keys, i), key) == 0)
            return g_ptr_array_index(obj->values, i);
    }
    return NULL;
}

static const char *jstr(const JNode *obj, const char *key) {
    JNode *value = jobj_get(obj, key);
    if (value != NULL && value->type == J_STRING) return value->str;
    return NULL;
}

UpdateRelease *updater_release_parse(const char *json, gsize len) {
    JNode *root = json_parse(json, len);
    if (root == NULL) return NULL;
    if (root->type != J_OBJECT) {
        jnode_free(root);
        return NULL;
    }
    const char *tag = jstr(root, "tag_name");
    char *version = updater_version_from_tag(tag);
    if (version == NULL) {
        jnode_free(root);
        return NULL;
    }
    UpdateRelease *rel = g_new0(UpdateRelease, 1);
    rel->tag_name = g_strdup(tag);
    rel->version = version;
    const char *name = jstr(root, "name");
    rel->name = g_strdup(name && name[0] ? name : version);
    const char *html_url = jstr(root, "html_url");
    rel->release_url = g_strdup(html_url && html_url[0] ? html_url : UPDATER_RELEASES_URL);
    const char *body = jstr(root, "body");
    rel->notes = g_strdup(body ? body : "");

    JNode *assets = jobj_get(root, "assets");
    if (assets != NULL && assets->type == J_ARRAY) {
        for (guint i = 0; i < assets->items->len && rel->asset_url == NULL; i++) {
            JNode *item = g_ptr_array_index(assets->items, i);
            if (item->type != J_OBJECT) continue;
            const char *aname = jstr(item, "name");
            const char *url = jstr(item, "browser_download_url");
            if (aname == NULL || url == NULL) continue;
            if (g_str_has_suffix(aname, ".tar.gz") && strstr(aname, "x86_64") != NULL) {
                rel->asset_name = g_strdup(aname);
                rel->asset_url = g_strdup(url);
                JNode *size = jobj_get(item, "size");
                if (size != NULL && size->type == J_NUMBER && size->number > 0)
                    rel->asset_size = (guint64)size->number;
            }
        }
        if (rel->asset_name != NULL) {
            char *exact = g_strconcat(rel->asset_name, ".sha256", NULL);
            for (guint i = 0; i < assets->items->len; i++) {
                JNode *item = g_ptr_array_index(assets->items, i);
                if (item->type != J_OBJECT) continue;
                const char *aname = jstr(item, "name");
                const char *url = jstr(item, "browser_download_url");
                if (aname == NULL || url == NULL) continue;
                if (strcmp(aname, exact) == 0) {
                    rel->checksum_name = g_strdup(aname);
                    rel->checksum_url = g_strdup(url);
                    break;
                }
            }
            g_free(exact);
        }
        if (rel->checksum_url == NULL) {
            for (guint i = 0; i < assets->items->len; i++) {
                JNode *item = g_ptr_array_index(assets->items, i);
                if (item->type != J_OBJECT) continue;
                const char *aname = jstr(item, "name");
                const char *url = jstr(item, "browser_download_url");
                if (aname == NULL || url == NULL) continue;
                if (g_str_has_suffix(aname, ".sha256") &&
                    (strstr(aname, "x86_64") != NULL || g_str_has_prefix(aname, "search-linux-"))) {
                    rel->checksum_name = g_strdup(aname);
                    rel->checksum_url = g_strdup(url);
                    break;
                }
            }
        }
    }
    jnode_free(root);
    return rel;
}

// ── SHA-256 helpers ────────────────────────────────────────────────────────

char *updater_checksum_parse(const char *text) {
    if (text == NULL) return NULL;
    const char *p = text;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p == '*') p++;
    char *hex = g_strndup(p, 64);
    if (strlen(hex) != 64) {
        g_free(hex);
        return NULL;
    }
    for (int i = 0; i < 64; i++) {
        if (!g_ascii_isxdigit(hex[i])) {
            g_free(hex);
            return NULL;
        }
        hex[i] = g_ascii_tolower(hex[i]);
    }
    // The 64 hex characters must end at a delimiter or the end of the file.
    if (p[64] != '\0' && !g_ascii_isspace(p[64]) && p[64] != '*') {
        g_free(hex);
        return NULL;
    }
    return hex;
}

char *updater_sha256_hex(const void *data, gsize len) {
    return g_compute_checksum_for_data(G_CHECKSUM_SHA256,
                                       (const guchar *)(data ? data : ""), len);
}

gboolean updater_sha256_matches(const void *data, gsize len, const char *expected_hex) {
    char *actual = updater_sha256_hex(data, len);
    gboolean same = actual != NULL && expected_hex != NULL &&
                    g_ascii_strcasecmp(actual, expected_hex) == 0;
    g_free(actual);
    return same;
}

// ── async HTTP client ──────────────────────────────────────────────────────

typedef enum { REQ_CHECK, REQ_CHECKSUM, REQ_TARBALL } ReqKind;

typedef struct UpdateRequest {
    UpdateClient *client;
    SoupMessage *msg;
    GCancellable *cancellable;
    guint generation;
    ReqKind kind;
    char *asset_url;
    char *asset_name;
    char *checksum_url;
    char *dest_dir;
    char *expected_sha;
    UpdateCheckCallback check_cb;
    UpdateDownloadCallback download_cb;
    gpointer data;
} UpdateRequest;

struct UpdateClient {
    SoupSession *session;
    GProxyResolver *resolver;
    gboolean allow_http_loopback;
    guint generation;
    UpdateRequest *current;
};

static gboolean updater_url_allowed(const char *url, gboolean allow_http_loopback) {
    if (url == NULL || url[0] == '\0') return FALSE;
    if (g_str_has_prefix(url, "https://")) return TRUE;
    if (!allow_http_loopback || !g_str_has_prefix(url, "http://")) return FALSE;
    const char *host = url + strlen("http://");
    return g_str_has_prefix(host, "127.0.0.1:") || g_str_has_prefix(host, "127.0.0.1/") ||
           g_str_has_prefix(host, "localhost:") || g_str_has_prefix(host, "localhost/") ||
           g_str_has_prefix(host, "[::1]:");
}

static void request_free(UpdateRequest *req) {
    if (req == NULL) return;
    if (req->msg) g_object_unref(req->msg);
    if (req->cancellable) g_object_unref(req->cancellable);
    g_free(req->asset_url);
    g_free(req->asset_name);
    g_free(req->checksum_url);
    g_free(req->dest_dir);
    g_free(req->expected_sha);
    g_free(req);
}

static void on_response(GObject *source, GAsyncResult *res, gpointer data);

static void send_request(UpdateClient *client, UpdateRequest *req, const char *url,
                         const char *accept) {
    SoupMessage *msg = soup_message_new("GET", url);
    if (msg == NULL) {
        UpdateRequest *failed = req;
        failed->client = NULL;
        const char *err = "invalid URL";
        if (failed->kind == REQ_CHECK && failed->check_cb)
            failed->check_cb(NULL, err, failed->data);
        else if ((failed->kind == REQ_CHECKSUM || failed->kind == REQ_TARBALL) && failed->download_cb)
            failed->download_cb(NULL, err, failed->data);
        request_free(failed);
        return;
    }
    SoupMessageHeaders *headers = soup_message_get_request_headers(msg);
    soup_message_headers_replace(headers, "Accept", accept);
    soup_message_headers_replace(headers, "User-Agent", "Search/" SEARCH_LINUX_VERSION " (Linux)");
    if (req->kind == REQ_CHECK)
        soup_message_headers_replace(headers, "X-GitHub-Api-Version", "2022-11-28");
    if (req->msg != NULL) g_object_unref(req->msg);
    req->msg = msg;
    req->generation = client->generation;
    req->client = client;
    client->current = req;
    soup_session_send_and_read_async(client->session, msg, G_PRIORITY_DEFAULT,
                                     req->cancellable, on_response, req);
}

static char *sha256_from_bytes(GBytes *bytes) {
    gsize len = 0;
    const char *data = g_bytes_get_data(bytes, &len);
    if (data == NULL) data = "";
    return updater_sha256_hex(data, len);
}

static void finish_download(UpdateRequest *req, const char *path, const char *error) {
    UpdateDownloadCallback cb = req->download_cb;
    gpointer data = req->data;
    char *path_copy = path ? g_strdup(path) : NULL;
    char *error_copy = error ? g_strdup(error) : NULL;
    request_free(req);
    if (cb != NULL) cb(path_copy, error_copy, data);
    g_free(path_copy);
    g_free(error_copy);
}

static void finish_check(UpdateRequest *req, UpdateRelease *release, const char *error) {
    UpdateCheckCallback cb = req->check_cb;
    gpointer data = req->data;
    char *error_copy = error ? g_strdup(error) : NULL;
    request_free(req);
    if (cb != NULL) cb(release, error_copy, data);
    else updater_release_free(release);
    g_free(error_copy);
}

static void on_response(GObject *source, GAsyncResult *res, gpointer data) {
    (void)source;
    UpdateRequest *req = data;
    UpdateClient *client = req->client;
    GError *error = NULL;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &error);
    gboolean stale = client == NULL || req->generation != client->generation;
    if (client != NULL && client->current == req) client->current = NULL;

    if (stale) {
        if (bytes) g_bytes_unref(bytes);
        if (error) g_error_free(error);
        request_free(req);
        return;
    }

    guint status = req->msg ? (guint)soup_message_get_status(req->msg) : 0;
    if (error != NULL || bytes == NULL) {
        char *err = g_strdup_printf("%s", error ? error->message : "no response");
        if (bytes) g_bytes_unref(bytes);
        if (error) g_error_free(error);
        if (req->kind == REQ_CHECK) finish_check(req, NULL, err);
        else finish_download(req, NULL, err);
        g_free(err);
        return;
    }

    if (req->kind == REQ_CHECK) {
        if (status < 200 || status >= 300) {
            char *err = g_strdup_printf("GitHub answered HTTP %u", status);
            g_bytes_unref(bytes);
            finish_check(req, NULL, err);
            g_free(err);
            return;
        }
        gsize len = 0;
        const char *body = g_bytes_get_data(bytes, &len);
        UpdateRelease *rel = updater_release_parse(body, len);
        g_bytes_unref(bytes);
        if (rel == NULL) finish_check(req, NULL, "No Linux release found in the GitHub response.");
        else finish_check(req, rel, NULL);
        return;
    }

    if (req->kind == REQ_CHECKSUM) {
        if (status < 200 || status >= 300) {
            char *err = g_strdup_printf("Checksum download answered HTTP %u", status);
            g_bytes_unref(bytes);
            finish_download(req, NULL, err);
            g_free(err);
            return;
        }
        gsize len = 0;
        const char *body = g_bytes_get_data(bytes, &len);
        char *text = g_strndup(body ? body : "", len);
        g_bytes_unref(bytes);
        char *sha = updater_checksum_parse(text);
        g_free(text);
        if (sha == NULL) {
            finish_download(req, NULL, "The SHA-256 checksum file could not be read.");
            return;
        }
        req->expected_sha = sha;
        req->kind = REQ_TARBALL;
        // Keep the same generation and request object; start the tarball fetch.
        send_request(client, req, req->asset_url, "application/octet-stream");
        return;
    }

    // REQ_TARBALL
    if (status < 200 || status >= 300) {
        char *err = g_strdup_printf("Download answered HTTP %u", status);
        g_bytes_unref(bytes);
        finish_download(req, NULL, err);
        g_free(err);
        return;
    }
    gsize len = 0;
    const char *body = g_bytes_get_data(bytes, &len);
    char *actual = sha256_from_bytes(bytes);
    if (actual == NULL || req->expected_sha == NULL ||
        g_ascii_strcasecmp(actual, req->expected_sha) != 0) {
        g_free(actual);
        g_bytes_unref(bytes);
        finish_download(req, NULL, "SHA-256 mismatch: the download was not saved.");
        return;
    }
    g_free(actual);

    char *base = g_path_get_basename(req->asset_name ? req->asset_name : "search-linux-update.tar.gz");
    if (base[0] == '\0' || strcmp(base, ".") == 0 || strcmp(base, "..") == 0) {
        g_free(base);
        base = g_strdup("search-linux-update.tar.gz");
    }
    if (g_mkdir_with_parents(req->dest_dir, 0755) != 0) {
        char *err = g_strdup_printf("Could not create %s", req->dest_dir);
        g_free(base);
        g_bytes_unref(bytes);
        finish_download(req, NULL, err);
        g_free(err);
        return;
    }
    char *path = g_build_filename(req->dest_dir, base, NULL);
    g_free(base);
    GError *werr = NULL;
    gboolean wrote = g_file_set_contents(path, body, (gssize)len, &werr);
    g_bytes_unref(bytes);
    if (!wrote) {
        char *err = g_strdup_printf("Could not save the download: %s",
                                    werr ? werr->message : "unknown error");
        if (werr) g_error_free(werr);
        g_free(path);
        finish_download(req, NULL, err);
        g_free(err);
        return;
    }
    finish_download(req, path, NULL);
    g_free(path);
}

UpdateClient *update_client_new(void) {
    UpdateClient *client = g_new0(UpdateClient, 1);
    client->session = soup_session_new();
    soup_session_set_timeout(client->session, 15);
    soup_session_set_idle_timeout(client->session, 15);
    return client;
}

void update_client_cancel(UpdateClient *client) {
    if (client == NULL) return;
    client->generation++;
    if (client->current != NULL) {
        UpdateRequest *req = client->current;
        client->current = NULL;
        if (req->cancellable) g_cancellable_cancel(req->cancellable);
    }
}

void update_client_free(UpdateClient *client) {
    if (client == NULL) return;
    UpdateRequest *req = client->current;
    client->current = NULL;
    client->generation++;
    if (req != NULL) {
        if (req->cancellable) g_cancellable_cancel(req->cancellable);
        req->client = NULL;
    }
    if (client->resolver) g_object_unref(client->resolver);
    if (client->session) g_object_unref(client->session);
    g_free(client);
}

void update_client_set_allow_http_loopback(UpdateClient *client, gboolean allow) {
    if (client != NULL) client->allow_http_loopback = allow;
}

void update_client_set_proxy(UpdateClient *client, const char *proxy) {
    if (client == NULL) return;
    char *trimmed = g_strstrip(g_strdup(proxy ? proxy : ""));
    if (trimmed[0] == '\0') {
        GProxyResolver *fallback = g_proxy_resolver_get_default();
        soup_session_set_proxy_resolver(client->session, fallback);
        if (client->resolver != NULL) {
            g_object_unref(client->resolver);
            client->resolver = NULL;
        }
    } else {
        GProxyResolver *resolver = g_simple_proxy_resolver_new(trimmed, NULL);
        if (resolver != NULL) {
            soup_session_set_proxy_resolver(client->session, resolver);
            if (client->resolver != NULL) g_object_unref(client->resolver);
            client->resolver = resolver;
        }
    }
    g_free(trimmed);
}

void update_client_check(UpdateClient *client, const char *api_url,
                         UpdateCheckCallback callback, gpointer data) {
    if (client == NULL) return;
    update_client_cancel(client);
    if (!updater_url_allowed(api_url, client->allow_http_loopback)) {
        if (callback != NULL) callback(NULL, "Unsafe update check URL.", data);
        return;
    }
    UpdateRequest *req = g_new0(UpdateRequest, 1);
    req->client = client;
    req->cancellable = g_cancellable_new();
    req->kind = REQ_CHECK;
    req->check_cb = callback;
    req->data = data;
    send_request(client, req, api_url, "application/vnd.github+json");
}

void update_client_download(UpdateClient *client, const UpdateRelease *release,
                            const char *dest_dir, UpdateDownloadCallback callback, gpointer data) {
    if (client == NULL) return;
    update_client_cancel(client);
    if (release == NULL || release->asset_url == NULL || release->checksum_url == NULL) {
        if (callback != NULL) callback(NULL, "This release has no x86_64 tarball and SHA-256 checksum.", data);
        return;
    }
    if (dest_dir == NULL || dest_dir[0] == '\0') {
        if (callback != NULL) callback(NULL, "No downloads folder is available.", data);
        return;
    }
    if (!updater_url_allowed(release->asset_url, client->allow_http_loopback) ||
        !updater_url_allowed(release->checksum_url, client->allow_http_loopback)) {
        if (callback != NULL) callback(NULL, "Unsafe download URL.", data);
        return;
    }
    UpdateRequest *req = g_new0(UpdateRequest, 1);
    req->client = client;
    req->cancellable = g_cancellable_new();
    req->kind = REQ_CHECKSUM;
    req->asset_url = g_strdup(release->asset_url);
    req->asset_name = g_strdup(release->asset_name ? release->asset_name : "search-linux-update.tar.gz");
    req->checksum_url = g_strdup(release->checksum_url);
    req->dest_dir = g_strdup(dest_dir);
    req->download_cb = callback;
    req->data = data;
    send_request(client, req, release->checksum_url, "text/plain, */*;q=0.1");
}
