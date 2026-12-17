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

// Quote a path for the desktop entry Exec= key (literal '%' becomes '%%').
char *desktop_quote_exec(const char *path);

// The complete [Desktop Entry] file for launching `exec_path` with %U.
char *desktop_entry_content(const char *exec_path);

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

// Install into the user's applications folder and refresh the desktop
// database when update-desktop-database is available.
gboolean desktop_install_entry(const char *launcher, char **installed_path, GError **error);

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

#endif
