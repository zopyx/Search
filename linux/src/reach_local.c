#include "reach_local.h"

#include <gio/gio.h>
#include <string.h>

static gboolean name_in_list(const char *name, const char *const *list) {
    for (guint i = 0; list[i] != NULL; i++) {
        if (g_ascii_strcasecmp(name, list[i]) == 0) return TRUE;
    }
    return FALSE;
}

static gboolean strip_brackets(const char *host, const char **out, gsize *len_out) {
    if (host == NULL || host[0] == '\0') return FALSE;
    gsize len = strlen(host);
    if (host[0] == '[' && len > 2 && host[len - 1] == ']') {
        host++;
        len -= 2;
    }
    *out = host;
    *len_out = len;
    return TRUE;
}

gboolean reach_local_host_is_local(const char *host) {
    const char *h = NULL;
    gsize len = 0;
    if (!strip_brackets(host, &h, &len) || len == 0) return FALSE;
    char *plain = g_strndup(h, len);
    gboolean local = FALSE;
    if (g_ascii_strcasecmp(plain, "localhost") == 0) {
        local = TRUE;
    } else {
        GInetAddress *addr = g_inet_address_new_from_string(plain);
        if (addr != NULL) {
            local = g_inet_address_get_is_loopback(addr);
            g_object_unref(addr);
        }
    }
    g_free(plain);
    return local;
}

gboolean reach_local_is_https_uri(const char *uri) {
    if (uri == NULL) return FALSE;
    GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return FALSE;
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    gboolean ok = scheme != NULL && g_ascii_strcasecmp(scheme, "https") == 0 &&
                  host != NULL && host[0] != '\0';
    g_uri_unref(parsed);
    return ok;
}

gboolean reach_local_is_local_http_uri(const char *uri) {
    if (uri == NULL) return FALSE;
    GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return FALSE;
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    gint port = g_uri_get_port(parsed);
    const char *userinfo = g_uri_get_userinfo(parsed);
    gboolean ok = scheme != NULL && g_ascii_strcasecmp(scheme, "http") == 0 &&
                  host != NULL && reach_local_host_is_local(host) &&
                  userinfo == NULL && (port < 0 || (port > 0 && port <= 65535));
    g_uri_unref(parsed);
    return ok;
}

gboolean reach_local_token_valid(const char *token) {
    if (token == NULL || token[0] == '\0') return FALSE;
    gsize len = strlen(token);
    if (len > 128) return FALSE;
    for (gsize i = 0; i < len; i++) {
        char c = token[i];
        if (!(g_ascii_isalnum(c) || c == '-' || c == '_' || c == '.')) return FALSE;
    }
    return TRUE;
}

static char *format_http_authority(const char *host, gint port) {
    gboolean ipv6 = strchr(host, ':') != NULL;
    GString *out = g_string_new(ipv6 ? "[" : "");
    g_string_append(out, host);
    if (ipv6) g_string_append_c(out, ']');
    if (port > 0) g_string_append_printf(out, ":%d", port);
    return g_string_free(out, FALSE);
}

char *reach_local_rewrite_url(const char *http_url, const char *token) {
    if (!reach_local_token_valid(token) || http_url == NULL) return NULL;
    GUri *parsed = g_uri_parse(http_url, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return NULL;
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    gint port = g_uri_get_port(parsed);
    const char *userinfo = g_uri_get_userinfo(parsed);
    gboolean allowed = scheme != NULL && g_ascii_strcasecmp(scheme, "http") == 0 &&
                       host != NULL && reach_local_host_is_local(host) &&
                       userinfo == NULL && (port < 0 || (port > 0 && port <= 65535));
    if (!allowed) {
        g_uri_unref(parsed);
        return NULL;
    }
    const char *path = g_uri_get_path(parsed);
    const char *query = g_uri_get_query(parsed);
    char *authority = format_http_authority(host, port);
    GString *out = g_string_new(REACH_LOCAL_SCHEME "://");
    g_string_append(out, authority);
    g_string_append(out, REACH_LOCAL_PREFIX);
    g_string_append(out, token);
    g_string_append(out, (path != NULL && path[0] != '\0') ? path : "/");
    if (query != NULL) {
        g_string_append_c(out, '?');
        g_string_append(out, query);
    }
    g_free(authority);
    g_uri_unref(parsed);
    return g_string_free(out, FALSE);
}

gboolean reach_local_parse_request_uri(const char *custom_uri, char **token_out, char **http_url_out) {
    if (token_out) *token_out = NULL;
    if (http_url_out) *http_url_out = NULL;
    if (custom_uri == NULL) return FALSE;
    GUri *parsed = g_uri_parse(custom_uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return FALSE;
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    gint port = g_uri_get_port(parsed);
    const char *userinfo = g_uri_get_userinfo(parsed);
    const char *path = g_uri_get_path(parsed);
    const char *query = g_uri_get_query(parsed);
    gboolean ok = scheme != NULL && g_ascii_strcasecmp(scheme, REACH_LOCAL_SCHEME) == 0 &&
                  host != NULL && reach_local_host_is_local(host) &&
                  userinfo == NULL && (port < 0 || (port > 0 && port <= 65535)) &&
                  path != NULL && g_str_has_prefix(path, REACH_LOCAL_PREFIX);
    char *token = NULL;
    char *target_path = NULL;
    if (ok) {
        const char *rest = path + strlen(REACH_LOCAL_PREFIX);
        const char *slash = strchr(rest, '/');
        if (slash == NULL) {
            ok = FALSE;
        } else {
            token = g_strndup(rest, (gsize)(slash - rest));
            target_path = g_strdup(slash);
            if (!reach_local_token_valid(token) || target_path[0] != '/') ok = FALSE;
        }
    }
    char *target = NULL;
    if (ok) {
        char *authority = format_http_authority(host, port);
        GString *url = g_string_new("http://");
        g_string_append(url, authority);
        g_string_append(url, target_path);
        if (query != NULL) {
            g_string_append_c(url, '?');
            g_string_append(url, query);
        }
        target = g_string_free(url, FALSE);
        g_free(authority);
    }
    g_free(target_path);
    g_uri_unref(parsed);
    if (!ok || target == NULL) {
        g_free(target);
        g_free(token);
        return FALSE;
    }
    if (token_out) *token_out = g_strdup(token ? token : "");
    if (http_url_out) *http_url_out = target;
    else g_free(target);
    g_free(token);
    return TRUE;
}

static gboolean simple_method(const char *method) {
    if (method == NULL) return TRUE;
    return g_ascii_strcasecmp(method, "GET") == 0 || g_ascii_strcasecmp(method, "HEAD") == 0 ||
           g_ascii_strcasecmp(method, "POST") == 0;
}

static gboolean simple_content_type(const char *content_type) {
    if (content_type == NULL || content_type[0] == '\0') return TRUE;
    const char *semi = strchr(content_type, ';');
    gsize len = semi != NULL ? (gsize)(semi - content_type) : strlen(content_type);
    char *type = g_strndup(content_type, len);
    g_strstrip(type);
    gboolean simple = g_ascii_strcasecmp(type, "application/x-www-form-urlencoded") == 0 ||
                      g_ascii_strcasecmp(type, "multipart/form-data") == 0 ||
                      g_ascii_strcasecmp(type, "text/plain") == 0;
    g_free(type);
    return simple;
}

// Header names a browser may add on its own (or that WebKit adds) without the
// page asking for them; they never trigger a preflight by themselves.
static gboolean cors_safelisted_header(const char *name) {
    static const char *const safe[] = {
        "accept", "accept-language", "content-language", "content-type", "range",
        "origin", "referer", "user-agent", "accept-encoding", "content-length",
        "cache-control", "pragma", "dnt", "te", "upgrade-insecure-requests", NULL
    };
    if (name_in_list(name, safe)) return TRUE;
    if (g_ascii_strncasecmp(name, "sec-", 4) == 0) return TRUE;
    return FALSE;
}

gboolean reach_local_needs_preflight(const char *method, const char *content_type,
                                     const char *const *header_names, guint n_header_names) {
    if (!simple_method(method)) return TRUE;
    if (!simple_content_type(content_type)) return TRUE;
    for (guint i = 0; i < n_header_names; i++) {
        const char *name = header_names[i];
        if (name == NULL || name[0] == '\0') continue;
        if (g_ascii_strcasecmp(name, "content-type") == 0) continue; // checked above
        if (!cors_safelisted_header(name)) return TRUE;
    }
    return FALSE;
}

gboolean reach_local_cors_origin_matches(const char *allow_origin, const char *origin) {
    if (origin == NULL || origin[0] == '\0') return TRUE;
    if (allow_origin == NULL) return FALSE;
    char *value = g_strstrip(g_strdup(allow_origin));
    gboolean ok = FALSE;
    if (strcmp(value, "*") == 0) ok = TRUE;
    else if (g_ascii_strcasecmp(value, origin) == 0) ok = TRUE;
    g_free(value);
    return ok;
}

gboolean reach_local_cors_list_has(const char *list, const char *item) {
    if (list == NULL || item == NULL || item[0] == '\0') return FALSE;
    char **parts = g_strsplit(list, ",", -1);
    gboolean found = FALSE;
    for (guint i = 0; parts != NULL && parts[i] != NULL && !found; i++) {
        char *part = g_strstrip(parts[i]);
        if (strcmp(part, "*") == 0 || g_ascii_strcasecmp(part, item) == 0) found = TRUE;
    }
    g_strfreev(parts);
    return found;
}

gboolean reach_local_request_header_forwardable(const char *name) {
    static const char *const drop[] = {
        "host", "cookie", "cookie2", "connection", "keep-alive", "proxy-connection",
        "proxy-authorization", "te", "trailer", "transfer-encoding", "upgrade",
        "content-length", "accept-encoding", NULL
    };
    if (name == NULL || name[0] == '\0') return FALSE;
    if (name_in_list(name, drop)) return FALSE;
    if (g_ascii_strncasecmp(name, "proxy-", 6) == 0) return FALSE;
    return TRUE;
}

gboolean reach_local_response_header_forwardable(const char *name) {
    static const char *const drop[] = {
        "set-cookie", "set-cookie2", "connection", "keep-alive", "proxy-connection",
        "te", "trailer", "transfer-encoding", "upgrade", "content-length", NULL
    };
    if (name == NULL || name[0] == '\0') return FALSE;
    if (name_in_list(name, drop)) return FALSE;
    if (g_ascii_strncasecmp(name, "proxy-", 6) == 0) return FALSE;
    return TRUE;
}

gboolean reach_local_redirect_target(const char *current_url, const char *location, char **next_out) {
    if (next_out) *next_out = NULL;
    if (current_url == NULL || location == NULL || location[0] == '\0') return FALSE;
    GUri *current = g_uri_parse(current_url, G_URI_FLAGS_NONE, NULL);
    if (current == NULL) return FALSE;
    const char *cur_host = g_uri_get_host(current);
    gint cur_port = g_uri_get_port(current);
    if (cur_port < 0) cur_port = 80;
    if (cur_host == NULL) {
        g_uri_unref(current);
        return FALSE;
    }
    char *cur_host_copy = g_strdup(cur_host);
    g_uri_unref(current);
    GError *error = NULL;
    char *resolved = g_uri_resolve_relative(current_url, location, G_URI_FLAGS_NONE, &error);
    if (error != NULL) g_error_free(error);
    if (resolved == NULL) {
        g_free(cur_host_copy);
        return FALSE;
    }
    GUri *next = g_uri_parse(resolved, G_URI_FLAGS_NONE, NULL);
    gboolean ok = FALSE;
    if (next != NULL) {
        const char *scheme = g_uri_get_scheme(next);
        const char *host = g_uri_get_host(next);
        gint port = g_uri_get_port(next);
        if (port < 0) port = 80;
        ok = scheme != NULL && g_ascii_strcasecmp(scheme, "http") == 0 &&
             host != NULL && g_ascii_strcasecmp(host, cur_host_copy) == 0 && port == cur_port &&
             g_uri_get_userinfo(next) == NULL && reach_local_host_is_local(host);
        g_uri_unref(next);
    }
    g_free(cur_host_copy);
    if (!ok) {
        g_free(resolved);
        return FALSE;
    }
    if (next_out) *next_out = resolved;
    else g_free(resolved);
    return TRUE;
}
