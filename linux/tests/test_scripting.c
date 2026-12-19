#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "jsonx.h"
#include "scripting.h"

#include <gio/gio.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static char *fake_windows(gpointer data) {
    (void)data;
    return g_strdup("[{\"id\":1,\"tabs\":[{\"url\":\"https://a.test/\",\"name\":\"A\"}],"
                    "\"current_tab\":0,\"space\":\"Home\",\"profile\":\"Personal\"},"
                    "{\"id\":2,\"tabs\":[],\"current_tab\":null,\"space\":null,\"profile\":null}]");
}

static char *fake_tabs(gpointer data, int window_id, gboolean *found) {
    (void)data;
    *found = FALSE;
    if (window_id == 0 || window_id == 1) {
        *found = TRUE;
        return g_strdup("[{\"url\":\"https://a.test/\",\"name\":\"A\"}]");
    }
    if (window_id == 2) {
        *found = TRUE;
        return g_strdup("[]");
    }
    return NULL;
}

static char *fake_profiles(gpointer data) {
    (void)data;
    return g_strdup("[{\"id\":\"personal\",\"name\":\"Personal\"},{\"id\":\"work\",\"name\":\"Work\"}]");
}

static char *fake_current_profile(gpointer data) {
    (void)data;
    return g_strdup("{\"id\":\"personal\",\"name\":\"Personal\"}");
}

static char *fake_set_profile(gpointer data, const char *name) {
    (void)data;
    if (g_ascii_strcasecmp(name, "work") == 0 || strcmp(name, "work-id") == 0)
        return g_strdup("{\"id\":\"work\",\"name\":\"Work\"}");
    return NULL;
}

static ScriptingOps fake_ops(void) {
    ScriptingOps ops = {NULL, fake_windows, fake_tabs, fake_profiles, fake_current_profile,
                        fake_set_profile};
    return ops;
}

static void expect_line(ScriptingOps *ops, const char *request, const char *needle, const char *what) {
    char *reply = scripting_handle_line(ops, request, strlen(request));
    if (reply == NULL || strstr(reply, needle) == NULL) {
        fprintf(stderr, "FAIL %s (line %d): %s\n", what, __LINE__, reply ? reply : "(null)");
        failures++;
    }
    g_free(reply);
}

static void test_protocol(void) {
    ScriptingOps ops = fake_ops();
    expect_line(&ops, "{\"n\":1,\"do\":\"windows\"}", "\"windows\":[{\"id\":1", "windows");
    expect_line(&ops, "{\"n\":2,\"do\":\"tabs\"}", "\"tabs\":[{\"url\":\"https://a.test/\"", "tabs front");
    expect_line(&ops, "{\"n\":3,\"do\":\"tabs\",\"window\":2}", "\"tabs\":[]", "tabs window 2");
    expect_line(&ops, "{\"n\":4,\"do\":\"tabs\",\"window\":99}", "\"code\":\"no_such_window\"",
                "tabs unknown window");
    expect_line(&ops, "{\"n\":5,\"do\":\"profiles\"}", "\"profiles\":[{\"id\":\"personal\"", "profiles");
    expect_line(&ops, "{\"n\":6,\"do\":\"current-profile\"}", "\"profile\":{\"id\":\"personal\"",
                "current profile");
    expect_line(&ops, "{\"n\":7,\"do\":\"set-current-profile\",\"profile\":\"Work\"}",
                "\"profile\":{\"id\":\"work\"", "set profile by name");
    expect_line(&ops, "{\"n\":8,\"do\":\"set-current-profile\",\"profile\":\"work\"}",
                "\"profile\":{\"id\":\"work\"", "set profile by case-insensitive name");
    expect_line(&ops, "{\"n\":9,\"do\":\"set-current-profile\",\"profile\":\"Nope\"}",
                "\"code\":\"no_such_profile\"", "set missing profile");
    expect_line(&ops, "{\"n\":10,\"do\":\"set-current-profile\"}", "\"code\":\"bad_request\"",
                "set profile without name");
    expect_line(&ops, "{\"n\":11,\"do\":\"launch\"}", "\"code\":\"no_such_verb\"", "unknown verb");
    expect_line(&ops, "not json", "\"code\":\"bad_request\"", "bad JSON");
    expect_line(&ops, "{\"n\":12}", "\"code\":\"bad_request\"", "missing verb");
    expect_line(&ops, "{\"n\":13,\"do\":\"version\"}", "\"protocol\":1", "version");

    // A missing value (no profile / private front tab) is null, not omitted.
    ScriptingOps none = fake_ops();
    none.current_profile_json = NULL;
    char *reply = scripting_handle_line(&none, "{\"n\":1,\"do\":\"current-profile\"}",
                                        strlen("{\"n\":1,\"do\":\"current-profile\"}"));
    EXPECT(reply != NULL && strstr(reply, "\"profile\":null") != NULL, "missing profile is null");
    g_free(reply);
}

static void test_url_clean(void) {
    char *url = scripting_clean_url("https://user:pass@example.com/a?x=1#f");
    EXPECT(url != NULL && strcmp(url, "https://example.com/a?x=1#f") == 0, "userinfo stripped");
    g_free(url);
    url = scripting_clean_url("https://example.com/a?x=1#f");
    EXPECT(url != NULL && strcmp(url, "https://example.com/a?x=1#f") == 0, "no userinfo kept");
    g_free(url);
    url = scripting_clean_url("https://user@example.com/");
    EXPECT(url != NULL && strcmp(url, "https://example.com/") == 0, "user only stripped");
    g_free(url);
    url = scripting_clean_url(NULL);
    EXPECT(url != NULL && strcmp(url, "") == 0, "null url is empty");
    g_free(url);
}

typedef struct {
    int fd;
    char buf[4096];
    gsize len;
} Conn;

static Conn connect_to(const char *path) {
    Conn c = {.fd = -1};
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return c;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    g_strlcpy(addr.sun_path, path, sizeof addr.sun_path);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        close(fd);
        return c;
    }
    c.fd = fd;
    return c;
}

static char *exchange(Conn *c, const char *line) {
    GString *request = g_string_new(line);
    g_string_append_c(request, '\n');
    gsize off = 0;
    while (off < request->len) {
        ssize_t n = send(c->fd, request->str + off, request->len - off, MSG_NOSIGNAL);
        if (n < 0) {
            g_string_free(request, TRUE);
            return NULL;
        }
        off += (gsize)n;
    }
    g_string_free(request, TRUE);
    gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
        struct pollfd pfd = {c->fd, POLLIN, 0};
        if (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = recv(c->fd, c->buf + c->len, sizeof c->buf - 1 - c->len, 0);
            if (n <= 0) return NULL;
            c->len += (gsize)n;
            c->buf[c->len] = '\0';
            char *nl = memchr(c->buf, '\n', c->len);
            if (nl != NULL) {
                gsize line_len = (gsize)(nl - c->buf);
                char *out = g_strndup(c->buf, line_len);
                gsize rest = c->len - line_len - 1;
                memmove(c->buf, nl + 1, rest);
                c->len = rest;
                c->buf[c->len] = '\0';
                return out;
            }
        }
        g_usleep(2000);
    }
    return NULL;
}

static void test_socket(const char *dir) {
    char *path = g_build_filename(dir, "Script", "script.sock", NULL);
    ScriptingOps ops = fake_ops();
    GError *error = NULL;
    Scripting *server = scripting_start(path, ops, &error);
    EXPECT(server != NULL, "server starts");
    if (server == NULL) {
        if (error != NULL) {
            fprintf(stderr, "scripting_start: %s\n", error->message);
            g_error_free(error);
        }
        g_free(path);
        return;
    }
    struct stat st;
    char *folder = g_build_filename(dir, "Script", NULL);
    EXPECT(stat(folder, &st) == 0 && (st.st_mode & 0777) == 0700, "socket folder 0700");
    EXPECT(stat(path, &st) == 0 && S_ISSOCK(st.st_mode) && (st.st_mode & 0777) == 0600,
           "socket 0600");
    g_free(folder);

    Conn c = connect_to(path);
    EXPECT(c.fd >= 0, "client connects");
    if (c.fd >= 0) {
        char *line = exchange(&c, "{\"n\":1,\"do\":\"windows\"}");
        EXPECT(line != NULL && strstr(line, "\"windows\"") != NULL, "socket windows answer");
        g_free(line);
        line = exchange(&c, "{\"n\":2,\"do\":\"set-current-profile\",\"profile\":\"Work\"}");
        EXPECT(line != NULL && strstr(line, "\"id\":\"work\"") != NULL, "socket set profile answer");
        g_free(line);
        line = exchange(&c, "{\"n\":3,\"do\":\"tabs\",\"window\":2}");
        EXPECT(line != NULL && strstr(line, "\"tabs\":[]") != NULL, "socket second request on same connection");
        g_free(line);
        close(c.fd);
    }
    scripting_stop(server);
    EXPECT(stat(path, &st) != 0, "socket removed on stop");
    g_free(path);
}

int main(void) {
    test_protocol();
    test_url_clean();
    char *dir = g_dir_make_tmp("search-scripting-test-XXXXXX", NULL);
    if (dir == NULL) return 2;
    test_socket(dir);
    char *folder = g_build_filename(dir, "Script", NULL);
    rmdir(folder);
    g_free(folder);
    rmdir(dir);
    g_free(dir);
    if (failures != 0) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("scripting: all passed\n");
    return 0;
}
