// Settings transfer: settings.ini and shortcuts.ini as one key file.
// The file has [transfer] (format/version), [general] (the settings),
// [shortcuts] and [shortcut-options] (the shortcuts.ini groups). Plain GLib,
// no GTK, so export/import round trips are unit tested headless.
#ifndef SEARCH_SETTINGS_TRANSFER_H
#define SEARCH_SETTINGS_TRANSFER_H

#include <glib.h>

#include "settings.h"
#include "shortcuts.h"

// Builds the transfer file data. Free with g_free().
char *settings_transfer_build(const Settings *settings, const Shortcuts *shortcuts,
                              gsize *length);
// Applies the transfer data to settings and shortcuts. A settings-only file
// (no [shortcuts]/[shortcut-options] groups) leaves shortcuts untouched.
// Callers save the stores afterwards.
gboolean settings_transfer_import(Settings *settings, Shortcuts *shortcuts, const char *data,
                                  gsize length, GError **error);

#endif
