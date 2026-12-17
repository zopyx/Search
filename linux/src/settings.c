#include "settings.h"
#include "translate.h"

#include <glib/gstdio.h>

static const Engine engines[] = {
    ENGINE_GOOGLE, ENGINE_DUCKDUCKGO, ENGINE_BING, ENGINE_ECOSIA,
    ENGINE_STARTPAGE, ENGINE_KAGI, ENGINE_BRAVE, ENGINE_QWANT,
};

const char *settings_engine_name(Engine engine) {
    switch (engine) {
    case ENGINE_GOOGLE: return "google";
    case ENGINE_DUCKDUCKGO: return "duckduckgo";
    case ENGINE_BING: return "bing";
    case ENGINE_ECOSIA: return "ecosia";
    case ENGINE_STARTPAGE: return "startpage";
    case ENGINE_KAGI: return "kagi";
    case ENGINE_BRAVE: return "brave";
    case ENGINE_QWANT: return "qwant";
    }
    return "google";
}

Engine settings_engine_from_name(const char *name) {
    for (guint i = 0; i < G_N_ELEMENTS(engines); i++) {
        if (g_strcmp0(name, settings_engine_name(engines[i])) == 0) return engines[i];
    }
    return ENGINE_GOOGLE;
}

const char *settings_engine_template(Engine engine) {
    switch (engine) {
    case ENGINE_GOOGLE: return "https://www.google.com/search?q=%s";
    case ENGINE_DUCKDUCKGO: return "https://duckduckgo.com/?q=%s";
    case ENGINE_BING: return "https://www.bing.com/search?q=%s";
    case ENGINE_ECOSIA: return "https://www.ecosia.org/search?q=%s";
    case ENGINE_STARTPAGE: return "https://www.startpage.com/sp/search?query=%s";
    case ENGINE_KAGI: return "https://kagi.com/search?q=%s";
    case ENGINE_BRAVE: return "https://search.brave.com/search?q=%s";
    case ENGINE_QWANT: return "https://www.qwant.com/?q=%s";
    }
    return "https://www.google.com/search?q=%s";
}

const char *settings_theme_name(Theme theme) {
    switch (theme) {
    case THEME_SYSTEM: return "system";
    case THEME_LIGHT: return "light";
    case THEME_DARK: return "dark";
    }
    return "system";
}

Theme settings_theme_from_name(const char *name) {
    if (g_strcmp0(name, "light") == 0) return THEME_LIGHT;
    if (g_strcmp0(name, "dark") == 0) return THEME_DARK;
    return THEME_SYSTEM;
}

const char *settings_layout_name(WindowLayout layout) {
    switch (layout) {
    case LAYOUT_SIDEBAR: return "sidebar";
    case LAYOUT_TOP_TABS: return "top";
    }
    return "sidebar";
}

WindowLayout settings_layout_from_name(const char *name) {
    if (g_strcmp0(name, "top") == 0) return LAYOUT_TOP_TABS;
    return LAYOUT_SIDEBAR;
}

Settings *settings_open(const char *path) {
    Settings *s = g_new0(Settings, 1);
    s->path = g_strdup(path);
    s->engine = ENGINE_GOOGLE;
    s->block_ads = TRUE;
    s->restore_session = TRUE;
    s->sidebar = TRUE;
    s->layout = LAYOUT_SIDEBAR;
    s->sidebar_icons_only = FALSE;
    s->sidebar_show_newtab = TRUE;
    s->sidebar_show_bookmarks = TRUE;
    s->sidebar_show_downloads = TRUE;
    s->sidebar_show_profile = TRUE;
    s->high_contrast_tabs = FALSE;
    s->roomy_tabs = FALSE;
    s->bookmarks_bar = TRUE;
    s->bookmarks_bar_icons = FALSE;
    s->block_popups = TRUE;
    s->custom_filters = TRUE;
    s->suggest = FALSE;
    s->clean_links = TRUE;
    s->omnibox_commands = TRUE;
    s->web_inspector = TRUE;
    s->developer_local = TRUE;
    s->theme = THEME_SYSTEM;
    s->proxy = g_strdup("");
    s->warn_download_duplicates = TRUE;
    s->ask_where_to_save = FALSE;
    s->remember_download_folder = FALSE;
    s->always_show_downloads = FALSE;
    s->last_download_dir = g_strdup("");
    s->translate_enabled = TRUE;
    s->translate_target = g_strdup(TRANSLATE_DEFAULT_TARGET);
    s->translate_endpoint = g_strdup(TRANSLATE_DEFAULT_ENDPOINT);
    s->tab_sleep_enabled = TRUE;
    s->tab_sleep_minutes = 30;
    s->tab_sleep_max_tabs = 12;

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        char *engine = g_key_file_get_string(file, "general", "engine", NULL);
        if (engine) {
            s->engine = settings_engine_from_name(engine);
            g_free(engine);
        }
        char *theme = g_key_file_get_string(file, "general", "theme", NULL);
        if (theme) {
            s->theme = settings_theme_from_name(theme);
            g_free(theme);
        }
        char *layout = g_key_file_get_string(file, "general", "layout", NULL);
        if (layout) {
            s->layout = settings_layout_from_name(layout);
            g_free(layout);
        }
        char *proxy = g_key_file_get_string(file, "general", "proxy", NULL);
        if (proxy) {
            g_free(s->proxy);
            s->proxy = proxy;
        }
        char *translate_target = g_key_file_get_string(file, "general", "translate-target", NULL);
        if (translate_target) {
            if (translate_language_known(translate_target)) {
                g_free(s->translate_target);
                s->translate_target = translate_target;
            } else {
                g_free(translate_target);
            }
        }
        char *translate_endpoint = g_key_file_get_string(file, "general", "translate-endpoint", NULL);
        if (translate_endpoint) {
            g_free(s->translate_endpoint);
            s->translate_endpoint = translate_endpoint;
        }
        GError *e = NULL;
        gboolean b = g_key_file_get_boolean(file, "general", "block-ads", &e);
        if (e) g_clear_error(&e);
        else s->block_ads = b;
        b = g_key_file_get_boolean(file, "general", "restore-session", &e);
        if (e) g_clear_error(&e);
        else s->restore_session = b;
        b = g_key_file_get_boolean(file, "general", "sidebar", &e);
        if (e) g_clear_error(&e);
        else s->sidebar = b;
        b = g_key_file_get_boolean(file, "general", "sidebar-icons-only", &e);
        if (e) g_clear_error(&e);
        else s->sidebar_icons_only = b;
        b = g_key_file_get_boolean(file, "general", "sidebar-newtab", &e);
        if (e) g_clear_error(&e);
        else s->sidebar_show_newtab = b;
        b = g_key_file_get_boolean(file, "general", "sidebar-bookmarks", &e);
        if (e) g_clear_error(&e);
        else s->sidebar_show_bookmarks = b;
        b = g_key_file_get_boolean(file, "general", "sidebar-downloads", &e);
        if (e) g_clear_error(&e);
        else s->sidebar_show_downloads = b;
        b = g_key_file_get_boolean(file, "general", "sidebar-profile", &e);
        if (e) g_clear_error(&e);
        else s->sidebar_show_profile = b;
        b = g_key_file_get_boolean(file, "general", "high-contrast-tabs", &e);
        if (e) g_clear_error(&e);
        else s->high_contrast_tabs = b;
        b = g_key_file_get_boolean(file, "general", "roomy-tabs", &e);
        if (e) g_clear_error(&e);
        else s->roomy_tabs = b;
        b = g_key_file_get_boolean(file, "general", "bookmarks-bar", &e);
        if (e) g_clear_error(&e);
        else s->bookmarks_bar = b;
        b = g_key_file_get_boolean(file, "general", "bookmarks-bar-icons", &e);
        if (e) g_clear_error(&e);
        else s->bookmarks_bar_icons = b;
        b = g_key_file_get_boolean(file, "general", "warn-download-duplicates", &e);
        if (e) g_clear_error(&e);
        else s->warn_download_duplicates = b;
        b = g_key_file_get_boolean(file, "general", "ask-where-to-save", &e);
        if (e) g_clear_error(&e);
        else s->ask_where_to_save = b;
        b = g_key_file_get_boolean(file, "general", "remember-download-folder", &e);
        if (e) g_clear_error(&e);
        else s->remember_download_folder = b;
        b = g_key_file_get_boolean(file, "general", "always-show-downloads", &e);
        if (e) g_clear_error(&e);
        else s->always_show_downloads = b;
        char *last_dir = g_key_file_get_string(file, "general", "last-download-dir", NULL);
        if (last_dir) {
            g_free(s->last_download_dir);
            s->last_download_dir = last_dir;
        }
        b = g_key_file_get_boolean(file, "general", "block-popups", &e);
        if (e) g_clear_error(&e);
        else s->block_popups = b;
        b = g_key_file_get_boolean(file, "general", "custom-filters", &e);
        if (e) g_clear_error(&e);
        else s->custom_filters = b;
        b = g_key_file_get_boolean(file, "general", "suggestions", &e);
        if (e) g_clear_error(&e);
        else s->suggest = b;
        b = g_key_file_get_boolean(file, "general", "clean-links", &e);
        if (e) g_clear_error(&e);
        else s->clean_links = b;
        b = g_key_file_get_boolean(file, "general", "omnibox-commands", &e);
        if (e) g_clear_error(&e);
        else s->omnibox_commands = b;
        b = g_key_file_get_boolean(file, "general", "web-inspector", &e);
        if (e) g_clear_error(&e);
        else s->web_inspector = b;
        b = g_key_file_get_boolean(file, "general", "developer-local", &e);
        if (e) g_clear_error(&e);
        else s->developer_local = b;
        b = g_key_file_get_boolean(file, "general", "translate-enabled", &e);
        if (e) g_clear_error(&e);
        else s->translate_enabled = b;
        b = g_key_file_get_boolean(file, "general", "tab-sleep-enabled", &e);
        if (e) g_clear_error(&e);
        else s->tab_sleep_enabled = b;
        gint minutes = g_key_file_get_integer(file, "general", "tab-sleep-minutes", &e);
        if (e) g_clear_error(&e);
        else if (minutes >= 1 && minutes <= 240) s->tab_sleep_minutes = minutes;
        gint max_tabs = g_key_file_get_integer(file, "general", "tab-sleep-max-tabs", &e);
        if (e) g_clear_error(&e);
        else if (max_tabs >= 2 && max_tabs <= 100) s->tab_sleep_max_tabs = max_tabs;
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return s;
}

void settings_save(Settings *s) {
    if (s == NULL) return;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, "general", "engine", settings_engine_name(s->engine));
    g_key_file_set_string(file, "general", "theme", settings_theme_name(s->theme));
    g_key_file_set_string(file, "general", "proxy", s->proxy ? s->proxy : "");
    g_key_file_set_boolean(file, "general", "block-ads", s->block_ads);
    g_key_file_set_boolean(file, "general", "restore-session", s->restore_session);
    g_key_file_set_boolean(file, "general", "sidebar", s->sidebar);
    g_key_file_set_string(file, "general", "layout", settings_layout_name(s->layout));
    g_key_file_set_boolean(file, "general", "sidebar-icons-only", s->sidebar_icons_only);
    g_key_file_set_boolean(file, "general", "sidebar-newtab", s->sidebar_show_newtab);
    g_key_file_set_boolean(file, "general", "sidebar-bookmarks", s->sidebar_show_bookmarks);
    g_key_file_set_boolean(file, "general", "sidebar-downloads", s->sidebar_show_downloads);
    g_key_file_set_boolean(file, "general", "sidebar-profile", s->sidebar_show_profile);
    g_key_file_set_boolean(file, "general", "high-contrast-tabs", s->high_contrast_tabs);
    g_key_file_set_boolean(file, "general", "roomy-tabs", s->roomy_tabs);
    g_key_file_set_boolean(file, "general", "bookmarks-bar", s->bookmarks_bar);
    g_key_file_set_boolean(file, "general", "bookmarks-bar-icons", s->bookmarks_bar_icons);
    g_key_file_set_boolean(file, "general", "warn-download-duplicates", s->warn_download_duplicates);
    g_key_file_set_boolean(file, "general", "ask-where-to-save", s->ask_where_to_save);
    g_key_file_set_boolean(file, "general", "remember-download-folder", s->remember_download_folder);
    g_key_file_set_boolean(file, "general", "always-show-downloads", s->always_show_downloads);
    g_key_file_set_string(file, "general", "last-download-dir", s->last_download_dir ? s->last_download_dir : "");
    g_key_file_set_boolean(file, "general", "block-popups", s->block_popups);
    g_key_file_set_boolean(file, "general", "custom-filters", s->custom_filters);
    g_key_file_set_boolean(file, "general", "suggestions", s->suggest);
    g_key_file_set_boolean(file, "general", "clean-links", s->clean_links);
    g_key_file_set_boolean(file, "general", "omnibox-commands", s->omnibox_commands);
    g_key_file_set_boolean(file, "general", "web-inspector", s->web_inspector);
    g_key_file_set_boolean(file, "general", "developer-local", s->developer_local);
    g_key_file_set_boolean(file, "general", "translate-enabled", s->translate_enabled);
    g_key_file_set_string(file, "general", "translate-target",
                          s->translate_target ? s->translate_target : TRANSLATE_DEFAULT_TARGET);
    g_key_file_set_string(file, "general", "translate-endpoint",
                          s->translate_endpoint ? s->translate_endpoint : TRANSLATE_DEFAULT_ENDPOINT);
    g_key_file_set_boolean(file, "general", "tab-sleep-enabled", s->tab_sleep_enabled);
    g_key_file_set_integer(file, "general", "tab-sleep-minutes", s->tab_sleep_minutes);
    g_key_file_set_integer(file, "general", "tab-sleep-max-tabs", s->tab_sleep_max_tabs);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *dir = g_path_get_dirname(s->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(s->path, data, (gssize)len, &error)) {
        g_warning("search: could not save settings to %s: %s", s->path, error->message);
        g_error_free(error);
    }
    g_free(data);
    g_key_file_free(file);
}

void settings_free(Settings *s) {
    if (s == NULL) return;
    g_free(s->path);
    g_free(s->proxy);
    g_free(s->last_download_dir);
    g_free(s->translate_target);
    g_free(s->translate_endpoint);
    g_free(s);
}
