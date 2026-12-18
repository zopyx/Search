#include "i18n.h"
#include "menu.h"
#include "settings_index.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

// Walk a GMenuModel and collect every visible label (submenu titles and
// items, sections included).
static void collect_labels(GMenuModel *model, GPtrArray *out) {
    int n = g_menu_model_get_n_items(model);
    for (int i = 0; i < n; i++) {
        char *label = NULL;
        if (g_menu_model_get_item_attribute(model, i, G_MENU_ATTRIBUTE_LABEL, "s", &label) && label != NULL) {
            g_ptr_array_add(out, label);
        } else {
            g_free(label);
        }
        GMenuModel *sub = g_menu_model_get_item_link(model, i, G_MENU_LINK_SUBMENU);
        if (sub != NULL) {
            collect_labels(sub, out);
            g_object_unref(sub);
        }
        GMenuModel *section = g_menu_model_get_item_link(model, i, G_MENU_LINK_SECTION);
        if (section != NULL) {
            collect_labels(section, out);
            g_object_unref(section);
        }
    }
}

int main(void) {
    // Default is English: the identity translation.
    i18n_set_language(NULL);
    EXPECT(strcmp(i18n_language(), "en") == 0, "default language en");
    EXPECT(strcmp(i18n_tr("Settings"), "Settings") == 0, "English identity");
    EXPECT(strcmp(i18n_tr(NULL), "") == 0, "NULL translation safe");
    EXPECT(g_utf8_validate(i18n_tr("Accessibility"), -1, NULL), "translation utf8");

    // German catalogue and fallbacks.
    i18n_set_language("de-DE");
    EXPECT(strcmp(i18n_language(), "de") == 0, "German selected");
    EXPECT(strcmp(i18n_tr("Settings"), "Einstellungen") == 0, "German Settings");
    EXPECT(strcmp(i18n_tr("Accessibility"), "Barrierefreiheit") == 0,
           "German Accessibility");
    EXPECT(strcmp(i18n_tr("Tidy tab titles"), "Tab-Titel bereinigen") == 0,
           "German Tidy tab titles");
    EXPECT(strcmp(i18n_tr("not in catalogue"), "not in catalogue") == 0,
           "unknown string falls back to msgid");
    EXPECT(g_utf8_validate(i18n_tr("Close"), -1, NULL), "German translation utf8");
    EXPECT(i18n_catalogue_size() >= 20, "catalogue populated");
    EXPECT(i18n_tr_opt(NULL) == NULL, "optional translation keeps NULL");
    EXPECT(strcmp(i18n_tr_opt("Settings"), "Einstellungen") == 0, "optional translation translates");
    EXPECT(i18n_has_entry("Settings"), "has_entry finds a catalogue string");
    EXPECT(!i18n_has_entry("not in catalogue"), "has_entry rejects an unknown string");
    EXPECT(!i18n_has_entry(NULL), "has_entry handles NULL");

    // Regression test for issue #4: the whole menu structure is German. The
    // catalogue covers every label in the menu table, in the other languages
    // the same labels stay unchanged.
    i18n_set_language("en");
    GMenuModel *english = menu_build_model();
    GPtrArray *english_labels = g_ptr_array_new_with_free_func(g_free);
    collect_labels(english, english_labels);
    g_object_unref(english);
    EXPECT(strcmp(menu_section_title(MENU_FILE), "File") == 0, "English File menu");
    EXPECT(english_labels->len > 50, "English menu has all labels");
    g_ptr_array_free(english_labels, TRUE);

    i18n_set_language("de");
    EXPECT(strcmp(menu_section_title(MENU_FILE), "Datei") == 0, "German File menu");
    EXPECT(strcmp(menu_section_title(MENU_EDIT), "Bearbeiten") == 0, "German Edit menu");
    EXPECT(strcmp(menu_section_title(MENU_VIEW), "Ansicht") == 0, "German View menu");
    EXPECT(strcmp(menu_section_title(MENU_TABS), "Tabs") == 0, "German Tabs menu");
    EXPECT(strcmp(menu_section_title(MENU_BOOKMARKS), "Lesezeichen") == 0, "German Bookmarks menu");
    EXPECT(strcmp(menu_section_title(MENU_HISTORY), "Verlauf") == 0, "German History menu");
    EXPECT(strcmp(menu_section_title(MENU_WINDOW), "Fenster") == 0, "German Window menu");
    EXPECT(strcmp(menu_section_title(MENU_HELP), "Hilfe") == 0, "German Help menu");
    EXPECT(strcmp(i18n_tr("New Tab"), "Neuer Tab") == 0, "German New Tab");
    EXPECT(strcmp(i18n_tr("Quit"), "Beenden") == 0, "German Quit");
    EXPECT(strcmp(i18n_tr("About Search"), "Über Search") == 0, "German About");

    gsize menu_count = 0;
    const MenuItem *menu = menu_items(&menu_count);
    for (gsize i = 0; i < menu_count; i++) {
        if (menu[i].label == NULL) continue;
        char *what = g_strdup_printf("menu label in catalogue: %s", menu[i].label);
        EXPECT(i18n_has_entry(menu[i].label), what);
        g_free(what);
    }

    // The GMenu the window and the menu bar are built from carries the
    // German labels too, not only the table.
    GMenuModel *german = menu_build_model();
    GPtrArray *german_labels = g_ptr_array_new_with_free_func(g_free);
    collect_labels(german, german_labels);
    g_object_unref(german);
    gboolean has_datei = FALSE, has_new_tab = FALSE, has_beenden = FALSE, has_quitt = FALSE;
    for (guint i = 0; i < german_labels->len; i++) {
        const char *label = g_ptr_array_index(german_labels, i);
        if (strcmp(label, "Datei") == 0) has_datei = TRUE;
        if (strcmp(label, "Neuer Tab") == 0) has_new_tab = TRUE;
        if (strcmp(label, "Beenden") == 0) has_beenden = TRUE;
        if (strcmp(label, "Quit") == 0) has_quitt = TRUE;
    }
    EXPECT(has_datei, "GMenu has the German File title");
    EXPECT(has_new_tab, "GMenu has the German New Tab item");
    EXPECT(has_beenden, "GMenu has the German Quit item");
    EXPECT(!has_quitt, "GMenu has no English Quit left");
    g_ptr_array_free(german_labels, TRUE);

    GMenuModel *bar = menu_build_bar_model();
    GPtrArray *bar_labels = g_ptr_array_new_with_free_func(g_free);
    collect_labels(bar, bar_labels);
    g_object_unref(bar);
    gboolean bar_has_hilfe = FALSE, bar_has_help = FALSE;
    for (guint i = 0; i < bar_labels->len; i++) {
        const char *label = g_ptr_array_index(bar_labels, i);
        if (strcmp(label, "Hilfe") == 0) bar_has_hilfe = TRUE;
        if (strcmp(label, "Help") == 0) bar_has_help = TRUE;
    }
    EXPECT(bar_has_hilfe, "menu bar has the German Help title");
    EXPECT(!bar_has_help, "menu bar has no English Help left");
    g_ptr_array_free(bar_labels, TRUE);

    // The Settings pages come from settings_index.c and go through i18n_tr()
    // in main.c; their titles and descriptions are in the catalogue.
    gsize page_count = 0;
    const SettingsPageInfo *pages = settings_index_pages(&page_count);
    EXPECT(pages != NULL && page_count >= 10, "settings pages listed");
    for (gsize i = 0; i < page_count; i++) {
        char *what = g_strdup_printf("settings page title in catalogue: %s", pages[i].title);
        EXPECT(i18n_has_entry(pages[i].title), what);
        g_free(what);
        what = g_strdup_printf("settings page description in catalogue: %s", pages[i].description);
        EXPECT(i18n_has_entry(pages[i].description), what);
        g_free(what);
    }

    // Language support and unknown codes.
    EXPECT(i18n_language_supported("de"), "de supported");
    EXPECT(i18n_language_supported("en_US"), "en supported");
    EXPECT(!i18n_language_supported("fr"), "fr not yet supported");
    i18n_set_language("fr");
    EXPECT(strcmp(i18n_language(), "en") == 0, "unsupported falls back to en");
    i18n_set_language("");

    // Environment selection: SEARCH_LANG wins; without it the desktop locale
    // decides — a German desktop starts in German, every other locale keeps
    // English (fallback path: the app starts and yields the English strings).
    g_unsetenv("SEARCH_LANG");
    g_unsetenv("LANGUAGE");
    g_unsetenv("LC_ALL");
    g_unsetenv("LC_MESSAGES");
    g_setenv("LANG", "de_DE.UTF-8", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "German LANG selects German");
    g_setenv("LANG", "de-DE", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "German language tag selects German");
    g_setenv("LANG", "de", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "bare de selects German");
    g_setenv("LANG", "en_US.UTF-8", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "English LANG stays English");
    g_setenv("LANG", "fr_FR.UTF-8", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "unsupported locale falls back to English");
    EXPECT(strcmp(i18n_tr("File"), "File") == 0, "fallback keeps English menu text");
    g_setenv("LANG", "C", TRUE);
    g_setenv("LC_ALL", "de_DE.UTF-8", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "LC_ALL beats LANG");
    g_unsetenv("LC_ALL");
    g_setenv("LANG", "en_GB.UTF-8", TRUE);
    g_setenv("LC_MESSAGES", "de_DE.UTF-8", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "LC_MESSAGES beats LANG");
    g_unsetenv("LC_MESSAGES");
    g_setenv("LANGUAGE", "de_DE:en", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "LANGUAGE list picks its first language");
    g_setenv("LANGUAGE", "fr_FR:de_DE", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "unsupported LANGUAGE falls through to LANG");
    g_unsetenv("LANGUAGE");
    g_setenv("LANG", "de_DE.UTF-8", TRUE);
    g_setenv("SEARCH_LANG", "en", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "SEARCH_LANG overrides the locale");
    g_setenv("SEARCH_LANG", "fr", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "unsupported SEARCH_LANG means English");
    g_setenv("SEARCH_LANG", "de_DE", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "SEARCH_LANG de detected");
    g_unsetenv("SEARCH_LANG");
    g_unsetenv("LANG");
    g_setenv("LC_ALL", "C", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "C locale means English");
    g_unsetenv("LC_ALL");
    i18n_set_language(NULL);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("i18n: all passed\n");
    return 0;
}
