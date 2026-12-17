// Tiny gettext-like string wrapper for the Linux port. The UI is still
// written in English in the source, but new and selected strings can go
// through i18n_tr() so a German catalogue (or a future .mo/.po loader) can
// translate them without touching call sites.
#ifndef SEARCH_I18N_H
#define SEARCH_I18N_H

#include <glib.h>

// Language code currently active: "en" or "de". Never NULL.
const char *i18n_language(void);

// Sets the language from a code ("de", "de_DE", "en-US", ...). Unknown codes
// fall back to "en". NULL or "" also selects "en".
void i18n_set_language(const char *code);

// Picks the language from SEARCH_LANG ("de", "de_DE", "en", ...). Unknown or
// missing values keep the default "en". Returns the active code.
const char *i18n_init_from_environment(void);

gboolean i18n_language_supported(const char *code);

// Translates msgid in the active language; returns msgid unchanged when no
// entry exists. Never returns NULL.
const char *i18n_tr(const char *msgid);

// Number of entries in the built-in catalogue (for tests/diagnostics).
guint i18n_catalogue_size(void);

#endif
