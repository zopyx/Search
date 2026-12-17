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
    settings_free(again);

    // A partial settings file keeps the defaults for the missing keys and
    // reads the one that is there.
    g_file_set_contents(path, "[general]\nengine=brave\nsuggestions=true\n", -1, NULL);
    Settings *partial = settings_open(path);
    EXPECT(partial->engine == ENGINE_BRAVE, "partial file reads engine");
    EXPECT(partial->suggest == TRUE, "partial file reads suggestions");
    EXPECT(partial->block_ads == TRUE, "partial file keeps block ads default");
    settings_free(partial);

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

    // Reset to defaults keeps the path and restores every field.
    Settings *reset = settings_open(path);
    reset->engine = ENGINE_KAGI;
    reset->theme = THEME_DARK;
    reset->block_ads = FALSE;
    reset->sidebar = FALSE;
    reset->restore_session = FALSE;
    reset->suggest = TRUE;
    reset->ask_where_to_save = TRUE;
    reset->web_inspector = FALSE;
    g_free(reset->proxy);
    reset->proxy = g_strdup("http://host:3128");
    g_free(reset->translate_target);
    reset->translate_target = g_strdup("de");
    settings_reset_defaults(reset);
    EXPECT(g_strcmp0(reset->path, path) == 0, "reset keeps the path");
    EXPECT(reset->engine == ENGINE_GOOGLE, "reset restores engine");
    EXPECT(reset->theme == THEME_SYSTEM, "reset restores theme");
    EXPECT(reset->block_ads == TRUE, "reset restores block ads");
    EXPECT(reset->sidebar == TRUE, "reset restores sidebar");
    EXPECT(reset->restore_session == TRUE, "reset restores session option");
    EXPECT(reset->suggest == FALSE, "reset restores suggestions");
    EXPECT(reset->ask_where_to_save == FALSE, "reset restores download dialog");
    EXPECT(reset->web_inspector == TRUE, "reset restores web inspector");
    EXPECT(g_strcmp0(reset->proxy, "") == 0, "reset clears proxy");
    EXPECT(g_strcmp0(reset->translate_target, "en") == 0, "reset restores translate target");
    settings_free(reset);

    // Settings transfer: export is a key file with [transfer] and [general];
    // importing it into another store restores every value.
    Settings *source = settings_open(path);
    source->engine = ENGINE_BRAVE;
    source->theme = THEME_LIGHT;
    source->block_ads = FALSE;
    source->restore_session = FALSE;
    source->sidebar = FALSE;
    source->bookmarks_bar = FALSE;
    source->bookmarks_bar_icons = TRUE;
    source->block_popups = FALSE;
    source->custom_filters = FALSE;
    source->suggest = TRUE;
    source->web_inspector = FALSE;
    source->developer_local = FALSE;
    source->warn_download_duplicates = FALSE;
    source->ask_where_to_save = TRUE;
    source->remember_download_folder = TRUE;
    source->always_show_downloads = TRUE;
    source->translate_enabled = FALSE;
    g_free(source->proxy);
    source->proxy = g_strdup("http://127.0.0.1:8080");
    g_free(source->last_download_dir);
    source->last_download_dir = g_strdup("/tmp/downloads");
    g_free(source->translate_target);
    source->translate_target = g_strdup("fr");
    g_free(source->translate_endpoint);
    source->translate_endpoint = g_strdup("http://127.0.0.1:9001/t?tl={lang}&q={q}");
    gsize exported_len = 0;
    char *exported = settings_export_data(source, &exported_len);
    EXPECT(exported != NULL && exported_len > 0, "export produces data");
    EXPECT(exported != NULL && strstr(exported, "[transfer]") != NULL, "export has transfer group");
    EXPECT(exported != NULL && strstr(exported, "version=1") != NULL, "export has version");
    EXPECT(exported != NULL && strstr(exported, "engine=brave") != NULL, "export has engine");
    EXPECT(exported != NULL && strstr(exported, "translate-target=fr") != NULL, "export has translate target");

    Settings *dest = settings_open(path);
    GError *import_error = NULL;
    EXPECT(settings_import_data(dest, exported, exported_len, &import_error), "import succeeds");
    EXPECT(import_error == NULL, "import leaves no error");
    EXPECT(dest->engine == ENGINE_BRAVE, "import engine");
    EXPECT(dest->theme == THEME_LIGHT, "import theme");
    EXPECT(dest->block_ads == FALSE, "import block ads");
    EXPECT(dest->restore_session == FALSE, "import restore session");
    EXPECT(dest->sidebar == FALSE, "import sidebar");
    EXPECT(dest->bookmarks_bar == FALSE, "import bookmarks bar");
    EXPECT(dest->bookmarks_bar_icons == TRUE, "import bookmarks style");
    EXPECT(dest->block_popups == FALSE, "import popup blocker");
    EXPECT(dest->custom_filters == FALSE, "import custom filters");
    EXPECT(dest->suggest == TRUE, "import suggestions");
    EXPECT(dest->web_inspector == FALSE, "import web inspector");
    EXPECT(dest->developer_local == FALSE, "import developer local");
    EXPECT(dest->warn_download_duplicates == FALSE, "import warn duplicates");
    EXPECT(dest->ask_where_to_save == TRUE, "import ask where");
    EXPECT(dest->remember_download_folder == TRUE, "import remember folder");
    EXPECT(dest->always_show_downloads == TRUE, "import always show downloads");
    EXPECT(dest->translate_enabled == FALSE, "import translate enabled");
    EXPECT(g_strcmp0(dest->proxy, "http://127.0.0.1:8080") == 0, "import proxy");
    EXPECT(g_strcmp0(dest->last_download_dir, "/tmp/downloads") == 0, "import last download dir");
    EXPECT(g_strcmp0(dest->translate_target, "fr") == 0, "import translate target");
    EXPECT(g_strcmp0(dest->translate_endpoint, "http://127.0.0.1:9001/t?tl={lang}&q={q}") == 0,
           "import translate endpoint");
    g_free(exported);
    settings_free(source);

    // A partial file resets missing keys to defaults instead of keeping old values.
    dest->engine = ENGINE_KAGI;
    dest->block_ads = FALSE;
    const char *partial_data = "[general]\nengine=qwant\n";
    GError *partial_error = NULL;
    EXPECT(settings_import_data(dest, partial_data, strlen(partial_data), &partial_error),
           "partial import succeeds");
    EXPECT(partial_error == NULL, "partial import leaves no error");
    EXPECT(dest->engine == ENGINE_QWANT, "partial import reads engine");
    EXPECT(dest->block_ads == TRUE, "partial import resets missing keys to defaults");
    settings_free(dest);

    // Bad input is refused and reports why.
    Settings *bad_dest = settings_open(path);
    GError *bad_error = NULL;
    const char *garbage = "this is not a key file";
    EXPECT(!settings_import_data(bad_dest, garbage, strlen(garbage), &bad_error),
           "garbage import fails");
    EXPECT(bad_error != NULL, "garbage import sets an error");
    g_clear_error(&bad_error);
    const char *no_general = "[transfer]\nversion=1\n";
    EXPECT(!settings_import_data(bad_dest, no_general, strlen(no_general), &bad_error),
           "missing general group fails");
    EXPECT(bad_error != NULL, "missing general sets an error");
    g_clear_error(&bad_error);
    const char *future = "[transfer]\nversion=2\n[general]\nengine=bing\n";
    EXPECT(!settings_import_data(bad_dest, future, strlen(future), &bad_error),
           "newer transfer version fails");
    EXPECT(bad_error != NULL, "newer version sets an error");
    g_clear_error(&bad_error);
    settings_free(bad_dest);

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
