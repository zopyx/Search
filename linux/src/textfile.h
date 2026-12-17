// Local text file decoding: BOMs, UTF-8 validation, UTF-16/UTF-32 through
// GLib's converters and a Windows-1252 fallback. Plain GLib, headless tested.
#ifndef SEARCH_TEXTFILE_H
#define SEARCH_TEXTFILE_H

#include <glib.h>

// Decode bytes to UTF-8. Returns a newly allocated string (never NULL on
// success); on failure returns NULL and sets error. encoding_out receives a
// short label such as "UTF-8", "UTF-16 LE" or "Windows-1252".
char *textfile_decode(const guint8 *data, gsize len, char **encoding_out, GError **error);

// Conservative binary sniff: NUL bytes or many other control bytes.
gboolean textfile_looks_binary(const guint8 *data, gsize len);

// File extensions shown in the text viewer (Markdown handled separately;
// HTML/XML stay with WebKit).
gboolean textfile_extension_supported(const char *path);

#endif
