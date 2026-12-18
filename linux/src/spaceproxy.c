#include "spaceproxy.h"

#include <string.h>

static char *trimmed_dup(const char *text) {
    if (text == NULL) return g_strdup("");
    return g_strstrip(g_strdup(text));
}

// Host part of a proxy URI: a name, an IPv4 address, or an IPv6 address in
// brackets. No spaces, paths, credentials or port.
static gboolean host_valid(const char *host, gsize len) {
    if (len == 0) return FALSE;
    if (host[0] == '[') {
        if (len < 4 || host[len - 1] != ']') return FALSE;
        gboolean has_colon = FALSE;
        for (gsize i = 1; i + 1 < len; i++) {
            unsigned char c = (unsigned char)host[i];
            if (c == ':')
                has_colon = TRUE;
            else if (!(g_ascii_isxdigit(c) || c == '.'))
                return FALSE;
        }
        return has_colon;
    }
    for (gsize i = 0; i < len; i++) {
        unsigned char c = (unsigned char)host[i];
        if (!(g_ascii_isalnum(c) || c == '.' || c == '-' || c == '_')) return FALSE;
    }
    return TRUE;
}

char *spaceproxy_normalize(const char *setting) {
    char *text = trimmed_dup(setting);
    if (text[0] == '\0') return text;
    if (g_ascii_strcasecmp(text, SPACEPROXY_DIRECT) == 0) {
        g_free(text);
        return g_strdup(SPACEPROXY_DIRECT);
    }
    const char *sep = strstr(text, "://");
    if (sep == NULL) {
        g_free(text);
        return NULL;
    }
    char *scheme = g_ascii_strdown(text, (gssize)(sep - text));
    gboolean ok_scheme = strcmp(scheme, "http") == 0 || strcmp(scheme, "socks5") == 0 ||
                         strcmp(scheme, "socks") == 0;
    if (!ok_scheme) {
        g_free(scheme);
        g_free(text);
        return NULL;
    }
    const char *rest = sep + 3;
    if (rest[0] == '\0' || strpbrk(rest, "/?#@ \t\r\n") != NULL) {
        g_free(scheme);
        g_free(text);
        return NULL;
    }
    const char *host = rest;
    gsize host_len = 0;
    const char *port_text = NULL;
    if (rest[0] == '[') {
        const char *close = strchr(rest, ']');
        if (close == NULL || close[1] != ':') {
            g_free(scheme);
            g_free(text);
            return NULL;
        }
        host_len = (gsize)(close - rest + 1);
        port_text = close + 2;
    } else {
        const char *colon = strrchr(rest, ':');
        if (colon == NULL) {
            g_free(scheme);
            g_free(text);
            return NULL;
        }
        host_len = (gsize)(colon - rest);
        if (memchr(rest, ':', host_len) != NULL) {
            g_free(scheme);
            g_free(text);
            return NULL;
        }
        port_text = colon + 1;
    }
    if (!host_valid(host, host_len) || port_text[0] == '\0') {
        g_free(scheme);
        g_free(text);
        return NULL;
    }
    long port = 0;
    for (const char *p = port_text; *p != '\0'; p++) {
        if (!g_ascii_isdigit(*p)) {
            g_free(scheme);
            g_free(text);
            return NULL;
        }
        port = port * 10 + (*p - '0');
        if (port > 65535) {
            g_free(scheme);
            g_free(text);
            return NULL;
        }
    }
    if (port < 1) {
        g_free(scheme);
        g_free(text);
        return NULL;
    }
    // socks:// means SOCKS5/4a/4 in WebKit; store the explicit SOCKS5 form.
    const char *canonical = strcmp(scheme, "http") == 0 ? "http" : "socks5";
    char *out = g_strdup_printf("%s://%.*s:%d", canonical, (int)host_len, host, (int)port);
    g_free(scheme);
    g_free(text);
    return out;
}

gboolean spaceproxy_valid(const char *setting) {
    char *norm = spaceproxy_normalize(setting);
    gboolean ok = norm != NULL;
    g_free(norm);
    return ok;
}

gboolean spaceproxy_uses_own_route(const char *setting) {
    char *text = trimmed_dup(setting);
    gboolean own = text[0] != '\0';
    g_free(text);
    return own;
}

SpaceProxyRoute spaceproxy_route(const char *setting, const char *browser, char **uri_out) {
    if (uri_out != NULL) *uri_out = NULL;
    if (!spaceproxy_uses_own_route(setting)) {
        char *plain = trimmed_dup(browser);
        if (plain[0] == '\0') {
            g_free(plain);
            return SPACEPROXY_ROUTE_DEFAULT;
        }
        if (uri_out != NULL)
            *uri_out = plain;
        else
            g_free(plain);
        return SPACEPROXY_ROUTE_CUSTOM;
    }
    char *norm = spaceproxy_normalize(setting);
    if (norm == NULL || norm[0] == '\0') {
        // Unusable stored value: refuse connections instead of going direct.
        g_free(norm);
        if (uri_out != NULL) *uri_out = g_strdup(SPACEPROXY_BLOCK_URI);
        return SPACEPROXY_ROUTE_CUSTOM;
    }
    if (strcmp(norm, SPACEPROXY_DIRECT) == 0) {
        g_free(norm);
        return SPACEPROXY_ROUTE_DIRECT;
    }
    if (uri_out != NULL)
        *uri_out = norm;
    else
        g_free(norm);
    return SPACEPROXY_ROUTE_CUSTOM;
}
