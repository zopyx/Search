#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "agent.h"
#include "jsonx.h"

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

typedef struct {
    int shows;
    int hides;
    int allowed;
    int closed;
    int last_session;
    char last_client[128];
    gboolean last_sees;
    AgentReplyFunc saved_reply;
    gpointer saved_data;
} Fake;

static void fake_prepare(gpointer data, int id, const char *client) {
    Fake *f = data;
    f->last_session = id;
    g_strlcpy(f->last_client, client, sizeof f->last_client);
}

static void fake_show(gpointer data, int id, const char *client) {
    Fake *f = data;
    f->shows++;
    f->last_session = id;
    g_strlcpy(f->last_client, client, sizeof f->last_client);
}

static void fake_hide(gpointer data, int id) {
    Fake *f = data;
    (void)id;
    f->hides++;
}

static void fake_changed(gpointer data, int id, const char *client, gboolean allowed,
                         gboolean sees) {
    Fake *f = data;
    (void)id;
    (void)client;
    if (allowed) f->allowed++;
    f->last_sees = sees;
}

static char *fake_extra(gpointer data, int id) {
    (void)data;
    (void)id;
    return g_strdup("\"profile\":\"Personal\",\"space\":\"Home\"");
}

static void fake_dispatch(gpointer data, int id, const char *verb, Jsonx *request,
                          AgentReplyFunc reply, gpointer reply_data) {
    Fake *f = data;
    (void)id;
    if (strcmp(verb, "status") == 0) {
        reply("{\"allowed\":true,\"seesTabs\":true,\"client\":\"claude-code\"}", reply_data);
    } else if (strcmp(verb, "slow") == 0) {
        f->saved_reply = reply;
        f->saved_data = reply_data;
    } else if (strcmp(verb, "tabs") == 0) {
        const char *v = jsonx_string(request, "value");
        GString *body = g_string_new("{\"tabs\":[{\"page\":\"p1\",\"url\":");
        jsonx_append_quoted(body, v != NULL ? v : "");
        g_string_append(body, "}]}");
        reply(body->str, reply_data);
        g_string_free(body, TRUE);
    } else {
        char *body = agent_json_error("not_ported", "Search for Linux doesn't do that yet", NULL);
        reply(body, reply_data);
        g_free(body);
    }
}

static void fake_closed(gpointer data, int id) {
    Fake *f = data;
    (void)id;
    f->closed++;
}

static AgentOps fake_ops(Fake *f) {
    AgentOps ops = {f, fake_prepare, fake_show, fake_hide, fake_changed, fake_extra, fake_dispatch,
                    fake_closed};
    return ops;
}

typedef struct {
    int fd;
    char buf[8192];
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

static void pump_ms(int ms) {
    gint64 end = g_get_monotonic_time() + (gint64)ms * 1000;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
        g_usleep(1000);
    }
}

static void send_raw(Conn *c, const char *line) {
    GString *request = g_string_new(line);
    g_string_append_c(request, '\n');
    gsize off = 0;
    while (off < request->len) {
        ssize_t n = send(c->fd, request->str + off, request->len - off, MSG_NOSIGNAL);
        if (n < 0) break;
        off += (gsize)n;
    }
    g_string_free(request, TRUE);
}

static char *recv_line(Conn *c, int timeout_ms) {
    gint64 end = g_get_monotonic_time() + (gint64)timeout_ms * 1000;
    while (g_get_monotonic_time() < end) {
        while (g_main_context_iteration(NULL, FALSE)) {
        }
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
        struct pollfd pfd = {c->fd, POLLIN, 0};
        if (poll(&pfd, 1, 0) > 0 && (pfd.revents & (POLLIN | POLLHUP))) {
            ssize_t n = recv(c->fd, c->buf + c->len, sizeof c->buf - 1 - c->len, 0);
            if (n <= 0) return NULL;
            c->len += (gsize)n;
            c->buf[c->len] = '\0';
        } else {
            g_usleep(1000);
        }
    }
    return NULL;
}

static void test_rules(void) {
    char *norm = NULL;
    EXPECT(agent_rule_address("example.com", &norm) && strcmp(norm, "https://example.com") == 0,
           "bare host becomes https");
    g_free(norm);
    norm = NULL;
    EXPECT(agent_rule_address("http://127.0.0.1:8080/x", &norm) && strcmp(norm, "http://127.0.0.1:8080/x") == 0,
           "http kept");
    g_free(norm);
    norm = NULL;
    EXPECT(!agent_rule_address("file:///etc/passwd", &norm) && norm == NULL, "file refused");
    EXPECT(!agent_rule_address("search://history", &norm), "search: refused");
    EXPECT(!agent_rule_address("https://user:pw@example.com/", &norm), "userinfo refused");
    EXPECT(!agent_rule_address("http://example.com/a b", &norm), "whitespace refused");
    EXPECT(!agent_rule_address("", &norm), "empty refused");
    EXPECT(!agent_rule_address("javascript:alert(1)", &norm), "javascript refused");

    char *name = agent_rule_client_name("  claude-code\n ");
    EXPECT(strcmp(name, "claude-code") == 0, "client name trimmed");
    g_free(name);
    name = agent_rule_client_name("\t\x01 ");
    EXPECT(strcmp(name, "An agent") == 0, "empty client name default");
    g_free(name);
    char *longname = g_strdup_printf("%070d", 1);
    name = agent_rule_client_name(longname);
    EXPECT(strlen(name) <= 60, "client name capped");
    g_free(name);
    g_free(longname);
    name = agent_rule_client_name("Grüße");
    EXPECT(strcmp(name, "Grüße") == 0, "utf8 client name kept");
    g_free(name);
}

static void test_consent(const char *dir) {
    char *path = g_build_filename(dir, "Agent", "agent.sock", NULL);
    Fake fake = {0};
    AgentControl *agent = agent_control_new(path, fake_ops(&fake));
    GError *error = NULL;
    EXPECT(agent_control_start(agent, &error), "agent starts");
    if (error != NULL) {
        fprintf(stderr, "start: %s\n", error->message);
        g_error_free(error);
    }
    struct stat st;
    EXPECT(stat(path, &st) == 0 && S_ISSOCK(st.st_mode) && (st.st_mode & 0777) == 0600,
           "agent socket 0600");
    char *folder = g_build_filename(dir, "Agent", NULL);
    EXPECT(stat(folder, &st) == 0 && (st.st_mode & 0777) == 0700, "agent folder 0700");
    g_free(folder);

    Conn a = connect_to(path);
    Conn b = connect_to(path);
    EXPECT(a.fd >= 0 && b.fd >= 0, "two clients connect");
    pump_ms(30);

    // Nothing before hello.
    send_raw(&a, "{\"n\":1,\"do\":\"status\"}");
    char *line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"hello_first\"") != NULL, "status before hello refused");
    g_free(line);

    // Hello puts the question up (once) and nothing else is answered while asking.
    send_raw(&a, "{\"n\":2,\"do\":\"hello\",\"client\":\"claude-code\"}");
    pump_ms(50);
    EXPECT(fake.shows == 1 && strcmp(fake.last_client, "claude-code") == 0, "question shown");
    int session_a = fake.last_session;
    send_raw(&a, "{\"n\":3,\"do\":\"status\"}");
    line = recv_line(&a, 200);
    EXPECT(line == NULL, "held while asking");

    // Second connection waits its turn: no second question while the first is up.
    send_raw(&b, "{\"n\":1,\"do\":\"hello\",\"client\":\"codex\"}");
    pump_ms(50);
    EXPECT(fake.shows == 1, "only one question at a time");
    int session_b = session_a + 1;
    (void)session_b;

    // Allow the first with "see my open tabs".
    agent_control_answer(agent, session_a, TRUE, TRUE);
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"n\":2") != NULL && strstr(line, "\"allowed\":true") != NULL,
           "hello answer allowed");
    EXPECT(line != NULL && strstr(line, "\"seesTabs\":true") != NULL, "seesTabs in hello answer");
    EXPECT(line != NULL && strstr(line, "\"profile\":\"Personal\"") != NULL, "profile in hello answer");
    g_free(line);
    EXPECT(fake.allowed == 1 && fake.last_sees == TRUE, "session changed allowed");
    EXPECT(fake.shows == 2 && strcmp(fake.last_client, "codex") == 0, "second question shown next");

    // The held status request is answered now.
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"n\":3") != NULL && strstr(line, "\"allowed\":true") != NULL,
           "held status answered after allow");
    g_free(line);

    // Verbs go to the browser side.
    send_raw(&a, "{\"n\":4,\"do\":\"tabs\",\"value\":\"https://x.test/\"}");
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"page\":\"p1\"") != NULL && strstr(line, "https://x.test/") != NULL,
           "tabs dispatch answer");
    g_free(line);
    send_raw(&a, "{\"n\":5,\"do\":\"click\"}");
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"not_ported\"") != NULL, "unported verb refused");
    g_free(line);

    // Async dispatch: the next request waits for the reply of the one before.
    send_raw(&a, "{\"n\":6,\"do\":\"slow\"}");
    pump_ms(50);
    EXPECT(fake.saved_reply != NULL, "async dispatch saved");
    send_raw(&a, "{\"n\":7,\"do\":\"status\"}");
    line = recv_line(&a, 200);
    EXPECT(line == NULL, "next request held while one is running");
    if (fake.saved_reply != NULL) {
        fake.saved_reply("{\"slow\":true}", fake.saved_data);
        fake.saved_reply = NULL;
    }
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"n\":6") != NULL && strstr(line, "\"slow\":true") != NULL,
           "async reply arrives");
    g_free(line);
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"n\":7") != NULL, "queued request follows async reply");
    g_free(line);

    // A second hello after being allowed is refused.
    send_raw(&a, "{\"n\":8,\"do\":\"hello\"}");
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"said_hello\"") != NULL, "second hello refused");
    g_free(line);

    // Refuse the second connection.
    agent_control_answer(agent, session_b, FALSE, FALSE);
    line = recv_line(&b, 3000);
    EXPECT(line != NULL && strstr(line, "\"not_allowed\"") != NULL, "refusal answer");
    g_free(line);
    pump_ms(30);
    EXPECT(fake.closed >= 1, "refused session closed");
    close(b.fd);

    // Stop closes the session and its tabs.
    int closed_before = fake.closed;
    agent_control_stop_session(agent, session_a);
    line = recv_line(&a, 3000);
    EXPECT(line != NULL && strstr(line, "\"stopped\"") != NULL, "stop tells the client");
    g_free(line);
    close(a.fd);
    pump_ms(30);
    EXPECT(fake.closed > closed_before, "stopped session closed handler");

    // Idle: an allowed session is let go after the timeout.
    agent_control_set_idle_seconds(agent, 1);
    Conn c = connect_to(path);
    send_raw(&c, "{\"n\":1,\"do\":\"hello\",\"client\":\"idle-agent\"}");
    pump_ms(50);
    int session_c = fake.last_session;
    agent_control_answer(agent, session_c, TRUE, FALSE);
    line = recv_line(&c, 3000);
    EXPECT(line != NULL && strstr(line, "\"allowed\":true") != NULL, "idle test allowed");
    g_free(line);
    line = recv_line(&c, 4000);
    EXPECT(line != NULL && strstr(line, "\"idle\"") != NULL, "idle error sent");
    g_free(line);
    close(c.fd);
    pump_ms(30);

    // stop() ends everything and removes the socket; start can follow again.
    agent_control_stop(agent);
    EXPECT(stat(path, &st) != 0, "socket removed on stop");
    EXPECT(agent_control_start(agent, &error), "agent restarts");
    agent_control_stop(agent);
    agent_control_free(agent);
    g_free(path);
}

int main(void) {
    test_rules();
    char *dir = g_dir_make_tmp("search-agent-test-XXXXXX", NULL);
    if (dir == NULL) return 2;
    test_consent(dir);
    char *folder = g_build_filename(dir, "Agent", NULL);
    rmdir(folder);
    g_free(folder);
    rmdir(dir);
    g_free(dir);
    if (failures != 0) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("agent: all passed\n");
    return 0;
}
