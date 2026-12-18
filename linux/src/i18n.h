// Tiny gettext-like string wrapper for the Linux port. The UI is written in
// English in the source; i18n_tr() looks the msgid up in the built-in German
// catalogue and returns it unchanged when the active language has no entry
// (or is English). main.c includes i18n_gtk.h, which sends widget labels,
// button texts, window titles, placeholders and tooltips through i18n_tr();
// menu.c translates its table labels when it builds the GMenu.
#ifndef SEARCH_I18N_H
#define SEARCH_I18N_H

#include <glib.h>

// Language code currently active: "en" or "de". Never NULL.
const char *i18n_language(void);

// Sets the language from a code ("de", "de_DE", "en-US", ...). Unknown codes
// fall back to "en". NULL or "" also selects "en".
void i18n_set_language(const char *code);

// Picks the language at startup. SEARCH_LANG ("de", "de_DE", "en", ...) wins
// when set; an unsupported SEARCH_LANG means English. Without SEARCH_LANG the
// desktop locale decides in the usual order (LC_ALL, LC_MESSAGES, LANGUAGE,
// LANG): "de*" selects German, everything else ("en*", C, POSIX, other
// languages) English. Returns the active code.
const char *i18n_init_from_environment(void);

gboolean i18n_language_supported(const char *code);

// Translates msgid in the active language; returns msgid unchanged when no
// entry exists. Never returns NULL.
const char *i18n_tr(const char *msgid);

// Like i18n_tr(), but keeps NULL as NULL — for GTK setters where NULL removes
// a label or tooltip instead of showing empty text.
const char *i18n_tr_opt(const char *msgid);

// Whether msgid has a German entry in the built-in catalogue (for tests and
// diagnostics; an identity entry such as "Tabs" counts as covered).
gboolean i18n_has_entry(const char *msgid);

// printf-style formatting whose format string is translated first, so a
// message like "No settings match “%s”." can carry placeholders. A format
// string without a catalogue entry formats unchanged. Returns newly allocated
// memory (g_free), NULL for a NULL format.
char *i18n_printf(const char *format, ...) G_GNUC_PRINTF(1, 2);

// Number of entries in the built-in catalogue (for tests/diagnostics).
guint i18n_catalogue_size(void);

#endif
