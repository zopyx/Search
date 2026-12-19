#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "scripting.h"

#include "jsonx.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

typedef struct {
    Scripting *server;
    gint fd;
    GString *inbuf;
    guint watch;
    guint id;
} ScriptClient;

struct Scripting {
    char *socket_path;
    ScriptingOps ops;
    gint listen_fd;
    guint accept_watch;
    GPtrArray *clients; // ScriptClient*
    guint next_client;
};

// ── the answers ─────────────────────────────────────────────────────────────

static char *error_json(const char *code, const char *message, int has_n, int n) {
    GString *out = g_string_new("{");
    if (has_n) g_string_append_printf(out, "\"n\":%d,", n);
    g_string_append(out, "\"error\":{\"code\":");
    jsonx_append_quoted(out, code);
    g_string_append(out, ",\"message\":");
    jsonx_append_quoted(out, message);
    g_string_append(out, "}}");
    return g_string_free(out, FALSE);
}

static char *ok_json(int has_n, int n, const char *key, const char *value_json) {
    GString *out = g_string_new("{");
    if (has_n) g_string_append_printf(out, "\"n\":%d,", n);
    g_string_append(out, "\"");
    g_string_append(out, key);
    g_string_append(out, "\":");
    g_string_append(out, value_json != NULL ? value_json : "null");
    g_string_append_c(out, '}');
    return g_string_free(out, FALSE);
}

char *scripting_handle_line(ScriptingOps *ops, const char *line, gsize len) {
    GError *error = NULL;
    Jsonx *request = jsonx_parse(line, len, &error);
    if (error != NULL) g_error_free(error);
    if (request == NULL || jsonx_type(request) != JSONX_OBJECT) {
        if (request != NULL) jsonx_free(request);
        return error_json("bad_request", "Not a JSON object", 0, 0);
    }
    gboolean has_n = jsonx_has(request, "n");
    int n = jsonx_int(request, "n", 0);
    const char *verb = jsonx_string(request, "do");
    if (verb == NULL || verb[0] == '\0') {
        jsonx_free(request);
        return error_json("bad_request", "No verb: send {\"do\":\"windows\"}", has_n, n);
    }
    char *response = NULL;
    if (strcmp(verb, "windows") == 0) {
        char *windows = ops != NULL && ops->windows_json != NULL ? ops->windows_json(ops->data) : NULL;
        response = ok_json(has_n, n, "windows", windows != NULL ? windows : "[]");
        g_free(windows);
    } else if (strcmp(verb, "tabs") == 0) {
        int window_id = jsonx_int(request, "window", 0);
        gboolean found = FALSE;
        char *tabs = ops != NULL && ops->tabs_json != NULL
                         ? ops->tabs_json(ops->data, window_id, &found)
                         : NULL;
        if (tabs == NULL || !found) {
            g_free(tabs);
            response = error_json("no_such_window", "No window with that id",
                                  has_n, n);
        } else {
            response = ok_json(has_n, n, "tabs", tabs);
            g_free(tabs);
        }
    } else if (strcmp(verb, "profiles") == 0) {
        char *profiles = ops != NULL && ops->profiles_json != NULL ? ops->profiles_json(ops->data) : NULL;
        response = ok_json(has_n, n, "profiles", profiles != NULL ? profiles : "[]");
        g_free(profiles);
    } else if (strcmp(verb, "current-profile") == 0) {
        char *profile =
            ops != NULL && ops->current_profile_json != NULL ? ops->current_profile_json(ops->data) : NULL;
        response = ok_json(has_n, n, "profile", profile != NULL ? profile : "null");
        g_free(profile);
    } else if (strcmp(verb, "set-current-profile") == 0) {
        const char *name = jsonx_string(request, "profile");
        if (name == NULL || name[0] == '\0') {
            response = error_json("bad_request", "A profile name or id is needed", has_n, n);
        } else {
            char *profile = ops != NULL && ops->set_current_profile != NULL
                                ? ops->set_current_profile(ops->data, name)
                                : NULL;
            if (profile == NULL) {
                int need = (int)strlen(name) + 40;
                char *message = g_malloc(need + 1);
                g_snprintf(message, (gsize)need + 1, "Can't get profile \"%s\".", name);
                response = error_json("no_such_profile", message, has_n, n);
                g_free(message);
            } else {
                response = ok_json(has_n, n, "profile", profile);
                g_free(profile);
            }
        }
    } else if (strcmp(verb, "version") == 0) {
        response = ok_json(has_n, n, "protocol", "1");
    } else {
        char *message = g_strdup_printf("Search doesn't do \"%s\"", verb);
        response = error_json("no_such_verb", message, has_n, n);
        g_free(message);
    }
    jsonx_free(request);
    return response;
}

char *scripting_clean_url(const char *url) {
    if (url == NULL) return g_strdup("");
    GError *error = NULL;
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, &error);
    if (error != NULL) g_error_free(error);
    if (uri == NULL) return g_strdup(url);
    const char *userinfo = g_uri_get_userinfo(uri);
    if (userinfo == NULL || userinfo[0] == '\0') {
        char *same = g_strdup(url);
        g_uri_unref(uri);
        return same;
    }
    GUri *clean = g_uri_build(g_uri_get_flags(uri), g_uri_get_scheme(uri), NULL,
                              g_uri_get_host(uri), g_uri_get_port(uri), g_uri_get_path(uri),
                              g_uri_get_query(uri), g_uri_get_fragment(uri));
    char *out = g_uri_to_string(clean);
    if (clean != NULL) g_uri_unref(clean);
    g_uri_unref(uri);
    return out != NULL ? out : g_strdup("");
}

// ── the socket ──────────────────────────────────────────────────────────────

static gboolean client_write(ScriptClient *client, const char *line) {
    GString *buf = g_string_new(NULL);
    g_string_append(buf, line);
    g_string_append_c(buf, '\n');
    gsize off = 0;
    while (off < buf->len) {
        ssize_t n = write(client->fd, buf->str + off, buf->len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            g_string_free(buf, TRUE);
            return FALSE;
        }
        off += (gsize)n;
    }
    g_string_free(buf, TRUE);
    return TRUE;
}

static void client_close(ScriptClient *client) {
    if (client == NULL) return;
    if (client->watch != 0) {
        g_source_remove(client->watch);
        client->watch = 0;
    }
    if (client->fd >= 0) {
        close(client->fd);
        client->fd = -1;
    }
    if (client->inbuf != NULL) g_string_free(client->inbuf, TRUE);
    g_ptr_array_remove(client->server->clients, client);
    g_free(client);
}

static gboolean on_client_io(gint fd, GIOCondition cond, gpointer data) {
    ScriptClient *client = data;
    char buf[65536];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n < 0) {
        if (errno == EINTR) return G_SOURCE_CONTINUE;
        client->watch = 0;
        client_close(client);
        return G_SOURCE_REMOVE;
    }
    if (n == 0 || (cond & (G_IO_ERR | G_IO_NVAL)) != 0) {
        client->watch = 0;
        client_close(client);
        return G_SOURCE_REMOVE;
    }
    g_string_append_len(client->inbuf, buf, n);
    if (client->inbuf->len > 1024 * 1024) {
        char *reply = error_json("too_much", "Too much at once", 0, 0);
        client_write(client, reply);
        g_free(reply);
        client->watch = 0;
        client_close(client);
        return G_SOURCE_REMOVE;
    }
    gsize start = 0;
    char *nl;
    while ((nl = memchr(client->inbuf->str + start, '\n', client->inbuf->len - start)) != NULL) {
        gsize len = (gsize)(nl - (client->inbuf->str + start));
        if (len > 65536) {
            char *reply = error_json("too_much", "Request too long", 0, 0);
            client_write(client, reply);
            g_free(reply);
            client->watch = 0;
            client_close(client);
            return G_SOURCE_REMOVE;
        }
        if (len > 0) {
            char *reply = scripting_handle_line(&client->server->ops, client->inbuf->str + start, len);
            if (reply != NULL) {
                gboolean ok = client_write(client, reply);
                g_free(reply);
                if (!ok) {
                    client->watch = 0;
                    client_close(client);
                    return G_SOURCE_REMOVE;
                }
            }
        }
        start += len + 1;
    }
    if (start > 0) g_string_erase(client->inbuf, 0, (gssize)start);
    if ((cond & (G_IO_HUP | G_IO_ERR | G_IO_NVAL)) != 0) {
        client->watch = 0;
        client_close(client);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_accept(gint fd, GIOCondition cond, gpointer data) {
    (void)cond;
    Scripting *server = data;
    while (TRUE) {
        struct ucred cred;
        socklen_t cred_len = sizeof cred;
        int client_fd = accept(fd, NULL, NULL);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) != 0 ||
            cred.uid != getuid()) {
            // Another user: never read a byte from it.
            close(client_fd);
            continue;
        }
        ScriptClient *client = g_new0(ScriptClient, 1);
        client->server = server;
        client->fd = client_fd;
        client->inbuf = g_string_new(NULL);
        client->id = ++server->next_client;
        g_ptr_array_add(server->clients, client);
        client->watch = g_unix_fd_add((gint)client_fd, G_IO_IN | G_IO_HUP | G_IO_ERR | G_IO_NVAL,
                                      on_client_io, client);
    }
    return G_SOURCE_CONTINUE;
}

Scripting *scripting_start(const char *socket_path, ScriptingOps ops, GError **error) {
    if (socket_path == NULL || socket_path[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "No socket path");
        return NULL;
    }
    if (strlen(socket_path) >= sizeof(((struct sockaddr_un *)0)->sun_path)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Socket path too long");
        return NULL;
    }
    char *dir = g_path_get_dirname(socket_path);
    if (g_mkdir_with_parents(dir, 0700) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not create %s", dir);
        g_free(dir);
        return NULL;
    }
    chmod(dir, 0700);
    g_free(dir);
    struct stat st;
    if (lstat(socket_path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s exists and is not a socket",
                        socket_path);
            return NULL;
        }
        unlink(socket_path);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not make the socket");
        return NULL;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    g_strlcpy(addr.sun_path, socket_path, sizeof addr.sun_path);
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not bind %s", socket_path);
        close(fd);
        return NULL;
    }
    chmod(socket_path, 0600);
    if (listen(fd, 16) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not listen on %s", socket_path);
        close(fd);
        unlink(socket_path);
        return NULL;
    }
    Scripting *server = g_new0(Scripting, 1);
    server->socket_path = g_strdup(socket_path);
    server->ops = ops;
    server->listen_fd = fd;
    server->clients = g_ptr_array_new();
    server->accept_watch = g_unix_fd_add(fd, G_IO_IN, on_accept, server);
    return server;
}

void scripting_stop(Scripting *server) {
    if (server == NULL) return;
    if (server->accept_watch != 0) {
        g_source_remove(server->accept_watch);
        server->accept_watch = 0;
    }
    if (server->listen_fd >= 0) {
        close(server->listen_fd);
        server->listen_fd = -1;
    }
    while (server->clients->len > 0)
        client_close(g_ptr_array_index(server->clients, server->clients->len - 1));
    g_ptr_array_free(server->clients, TRUE);
    if (server->socket_path != NULL) unlink(server->socket_path);
    g_free(server->socket_path);
    g_free(server);
}

const char *scripting_socket_path(Scripting *server) {
    return server != NULL ? server->socket_path : "";
}
