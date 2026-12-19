// Desktop integration for the Linux port: the freedesktop .desktop entry,
// its Exec path and the xdg-mime / xdg-settings default-browser registration.
// Plain GLib, no GTK, so the entry text and path rules are unit tested
// headless; main.c wires them to Settings › Integration, the CLI helper and
// the release tarball.
#ifndef SEARCH_DESKTOP_H
#define SEARCH_DESKTOP_H

#include <glib.h>

#define DESKTOP_APP_ID "app.searchbrowser.SearchLinux"
#define DESKTOP_FILE_NAME "app.searchbrowser.SearchLinux.desktop"
#define DESKTOP_HANDLED_MIMES \
    "x-scheme-handler/http;x-scheme-handler/https;text/html;" \
    "x-scheme-handler/about;x-scheme-handler/unknown;"
#define DESKTOP_MAILTO_MIME "x-scheme-handler/mailto"

// Quote a path for the desktop entry Exec= key (literal '%' becomes '%%').
char *desktop_quote_exec(const char *path);

// The complete [Desktop Entry] file for launching `exec_path` with %U.
// `desktop_entry_content_for` optionally adds x-scheme-handler/mailto when
// the opt-in mailto handler is enabled; `desktop_entry_content` keeps the
// default entry (no mailto registration) so installing it cannot hijack the
// desktop's mail handler.
char *desktop_entry_content(const char *exec_path);
char *desktop_entry_content_for(const char *exec_path, gboolean include_mailto);

// $XDG_DATA_HOME/applications/app.searchbrowser.SearchLinux.desktop; data_home
// NULL uses g_get_user_data_dir().
char *desktop_entry_path(const char *data_home);

// Sibling `search` launcher next to the binary when present and executable
// (the launcher wraps search.bin and sets up .sysroot/WebKit), else the
// binary path itself.
char *desktop_launcher_from_exe(const char *exe_path);

// Resolve the running program (/proc/self/exe) to the launcher to put in Exec.
char *desktop_launcher_path(const char *argv0);

// Write the entry at `path` (creating parent folders).
gboolean desktop_write_entry(const char *path, const char *launcher, GError **error);
gboolean desktop_write_entry_for(const char *path, const char *launcher, gboolean include_mailto,
                                 GError **error);

// Install into the user's applications folder and refresh the desktop
// database when update-desktop-database is available.
gboolean desktop_install_entry(const char *launcher, char **installed_path, GError **error);
gboolean desktop_install_entry_for(const char *launcher, gboolean include_mailto,
                                   char **installed_path, GError **error);

// Register the entry for http/https/text/html through `xdg-mime default` and
// make it the default web browser through `xdg-settings set
// default-web-browser`. The entry must already be installed.
gboolean desktop_register_default(GError **error);

// Current default from `xdg-settings get default-web-browser`, falling back to
// `xdg-mime query default x-scheme-handler/https`; never NULL (may be "").
char *desktop_current_default_browser(void);

// TRUE when `xdg-settings check default-web-browser <ours>` says yes, or when
// both http and https resolve to our desktop file.
gboolean desktop_check_default_browser(void);

// Human-readable status for the Settings page (installed/default state).
char *desktop_status_text(void);

// ── mailto: links and webmail handler ──────────────────────────────────────

// Built-in webmail compose templates. Each template is an http/https URL with
// {to}, {subject}, {body} (and optionally {cc}, {bcc}) placeholders.
typedef struct {
    const char *id;       // "gmail", "outlook", "fastmail"
    const char *name;     // display name
    const char *template; // compose URL template
} DesktopWebmailProvider;

const DesktopWebmailProvider *desktop_webmail_providers(gsize *count);
const char *desktop_webmail_template_for(const char *id);

// Parsed mailto: URI (RFC 6068). Owned strings, freed with
// desktop_mailto_clear(); missing fields are empty strings, never NULL.
typedef struct {
    char *to;
    char *cc;
    char *bcc;
    char *subject;
    char *body;
} DesktopMailto;

// Validate an http/https webmail compose template: must contain {to}, only
// known placeholders, no whitespace/control characters and a host.
gboolean desktop_webmail_template_valid(const char *template, GError **error);

// Parse and validate a mailto: URI: scheme, percent-encoding, e-mail address
// shape, no control characters in addresses/subject (prevents header
// injection). Rejects malformed input with a descriptive error.
gboolean desktop_mailto_parse(const char *uri, DesktopMailto *out, GError **error);
void desktop_mailto_clear(DesktopMailto *m);

// Translate a mailto: URI into the compose URL for `template` (template is
// validated; values are percent-encoded for the query string).
char *desktop_mailto_compose_url(const char *template, const char *uri, GError **error);
char *desktop_mailto_compose_url_parsed(const char *template, const DesktopMailto *mailto,
                                        GError **error);

// Fallback: argv for `xdg-email <mailto-uri>` (validated URI only) and a
// detached spawn helper. The child inherits stdout/stderr; errors are
// reported through `error`.
char **desktop_mailto_xdg_email_argv(const char *uri);
gboolean desktop_mailto_launch_external(const char *uri, GError **error);

// Register/unregister x-scheme-handler/mailto for our desktop entry.
// `desktop_register_mailto` runs `xdg-mime default`; the entry must already
// include the MIME type. `desktop_unregister_mailto` removes our entry from
// the user's mimeapps.list Default Applications / Added Associations so the
// previous desktop handler applies again.
gboolean desktop_register_mailto(GError **error);
gboolean desktop_unregister_mailto(GError **error);
char *desktop_current_mailto_handler(void);

#endif
