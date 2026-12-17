// Spaces export/import in Search's own JSON format ("search-spaces", version
// 1), shaped like the macOS app's file so colours, icons and gradients carry
// over. Pins are written once at profile level ("everySpace") because Linux
// keeps one pin row shared by every space. Import reads the first profile into
// the current profile's window.
#ifndef SEARCH_SPACES_EXPORT_H
#define SEARCH_SPACES_EXPORT_H

#include "session.h"

#include <glib.h>

#define SPACES_EXPORT_FORMAT "search-spaces"
#define SPACES_EXPORT_VERSION 1

// Pretty-printed JSON for one profile's spaces and pins. Free with g_free().
char *spaces_export_json(const Session *session, const char *profile_name, const char *exported_iso);

gboolean spaces_export_write_file(const Session *session, const char *profile_name, const char *path,
                                  GError **error);

// Parses a spaces JSON file. Returns a new Session with spaces, tabs, groups,
// styles and pins; *profile_name_out (optional) receives the profile's name.
// Free the result with session_free().
Session *spaces_import_json(const char *text, char **profile_name_out, GError **error);
Session *spaces_import_file(const char *path, char **profile_name_out, GError **error);

#endif
