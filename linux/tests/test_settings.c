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
    EXPECT(s->newtab_bg == NEWTAB_BG_PLAIN, "plain new tab background by default");
    EXPECT(g_strcmp0(s->newtab_color, SETTINGS_DEFAULT_NEWTAB_COLOR) == 0, "default new tab colour");
    EXPECT(settings_valid_hex_color(s->newtab_color), "default new tab colour is a hex colour");
    EXPECT(g_strcmp0(s->newtab_gradient, "dusk") == 0, "default newtab gradient");
    EXPECT(g_strcmp0(s->newtab_mural, "stars") == 0, "default newtab mural");
    EXPECT(s->newtab_image != NULL && s->newtab_image[0] == '\0', "no new tab image by default");
    EXPECT(s->darken_light_pages == FALSE, "darken light pages off by default");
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
    s->newtab_bg = NEWTAB_BG_MURAL;
    g_free(s->newtab_color);
    s->newtab_color = g_strdup("#123456");
    g_free(s->newtab_gradient);
    s->newtab_gradient = g_strdup("ocean");
    g_free(s->newtab_mural);
    s->newtab_mural = g_strdup("aurora");
    g_free(s->newtab_image);
    s->newtab_image = g_strdup("/home/someone/.config/search-linux/backgrounds/bg.png");
    s->darken_light_pages = TRUE;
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
    EXPECT(again->newtab_bg == NEWTAB_BG_MURAL, "new tab background type saved");
    EXPECT(g_strcmp0(again->newtab_color, "#123456") == 0, "new tab colour saved");
    EXPECT(g_strcmp0(again->newtab_gradient, "ocean") == 0, "new tab gradient saved");
    EXPECT(g_strcmp0(again->newtab_mural, "aurora") == 0, "new tab mural saved");
    EXPECT(g_strcmp0(again->newtab_image,
                     "/home/someone/.config/search-linux/backgrounds/bg.png") == 0,
           "new tab image path saved");
    EXPECT(again->darken_light_pages == TRUE, "darken light pages saved");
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
    g_file_set_contents(path,
                        "[general]\nengine=brave\nsuggestions=true\n"
                        "newtab-background=gradient\nnewtab-gradient=forest\n"
                        "darken-light-pages=true\n",
                        -1, NULL);
    Settings *partial = settings_open(path);
    EXPECT(partial->engine == ENGINE_BRAVE, "partial file reads engine");
    EXPECT(partial->suggest == TRUE, "partial file reads suggestions");
    EXPECT(partial->block_ads == TRUE, "partial file keeps block ads default");
    EXPECT(partial->newtab_bg == NEWTAB_BG_GRADIENT, "partial file reads newtab background");
    EXPECT(g_strcmp0(partial->newtab_gradient, "forest") == 0, "partial file reads gradient preset");
    EXPECT(partial->darken_light_pages == TRUE, "partial file reads darken toggle");
    EXPECT(g_strcmp0(partial->newtab_mural, "stars") == 0, "partial file keeps mural default");
    settings_free(partial);

    // An unknown saved language falls back to the default instead of breaking.
    // Unknown background values fall back the same way.
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf, "general", "translate-target", "klingon");
    g_key_file_set_string(kf, "general", "newtab-background", "bogus");
    g_key_file_set_string(kf, "general", "newtab-color", "not-a-colour");
    g_key_file_set_string(kf, "general", "newtab-gradient", "nonsense");
    g_key_file_set_string(kf, "general", "newtab-mural", "nonsense");
    g_key_file_save_to_file(kf, path, NULL);
    g_key_file_free(kf);
    Settings *bad = settings_open(path);
    EXPECT(strcmp(bad->translate_target, "en") == 0, "unknown translate target ignored");
    EXPECT(bad->newtab_bg == NEWTAB_BG_PLAIN, "unknown background falls back to plain");
    EXPECT(settings_valid_hex_color(bad->newtab_color), "invalid colour ignored");
    EXPECT(g_strcmp0(bad->newtab_color, SETTINGS_DEFAULT_NEWTAB_COLOR) == 0,
           "invalid colour keeps default");
    EXPECT(g_strcmp0(bad->newtab_gradient, "dusk") == 0, "unknown gradient keeps default");
    EXPECT(g_strcmp0(bad->newtab_mural, "stars") == 0, "unknown mural keeps default");
    settings_free(bad);

    // The engines are the ones Engine.swift has, with the same templates.
    EXPECT(strcmp(settings_engine_template(ENGINE_GOOGLE), "https://www.google.com/search?q=%s") == 0,
           "google template");
    EXPECT(strcmp(settings_engine_template(ENGINE_QWANT), "https://www.qwant.com/?q=%s") == 0, "qwant template");
    EXPECT(settings_engine_from_name("bing") == ENGINE_BING, "engine by name");
    EXPECT(settings_engine_from_name("nonsense") == ENGINE_GOOGLE, "unknown engine falls back");
    EXPECT(settings_theme_from_name("light") == THEME_LIGHT, "theme by name");

    // Background presets and the generated new-tab CSS.
    EXPECT(settings_newtab_bg_from_name("mural") == NEWTAB_BG_MURAL, "background type by name");
    EXPECT(settings_newtab_bg_from_name("nonsense") == NEWTAB_BG_PLAIN, "unknown background type");
    EXPECT(settings_valid_hex_color("#abcdef"), "valid hex colour");
    EXPECT(!settings_valid_hex_color("#abc"), "short hex colour rejected");
    EXPECT(!settings_valid_hex_color("abcdef"), "hex colour needs #");
    EXPECT(!settings_valid_hex_color("#abcdeg"), "non-hex digit rejected");
    EXPECT(!settings_valid_hex_color(NULL), "null colour rejected");
    EXPECT(settings_gradient_count() >= 3, "bundled gradients present");
    EXPECT(settings_mural_count() >= 3, "bundled murals present");
    EXPECT(settings_color_preset_count() >= 3, "bundled colour presets present");
    EXPECT(settings_gradient_find("dusk") != NULL, "dusk gradient preset");
    EXPECT(settings_mural_find("stars") != NULL, "stars mural preset");
    EXPECT(settings_gradient_find("nope") == NULL, "unknown gradient preset");
    EXPECT(settings_mural_find("nope") == NULL, "unknown mural preset");
    for (gsize i = 0; i < settings_gradient_count(); i++) {
        const BackgroundPreset *p = settings_gradient_at(i);
        EXPECT(p != NULL && p->id != NULL && p->label != NULL && p->css != NULL &&
                   strstr(p->css, "gradient(") != NULL,
               "gradient preset has CSS");
    }
    for (gsize i = 0; i < settings_mural_count(); i++) {
        const BackgroundPreset *p = settings_mural_at(i);
        EXPECT(p != NULL && p->id != NULL && p->label != NULL && p->css != NULL &&
                   strstr(p->css, "background") != NULL,
               "mural preset has CSS");
    }

    Settings *css_settings = g_new0(Settings, 1);
    css_settings->newtab_bg = NEWTAB_BG_COLOR;
    css_settings->newtab_color = g_strdup("#1e3a5f");
    char *css = settings_newtab_css(css_settings, FALSE, NULL);
    EXPECT(strstr(css, "background-color:#1e3a5f") != NULL, "colour newtab CSS");
    g_free(css);
    css_settings->newtab_bg = NEWTAB_BG_GRADIENT;
    g_free(css_settings->newtab_gradient);
    css_settings->newtab_gradient = g_strdup("ocean");
    css = settings_newtab_css(css_settings, TRUE, NULL);
    EXPECT(strstr(css, "linear-gradient") != NULL && strstr(css, "#1e3c72") != NULL,
           "gradient newtab CSS");
    g_free(css);
    css_settings->newtab_bg = NEWTAB_BG_MURAL;
    g_free(css_settings->newtab_mural);
    css_settings->newtab_mural = g_strdup("stars");
    css = settings_newtab_css(css_settings, FALSE, NULL);
    EXPECT(strstr(css, "background-image") != NULL && strstr(css, "radial-gradient") != NULL,
           "mural newtab CSS");
    g_free(css);
    css_settings->newtab_bg = NEWTAB_BG_IMAGE;
    css = settings_newtab_css(css_settings, FALSE, "data:image/png;base64,AAAA");
    EXPECT(strstr(css, "data:image/png;base64,AAAA") != NULL, "image newtab CSS");
    g_free(css);
    css = settings_newtab_css(css_settings, FALSE, "javascript:alert(1)");
    EXPECT(strstr(css, "javascript") == NULL && strstr(css, "background-color:#ffffff") != NULL,
           "unsafe image URI falls back");
    g_free(css);
    css = settings_newtab_css(css_settings, TRUE, NULL);
    EXPECT(strstr(css, "background-color:#1c1c1c") != NULL, "missing image falls back to dark");
    g_free(css);
    const char *darken_css = settings_darken_light_pages_css();
    EXPECT(strstr(darken_css, "prefers-color-scheme: light") != NULL, "darken CSS media query");
    EXPECT(strstr(darken_css, "invert(1)") != NULL && strstr(darken_css, "hue-rotate(180deg)") != NULL,
           "darken CSS filter");
    settings_free(css_settings);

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
