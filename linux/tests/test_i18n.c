#include "i18n.h"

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

    // Language support and unknown codes.
    EXPECT(i18n_language_supported("de"), "de supported");
    EXPECT(i18n_language_supported("en_US"), "en supported");
    EXPECT(!i18n_language_supported("fr"), "fr not yet supported");
    i18n_set_language("fr");
    EXPECT(strcmp(i18n_language(), "en") == 0, "unsupported falls back to en");
    i18n_set_language("");

    // Environment selection: SEARCH_LANG selects a language; LANG alone does
    // not switch the still-mostly-English UI behind the user's back.
    g_setenv("LANG", "de_DE.UTF-8", TRUE);
    g_unsetenv("SEARCH_LANG");
    g_unsetenv("LANGUAGE");
    g_unsetenv("LC_ALL");
    g_unsetenv("LC_MESSAGES");
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "LANG alone stays en");
    g_setenv("SEARCH_LANG", "de", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "de") == 0, "SEARCH_LANG de detected");
    g_setenv("SEARCH_LANG", "en", TRUE);
    EXPECT(strcmp(i18n_init_from_environment(), "en") == 0, "SEARCH_LANG overrides");
    g_unsetenv("SEARCH_LANG");
    g_unsetenv("LANG");
    i18n_set_language(NULL);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("i18n: all passed\n");
    return 0;
}
