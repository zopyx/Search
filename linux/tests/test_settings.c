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
    EXPECT(s->layout == LAYOUT_SIDEBAR, "sidebar layout by default");
    EXPECT(s->sidebar_icons_only == FALSE, "sidebar expanded by default");
    EXPECT(s->sidebar_show_newtab == TRUE, "new tab button shown by default");
    EXPECT(s->sidebar_show_bookmarks == TRUE, "bookmarks button shown by default");
    EXPECT(s->sidebar_show_downloads == TRUE, "downloads button shown by default");
    EXPECT(s->sidebar_show_profile == TRUE, "profile button shown by default");
    EXPECT(s->high_contrast_tabs == FALSE, "normal tab contrast by default");
    EXPECT(s->roomy_tabs == FALSE, "regular tab density by default");
    EXPECT(s->bookmarks_bar == TRUE, "bookmarks bar shown by default");
    EXPECT(s->bookmarks_bar_icons == FALSE, "bookmarks bar titles by default");
    EXPECT(s->suggest == FALSE, "engine suggestions off by default");
    EXPECT(s->clean_links == TRUE, "clean links on by default");
    EXPECT(s->omnibox_commands == TRUE, "omnibox commands on by default");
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
    EXPECT(s->tab_sleep_enabled == TRUE, "tab sleep on by default");
    EXPECT(s->tab_sleep_minutes == 30, "default tab sleep 30 minutes");
    EXPECT(s->tab_sleep_max_tabs == 12, "default tab sleep max tabs 12");

    s->engine = ENGINE_DUCKDUCKGO;
    s->block_ads = FALSE;
    s->restore_session = FALSE;
    s->sidebar = FALSE;
    s->layout = LAYOUT_TOP_TABS;
    s->sidebar_icons_only = TRUE;
    s->sidebar_show_newtab = FALSE;
    s->sidebar_show_bookmarks = FALSE;
    s->sidebar_show_downloads = FALSE;
    s->sidebar_show_profile = FALSE;
    s->high_contrast_tabs = TRUE;
    s->roomy_tabs = TRUE;
    s->bookmarks_bar = FALSE;
    s->bookmarks_bar_icons = TRUE;
    s->block_popups = FALSE;
    s->custom_filters = FALSE;
    s->suggest = TRUE;
    s->clean_links = FALSE;
    s->omnibox_commands = FALSE;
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
    s->tab_sleep_enabled = FALSE;
    s->tab_sleep_minutes = 7;
    s->tab_sleep_max_tabs = 20;
    settings_save(s);
    settings_free(s);

    Settings *again = settings_open(path);
    EXPECT(again->engine == ENGINE_DUCKDUCKGO, "engine saved");
    EXPECT(again->block_ads == FALSE, "block ads saved");
    EXPECT(again->restore_session == FALSE, "restore saved");
    EXPECT(again->sidebar == FALSE, "sidebar saved");
    EXPECT(again->layout == LAYOUT_TOP_TABS, "top tabs layout saved");
    EXPECT(again->sidebar_icons_only == TRUE, "icons-only sidebar saved");
    EXPECT(again->sidebar_show_newtab == FALSE, "new tab button setting saved");
    EXPECT(again->sidebar_show_bookmarks == FALSE, "bookmarks button setting saved");
    EXPECT(again->sidebar_show_downloads == FALSE, "downloads button setting saved");
    EXPECT(again->sidebar_show_profile == FALSE, "profile button setting saved");
    EXPECT(again->high_contrast_tabs == TRUE, "high contrast tabs saved");
    EXPECT(again->roomy_tabs == TRUE, "roomy tabs saved");
    EXPECT(again->bookmarks_bar == FALSE, "bookmarks bar saved");
    EXPECT(again->bookmarks_bar_icons == TRUE, "bookmarks bar style saved");
    EXPECT(again->block_popups == FALSE, "popup blocker saved");
    EXPECT(again->custom_filters == FALSE, "custom filters saved");
    EXPECT(again->suggest == TRUE, "suggestions saved");
    EXPECT(again->clean_links == FALSE, "clean links saved");
    EXPECT(again->omnibox_commands == FALSE, "omnibox commands saved");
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
    EXPECT(again->tab_sleep_enabled == FALSE, "tab sleep toggle saved");
    EXPECT(again->tab_sleep_minutes == 7, "tab sleep minutes saved");
    EXPECT(again->tab_sleep_max_tabs == 20, "tab sleep max tabs saved");
    settings_free(again);

    // A partial settings file keeps the defaults for the missing keys and
    // reads the one that is there.
    g_file_set_contents(path, "[general]\nengine=brave\nsuggestions=true\n", -1, NULL);
    Settings *partial = settings_open(path);
    EXPECT(partial->engine == ENGINE_BRAVE, "partial file reads engine");
    EXPECT(partial->suggest == TRUE, "partial file reads suggestions");
    EXPECT(partial->block_ads == TRUE, "partial file keeps block ads default");
    EXPECT(partial->layout == LAYOUT_SIDEBAR, "partial file keeps sidebar layout default");
    EXPECT(partial->sidebar_icons_only == FALSE, "partial file keeps collapsed sidebar default");
    EXPECT(partial->sidebar_show_bookmarks == TRUE, "partial file keeps sidebar button default");
    settings_free(partial);

    // Unknown layout and malformed values fall back to the defaults.
    g_file_set_contents(path, "[general]\nlayout=diagonal\nsidebar-icons-only=yes\n", -1, NULL);
    Settings *unknown = settings_open(path);
    EXPECT(unknown->layout == LAYOUT_SIDEBAR, "unknown layout falls back to sidebar");
    EXPECT(unknown->sidebar_icons_only == FALSE, "malformed boolean keeps default");
    settings_free(unknown);
    EXPECT(strcmp(settings_layout_name(LAYOUT_TOP_TABS), "top") == 0, "layout name top");
    EXPECT(settings_layout_from_name("top") == LAYOUT_TOP_TABS, "layout from name top");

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
