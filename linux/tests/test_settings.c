#include "settings.h"
#include "ai.h"
#include "atrest.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static gboolean has_text(const char *hay, gsize hay_len, const char *needle) {
    gsize n = strlen(needle);
    if (hay_len < n) return FALSE;
    for (gsize i = 0; i + n <= hay_len; i++) {
        if (memcmp(hay + i, needle, n) == 0) return TRUE;
    }
    return FALSE;
}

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
    EXPECT(s->reduced_motion == FALSE, "animations on by default");
    EXPECT(s->focus_rings == TRUE, "focus rings visible by default");
    EXPECT(s->tidy_titles == FALSE, "tidy titles off by default");
    EXPECT(s->bookmarks_bar == TRUE, "bookmarks bar shown by default");
    EXPECT(s->bookmarks_bar_icons == FALSE, "bookmarks bar titles by default");
    EXPECT(s->suggest == FALSE, "engine suggestions off by default");
    EXPECT(s->clean_links == TRUE, "clean links on by default");
    EXPECT(s->omnibox_commands == TRUE, "omnibox commands on by default");
    EXPECT(s->go_to_selection == TRUE, "go to selected address on by default");
    EXPECT(s->web_inspector == TRUE, "web inspector on by default");
    EXPECT(s->developer_local == TRUE, "developer mode on local sites by default");
    EXPECT(s->theme == THEME_SYSTEM, "system theme by default");
    EXPECT(s->newtab_bg == NEWTAB_BG_PLAIN, "plain new tab background by default");
    EXPECT(g_strcmp0(s->newtab_color, SETTINGS_DEFAULT_NEWTAB_COLOR) == 0, "default new tab colour");
    EXPECT(settings_valid_hex_color(s->newtab_color), "default new tab colour is a hex colour");
    EXPECT(g_strcmp0(s->newtab_gradient, "dusk") == 0, "default newtab gradient");
    EXPECT(g_strcmp0(s->newtab_mural, "stars") == 0, "default newtab mural");
    EXPECT(g_strcmp0(s->newtab_pack, "space") == 0, "default sticker pack");
    EXPECT(s->newtab_density == 0.5, "default sticker density");
    EXPECT(s->newtab_scale == 0.5, "default sticker scale");
    EXPECT(s->newtab_image != NULL && s->newtab_image[0] == '\0', "no new tab image by default");
    EXPECT(s->darken_light_pages == FALSE, "darken light pages off by default");
    EXPECT(s->standard_menu == FALSE, "standard menu bar off by default");
    EXPECT(s->warn_download_duplicates == TRUE, "duplicate download warning on by default");
    EXPECT(s->ask_where_to_save == FALSE, "ask where to save off by default");
    EXPECT(s->remember_download_folder == FALSE, "remember last folder off by default");
    EXPECT(s->always_show_downloads == FALSE, "always show downloads button off by default");
    EXPECT(s->show_screenshots == FALSE, "screenshots in downloads off by default");
    EXPECT(s->download_notifications == TRUE, "download notifications on by default");
    EXPECT(s->mailto_handler_enabled == FALSE, "mailto handler off by default");
    EXPECT(g_strcmp0(s->webmail_url, "") == 0, "webmail URL empty by default");
    EXPECT(s->last_download_dir != NULL && s->last_download_dir[0] == '\0', "no last folder by default");
    EXPECT(s->block_popups == TRUE, "popup blocker on by default");
    EXPECT(s->custom_filters == TRUE, "custom filters on by default");
    EXPECT(s->translate_enabled == TRUE, "translation enabled by default");
    EXPECT(strcmp(s->translate_target, "en") == 0, "default translate target en");
    EXPECT(strstr(s->translate_endpoint, "translate.googleapis.com") != NULL, "default translate endpoint");
    EXPECT(s->tab_sleep_enabled == TRUE, "tab sleep on by default");
    EXPECT(s->tab_sleep_minutes == 30, "default tab sleep 30 minutes");
    EXPECT(s->tab_sleep_max_tabs == 12, "default tab sleep max tabs 12");
    EXPECT(s->reader_font_size == 19, "default reader font 19");
    EXPECT(s->reader_line_width == 680, "default reader width 680");
    EXPECT(s->reader_theme == READER_THEME_AUTO, "default reader theme auto");
    EXPECT(s->ai_enabled == FALSE, "AI off by default");
    EXPECT(s->ai_local_engine == FALSE, "local AI engine off by default");
    EXPECT(s->agent_enabled == FALSE, "coding agents off by default");
    EXPECT(s->scripting_enabled == FALSE, "scripting API off by default");
    EXPECT(g_strcmp0(s->ai_endpoint, AI_DEFAULT_ENDPOINT) == 0, "default AI endpoint");
    EXPECT(g_strcmp0(s->ai_model, AI_DEFAULT_MODEL) == 0, "default AI model");
    EXPECT(s->check_for_updates == TRUE, "update checks on by default");
    EXPECT(s->update_interval_hours == 24, "default update interval 24 hours");
    EXPECT(s->update_channel == UPDATE_CHANNEL_STABLE, "stable update channel by default");
    EXPECT(g_strcmp0(s->update_target_version, "") == 0, "no update target by default");
    EXPECT(s->update_require_signature == TRUE, "signed update checksums required by default");
    EXPECT(s->fullscreen_hide_sidebar == TRUE, "hide sidebar in fullscreen by default");
    EXPECT(s->reduce_motion == FALSE, "motion enabled by default");
    EXPECT(!settings_reduced_motion(s), "motion not reduced by default");
    EXPECT(!settings_reduced_motion(NULL), "reduced motion helper NULL safe");
    s->reduced_motion = TRUE;
    EXPECT(settings_reduced_motion(s), "accessibility reduced motion stops motion");
    s->reduced_motion = FALSE;
    s->reduce_motion = TRUE;
    EXPECT(settings_reduced_motion(s), "appearance reduce motion stops motion");
    s->reduce_motion = FALSE;
    EXPECT(s->scrollbars == SCROLLBARS_SYSTEM, "system scrollbars by default");
    EXPECT(s->glass == FALSE, "glass off by default");
    EXPECT(s->encrypt_at_rest == FALSE, "at-rest encryption off by default");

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
    s->reduced_motion = TRUE;
    s->focus_rings = FALSE;
    s->tidy_titles = TRUE;
    s->bookmarks_bar = FALSE;
    s->bookmarks_bar_icons = TRUE;
    s->block_popups = FALSE;
    s->custom_filters = FALSE;
    s->suggest = TRUE;
    s->clean_links = FALSE;
    s->omnibox_commands = FALSE;
    s->go_to_selection = FALSE;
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
    g_free(s->newtab_pack);
    s->newtab_pack = g_strdup("ocean");
    s->newtab_density = 0.8;
    s->newtab_scale = 0.25;
    g_free(s->newtab_image);
    s->newtab_image = g_strdup("/home/someone/.config/search-linux/backgrounds/bg.png");
    s->darken_light_pages = TRUE;
    s->standard_menu = TRUE;
    s->warn_download_duplicates = FALSE;
    s->ask_where_to_save = TRUE;
    s->remember_download_folder = TRUE;
    s->always_show_downloads = TRUE;
    s->show_screenshots = TRUE;
    s->download_notifications = FALSE;
    s->mailto_handler_enabled = TRUE;
    g_free(s->webmail_url);
    s->webmail_url = g_strdup("https://mail.example.com/compose?to={to}&subject={subject}");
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
    s->reader_font_size = 24;
    s->reader_line_width = 860;
    s->reader_theme = READER_THEME_SEPIA;
    s->ai_enabled = TRUE;
    s->ai_local_engine = TRUE;
    s->agent_enabled = TRUE;
    s->scripting_enabled = TRUE;
    g_free(s->ai_endpoint);
    s->ai_endpoint = g_strdup("https://api.example.com/v1");
    g_free(s->ai_model);
    s->ai_model = g_strdup("example-model");
    s->check_for_updates = FALSE;
    s->update_interval_hours = 6;
    s->update_channel = UPDATE_CHANNEL_BETA;
    g_free(s->update_target_version);
    s->update_target_version = g_strdup("1.2.3");
    s->update_require_signature = FALSE;
    s->fullscreen_hide_sidebar = FALSE;
    s->reduce_motion = TRUE;
    s->scrollbars = SCROLLBARS_OVERLAY;
    s->glass = TRUE;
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
    EXPECT(again->reduced_motion == TRUE, "reduced motion saved");
    EXPECT(again->focus_rings == FALSE, "focus rings saved");
    EXPECT(again->tidy_titles == TRUE, "tidy titles saved");
    EXPECT(again->bookmarks_bar == FALSE, "bookmarks bar saved");
    EXPECT(again->bookmarks_bar_icons == TRUE, "bookmarks bar style saved");
    EXPECT(again->block_popups == FALSE, "popup blocker saved");
    EXPECT(again->custom_filters == FALSE, "custom filters saved");
    EXPECT(again->suggest == TRUE, "suggestions saved");
    EXPECT(again->clean_links == FALSE, "clean links saved");
    EXPECT(again->omnibox_commands == FALSE, "omnibox commands saved");
    EXPECT(again->go_to_selection == FALSE, "go to selected address saved");
    EXPECT(again->web_inspector == FALSE, "web inspector saved");
    EXPECT(again->developer_local == FALSE, "developer mode local saved");
    EXPECT(again->encrypt_at_rest == FALSE, "at-rest encryption saved off");
    EXPECT(again->theme == THEME_DARK, "theme saved");
    EXPECT(again->newtab_bg == NEWTAB_BG_MURAL, "new tab background type saved");
    EXPECT(g_strcmp0(again->newtab_color, "#123456") == 0, "new tab colour saved");
    EXPECT(g_strcmp0(again->newtab_gradient, "ocean") == 0, "new tab gradient saved");
    EXPECT(g_strcmp0(again->newtab_mural, "aurora") == 0, "new tab mural saved");
    EXPECT(g_strcmp0(again->newtab_pack, "ocean") == 0, "sticker pack saved");
    EXPECT(again->newtab_density == 0.8, "sticker density saved");
    EXPECT(again->newtab_scale == 0.25, "sticker scale saved");
    EXPECT(g_strcmp0(again->newtab_image,
                     "/home/someone/.config/search-linux/backgrounds/bg.png") == 0,
           "new tab image path saved");
    EXPECT(again->darken_light_pages == TRUE, "darken light pages saved");
    EXPECT(again->standard_menu == TRUE, "standard menu bar saved");
    EXPECT(again->warn_download_duplicates == FALSE, "duplicate warning saved");
    EXPECT(again->ask_where_to_save == TRUE, "ask where saved");
    EXPECT(again->remember_download_folder == TRUE, "remember folder saved");
    EXPECT(again->always_show_downloads == TRUE, "always show downloads saved");
    EXPECT(again->show_screenshots == TRUE, "screenshots in downloads saved");
    EXPECT(again->download_notifications == FALSE, "download notifications saved");
    EXPECT(again->mailto_handler_enabled == TRUE, "mailto handler saved");
    EXPECT(g_strcmp0(again->webmail_url, "https://mail.example.com/compose?to={to}&subject={subject}") == 0,
           "webmail URL saved");
    EXPECT(g_strcmp0(again->last_download_dir, "/home/someone/Downloads/saved") == 0, "last folder saved");
    EXPECT(again->translate_enabled == FALSE, "translate toggle saved");
    EXPECT(strcmp(again->translate_target, "de") == 0, "translate target saved");
    EXPECT(strcmp(again->translate_endpoint, "http://127.0.0.1:9000/t?tl={lang}&q={q}") == 0,
           "translate endpoint saved");
    EXPECT(again->tab_sleep_enabled == FALSE, "tab sleep toggle saved");
    EXPECT(again->tab_sleep_minutes == 7, "tab sleep minutes saved");
    EXPECT(again->tab_sleep_max_tabs == 20, "tab sleep max tabs saved");
    EXPECT(again->reader_font_size == 24, "reader font saved");
    EXPECT(again->reader_line_width == 860, "reader width saved");
    EXPECT(again->reader_theme == READER_THEME_SEPIA, "reader theme saved");
    EXPECT(again->ai_enabled == TRUE, "AI toggle saved");
    EXPECT(again->ai_local_engine == TRUE, "local AI engine saved");
    EXPECT(again->agent_enabled == TRUE, "coding agents toggle saved");
    EXPECT(again->scripting_enabled == TRUE, "scripting API toggle saved");
    EXPECT(g_strcmp0(again->ai_endpoint, "https://api.example.com/v1") == 0, "AI endpoint saved");
    EXPECT(g_strcmp0(again->ai_model, "example-model") == 0, "AI model saved");
    EXPECT(again->check_for_updates == FALSE, "update check setting saved");
    EXPECT(again->update_interval_hours == 6, "update interval saved");
    EXPECT(again->update_channel == UPDATE_CHANNEL_BETA, "update channel saved");
    EXPECT(g_strcmp0(again->update_target_version, "1.2.3") == 0, "update target version saved");
    EXPECT(again->update_require_signature == FALSE, "signature policy toggle saved");
    EXPECT(again->fullscreen_hide_sidebar == FALSE, "fullscreen sidebar option saved");
    EXPECT(again->reduce_motion == TRUE, "reduce motion saved");
    EXPECT(again->scrollbars == SCROLLBARS_OVERLAY, "scrollbar style saved");
    EXPECT(again->glass == TRUE, "glass setting saved");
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
    EXPECT(partial->layout == LAYOUT_SIDEBAR, "partial file keeps sidebar layout default");
    EXPECT(partial->sidebar_icons_only == FALSE, "partial file keeps collapsed sidebar default");
    EXPECT(partial->sidebar_show_bookmarks == TRUE, "partial file keeps sidebar button default");
    EXPECT(partial->newtab_bg == NEWTAB_BG_GRADIENT, "partial file reads newtab background");
    EXPECT(g_strcmp0(partial->newtab_gradient, "forest") == 0, "partial file reads gradient preset");
    EXPECT(partial->darken_light_pages == TRUE, "partial file reads darken toggle");
    EXPECT(g_strcmp0(partial->newtab_mural, "stars") == 0, "partial file keeps mural default");
    EXPECT(g_strcmp0(partial->newtab_pack, "space") == 0, "partial file keeps sticker pack default");
    EXPECT(partial->newtab_density == 0.5 && partial->newtab_scale == 0.5,
           "partial file keeps sticker tuning defaults");
    EXPECT(partial->reader_font_size == 19, "partial file keeps reader defaults");
    EXPECT(partial->fullscreen_hide_sidebar == TRUE, "partial file keeps fullscreen sidebar default");
    EXPECT(partial->reduce_motion == FALSE, "partial file keeps motion default");
    EXPECT(partial->scrollbars == SCROLLBARS_SYSTEM, "partial file keeps scrollbar default");
    EXPECT(partial->glass == FALSE, "partial file keeps glass default");
    settings_free(partial);

    // Unknown layout and malformed values fall back to the defaults.
    g_file_set_contents(path, "[general]\nlayout=diagonal\nsidebar-icons-only=yes\n", -1, NULL);
    Settings *unknown = settings_open(path);
    EXPECT(unknown->layout == LAYOUT_SIDEBAR, "unknown layout falls back to sidebar");
    EXPECT(unknown->sidebar_icons_only == FALSE, "malformed boolean keeps default");
    settings_free(unknown);

    // Update policy keys: an unknown channel falls back to stable, an invalid
    // target version to empty (newest in channel).
    g_file_set_contents(path,
                        "[general]\nupdate-channel=nightly\nupdate-target-version=garbage\n"
                        "update-require-signature=false\n",
                        -1, NULL);
    Settings *bad_policy = settings_open(path);
    EXPECT(bad_policy->update_channel == UPDATE_CHANNEL_STABLE, "unknown channel falls back to stable");
    EXPECT(g_strcmp0(bad_policy->update_target_version, "") == 0,
           "invalid target version falls back to empty");
    EXPECT(bad_policy->update_require_signature == FALSE, "signature policy read from file");
    settings_free(bad_policy);

    // A component-looking suffix without a separator is not a valid version;
    // prerelease and build suffixes are.
    g_file_set_contents(path, "[general]\nupdate-target-version=1.2.3foo\n", -1, NULL);
    Settings *sloppy_policy = settings_open(path);
    EXPECT(g_strcmp0(sloppy_policy->update_target_version, "") == 0,
           "target version with trailing text falls back to empty");
    settings_free(sloppy_policy);
    g_file_set_contents(path, "[general]\nupdate-target-version=1.2.3-rc.1+build.7\n", -1, NULL);
    Settings *pre_policy = settings_open(path);
    EXPECT(g_strcmp0(pre_policy->update_target_version, "1.2.3-rc.1+build.7") == 0,
           "prerelease target version accepted");
    settings_free(pre_policy);
    EXPECT(strcmp(settings_layout_name(LAYOUT_TOP_TABS), "top") == 0, "layout name top");
    EXPECT(settings_layout_from_name("top") == LAYOUT_TOP_TABS, "layout from name top");

    // Scrollbar style names round-trip, unknown names fall back to system,
    // and the generated page CSS matches the chosen style.
    EXPECT(strcmp(settings_scrollbar_style_name(SCROLLBARS_OVERLAY), "overlay") == 0,
           "scrollbar name overlay");
    EXPECT(strcmp(settings_scrollbar_style_name(SCROLLBARS_HIDDEN), "hidden") == 0,
           "scrollbar name hidden");
    EXPECT(settings_scrollbar_style_from_name("overlay") == SCROLLBARS_OVERLAY,
           "scrollbar from overlay");
    EXPECT(settings_scrollbar_style_from_name("hidden") == SCROLLBARS_HIDDEN,
           "scrollbar from hidden");
    EXPECT(settings_scrollbar_style_from_name("bogus") == SCROLLBARS_SYSTEM,
           "unknown scrollbar style falls back to system");
    EXPECT(settings_scrollbars_css(SCROLLBARS_SYSTEM) == NULL, "system scrollbars need no CSS");
    const char *overlay_css = settings_scrollbars_css(SCROLLBARS_OVERLAY);
    EXPECT(overlay_css != NULL && strstr(overlay_css, "::-webkit-scrollbar") != NULL &&
               strstr(overlay_css, "search-scrolling") != NULL &&
               strstr(overlay_css, "transition") != NULL,
           "overlay scrollbar CSS");
    const char *hidden_css = settings_scrollbars_css(SCROLLBARS_HIDDEN);
    EXPECT(hidden_css != NULL && strstr(hidden_css, "display: none") != NULL &&
               strstr(hidden_css, "scrollbar-width") != NULL,
           "hidden scrollbar CSS");
    g_file_set_contents(path,
                        "[general]\nscrollbar-style=hidden\nreduce-motion=true\n"
                        "fullscreen-hide-sidebar=false\nglass=true\n",
                        -1, NULL);
    Settings *surface = settings_open(path);
    EXPECT(surface->scrollbars == SCROLLBARS_HIDDEN, "hidden scrollbar style read");
    EXPECT(surface->reduce_motion == TRUE, "reduce motion read");
    EXPECT(surface->fullscreen_hide_sidebar == FALSE, "fullscreen sidebar option read");
    EXPECT(surface->glass == TRUE, "glass setting read");
    settings_free(surface);
    g_file_set_contents(path, "[general]\nscrollbar-style=bogus\n", -1, NULL);
    Settings *bad_scroll = settings_open(path);
    EXPECT(bad_scroll->scrollbars == SCROLLBARS_SYSTEM, "unknown scrollbar style ignored");
    settings_free(bad_scroll);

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
    // Unknown background values fall back the same way.
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf, "general", "translate-target", "klingon");
    g_key_file_set_string(kf, "general", "newtab-background", "bogus");
    g_key_file_set_string(kf, "general", "newtab-color", "not-a-colour");
    g_key_file_set_string(kf, "general", "newtab-gradient", "nonsense");
    g_key_file_set_string(kf, "general", "newtab-mural", "nonsense");
    g_key_file_set_string(kf, "general", "newtab-pack", "nonsense");
    g_key_file_set_string(kf, "general", "newtab-density", "9");
    g_key_file_set_string(kf, "general", "newtab-scale", "not-a-number");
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
    EXPECT(g_strcmp0(bad->newtab_pack, "space") == 0, "unknown sticker pack keeps default");
    EXPECT(bad->newtab_density == 1.0, "sticker density clamped high");
    EXPECT(bad->newtab_scale == 0.5, "malformed sticker scale keeps default");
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
    EXPECT(strcmp(settings_newtab_bg_name(NEWTAB_BG_STICKERS), "stickers") == 0,
           "stickers background name");
    EXPECT(settings_newtab_bg_from_name("stickers") == NEWTAB_BG_STICKERS,
           "stickers background from name");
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
    EXPECT(settings_sticker_pack_count() == 10, "ten sticker packs");
    EXPECT(settings_sticker_pack_find("space") != NULL, "space sticker pack");
    EXPECT(settings_sticker_pack_find("search") != NULL, "search sticker pack");
    EXPECT(settings_sticker_pack_find("nope") == NULL, "unknown sticker pack");
    EXPECT(settings_sticker_pack_at(settings_sticker_pack_count()) == NULL, "sticker pack index out of range");
    for (gsize i = 0; i < settings_sticker_pack_count(); i++) {
        const StickerPack *p = settings_sticker_pack_at(i);
        EXPECT(p != NULL && p->id != NULL && p->id[0] != '\0' && p->label != NULL && p->label[0] != '\0',
               "sticker pack has id and label");
        for (gsize j = 0; j < settings_sticker_pack_count(); j++) {
            const StickerPack *q = settings_sticker_pack_at(j);
            if (p != NULL && q != NULL && i != j)
                EXPECT(strcmp(p->id, q->id) != 0, "sticker pack ids are unique");
        }
    }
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
    css_settings->newtab_bg = NEWTAB_BG_STICKERS;
    g_free(css_settings->newtab_pack);
    css_settings->newtab_pack = g_strdup("ocean");
    css = settings_newtab_css(css_settings, FALSE, NULL);
    EXPECT(strstr(css, "background-color:#ffffff") != NULL, "stickers newtab CSS fallback");
    g_free(css);
    css = settings_newtab_css(css_settings, TRUE, NULL);
    EXPECT(strstr(css, "background-color:#1c1c1c") != NULL, "stickers newtab CSS dark fallback");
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
    reset->fullscreen_hide_sidebar = FALSE;
    reset->reduce_motion = TRUE;
    reset->scrollbars = SCROLLBARS_OVERLAY;
    reset->glass = TRUE;
    reset->newtab_density = 1.0;
    reset->newtab_scale = 0.0;
    g_free(reset->newtab_pack);
    reset->newtab_pack = g_strdup("music");
    reset->reduced_motion = TRUE;
    reset->focus_rings = FALSE;
    reset->tidy_titles = TRUE;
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
    EXPECT(reset->mailto_handler_enabled == FALSE, "reset restores mailto handler off");
    EXPECT(g_strcmp0(reset->webmail_url, "") == 0, "reset clears webmail URL");
    EXPECT(reset->ask_where_to_save == FALSE, "reset restores download dialog");
    EXPECT(reset->web_inspector == TRUE, "reset restores web inspector");
    EXPECT(reset->fullscreen_hide_sidebar == TRUE, "reset restores fullscreen sidebar option");
    EXPECT(reset->reduce_motion == FALSE, "reset restores motion");
    EXPECT(reset->scrollbars == SCROLLBARS_SYSTEM, "reset restores scrollbar style");
    EXPECT(reset->glass == FALSE, "reset restores glass");
    EXPECT(reset->reduced_motion == FALSE, "reset restores reduced motion");
    EXPECT(reset->focus_rings == TRUE, "reset restores focus rings");
    EXPECT(reset->tidy_titles == FALSE, "reset restores tidy titles");
    EXPECT(g_strcmp0(reset->proxy, "") == 0, "reset clears proxy");
    EXPECT(g_strcmp0(reset->translate_target, "en") == 0, "reset restores translate target");
    EXPECT(g_strcmp0(reset->newtab_pack, "space") == 0, "reset restores sticker pack");
    EXPECT(reset->newtab_density == 0.5 && reset->newtab_scale == 0.5,
           "reset restores sticker tuning");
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
    source->show_screenshots = TRUE;
    source->download_notifications = FALSE;
    source->mailto_handler_enabled = TRUE;
    g_free(source->webmail_url);
    source->webmail_url = g_strdup("https://mail.example.com/c?to={to}");
    source->translate_enabled = FALSE;
    source->newtab_bg = NEWTAB_BG_STICKERS;
    g_free(source->newtab_pack);
    source->newtab_pack = g_strdup("jungle");
    source->newtab_density = 0.7;
    source->newtab_scale = 0.3;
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
    EXPECT(exported != NULL && strstr(exported, "newtab-pack=jungle") != NULL, "export has sticker pack");
    EXPECT(exported != NULL && strstr(exported, "newtab-background=stickers") != NULL,
           "export has stickers background");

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
    EXPECT(dest->show_screenshots == TRUE, "import screenshots in downloads");
    EXPECT(dest->download_notifications == FALSE, "import download notifications");
    EXPECT(dest->mailto_handler_enabled == TRUE, "import mailto handler");
    EXPECT(g_strcmp0(dest->webmail_url, "https://mail.example.com/c?to={to}") == 0,
           "import webmail URL");
    EXPECT(dest->translate_enabled == FALSE, "import translate enabled");
    EXPECT(dest->newtab_bg == NEWTAB_BG_STICKERS, "import stickers background");
    EXPECT(g_strcmp0(dest->newtab_pack, "jungle") == 0, "import sticker pack");
    EXPECT(dest->newtab_density == 0.7 && dest->newtab_scale == 0.3, "import sticker tuning");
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

    // ── settings.ini sealed at rest ────────────────────────────────────────
    char *sealed_path = g_build_filename(dir, "sealed-settings.ini", NULL);
    guint8 key[ATREST_KEY_SIZE];
    for (guint i = 0; i < ATREST_KEY_SIZE; i++) key[i] = (guint8)(i * 5 + 1);
    guint8 wrong[ATREST_KEY_SIZE];
    memcpy(wrong, key, sizeof key);
    wrong[0] ^= 0xff;

    Settings *sealed = settings_open(sealed_path);
    sealed->engine = ENGINE_BRAVE;
    sealed->theme = THEME_DARK;
    settings_set_encryption(sealed, key, TRUE);
    EXPECT(sealed->encrypt_at_rest == TRUE && sealed->atrest_key_set == TRUE, "encryption configured");
    settings_save(sealed);
    settings_free(sealed);

    GStatBuf st;
    EXPECT(g_stat(sealed_path, &st) == 0 && (st.st_mode & 0777) == 0600, "sealed settings mode 0600");
    char *raw = NULL;
    gsize raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read sealed settings");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "sealed settings header");
    EXPECT(raw_len < 36 || !has_text(raw, raw_len, "brave"), "sealed settings hide engine");
    EXPECT(raw_len < 36 || !has_text(raw, raw_len, "[general]"), "sealed settings hide sections");
    g_free(raw);

    // Opens with the right key, keeps the key for later saves.
    Settings *reopened = settings_open_ex(sealed_path, key);
    EXPECT(reopened->atrest_locked == FALSE, "sealed settings unlocked with key");
    EXPECT(reopened->engine == ENGINE_BRAVE, "sealed settings engine kept");
    EXPECT(reopened->theme == THEME_DARK, "sealed settings theme kept");
    EXPECT(reopened->encrypt_at_rest == TRUE, "sealed settings flag kept");
    EXPECT(reopened->atrest_key_set == TRUE, "sealed settings key kept in memory");
    reopened->suggest = TRUE;
    settings_save(reopened);
    Settings *after_save = settings_open_ex(sealed_path, key);
    EXPECT(after_save->suggest == TRUE, "save keeps settings sealed and readable");
    settings_free(after_save);
    settings_free(reopened);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read resealed settings");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "settings stayed sealed");
    char *raw_copy = g_malloc(raw_len);
    memcpy(raw_copy, raw, raw_len);
    gsize raw_copy_len = raw_len;
    g_free(raw);

    // Without the key, or with the wrong key: defaults, locked, never overwritten.
    Settings *nokey = settings_open_ex(sealed_path, NULL);
    EXPECT(nokey->atrest_locked == TRUE, "sealed settings without key is locked");
    nokey->engine = ENGINE_KAGI;
    settings_save(nokey);
    settings_free(nokey);
    Settings *wrongkey = settings_open_ex(sealed_path, wrong);
    EXPECT(wrongkey->atrest_locked == TRUE, "sealed settings with wrong key is locked");
    wrongkey->engine = ENGINE_KAGI;
    settings_save(wrongkey);
    settings_free(wrongkey);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read settings after locked saves");
    EXPECT(raw_len == raw_copy_len && memcmp(raw, raw_copy, raw_len) == 0,
           "locked settings file was not overwritten");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "locked settings file still sealed");
    g_free(raw);
    g_free(raw_copy);

    // Turning encryption off rewrites the file as plain text (mode 0600).
    Settings *unseal = settings_open_ex(sealed_path, key);
    EXPECT(unseal->atrest_locked == FALSE, "unseal opened with key");
    settings_set_encryption(unseal, NULL, FALSE);
    EXPECT(unseal->encrypt_at_rest == FALSE && unseal->atrest_key_set == FALSE, "encryption cleared");
    settings_save(unseal);
    settings_free(unseal);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read unsealed settings");
    EXPECT(!atrest_is_encrypted((const guint8 *)raw, raw_len), "settings plain again");
    EXPECT(raw_len >= 9 && has_text(raw, raw_len, "[general]"), "plain settings readable");
    EXPECT(g_stat(sealed_path, &st) == 0 && (st.st_mode & 0777) == 0600, "plain settings mode 0600");
    g_free(raw);
    Settings *plain_again = settings_open(sealed_path);
    EXPECT(plain_again->engine == ENGINE_BRAVE, "plain settings value kept");
    EXPECT(plain_again->encrypt_at_rest == FALSE, "plain settings flag off");
    settings_free(plain_again);

    // Refuses to write plain when the flag is on without a key (no silent downgrade).
    g_remove(sealed_path);
    Settings *nokey_on = settings_open(sealed_path);
    nokey_on->encrypt_at_rest = TRUE;
    settings_save(nokey_on);
    EXPECT(!g_file_test(sealed_path, G_FILE_TEST_EXISTS), "no plaintext written without key");
    settings_free(nokey_on);

    // Legacy plain file with encrypt-at-rest=true opens and is sealed on save.
    g_file_set_contents(sealed_path, "[general]\nencrypt-at-rest=true\nengine=ecosia\n", -1, NULL);
    Settings *legacy = settings_open(sealed_path);
    EXPECT(legacy->encrypt_at_rest == TRUE, "legacy flag read");
    EXPECT(legacy->engine == ENGINE_ECOSIA, "legacy value read");
    settings_set_encryption(legacy, key, TRUE);
    settings_save(legacy);
    settings_free(legacy);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read migrated settings");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "legacy settings sealed on save");
    g_free(raw);
    g_remove(sealed_path);
    g_free(sealed_path);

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
