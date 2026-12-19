// A coding agent (Claude Code, Codex) using the Search window you have open:
// the Linux counterpart of the core of AgentControl.swift.
//
// Off unless Settings › Developer › "Let coding agents use Search" is on.
// Then Search listens on Agent/agent.sock in the user's config folder (0700
// folder, 0600 socket, same-uid peers only, never the network). One JSON
// object per line, the same shape the macOS search-mcp speaks:
//
//   -> {"n":1,"do":"hello","client":"claude-code"}
//   <- {"n":1,"allowed":true,"seesTabs":false,"profile":"Personal","space":"Home"}
//
// Before hello is answered nothing else is looked at. The window asks
// "<client> wants to use Search" with Allow (and optionally "Let it see my
// open tabs") or Don't Allow; only a mouse click in the window answers, and
// only one question is up at a time (the next waits its turn). Allowed, the
// agent works in tabs of its own — opened at the end of the row, never
// selected, never in the session — and sees the person's own tabs read-only
// only when allowed to see them; private tabs it never sees. A session ends
// on Stop, bye, closing its connection, turning the setting off, or after
// five idle minutes.
//
// What the agent may do with its tabs is decided by the browser (AgentOps):
// this module owns the socket, the consent state machine, the question
// queue, the inbox limits and the idle rule. Ported verbs: hello, status,
// tabs, open, go, back, forward, close, read, bye. The macOS computer-use
// verbs (outline, check, click, type, text, press, scroll, wait_for, shot)
// and the code-signature "Always allow" trust store (AgentTrust) are not
// ported and are refused with code "not_ported", never guessed at.
#ifndef SEARCH_AGENT_H
#define SEARCH_AGENT_H

#include "jsonx.h"

#include <glib.h>

typedef struct AgentControl AgentControl;

// Reply with a complete JSON object body (without "n"; agent.c adds it:
// {"tabs":[...]} or {"error":{"code":...,"message":...,"hint":...}}). May be
// called synchronously inside dispatch or later from the main loop.
typedef void (*AgentReplyFunc)(const char *body, gpointer reply_data);

typedef struct {
    gpointer data;
    // The connection said hello and its question is about to be queued.
    void (*prepare_session)(gpointer data, int session_id, const char *client);
    // Show "<client> wants to use Search" with Allow / Don't Allow (and the
    // "see my open tabs" choice) in the session's window.
    void (*show_question)(gpointer data, int session_id, const char *client);
    void (*hide_question)(gpointer data, int session_id);
    // Allowed or refused: update the agent's pill/Stop; allowed sessions can
    // be stopped with agent_control_stop_session().
    void (*session_changed)(gpointer data, int session_id, const char *client, gboolean allowed,
                            gboolean sees_tabs);
    // JSON fields for hello's answer besides allowed/seesTabs/client, e.g.
    // "\"profile\":\"Personal\",\"space\":\"Home\"" (owned by the callback).
    char *(*hello_extra)(gpointer data, int session_id);
    // Everything after hello except "bye": status, tabs, open, go, back,
    // forward, close, read. Reply through the given function.
    void (*dispatch)(gpointer data, int session_id, const char *verb, Jsonx *request,
                     AgentReplyFunc reply, gpointer reply_data);
    // The session is over (bye, Stop, refusal, disconnect, idle): close its
    // tabs and free the browser-side state of session_id.
    void (*closed)(gpointer data, int session_id);
} AgentOps;

AgentControl *agent_control_new(const char *socket_path, AgentOps ops);
// Starts listening (creates the folder 0700 and socket 0600, replaces a stale
// socket). FALSE and error when the socket cannot be made.
gboolean agent_control_start(AgentControl *agent, GError **error);
// Stops listening, ends every session (telling them stopped) and removes the
// socket. Safe to call when not running; start() can follow again.
void agent_control_stop(AgentControl *agent);
void agent_control_free(AgentControl *agent);

gboolean agent_control_is_running(AgentControl *agent);
// The person's answer to the question that is up.
void agent_control_answer(AgentControl *agent, int session_id, gboolean allow, gboolean sees_tabs);
// Stop one agent (its tabs are closed, the connection ends).
void agent_control_stop_session(AgentControl *agent, int session_id);
void agent_control_stop_all(AgentControl *agent);
gboolean agent_control_session_alive(AgentControl *agent, int session_id);
gint64 agent_control_session_started(AgentControl *agent, int session_id);
// Tests: idle timeout after which an allowed session is let go (Mac: 300 s).
void agent_control_set_idle_seconds(AgentControl *agent, int seconds);

// Helpers shared with the browser side and the tests.
// Only http/https with a host and no userinfo; a bare host means https.
gboolean agent_rule_address(const char *text, char **normalized);
// A client name fit for the question: trimmed, no control characters, <= 60
// bytes of UTF-8, "An agent" when empty.
char *agent_rule_client_name(const char *text);
char *agent_json_error(const char *code, const char *message, const char *hint);

#endif
