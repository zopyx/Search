#include "i18n.h"

#include <string.h>

typedef struct {
    const char *msgid;
    const char *german;
} I18nEntry;

static const I18nEntry catalogue[] = {
    {"Settings", "Einstellungen"},
    {"Close", "Schlie\u00dfen"},
    {"Search settings", "Einstellungen durchsuchen"},
    {"Changes are saved as soon as you change them.",
     "\u00c4nderungen werden sofort gespeichert."},
    {"Accessibility", "Barrierefreiheit"},
    {"High contrast text, larger tabs, reduced motion, focus rings and tidy tab titles.",
     "Hochkontrast-Text, gr\u00f6\u00dfere Tabs, reduzierte Bewegung, Fokusringe und bereinigte Tab-Titel."},
    {"Accessibility settings",
     "Hochkontrast, gr\u00f6\u00dfere Tabs, reduzierte Bewegung und Fokusringe."},
    {"High-contrast text", "Hochkontrast-Text"},
    {"Use stronger text colours across the window, settings and tab list.",
     "St\u00e4rkere Textfarben f\u00fcr Fenster, Einstellungen und Tab-Leiste."},
    {"Larger, roomier tabs", "Gr\u00f6\u00dfere, luftigere Tabs"},
    {"Taller, more padded tab rows and top tabs with a little more space around each title.",
     "H\u00f6here, breitere Tab-Zeilen und obere Tabs mit mehr Abstand um jeden Titel."},
    {"Reduced motion", "Bewegung reduzieren"},
    {"Turn off sidebar, panel and popover animations.",
     "Animationen von Seitenleiste, Panel und Popovers ausschalten."},
    {"Visible focus rings", "Sichtbare Fokusringe"},
    {"Draw a strong focus outline around the control that has keyboard focus.",
     "Deutlichen Fokusrahmen um das per Tastatur fokussierte Element zeichnen."},
    {"Tidy tab titles", "Tab-Titel bereinigen"},
    {"Trim whitespace, unread counters and noisy site suffixes such as \" - YouTube\" from tab titles, and shorten very long titles.",
     "Leerzeichen, Ungelesen-Z\u00e4hler und st\u00f6rende Seitenanh\u00e4nge wie \" - YouTube\" aus Tab-Titeln entfernen und sehr lange Titel k\u00fcrzen."},
    {"General", "Allgemein"},
    {"Appearance", "Darstellung"},
    {"Sidebar & Tabs", "Seitenleiste & Tabs"},
    {"Omnibox", "Adressleiste"},
    {"Profiles", "Profile"},
    {"Tabs", "Tabs"},
    {"Downloads", "Downloads"},
    {"Privacy", "Datenschutz"},
    {"Passwords", "Passw\u00f6rter"},
    {"Ad Blocking", "Werbeblocker"},
    {"Site permissions", "Seitenberechtigungen"},
    {"Bookmarks", "Lesezeichen"},
    {"Keyboard & Mouse", "Tastatur & Maus"},
    {"Autofill", "Formularausf\u00fcllung"},
    {"Developer", "Entwickler"},
    {"Advanced", "Erweitert"},
    {"Search", "Suchen"},
};

static const char *active_language = "en";

gboolean i18n_language_supported(const char *code) {
    if (code == NULL) return FALSE;
    return g_ascii_strncasecmp(code, "de", 2) == 0 ||
           g_ascii_strncasecmp(code, "en", 2) == 0;
}

void i18n_set_language(const char *code) {
    if (code == NULL || code[0] == '\0') {
        active_language = "en";
        return;
    }
    if (g_ascii_strncasecmp(code, "de", 2) == 0) {
        active_language = "de";
        return;
    }
    active_language = "en";
}

const char *i18n_init_from_environment(void) {
    // Only SEARCH_LANG selects a translation on its own. The UI is still
    // mostly English, so falling back to the desktop locale would mix two
    // languages in one window (and make the existing tests locale-dependent).
    const char *value = g_getenv("SEARCH_LANG");
    if (value != NULL && value[0] != '\0') {
        char *code = g_strndup(value, 2);
        if (i18n_language_supported(code)) i18n_set_language(code);
        g_free(code);
    }
    return active_language;
}

const char *i18n_language(void) {
    return active_language;
}

const char *i18n_tr(const char *msgid) {
    if (msgid == NULL || msgid[0] == '\0') return msgid ? msgid : "";
    if (strcmp(active_language, "de") != 0) return msgid;
    for (gsize i = 0; i < G_N_ELEMENTS(catalogue); i++) {
        if (strcmp(catalogue[i].msgid, msgid) == 0) return catalogue[i].german;
    }
    return msgid;
}

guint i18n_catalogue_size(void) {
    return (guint)G_N_ELEMENTS(catalogue);
}
