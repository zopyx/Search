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
    EXPECT(s->suggest == FALSE, "engine suggestions off by default");
    EXPECT(s->theme == THEME_SYSTEM, "system theme by default");

    s->engine = ENGINE_DUCKDUCKGO;
    s->block_ads = FALSE;
    s->restore_session = FALSE;
    s->sidebar = FALSE;
    s->suggest = TRUE;
    s->theme = THEME_DARK;
    settings_save(s);
    settings_free(s);

    Settings *again = settings_open(path);
    EXPECT(again->engine == ENGINE_DUCKDUCKGO, "engine saved");
    EXPECT(again->block_ads == FALSE, "block ads saved");
    EXPECT(again->restore_session == FALSE, "restore saved");
    EXPECT(again->sidebar == FALSE, "sidebar saved");
    EXPECT(again->suggest == TRUE, "suggestions saved");
    EXPECT(again->theme == THEME_DARK, "theme saved");
    settings_free(again);

    // A partial settings file keeps the defaults for the missing keys and
    // reads the one that is there.
    g_file_set_contents(path, "[general]\nengine=brave\nsuggestions=true\n", -1, NULL);
    Settings *partial = settings_open(path);
    EXPECT(partial->engine == ENGINE_BRAVE, "partial file reads engine");
    EXPECT(partial->suggest == TRUE, "partial file reads suggestions");
    EXPECT(partial->block_ads == TRUE, "partial file keeps block ads default");
    settings_free(partial);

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
