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

Settings *settings_open(const char *path) {
    Settings *s = g_new0(Settings, 1);
    s->path = g_strdup(path);
    s->engine = ENGINE_GOOGLE;
    s->block_ads = TRUE;
    s->restore_session = TRUE;
    s->sidebar = TRUE;
    s->theme = THEME_SYSTEM;
    s->proxy = g_strdup("");
    s->translate_enabled = TRUE;
    s->translate_target = g_strdup(TRANSLATE_DEFAULT_TARGET);
    s->translate_endpoint = g_strdup(TRANSLATE_DEFAULT_ENDPOINT);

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
        if (e) { g_error_free(e); e = NULL; }
        else s->block_ads = b;
        b = g_key_file_get_boolean(file, "general", "restore-session", &e);
        if (e) { g_error_free(e); e = NULL; }
        else s->restore_session = b;
        b = g_key_file_get_boolean(file, "general", "sidebar", &e);
        if (e) { g_error_free(e); e = NULL; }
        else s->sidebar = b;
        b = g_key_file_get_boolean(file, "general", "translate-enabled", &e);
        if (e) { g_error_free(e); e = NULL; }
        else s->translate_enabled = b;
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
    g_key_file_set_boolean(file, "general", "translate-enabled", s->translate_enabled);
    g_key_file_set_string(file, "general", "translate-target",
                          s->translate_target ? s->translate_target : TRANSLATE_DEFAULT_TARGET);
    g_key_file_set_string(file, "general", "translate-endpoint",
                          s->translate_endpoint ? s->translate_endpoint : TRANSLATE_DEFAULT_ENDPOINT);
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
    g_free(s->translate_target);
    g_free(s->translate_endpoint);
    g_free(s);
}
