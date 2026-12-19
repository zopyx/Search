// The Linux counterpart of the AppleScript dictionary (Sources/Search/
// Scripting.swift, Search.sdef): scripts can ask a running Search which
// windows and tabs it shows, and the names of its profiles, and can switch
// the profile in front. Read-only otherwise: nothing here runs anything in a
// page, opens or closes a tab, or goes to an address. Private tabs are never
// listed, and a window whose tab in front is private reports no current tab,
// space or profile.
//
// AppleScript does not exist on Linux, so the transport is a Unix socket in
// the person's own config folder (Script/script.sock, folder 0700, socket
// 0600, peer uid checked): JSON objects, one per line, requests
// {"n":1,"do":"windows"} and answers {"n":1,"windows":[...]} or
// {"n":1,"error":{"code":"...","message":"..."}}. The listener only runs
// while Settings › Developer › Scripting API is on (off by default); that is
// the Linux counterpart of macOS's Automation permission. linux/search-script
// is the command-line client.
#ifndef SEARCH_SCRIPTING_H
#define SEARCH_SCRIPTING_H

#include <glib.h>

typedef struct Scripting Scripting;

// What the module asks the browser for. Each callback returns a newly
// allocated JSON fragment (the caller frees it).
typedef struct {
    gpointer data;
    char *(*windows_json)(gpointer data); // JSON array of window objects
    char *(*tabs_json)(gpointer data, int window_id, gboolean *found); // JSON array
    char *(*profiles_json)(gpointer data); // JSON array
    char *(*current_profile_json)(gpointer data); // JSON object, or NULL for no profile
    char *(*set_current_profile)(gpointer data, const char *name); // JSON object, or NULL
} ScriptingOps;

// Starts listening on socket_path. The parent folder is created (0700), a
// stale socket is replaced, the socket is 0600 and only connections of this
// user are served. Returns NULL and an error when the socket can't be made.
Scripting *scripting_start(const char *socket_path, ScriptingOps ops, GError **error);
void scripting_stop(Scripting *scripting);
const char *scripting_socket_path(Scripting *scripting);

// One request line (JSON) to one response line (JSON without the newline).
// Exposed for tests; the socket server calls this.
char *scripting_handle_line(ScriptingOps *ops, const char *line, gsize len);

// An address without its userinfo (name/password before @); '' for none.
char *scripting_clean_url(const char *url);

#endif
