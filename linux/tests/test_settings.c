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
    EXPECT(s->bookmarks_bar == TRUE, "bookmarks bar shown by default");
    EXPECT(s->bookmarks_bar_icons == FALSE, "bookmarks bar titles by default");
    EXPECT(s->suggest == FALSE, "engine suggestions off by default");
    EXPECT(s->web_inspector == TRUE, "web inspector on by default");
    EXPECT(s->developer_local == TRUE, "developer mode on local sites by default");
    EXPECT(s->theme == THEME_SYSTEM, "system theme by default");
    EXPECT(s->warn_download_duplicates == TRUE, "duplicate download warning on by default");
    EXPECT(s->ask_where_to_save == FALSE, "ask where to save off by default");
    EXPECT(s->remember_download_folder == FALSE, "remember last folder off by default");
    EXPECT(s->always_show_downloads == FALSE, "always show downloads button off by default");
    EXPECT(s->last_download_dir != NULL && s->last_download_dir[0] == '\0', "no last folder by default");
    EXPECT(s->block_popups == TRUE, "popup blocker on by default");
    EXPECT(s->custom_filters == TRUE, "custom filters on by default");
    EXPECT(s->translate_enabled == TRUE, "translation enabled by default");
    EXPECT(strcmp(s->translate_target, "en") == 0, "default translate target en");
    EXPECT(strstr(s->translate_endpoint, "translate.googleapis.com") != NULL, "default translate endpoint");
    EXPECT(s->reader_font_size == 19, "default reader font 19");
    EXPECT(s->reader_line_width == 680, "default reader width 680");
    EXPECT(s->reader_theme == READER_THEME_AUTO, "default reader theme auto");

    s->engine = ENGINE_DUCKDUCKGO;
    s->block_ads = FALSE;
    s->restore_session = FALSE;
    s->sidebar = FALSE;
    s->bookmarks_bar = FALSE;
    s->bookmarks_bar_icons = TRUE;
    s->block_popups = FALSE;
    s->custom_filters = FALSE;
    s->suggest = TRUE;
    s->web_inspector = FALSE;
    s->developer_local = FALSE;
    s->theme = THEME_DARK;
    s->warn_download_duplicates = FALSE;
    s->ask_where_to_save = TRUE;
    s->remember_download_folder = TRUE;
    s->always_show_downloads = TRUE;
    g_free(s->last_download_dir);
    s->last_download_dir = g_strdup("/home/someone/Downloads/saved");
    s->translate_enabled = FALSE;
    g_free(s->translate_target);
    s->translate_target = g_strdup("de");
    g_free(s->translate_endpoint);
    s->translate_endpoint = g_strdup("http://127.0.0.1:9000/t?tl={lang}&q={q}");
    s->reader_font_size = 24;
    s->reader_line_width = 860;
    s->reader_theme = READER_THEME_SEPIA;
    settings_save(s);
    settings_free(s);

    Settings *again = settings_open(path);
    EXPECT(again->engine == ENGINE_DUCKDUCKGO, "engine saved");
    EXPECT(again->block_ads == FALSE, "block ads saved");
    EXPECT(again->restore_session == FALSE, "restore saved");
    EXPECT(again->sidebar == FALSE, "sidebar saved");
    EXPECT(again->bookmarks_bar == FALSE, "bookmarks bar saved");
    EXPECT(again->bookmarks_bar_icons == TRUE, "bookmarks bar style saved");
    EXPECT(again->block_popups == FALSE, "popup blocker saved");
    EXPECT(again->custom_filters == FALSE, "custom filters saved");
    EXPECT(again->suggest == TRUE, "suggestions saved");
    EXPECT(again->web_inspector == FALSE, "web inspector saved");
    EXPECT(again->developer_local == FALSE, "developer mode local saved");
    EXPECT(again->theme == THEME_DARK, "theme saved");
    EXPECT(again->warn_download_duplicates == FALSE, "duplicate warning saved");
    EXPECT(again->ask_where_to_save == TRUE, "ask where saved");
    EXPECT(again->remember_download_folder == TRUE, "remember folder saved");
    EXPECT(again->always_show_downloads == TRUE, "always show downloads saved");
    EXPECT(g_strcmp0(again->last_download_dir, "/home/someone/Downloads/saved") == 0, "last folder saved");
    EXPECT(again->translate_enabled == FALSE, "translate toggle saved");
    EXPECT(strcmp(again->translate_target, "de") == 0, "translate target saved");
    EXPECT(strcmp(again->translate_endpoint, "http://127.0.0.1:9000/t?tl={lang}&q={q}") == 0,
           "translate endpoint saved");
    EXPECT(again->reader_font_size == 24, "reader font saved");
    EXPECT(again->reader_line_width == 860, "reader width saved");
    EXPECT(again->reader_theme == READER_THEME_SEPIA, "reader theme saved");
    settings_free(again);

    // A partial settings file keeps the defaults for the missing keys and
    // reads the one that is there.
    g_file_set_contents(path, "[general]\nengine=brave\nsuggestions=true\n", -1, NULL);
    Settings *partial = settings_open(path);
    EXPECT(partial->engine == ENGINE_BRAVE, "partial file reads engine");
    EXPECT(partial->suggest == TRUE, "partial file reads suggestions");
    EXPECT(partial->block_ads == TRUE, "partial file keeps block ads default");
    EXPECT(partial->reader_font_size == 19, "partial file keeps reader defaults");
    settings_free(partial);

    // Reader options outside their ranges are clamped, and names round-trip.
    GKeyFile *rk = g_key_file_new();
    g_key_file_set_integer(rk, "general", "reader-font-size", 99);
    g_key_file_set_integer(rk, "general", "reader-line-width", 10);
    g_key_file_set_string(rk, "general", "reader-theme", "dark");
    g_key_file_save_to_file(rk, path, NULL);
    g_key_file_free(rk);
    Settings *clamped = settings_open(path);
    EXPECT(clamped->reader_font_size == 28, "reader font clamped high");
    EXPECT(clamped->reader_line_width == 480, "reader width clamped low");
    EXPECT(clamped->reader_theme == READER_THEME_DARK, "reader theme read");
    EXPECT(strcmp(settings_reader_theme_name(READER_THEME_SEPIA), "sepia") == 0, "reader theme name");
    EXPECT(settings_reader_theme_from_name("bogus") == READER_THEME_AUTO, "unknown reader theme auto");
    settings_free(clamped);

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
