// Developer Mode, site by site: local sites turn it on by themselves unless
// Settings › Developer says otherwise, and any site can be switched on or off
// by hand from View › Developer Mode. The choices are kept in
// ~/.config/search-linux/devmode.ini. Plain GLib, no GTK, so host rules and
// the store are unit tested headless.
#ifndef SEARCH_DEVMODE_H
#define SEARCH_DEVMODE_H

#include <glib.h>

typedef struct DevMode DevMode;

// Lowercased host of an http(s) URL, without IPv6 brackets or a trailing dot;
// NULL for any other scheme or a URL without a host.
char *devmode_host_of(const char *uri);

// Whether a host only ever means this machine, or a developer's own site:
// localhost and its subdomains, 127.0.0.0/8, ::1, 0.0.0.0, .localhost, .test.
gboolean devmode_is_local_host(const char *host);
gboolean devmode_is_local_uri(const char *uri);

DevMode *devmode_open(const char *path);
void devmode_free(DevMode *devmode);
void devmode_save(DevMode *devmode);

// Whether the site at uri is in Developer Mode. `local` is Settings ›
// Developer's switch for local sites turning it on by themselves.
gboolean devmode_is_on(const DevMode *devmode, const char *uri, gboolean local);

// Sets/toggles the choice for the site at uri and remembers it when it is
// not what the site would do by itself.
void devmode_set(DevMode *devmode, const char *uri, gboolean on, gboolean local);
gboolean devmode_toggle(DevMode *devmode, const char *uri, gboolean local);

#endif
