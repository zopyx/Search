#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "agent.h"

#include "jsonx.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

enum {
    AS_CONNECTED,
    AS_ASKING,
    AS_ALLOWED,
    AS_REFUSED,
    AS_ENDED,
};

#define AGENT_IDLE_SECONDS 300
#define AGENT_MAX_LINE 65536
#define AGENT_MAX_INBOX 32

typedef struct AgentSession AgentSession;

struct AgentSession {
    AgentControl *control;
    int id;
    gint fd;
    guint watch;
    GString *inbuf;
    GPtrArray *inbox; // Jsonx*
    int state;
    gboolean sees_tabs;
    char *client;
    gboolean prepared;
    gboolean working;
    gboolean ended;
    gboolean hello_has_n;
    int hello_n;
    Jsonx *current;
    gboolean current_has_n;
    int current_n;
    guint idle_source;
    gint64 started;
};

struct AgentControl {
    char *socket_path;
    AgentOps ops;
    gint listen_fd;
    guint accept_watch;
    gboolean running;
    GPtrArray *sessions; // AgentSession*
    GPtrArray *asking;   // AgentSession*, in hello order
    AgentSession *active_question;
    int next_id;
    int idle_seconds;
};

typedef struct {
    AgentControl *agent;
    int session_id;
    gboolean has_n;
    int n;
} ReplyCtx;

// ── helpers ─────────────────────────────────────────────────────────────────

char *agent_json_error(const char *code, const char *message, const char *hint) {
    GString *out = g_string_new("{\"error\":{\"code\":");
    jsonx_append_quoted(out, code ? code : "error");
    g_string_append(out, ",\"message\":");
    jsonx_append_quoted(out, message ? message : "");
    if (hint != NULL && hint[0] != '\0') {
        g_string_append(out, ",\"hint\":");
        jsonx_append_quoted(out, hint);
    }
    g_string_append(out, "}}");
    return g_string_free(out, FALSE);
}

char *agent_rule_client_name(const char *text) {
    const char *source = text != NULL ? text : "";
    GString *clean = g_string_new(NULL);
    for (const char *p = source; *p != '\0';) {
        gunichar c = g_utf8_get_char_validated(p, -1);
        if (c == (gunichar)-1 || c == (gunichar)-2) {
            p++;
            continue;
        }
        const char *next = g_utf8_next_char(p);
        if (!g_unichar_iscntrl(c)) g_string_append_len(clean, p, next - p);
        p = next;
    }
    char *trimmed = g_strstrip(g_string_free(clean, FALSE));
    if (trimmed[0] == '\0') {
        g_free(trimmed);
        return g_strdup("An agent");
    }
    // At most 60 bytes, never cutting a UTF-8 character.
    if (strlen(trimmed) > 60) {
        GString *limited = g_string_new(NULL);
        for (const char *p = trimmed; *p != '\0';) {
            const char *next = g_utf8_next_char(p);
            if (limited->len + (gsize)(next - p) > 60) break;
            g_string_append_len(limited, p, next - p);
            p = next;
        }
        g_free(trimmed);
        trimmed = g_string_free(limited, FALSE);
    }
    return trimmed;
}

gboolean agent_rule_address(const char *text, char **normalized) {
    if (normalized != NULL) *normalized = NULL;
    if (text == NULL) return FALSE;
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0] == '\0') {
        g_free(trimmed);
        return FALSE;
    }
    for (const char *p = trimmed; *p; p++) {
        if (g_ascii_isspace(*p)) {
            g_free(trimmed);
            return FALSE;
        }
    }
    char *candidate = NULL;
    if (strstr(trimmed, "://") == NULL && strchr(trimmed, ':') == NULL)
        candidate = g_strconcat("https://", trimmed, NULL);
    else
        candidate = g_strdup(trimmed);
    g_free(trimmed);
    GError *error = NULL;
    GUri *uri = g_uri_parse(candidate, G_URI_FLAGS_NONE, &error);
    if (error != NULL) g_error_free(error);
    if (uri == NULL) {
        g_free(candidate);
        return FALSE;
    }
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    const char *userinfo = g_uri_get_userinfo(uri);
    gboolean ok = scheme != NULL && host != NULL && host[0] != '\0' &&
                  (userinfo == NULL || userinfo[0] == '\0') &&
                  (g_ascii_strcasecmp(scheme, "http") == 0 ||
                   g_ascii_strcasecmp(scheme, "https") == 0);
    g_uri_unref(uri);
    if (!ok) {
        g_free(candidate);
        return FALSE;
    }
    if (normalized != NULL) *normalized = candidate;
    else g_free(candidate);
    return TRUE;
}

static const char *refusal_text(const char *code) {
    if (strcmp(code, "hello_first") == 0) return "Say hello first";
    if (strcmp(code, "said_hello") == 0) return "Already said";
    if (strcmp(code, "not_allowed") == 0) return "You were not allowed to use Search";
    if (strcmp(code, "stopped") == 0) return "Stopped in Search";
    return "Refused";
}

static AgentSession *find_session(AgentControl *agent, int id) {
    if (agent == NULL) return NULL;
    for (guint i = 0; i < agent->sessions->len; i++) {
        AgentSession *s = g_ptr_array_index(agent->sessions, i);
        if (s->id == id) return s;
    }
    return NULL;
}

static gboolean write_line(AgentSession *session, const char *text) {
    if (session == NULL || session->fd < 0) return FALSE;
    GString *line = g_string_new(text);
    g_string_append_c(line, '\n');
    gsize off = 0;
    gboolean ok = TRUE;
    while (off < line->len) {
        ssize_t n = send(session->fd, line->str + off, line->len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = FALSE;
            break;
        }
        off += (gsize)n;
    }
    g_string_free(line, TRUE);
    return ok;
}

// Sends {"n":N,<body without its opening brace>} or {"n":N,...error...}.
static gboolean send_body(AgentSession *session, const char *body, gboolean has_n, int n) {
    if (session == NULL || session->ended) return FALSE;
    const char *use = body;
    char *made = NULL;
    if (use == NULL) {
        made = agent_json_error("internal", "Search gave no answer", NULL);
        use = made;
    }
    GString *line = g_string_new("{");
    if (has_n) g_string_append_printf(line, "\"n\":%d,", n);
    if (use[0] == '{')
        g_string_append(line, use + 1);
    else
        g_string_append(line, "}");
    gboolean ok = write_line(session, line->str);
    g_string_free(line, TRUE);
    g_free(made);
    return ok;
}

static void ask_next(AgentControl *agent);

static void end_session(AgentControl *agent, AgentSession *session) {
    if (session == NULL || session->ended) return;
    session->ended = TRUE;
    if (session->watch != 0) {
        g_source_remove(session->watch);
        session->watch = 0;
    }
    if (session->idle_source != 0) {
        g_source_remove(session->idle_source);
        session->idle_source = 0;
    }
    if (session->fd >= 0) {
        shutdown(session->fd, SHUT_RDWR);
        close(session->fd);
        session->fd = -1;
    }
    g_ptr_array_remove(agent->asking, session);
    gboolean was_active = agent->active_question == session;
    if (was_active) {
        agent->active_question = NULL;
        if (agent->ops.hide_question != NULL)
            agent->ops.hide_question(agent->ops.data, session->id);
    }
    if (session->prepared && agent->ops.closed != NULL) agent->ops.closed(agent->ops.data, session->id);
    g_ptr_array_remove(agent->sessions, session);
    for (guint i = 0; i < session->inbox->len; i++) jsonx_free(g_ptr_array_index(session->inbox, i));
    g_ptr_array_free(session->inbox, TRUE);
    jsonx_free(session->current);
    if (session->inbuf != NULL) g_string_free(session->inbuf, TRUE);
    g_free(session->client);
    g_free(session);
    if (was_active) ask_next(agent);
}

static gboolean on_idle_timeout(gpointer data) {
    AgentSession *session = data;
    session->idle_source = 0;
    AgentControl *agent = session->control;
    if (session->ended) return G_SOURCE_REMOVE;
    if (session->state == AS_ALLOWED && !session->working) {
        char *body = agent_json_error("idle", "Let go after a while with nothing asked",
                                      "Connect again when you next need Search.");
        write_line(session, body);
        g_free(body);
        end_session(agent, session);
    }
    return G_SOURCE_REMOVE;
}

static void idle_touch(AgentSession *session) {
    if (session->idle_source != 0) {
        g_source_remove(session->idle_source);
        session->idle_source = 0;
    }
    if (session->state == AS_ALLOWED && session->control->idle_seconds > 0) {
        session->idle_source = g_timeout_add_seconds((guint)session->control->idle_seconds,
                                                     on_idle_timeout, session);
    }
}

// ── consent ─────────────────────────────────────────────────────────────────

static int verdict_for(const AgentSession *session, const char *verb) {
    // 0 go, 1 wait, 2 refuse
    gboolean hello = verb != NULL && strcmp(verb, "hello") == 0;
    switch (session->state) {
    case AS_CONNECTED: return hello ? 0 : 2;
    case AS_ASKING: return 1;
    case AS_ALLOWED: return hello ? 2 : 0;
    case AS_REFUSED: return 2;
    default: return 2;
    }
}

static const char *refusal_code(const AgentSession *session, const char *verb) {
    if (session->state == AS_CONNECTED) return "hello_first";
    if (session->state == AS_ALLOWED) return "said_hello";
    if (session->state == AS_REFUSED) return "not_allowed";
    if (session->state == AS_ENDED) return "stopped";
    (void)verb;
    return "stopped";
}

static void ask_next(AgentControl *agent) {
    while (agent->active_question == NULL && agent->asking->len > 0) {
        AgentSession *session = g_ptr_array_index(agent->asking, 0);
        g_ptr_array_remove_index(agent->asking, 0);
        if (session == NULL || session->ended) continue;
        agent->active_question = session;
        if (agent->ops.show_question != NULL)
            agent->ops.show_question(agent->ops.data, session->id, session->client);
        break;
    }
}

static void pump(AgentSession *session);

static void on_verb_reply(const char *body, gpointer data) {
    ReplyCtx *ctx = data;
    AgentControl *agent = ctx->agent;
    AgentSession *session = find_session(agent, ctx->session_id);
    if (session != NULL && !session->ended) {
        gboolean ok = send_body(session, body, ctx->has_n, ctx->n);
        jsonx_free(session->current);
        session->current = NULL;
        session->working = FALSE;
        if (ok) {
            idle_touch(session);
            pump(session);
        } else {
            end_session(agent, session);
        }
    }
    g_free(ctx);
}

static void pump(AgentSession *session) {
    AgentControl *agent = session->control;
    while (!session->ended && !session->working && session->inbox->len > 0) {
        Jsonx *request = g_ptr_array_steal_index(session->inbox, 0);
        if (request == NULL || jsonx_type(request) != JSONX_OBJECT) {
            jsonx_free(request);
            continue;
        }
        const char *verb = jsonx_string(request, "do");
        if (verb == NULL) verb = "";
        gboolean has_n = jsonx_has(request, "n");
        int n = jsonx_int(request, "n", 0);
        int verdict = verdict_for(session, verb);
        if (verdict == 1) {
            // Held until the question is answered: keep the request at the front.
            g_ptr_array_insert(session->inbox, 0, request);
            return;
        }
        if (verdict == 2) {
            char *body = agent_json_error(refusal_code(session, verb), refusal_text(refusal_code(session, verb)), NULL);
            gboolean ok = send_body(session, body, has_n, n);
            g_free(body);
            jsonx_free(request);
            if (!ok) {
                end_session(agent, session);
                return;
            }
            if (session->state == AS_REFUSED) {
                end_session(agent, session);
                return;
            }
            continue;
        }
        if (strcmp(verb, "hello") == 0) {
            session->hello_has_n = has_n;
            session->hello_n = n;
            g_free(session->client);
            session->client = agent_rule_client_name(jsonx_string(request, "client"));
            session->state = AS_ASKING;
            session->prepared = TRUE;
            if (agent->ops.prepare_session != NULL)
                agent->ops.prepare_session(agent->ops.data, session->id, session->client);
            g_ptr_array_add(agent->asking, session);
            jsonx_free(request);
            ask_next(agent);
            return;
        }
        if (strcmp(verb, "bye") == 0) {
            gboolean ok = send_body(session, "{\"bye\":true}", has_n, n);
            jsonx_free(request);
            (void)ok;
            end_session(agent, session);
            return;
        }
        session->current = request;
        session->current_has_n = has_n;
        session->current_n = n;
        session->working = TRUE;
        ReplyCtx *ctx = g_new0(ReplyCtx, 1);
        ctx->agent = agent;
        ctx->session_id = session->id;
        ctx->has_n = has_n;
        ctx->n = n;
        if (agent->ops.dispatch != NULL) {
            agent->ops.dispatch(agent->ops.data, session->id, verb, request, on_verb_reply, ctx);
        } else {
            char *body = agent_json_error("not_ported", "Search for Linux doesn't do that yet", NULL);
            on_verb_reply(body, ctx);
            g_free(body);
        }
        return;
    }
}

void agent_control_answer(AgentControl *agent, int session_id, gboolean allow, gboolean sees_tabs) {
    if (agent == NULL) return;
    AgentSession *session = find_session(agent, session_id);
    if (session == NULL || session->ended || session->state != AS_ASKING) return;
    gboolean was_active = agent->active_question == session;
    if (was_active) {
        agent->active_question = NULL;
        if (agent->ops.hide_question != NULL)
            agent->ops.hide_question(agent->ops.data, session_id);
    }
    if (!allow) {
        session->state = AS_REFUSED;
        if (agent->ops.session_changed != NULL)
            agent->ops.session_changed(agent->ops.data, session_id, session->client, FALSE, FALSE);
        char *body = agent_json_error("not_allowed", "You were not allowed to use Search", NULL);
        send_body(session, body, session->hello_has_n, session->hello_n);
        g_free(body);
        end_session(agent, session);
        if (was_active) ask_next(agent);
        return;
    }
    session->state = AS_ALLOWED;
    session->sees_tabs = sees_tabs;
    char *extra = agent->ops.hello_extra != NULL ? agent->ops.hello_extra(agent->ops.data, session_id) : NULL;
    GString *body = g_string_new("{\"allowed\":true,\"seesTabs\":");
    g_string_append(body, sees_tabs ? "true" : "false");
    g_string_append(body, ",\"client\":");
    jsonx_append_quoted(body, session->client != NULL ? session->client : "");
    if (extra != NULL && extra[0] != '\0') {
        g_string_append_c(body, ',');
        g_string_append(body, extra);
    }
    g_string_append_c(body, '}');
    g_free(extra);
    gboolean ok = send_body(session, body->str, session->hello_has_n, session->hello_n);
    g_string_free(body, TRUE);
    if (!ok) {
        end_session(agent, session);
        if (was_active) ask_next(agent);
        return;
    }
    if (agent->ops.session_changed != NULL)
        agent->ops.session_changed(agent->ops.data, session_id, session->client, TRUE, sees_tabs);
    idle_touch(session);
    if (was_active) ask_next(agent);
    pump(session);
}

void agent_control_stop_session(AgentControl *agent, int session_id) {
    AgentSession *session = find_session(agent, session_id);
    if (session == NULL) return;
    if (session->state == AS_ALLOWED || session->state == AS_ASKING) {
        char *body = agent_json_error("stopped", "Stopped in Search", NULL);
        send_body(session, body, 0, 0);
        g_free(body);
    }
    end_session(agent, session);
}

void agent_control_stop_all(AgentControl *agent) {
    if (agent == NULL) return;
    while (agent->sessions->len > 0)
        end_session(agent, g_ptr_array_index(agent->sessions, 0));
}

gboolean agent_control_session_alive(AgentControl *agent, int session_id) {
    AgentSession *session = find_session(agent, session_id);
    return session != NULL && !session->ended && session->state == AS_ALLOWED;
}

gint64 agent_control_session_started(AgentControl *agent, int session_id) {
    AgentSession *session = find_session(agent, session_id);
    return session != NULL ? session->started : 0;
}

void agent_control_set_idle_seconds(AgentControl *agent, int seconds) {
    if (agent != NULL) agent->idle_seconds = seconds;
}

// ── the socket ──────────────────────────────────────────────────────────────

static gboolean on_session_io(gint fd, GIOCondition cond, gpointer data) {
    AgentSession *session = data;
    AgentControl *agent = session->control;
    int my_id = session->id;
    char buf[65536];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n < 0) {
        if (errno == EINTR) return G_SOURCE_CONTINUE;
        session->watch = 0;
        end_session(agent, session);
        return G_SOURCE_REMOVE;
    }
    if (n == 0 || (cond & (G_IO_ERR | G_IO_NVAL)) != 0) {
        session->watch = 0;
        end_session(agent, session);
        return G_SOURCE_REMOVE;
    }
    g_string_append_len(session->inbuf, buf, n);
    if (session->inbuf->len > 1024 * 1024) {
        char *body = agent_json_error("too_much", "Too much at once", NULL);
        send_body(session, body, 0, 0);
        g_free(body);
        session->watch = 0;
        end_session(agent, session);
        return G_SOURCE_REMOVE;
    }
    gsize start = 0;
    char *nl;
    while ((nl = memchr(session->inbuf->str + start, '\n', session->inbuf->len - start)) != NULL) {
        gsize len = (gsize)(nl - (session->inbuf->str + start));
        if (len > AGENT_MAX_LINE) {
            char *body = agent_json_error("too_much", "Too much at once", NULL);
            send_body(session, body, 0, 0);
            g_free(body);
            session->watch = 0;
            end_session(agent, session);
            return G_SOURCE_REMOVE;
        }
        if (len > 0) {
            GError *error = NULL;
            Jsonx *request = jsonx_parse(session->inbuf->str + start, len, &error);
            if (error != NULL) g_error_free(error);
            if (request == NULL || jsonx_type(request) != JSONX_OBJECT) {
                if (request != NULL) jsonx_free(request);
                char *body = agent_json_error("bad_request", "Not a JSON object", NULL);
                send_body(session, body, 0, 0);
                g_free(body);
            } else {
                g_ptr_array_add(session->inbox, request);
            }
        }
        start += len + 1;
    }
    if (start > 0) g_string_erase(session->inbuf, 0, (gssize)start);
    if (session->inbox->len > AGENT_MAX_INBOX) {
        char *body = agent_json_error("too_much", "Too much at once", NULL);
        send_body(session, body, 0, 0);
        g_free(body);
        session->watch = 0;
        end_session(agent, session);
        return G_SOURCE_REMOVE;
    }
    pump(session);
    if ((cond & (G_IO_HUP | G_IO_ERR | G_IO_NVAL)) != 0) {
        AgentSession *still = find_session(agent, my_id);
        if (still != NULL) {
            still->watch = 0;
            end_session(agent, still);
        }
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_accept(gint fd, GIOCondition cond, gpointer data) {
    (void)cond;
    AgentControl *agent = data;
    while (TRUE) {
        int client_fd = accept(fd, NULL, NULL);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        struct ucred cred;
        socklen_t cred_len = sizeof cred;
        if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) != 0 ||
            cred.uid != getuid()) {
            close(client_fd);
            continue;
        }
        AgentSession *session = g_new0(AgentSession, 1);
        session->control = agent;
        session->id = ++agent->next_id;
        session->fd = client_fd;
        session->inbuf = g_string_new(NULL);
        session->inbox = g_ptr_array_new();
        session->state = AS_CONNECTED;
        session->started = g_get_monotonic_time();
        g_ptr_array_add(agent->sessions, session);
        session->watch = g_unix_fd_add((gint)client_fd, G_IO_IN | G_IO_HUP | G_IO_ERR | G_IO_NVAL,
                                       on_session_io, session);
    }
    return G_SOURCE_CONTINUE;
}

AgentControl *agent_control_new(const char *socket_path, AgentOps ops) {
    signal(SIGPIPE, SIG_IGN);
    AgentControl *agent = g_new0(AgentControl, 1);
    agent->socket_path = g_strdup(socket_path != NULL ? socket_path : "");
    agent->ops = ops;
    agent->listen_fd = -1;
    agent->sessions = g_ptr_array_new();
    agent->asking = g_ptr_array_new();
    agent->idle_seconds = AGENT_IDLE_SECONDS;
    return agent;
}

gboolean agent_control_start(AgentControl *agent, GError **error) {
    if (agent == NULL) return FALSE;
    if (agent->running) return TRUE;
    if (agent->socket_path[0] == '\0') {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "No socket path");
        return FALSE;
    }
    if (strlen(agent->socket_path) >= sizeof(((struct sockaddr_un *)0)->sun_path)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Socket path too long");
        return FALSE;
    }
    char *dir = g_path_get_dirname(agent->socket_path);
    if (g_mkdir_with_parents(dir, 0700) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not create %s", dir);
        g_free(dir);
        return FALSE;
    }
    chmod(dir, 0700);
    g_free(dir);
    struct stat st;
    if (lstat(agent->socket_path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s exists and is not a socket",
                        agent->socket_path);
            return FALSE;
        }
        unlink(agent->socket_path);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not make the socket");
        return FALSE;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    g_strlcpy(addr.sun_path, agent->socket_path, sizeof addr.sun_path);
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not bind %s", agent->socket_path);
        close(fd);
        return FALSE;
    }
    chmod(agent->socket_path, 0600);
    if (listen(fd, 16) != 0) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not listen on %s",
                    agent->socket_path);
        close(fd);
        unlink(agent->socket_path);
        return FALSE;
    }
    agent->listen_fd = fd;
    agent->accept_watch = g_unix_fd_add(fd, G_IO_IN, on_accept, agent);
    agent->running = TRUE;
    return TRUE;
}

void agent_control_stop(AgentControl *agent) {
    if (agent == NULL) return;
    while (agent->sessions->len > 0) {
        AgentSession *session = g_ptr_array_index(agent->sessions, 0);
        if (session->state == AS_ALLOWED || session->state == AS_ASKING) {
            char *body = agent_json_error("stopped", "Stopped in Search", NULL);
            send_body(session, body, 0, 0);
            g_free(body);
        }
        end_session(agent, session);
    }
    if (agent->accept_watch != 0) {
        g_source_remove(agent->accept_watch);
        agent->accept_watch = 0;
    }
    if (agent->listen_fd >= 0) {
        close(agent->listen_fd);
        agent->listen_fd = -1;
    }
    if (agent->running) unlink(agent->socket_path);
    agent->running = FALSE;
}

gboolean agent_control_is_running(AgentControl *agent) {
    return agent != NULL && agent->running;
}

void agent_control_free(AgentControl *agent) {
    if (agent == NULL) return;
    agent_control_stop(agent);
    g_ptr_array_free(agent->sessions, TRUE);
    g_ptr_array_free(agent->asking, TRUE);
    g_free(agent->socket_path);
    g_free(agent);
}
