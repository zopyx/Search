#include "settings.h"
#include "translate.h"

#include <glib/gstdio.h>
#include <gio/gio.h>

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

// Puts every field back to its default. Safe on a zeroed struct and on one in
// use (the owned strings are freed); the path is left alone.
static void settings_defaults(Settings *s) {
    s->engine = ENGINE_GOOGLE;
    s->block_ads = TRUE;
    s->restore_session = TRUE;
    s->sidebar = TRUE;
    s->bookmarks_bar = TRUE;
    s->bookmarks_bar_icons = FALSE;
    s->block_popups = TRUE;
    s->custom_filters = TRUE;
    s->suggest = FALSE;
    s->web_inspector = TRUE;
    s->developer_local = TRUE;
    s->theme = THEME_SYSTEM;
    g_free(s->proxy);
    s->proxy = g_strdup("");
    s->warn_download_duplicates = TRUE;
    s->ask_where_to_save = FALSE;
    s->remember_download_folder = FALSE;
    s->always_show_downloads = FALSE;
    g_free(s->last_download_dir);
    s->last_download_dir = g_strdup("");
    s->translate_enabled = TRUE;
    g_free(s->translate_target);
    s->translate_target = g_strdup(TRANSLATE_DEFAULT_TARGET);
    g_free(s->translate_endpoint);
    s->translate_endpoint = g_strdup(TRANSLATE_DEFAULT_ENDPOINT);
}

void settings_reset_defaults(Settings *s) {
    if (s == NULL) return;
    settings_defaults(s);
}

static gboolean read_bool(GKeyFile *file, const char *key, gboolean fallback) {
    GError *error = NULL;
    gboolean value = g_key_file_get_boolean(file, "general", key, &error);
    if (error != NULL) {
        g_error_free(error);
        return fallback;
    }
    return value;
}

static void read_string(GKeyFile *file, const char *key, char **slot) {
    char *value = g_key_file_get_string(file, "general", key, NULL);
    if (value == NULL) return;
    g_free(*slot);
    *slot = value;
}

static void settings_apply_file(Settings *s, GKeyFile *file) {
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
    read_string(file, "proxy", &s->proxy);
    char *translate_target = g_key_file_get_string(file, "general", "translate-target", NULL);
    if (translate_target) {
        if (translate_language_known(translate_target)) {
            g_free(s->translate_target);
            s->translate_target = translate_target;
        } else {
            g_free(translate_target);
        }
    }
    read_string(file, "translate-endpoint", &s->translate_endpoint);

    s->block_ads = read_bool(file, "block-ads", s->block_ads);
    s->restore_session = read_bool(file, "restore-session", s->restore_session);
    s->sidebar = read_bool(file, "sidebar", s->sidebar);
    s->bookmarks_bar = read_bool(file, "bookmarks-bar", s->bookmarks_bar);
    s->bookmarks_bar_icons = read_bool(file, "bookmarks-bar-icons", s->bookmarks_bar_icons);
    s->warn_download_duplicates =
        read_bool(file, "warn-download-duplicates", s->warn_download_duplicates);
    s->ask_where_to_save = read_bool(file, "ask-where-to-save", s->ask_where_to_save);
    s->remember_download_folder =
        read_bool(file, "remember-download-folder", s->remember_download_folder);
    s->always_show_downloads =
        read_bool(file, "always-show-downloads", s->always_show_downloads);
    read_string(file, "last-download-dir", &s->last_download_dir);
    s->block_popups = read_bool(file, "block-popups", s->block_popups);
    s->custom_filters = read_bool(file, "custom-filters", s->custom_filters);
    s->suggest = read_bool(file, "suggestions", s->suggest);
    s->web_inspector = read_bool(file, "web-inspector", s->web_inspector);
    s->developer_local = read_bool(file, "developer-local", s->developer_local);
    s->translate_enabled = read_bool(file, "translate-enabled", s->translate_enabled);
}

Settings *settings_open(const char *path) {
    Settings *s = g_new0(Settings, 1);
    s->path = g_strdup(path);
    settings_defaults(s);

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        settings_apply_file(s, file);
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return s;
}

static void settings_fill_file(const Settings *s, GKeyFile *file) {
    g_key_file_set_string(file, "general", "engine", settings_engine_name(s->engine));
    g_key_file_set_string(file, "general", "theme", settings_theme_name(s->theme));
    g_key_file_set_string(file, "general", "proxy", s->proxy ? s->proxy : "");
    g_key_file_set_boolean(file, "general", "block-ads", s->block_ads);
    g_key_file_set_boolean(file, "general", "restore-session", s->restore_session);
    g_key_file_set_boolean(file, "general", "sidebar", s->sidebar);
    g_key_file_set_boolean(file, "general", "bookmarks-bar", s->bookmarks_bar);
    g_key_file_set_boolean(file, "general", "bookmarks-bar-icons", s->bookmarks_bar_icons);
    g_key_file_set_boolean(file, "general", "warn-download-duplicates", s->warn_download_duplicates);
    g_key_file_set_boolean(file, "general", "ask-where-to-save", s->ask_where_to_save);
    g_key_file_set_boolean(file, "general", "remember-download-folder", s->remember_download_folder);
    g_key_file_set_boolean(file, "general", "always-show-downloads", s->always_show_downloads);
    g_key_file_set_string(file, "general", "last-download-dir",
                          s->last_download_dir ? s->last_download_dir : "");
    g_key_file_set_boolean(file, "general", "block-popups", s->block_popups);
    g_key_file_set_boolean(file, "general", "custom-filters", s->custom_filters);
    g_key_file_set_boolean(file, "general", "suggestions", s->suggest);
    g_key_file_set_boolean(file, "general", "web-inspector", s->web_inspector);
    g_key_file_set_boolean(file, "general", "developer-local", s->developer_local);
    g_key_file_set_boolean(file, "general", "translate-enabled", s->translate_enabled);
    g_key_file_set_string(file, "general", "translate-target",
                          s->translate_target ? s->translate_target : TRANSLATE_DEFAULT_TARGET);
    g_key_file_set_string(file, "general", "translate-endpoint",
                          s->translate_endpoint ? s->translate_endpoint : TRANSLATE_DEFAULT_ENDPOINT);
}

char *settings_export_data(const Settings *s, gsize *length) {
    if (s == NULL) return NULL;
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "transfer", "version", 1);
    g_key_file_set_string(file, "transfer", "format", "search-settings");
    settings_fill_file(s, file);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    g_key_file_free(file);
    if (length != NULL) *length = len;
    return data;
}

gboolean settings_import_data(Settings *s, const char *data, gsize length, GError **error) {
    if (s == NULL) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "No settings to import into.");
        return FALSE;
    }
    GKeyFile *file = g_key_file_new();
    if (!g_key_file_load_from_data(file, data, length, G_KEY_FILE_NONE, error)) {
        g_key_file_free(file);
        return FALSE;
    }
    if (!g_key_file_has_group(file, "general")) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Not a Search settings file (missing [general]).");
        g_key_file_free(file);
        return FALSE;
    }
    if (g_key_file_has_group(file, "transfer")) {
        GError *verr = NULL;
        int version = g_key_file_get_integer(file, "transfer", "version", &verr);
        if (verr != NULL) g_error_free(verr);
        else if (version > 1) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                        "Settings file version %d is newer than this Search understands.", version);
            g_key_file_free(file);
            return FALSE;
        }
    }
    settings_defaults(s);
    settings_apply_file(s, file);
    g_key_file_free(file);
    return TRUE;
}

void settings_save(Settings *s) {
    if (s == NULL) return;
    GKeyFile *file = g_key_file_new();
    settings_fill_file(s, file);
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
