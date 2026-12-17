#include "settings.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void) {
    char *dir = g_dir_make_tmp("search-settings-XXXXXX", NULL);
    char *path = g_build_filename(dir, "settings.ini", NULL);

    // Defaults: Google, blocking on, session restored, the desktop's theme.
    Settings *s = settings_open(path);
    EXPECT(s->engine == ENGINE_GOOGLE, "default engine");
    EXPECT(s->block_ads == TRUE, "block ads on by default");
    EXPECT(s->restore_session == TRUE, "restore session on by default");
    EXPECT(s->sidebar == TRUE, "sidebar shown by default");
    EXPECT(s->theme == THEME_SYSTEM, "system theme by default");
    EXPECT(s->translate_enabled == TRUE, "translation enabled by default");
    EXPECT(strcmp(s->translate_target, "en") == 0, "default translate target en");
    EXPECT(strstr(s->translate_endpoint, "translate.googleapis.com") != NULL, "default translate endpoint");

    s->engine = ENGINE_DUCKDUCKGO;
    s->block_ads = FALSE;
    s->restore_session = FALSE;
    s->sidebar = FALSE;
    s->theme = THEME_DARK;
    s->translate_enabled = FALSE;
    g_free(s->translate_target);
    s->translate_target = g_strdup("de");
    g_free(s->translate_endpoint);
    s->translate_endpoint = g_strdup("http://127.0.0.1:9000/t?tl={lang}&q={q}");
    settings_save(s);
    settings_free(s);

    Settings *again = settings_open(path);
    EXPECT(again->engine == ENGINE_DUCKDUCKGO, "engine saved");
    EXPECT(again->block_ads == FALSE, "block ads saved");
    EXPECT(again->restore_session == FALSE, "restore saved");
    EXPECT(again->sidebar == FALSE, "sidebar saved");
    EXPECT(again->theme == THEME_DARK, "theme saved");
    EXPECT(again->translate_enabled == FALSE, "translate toggle saved");
    EXPECT(strcmp(again->translate_target, "de") == 0, "translate target saved");
    EXPECT(strcmp(again->translate_endpoint, "http://127.0.0.1:9000/t?tl={lang}&q={q}") == 0,
           "translate endpoint saved");
    settings_free(again);

    // An unknown saved language falls back to the default instead of breaking.
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf, "general", "translate-target", "klingon");
    g_key_file_save_to_file(kf, path, NULL);
    g_key_file_free(kf);
    Settings *bad = settings_open(path);
    EXPECT(strcmp(bad->translate_target, "en") == 0, "unknown translate target ignored");
    settings_free(bad);

    // The engines are the ones Engine.swift has, with the same templates.
    EXPECT(strcmp(settings_engine_template(ENGINE_GOOGLE), "https://www.google.com/search?q=%s") == 0,
           "google template");
    EXPECT(strcmp(settings_engine_template(ENGINE_QWANT), "https://www.qwant.com/?q=%s") == 0, "qwant template");
    EXPECT(settings_engine_from_name("bing") == ENGINE_BING, "engine by name");
    EXPECT(settings_engine_from_name("nonsense") == ENGINE_GOOGLE, "unknown engine falls back");
    EXPECT(settings_theme_from_name("light") == THEME_LIGHT, "theme by name");

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("settings: all passed\n");
    return 0;
}
